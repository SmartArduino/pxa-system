# 可选的游戏绘制与屏幕适配能力

这些能力没有默认帧缓存或堆容器，按需包含头文件。游戏帧使用调用方提供的命令缓冲，资源上传使用可复用的调用方暂存区。

- `game.hpp` 的 `Frame::palette_triangles(vertices, index)` 编码不带深度的纯色 painter 三角形批次。顶点 `depth_q8` 必须为零，`light` 选择合法的调色板光照行。适用于已排序的封闭等距场景；开放世界仍应使用深度测试。
- `game_upload.hpp` 的 `game::Upload(renderer, scratch)` 支持 INDEX8 纹理和 RGB565 调色板同步上传，检查尺寸、槽位、能力和暂存容量。允许源数据与暂存区重叠，返回后即可复用。纹理需要 `20 + width*height` 字节；调色板需要 `20 + 512*light_levels` 字节。上传完成后的资源内存由 Host 负责。
- 静态贴图优先在 `resources.json` 中声明，通过 `context.assets().load(AssetKind::texture, path)` 和 `renderer.bind_asset()` 绑定。这样无需把同一大图同时驻留在代码映射、Guest 线性内存和上传缓冲中。绑定后可释放临时 Asset，Renderer 保留资源。
- `game_quality.hpp` 的 `AdaptiveResolution` 使用累计 Host 光栅耗时和已渲染帧数做带迟滞的分辨率选择。预热 600 帧后，连续四个采样窗口超过 40 ms 才建议降档；连续二十个窗口低于 20 ms 且更精细档位未曾超预算才建议升档。面板排队时间不参与降画质判断。调用方负责采样频率与 Renderer 重建；未包含头文件的应用没有默认开销。
- `input.hpp` 将手柄、触摸/鼠标、音量键统一为应用级输入。声明 `on_controller(Context&, const input::ControllerState&)`、`on_pointer(Context&, const input::Pointer&)` 或 `on_volume_key(Context&, const input::VolumeKeyEvent&)` 即自动订阅，无需 Canvas 或 `view()`，可直接使用 GameRender / Surface。`input::Controller` 为 12 B、无堆分配，回调内更新并消费按下/松开边沿，逐帧查询持续方向；后台清空状态。见 `examples/game-input`。原 `ui_controller.hpp` 和 `ui_input.hpp` 保留兼容别名；区域内的控件指针回调仍有独立用途。
- `ui_geometry.hpp` 的 `safe_rectangle(metrics)` 返回位于安全边距和圆角/圆形轮廓内的保守矩形；背景仍可铺满屏幕。`scale_display(metrics,w,h)` 将安全距离、圆角和像素密度一次性换算到渲染坐标。Canvas 指针先用现有 `surface_point()` 换成物理像素，再映射到渲染坐标，避免重复 DPI 缩放。

Host 为不透明、横向 1:1 的 INDEX8 sprite 提供专用内核。相邻同高、同源、同尺寸且横向连续的重复 sprite 批次会复用已经绘制的行，按倍增长度复制；不增加临时缓存。透明、缩放、不同源或裁剪不满足条件时保留通用路径。分行光栅化的输出与逐个绘制一致。

示例应用 `jump-jump-3d-cpp` 使用有限三角形批次、三档抗锯齿字体和抖动背景；`pixel-dungeon-cpp` 使用外置贴图、整数像素缩放、固定存档缓冲和 Host 音频时钟。两者的共享适配器位于 pxa-apps 的 `common/cpp/`，不属于所有应用的默认启动路径。

## 在创建前试算资源

按需包含 `<pxa/game_plan.hpp>`。`game::plan(candidates, manifest, budget, reports)` 使用调用方给出的额度，按偏好顺序返回第一个可行候选的下标。`reports` 至少与候选等长；没有可行项时返回 `resource_limit`，仍可检查各项的 `reason`。只接受明确的宽、高和非零命令上限，不替自动协商猜尺寸。试算不查询系统空闲量，不分配或锁定资源；实际 `create()` 和绑定仍需处理失败。

