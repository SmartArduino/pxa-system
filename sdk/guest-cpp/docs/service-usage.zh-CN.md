# C++ 服务接口、所有权和读写

应用可以用下表选择类型化接口。示例见 [SDK Patterns](../examples/sdk-patterns/README.zh-CN.md) 和 [Service safety](../examples/service-safety/README.zh-CN.md)。

| 任务 | 接口与约束 |
| --- | --- |
| 保存标量或自定义存档 | `StorageService::get_value<T>` 和 `set_value`。复合值使用显式版本和 codec |
| 处理字节流 | `binary::Reader`、`binary::Writer`。逐字段指定类型和端序，避免依赖结构体内存布局 |
| 持有定长文本 | `FixedText<N>`。更新时检查容量和 UTF-8 |
| 写入 RGB565 | `SurfaceFrame::rgb565()` 提供借用视图，按行步长访问 |
| 绑定输入框 | `TextInput(...).box(State<TextInputBox>&)`，按需配置 `max_bytes`、`single_line` 和提交回调 |
| 判断 UI 能力 | `decode_start_ui_capabilities`、`decode_ui_capabilities` 和 `supports` |
| 读取启动语言与时钟通知 | `decode_start_system_environment` 和 `decode_clock_tick` |

## 资源和任务的生命周期

`Transport` 应放在地址稳定的 `Context` 中，或由应用稳定持有并通过引用传递。`Task` 为单一消费者：

```cpp
auto task = context.clock().now();
auto now = co_await std::move(task);
// 或：context.tasks().start(operation()); 检查返回的 Result<void>。
```

小型服务参数在调用时快照；Context、底层资源以及显式借用的输出/外部 packet 仍须在操作完成或取消前有效。任务不延长资源的 Host 生命周期；关闭底层资源后，Host 可以拒绝已经创建的请求。

```cpp
std::array bands{pxa::EqBand{1000, -256, 256}};
auto graph = session.graph(-12 * 256, bands);
pxa::AudioSession moved(std::move(session));
// 此后可以改动/销毁 bands，任务仍提交原参数；moved 必须保持打开。
auto applied = co_await std::move(graph);
```

`AudioSession::format()`、`Asset::descriptor()`、`Renderer::info()` 在左值上借用，在右值上返回小型值。`Renderer::frame()` 需要左值 Renderer。保存 `SurfaceFrame` 后再调用 `pixels()/rgb565()`；视图必须在 present、close、reset 或租约销毁前丢弃。

Frame 成功提交后不能重用；为下一帧重新调用 `renderer.frame(buffer)`。`would_block` 可重试同一 Frame；若另一帧已经成功提交，则旧 Frame 被判为 `bad_state`。DrawBuffer 仍由应用独占管理，不能同时交给多个正在编码/等待提交的帧。

HTTP 输入不得借用输出 packet 内存；普通 IPC 编码同样拒绝危险重叠。需要原地 IPC 时使用 `encode_ipc_call_in_place/encode_ipc_reply_in_place` 或类型化 Contract 接口。外部 packet 与输出仍借用至任务完成/取消。

`close()` 是可以检查错误并重试的操作；析构和 `reset()` 是尽力关闭并释放 Guest 所有权，不能在任意 Host 关闭失败后保证回收。应用需要可靠获知关闭失败时必须显式检查 `close()`。

## 有进度的 IO

```cpp
#include <pxa/io.hpp>

pxa::ReadTransfer transfer(buffer); // buffer / file 活到所有步骤完成
auto step = transfer.step(file, 1024);
if (!step) {
    // transfer.transferred() 保留先前进度；由业务决定放弃或重试。
} else if (step->state == pxa::TransferState::blocked) {
    // 等待下一事件或 co_await context.clock().yield()，不要忙等。
} else if (step->state == pxa::TransferState::end) {
    // 提前 EOF；completed_bytes() 只包含已经收到的内容。
}
```

complete 表示调用方所给 buffer 填满 / 写完，不能把它当成文件一定已到 EOF。
读返回 0 表示 EOF，写返回 0 表示没有进展；would_block 也是 blocked。
错误不重置进度，超过本次 span 的返回长度不推进游标。每次 max_bytes 必须大于 0；
空或已经完成的 transfer 不调用 IO。移动会使旧游标不再借用原缓冲。
`step_with` 可接入 PCM（`session.write_pcm`）等不同命名接口；PCM max_bytes 和
总容量需要按音频帧字节对齐。它不会悄悄做复制、转码、等待或无限重试。

## 自定义数据 codec

```cpp
#include <pxa/codec.hpp>

struct Preferences { std::uint32_t level; bool sound; };
struct PreferencesCodec {
    using value_type = Preferences;
    static constexpr std::size_t max_bytes = 7;
    static pxa::Result<void> encode(pxa::binary::Writer& out,
                                     const Preferences& value) {
        if (auto r=out.write(std::uint16_t{1}); !r) return r;
        if (auto r=out.write(value.level); !r) return r;
        return out.write(value.sound);
    }
    static pxa::Result<Preferences> decode(pxa::binary::Reader& in) {
        auto version=in.read<std::uint16_t>();
        if (!version) return std::unexpected(version.error());
        if (*version!=1) return std::unexpected(pxa::Error::unsupported);
        auto level=in.read<std::uint32_t>();
        if (!level) return std::unexpected(level.error());
        auto sound=in.read<bool>();
        if (!sound) return std::unexpected(sound.error());
        return Preferences{*level,*sound};
    }
};
// 在协程中：
auto saved = co_await ctx.storage().set_value<PreferencesCodec>("prefs", Preferences{3,true});
auto value = co_await ctx.storage().get_value<PreferencesCodec>("prefs");
```

max_bytes 为编码上限，实际封包只发送成功编码的字节。decode 包装器拒绝超过
上限或未消耗完的尾部；codec 自己负责版本、值范围和其他业务约束。输出必须
拥有内容，不能返回借用 Host 响应的 string_view / span。编码失败可能已经修改
调用方的缓冲，调用方应只在成功后使用结果。这里不隐式序列化原生结构布局。

Storage 协议上限仍为 2048 B；Host 可以配置更小限额。默认拥有封包的较大
codec 可能超过配置的 coroutine slot，返回 resource_limit；不要默认扩大池。
此时可使用显式复用的外部 packet，最大键 + 最大值共需 2140 B。
外部 packet 必须活到任务完成 / 取消，不能同时给另一未完成请求使用；源对象
不得与外部 packet 重叠，键会在编码前单独快照。较大解码结果本身仍需要应用
选择合适的帧容量，codec 也可以在类型内部使用按需动态存储。

## 关闭与错误回调

`close()` 成功表示 Core 接受关闭请求，不承诺数据落盘或介质 fsync。
提交拒绝时保留句柄，可在合法事件阶段重试；已经关闭返回成功。析构 / reset
仍是尽力释放并放弃 Guest 所有权，停止阶段不调用 Host，由 Host 回收组件资源。
显式处理关闭错误后，若希望保留资源供下一事件重试，必须同时让资源对象继续存活。

`on_error(Context&, Error)` 接收已开始的 scope 任务未处理错误，以及可恢复 UI
提交错误。`TaskScope::start` 的分配 / 容量失败仍由它的 Result 返回，必须检查；
被 co_await 后由父任务处理的错误不会重复报告。App 错误钩子必须不抛异常，
不要在钩子中重新启动必然立即失败的同一任务形成递归循环。
