# 服务生命周期与真实 AOT 回归

使用可选的 UI、FS、Clock、Device、Surface、GameRender、Permission 与 Audio 服务，验证异步任务的参数快照和资源移动。此例不增加其他应用的默认能力、内存或清单权限。

启动后自动运行核心检查；`Repeat checks` 再运行一次，`Test audio` 验证音频打开、EQ 参数快照、移动后的查询和 flush，并播放一个短而低音量的测试音。权限被拒绝时显示错误，不擅自修改系统权限。文件只使用自身私有目录中的 `round-trip.bin`，成功后移除。

映射 Surface 必须声明 pinned linear memory；示例固定上限 131,072 B，与其初始两页相同，避免内存增长后 Host 保留的像素指针失效。这不是所有应用的默认配置。Surface 很小且隐藏；GameRender 仅验证一次提交及重复提交错误。测试数据不能用来声称实际游戏 FPS 提升。

构建并运行完整模拟器测试：

```sh
# 在 pxa-system 仓库中，使用已有模拟器构建目录。
artifacts="local/artifacts/service-safety/$(date +%Y%m%d-%H%M%S)"
cmake --build /path/to/simulator --target pxsys_cpp_service_safety_test
WAMRC=/path/to/wamrc WASI_SDK_PATH=/path/to/wasi-sdk-35 \
  bash tools/package/test_cpp_service_safety.sh /path/to/simulator "$artifacts/simulator"
```

脚本使用开发签名钥匙的公钥验证包；可通过 `PXA_SIGNING_KEY` 指定自有钥匙。私钥不会进入报告或测试包。三个真实 AOT 配置是 240×320/160 DPI、480×640/305 DPI 和 454×454 圆形/305 DPI，每个配置都检查核心/音频两次、前后台切换和重复启动。屏幕安全边距通过 SDK `SafeArea` 处理。

原生回归与 ASan/UBSan：

```sh
bash tools/package/test_guest_cpp.sh
clang++ -std=c++2c -O1 -g -Wall -Wextra -Werror -Wno-attributes \
  -fno-exceptions -fno-rtti -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I sdk/guest-cpp/include sdk/guest-cpp/tests/service_lifetime_test.cpp \
  sdk/guest-cpp/src/{runtime,game,surface}.cpp -o /tmp/service-lifetime
ASAN_OPTIONS=detect_stack_use_after_return=1:detect_leaks=1 \
  UBSAN_OPTIONS=halt_on_error=1 /tmp/service-lifetime
```

HTTP/IPC 重叠编码的独立回归在 `tests/encoding_alias_test.cpp`，链接 `src/{runtime,net,ipc}.cpp`；编译诊断在 `tests/test_service_diagnostics.py`。

[服务使用指南](../../docs/service-usage.zh-CN.md)介绍资源生命周期、请求编码和关闭操作。

性能复现先为修改前/后各提供完整 `guest-cpp` 目录，再使用 `tests/benchmark_fs.py --before ... --after ... --output ...`；它以相同 O3、关闭 exceptions/RTTI/builtins 的参数交替执行同一工作负载，校验导入次数、字节摘要及任务池占用。测的是原生 Guest 编码/分派成本和相同模拟导入，真实存储或网络延迟应另测。

设备复现使用项目工作区的 PXADB。先构建/安装临时 `service-safety` 包，并在第一次点击 `Test audio` 时批准该测试包的可选音频权限；脚本默认不授权或修改设备设置。默认点击坐标对应296×240 pai-touch 的按钮中心，其他布局使用 `--core-point x,y --audio-point x,y` 调整。

```sh
python3 sdk/guest-cpp/examples/service-safety/tests/run_device.py \
  --pxadb /path/to/pxa-projects/tools/pxadb/pxadb.py --port /dev/ttyACM1 \
  --output "$artifacts/device" --repeat 3 --verify-text
```

`--verify-text` 需要 Pillow 与 tesseract，在有界等待期间截图识别实际结果；启动、重复核心检查、音频和恢复都必须看到成功文本。自动批准测试权限须显式传入 `--audio-allow-point x,y` 与对话框内该包的 `--permission-marker` 文本。省略 `--verify-text` 只采集截图，报告保留 `passed=false` 以待人工审核。

检查每轮的 `core-*.png` 和 `repeat-*.png` 显示 `Core checks OK`、`audio-*.png` 和 `resume-*.png` 显示 `Audio checks OK`。权限对话框或错误文本应判为失败，不能只以脚本退出码判断功能成功。`device.json` 将启动和稳定阶段分开，`MEMORY START/STOP` 测本次局部最小空闲值，不能和历史累计峰值混用。截图传输的临时内存也包含在该诊断窗口内；游戏内存应使用独立的无截图计时窗口。测试后通过 PXADB 卸载临时包，清除其私有目录与权限。