- `required_groups` 和 `preferred_groups` 是清单下标掩码，最多 64 组。先纳入全部必需组，再按清单顺序尝试可选组；同槽的高低清替代品应按偏好排列。检查 `selected_groups` 和 `first_omission`，不要向未选中的槽发绘制命令。
- `PlanBudget` 分开指定内部和外部内存的总额度、最大连续块、保留量和在途旧资源字节数。只把尚未扣除的占用填入 `reserve` 和 `retiring`，不要重复计费。`GroupCost` 是该组常驻字节、最大单次常驻分配和串行加载所需临时字节；最大分配填零按整组算。并发解码时自行合并临时峰值。
- 试算按 ESP 布局把 RGB565 色面、一份深度或覆盖缓冲、非借用模式的命令邮箱计入外部内存。邮箱默认三个槽。峰值为常驻量加最大临时量和在途量。对齐、分配器、元数据、音频和其他 UI 需另留预算。

## 更新驻留资源和排查坏帧

`renderer.replace_set(std::array{game::BindingUpdate{AssetKind::texture, 8, atlas.handle()}, game::BindingUpdate{AssetKind::texture, 3, 0}})` 在已有的 `asset-bindings` 能力上一次换绑槽 8、解绑槽 3，其他槽不变。不能重复指定同一槽；调色板使用 `AssetKind::palette` 和槽 0。整个批次成功后才释放临时句柄。这是 GameRender 绑定事务，不包含 Canvas 换页或资源加载。

先用 `renderer.supports(game::RenderCapability::region_upload)` 检查局部更新；旧 Host 仍需上传整张图或整套色表。`Upload::update_region({slot}, left, top, width, height, pixels, stride)` 的目标是已绑定的 INDEX8 纹理，`pixels` 从源矩形首像素开始，`stride` 是源行距字节数，省略时要求数据紧密排列且长度恰好为宽乘高。`update_palette(first_row, colors)` 按 256 个 RGB565 颜色一行更新已有色表。修改一行只需 532 B 暂存。若绑定独占资源，参考 Host 可直接写入小补丁；句柄、缓存或排队帧仍在引用时会复制完整资源。应预留副本空间，失败时不改变绑定。

`renderer.diagnostics()` 可查看 `resident({slot})`、`palette_resident`、`binding_revision`、上传量、最近上传和提交状态，以及 `last_rejection`。按 `frame_id` 核对出错帧，不把上一次错误当作当前结果。`Frame::try_quad()` 对量化后零面积的纯色面返回 `PrimitiveResult::culled`，不写命令；能力或容量不足仍报错。`quad()` 和 `solid_depth_quad()` 也跳过零面积面。整帧没有命令时不能提交。

调用 `renderer.submit_trace(game::TraceAction::start)` 清空并开始采样，`submit_trace()` 读取，`TraceAction::stop` 停止并保留最近八次提交。只遍历 `samples[0..count)`。`duration_us` 包括同步回调，借用模式会包含光栅工作，排队模式不包含后续等待；不能据此计算面板 FPS。旧 Host 返回 `unsupported` 时退回 `telemetry()`。

## 图集、锁角和安全区

`ui::safe_span(display, top, bottom, ui::GestureAvoidance::all)` 返回覆盖整个 `[top, bottom)` 高度的安全横向交集。圆屏顶栏与中间按钮分别计算；空矩形表示该高度不可用。用同一矩形绘制和命中，在布局或密度变化后重算。

```cpp
pxa::ui::CanvasCommands<768> hud;
hud.nine_patch({4, 4, 160, 48}, atlas, {0, 0, 40, 40}, {10, 10, 10, 10})
   .image_region({10, 12, 32, 32}, atlas, {40, 0, 24, 32})
   .meter({48, 20, 104, 12}, atlas, {0, 40, 80, 12}, {0, 52, 80, 12}, 32768);
```

`atlas` 是已加载的 IMAGE。`image_region` 默认等比居中、最近邻采样；`cover` 居中裁切，`stretch` 显式拉伸。`nine_patch` 的四个边距依次为左、上、右、下，源中心必须为正；目标过小时四角统一缩小，共享边界取整。`meter` 用 0–65536 表示从空到满，裁出固定填充图的左侧，不压缩高光。实现复用 Canvas 的裁剪、整图变换和弹栈，每片 54 B；完整九宫格需要 486 B，超过默认 480 B。保留额外一层裁剪深度；平滑采样要给子图预留防串色保护边。容量不足时检查 `present()` 的错误，`reset()` 后再重绘。

验证：运行 `tools/package/test_guest_cpp.sh`；`game_arcade_test` 检查真实 Host 光栅结果、裁剪、分行与逐实例等价、上传重叠、零堆分配和屏幕安全区域。
