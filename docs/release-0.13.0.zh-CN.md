# PXA System / DevKit 0.13.0

## 中文

- 视频可以输出到由 Host 写入的 Surface，减少解码后搬运帧数据的次数。先查询设备实际支持的格式、尺寸和输出方式。仍需兼容旧设备时，保留应用写入缓冲区的路径。
- 文件选择器和设置页支持更多手柄操作。改进目录授权、分段传输、文件替换和安装时的内存使用。
- 编译器基于固定的上游 WAMR 提交和 PXA 补丁构建，包含针对 Xtensa 和 RISC-V 的代码生成改进。重新编译应用后才会用到这些优化。
- DevKit 提供 Guest C/C++ SDK、WASI SDK 34、wamrc、模拟器和 PXADB。AI 工具单独发布为 [Agent Kit 0.8.0](https://github.com/SmartArduino/pxa-system/releases/tag/ai-kit-v0.8.0)。

Guest Core 仍为 2.1，AOT ABI 仍为 `wamr-pxa-aot-v6-core-1`。本版包含 FS 0.8、Audio 0.17、Surface 0.3、Video 0.4 和 Bluetooth 0.1。硬件能力因设备而异。只需普通应用写入的 Surface 时，可明确声明最低版本 0.2。依赖 Host 直接写入且没有回退路径的应用需要 0.3。

从[下载页](https://pxa.doit.am/docs/downloads/)选择对应平台的开发包。升级已有项目时，先在模拟器上运行同一组场景，再按芯片分别构建并签名。商城的 Wasm 包单独生成。浏览器运行时独立发布。

## English

Video can now write directly to a host-produced surface. Check the supported formats, dimensions and output paths on each device. Keep a guest-buffer path for older devices. This release also improves gamepad navigation, scoped file access, staged transfers and installer memory use.

The compiler builds from a pinned upstream WAMR revision with PXA patches for Xtensa and RISC-V. Rebuild each app to use the new code generation. The DevKit includes the C and C++ guest SDKs, WASI SDK 34, wamrc, the simulator and PXADB. [Agent Kit 0.8.0](https://github.com/SmartArduino/pxa-system/releases/tag/ai-kit-v0.8.0) ships separately.

Guest Core remains at 2.1 and the AOT ABI remains `wamr-pxa-aot-v6-core-1`. This release includes FS 0.8, Audio 0.17, Surface 0.3, Video 0.4 and Bluetooth 0.1. Hardware features vary. Guest-rendered surfaces can declare a minimum of 0.2. Apps requiring host-produced surfaces without a fallback need 0.3.

Choose a platform on the [downloads page](https://pxa.doit.am/en/docs/downloads/). Retest existing scenarios in the simulator, then build and sign one package per chip. Build the store's Wasm package separately. The browser runtime has its own release cycle.
