# 独立 C++26 DevKit

PXA 0.10.0 提供 Linux x86_64（glibc ≥ 2.39）与 Windows x64 原生开发套件。Guest SDK、CLI 和模拟器
共用发行号；Core 2.1、服务版本、Manifest/Container 版本及 AOT engine ABI
各自独立。0.2 系列的旧 Core 应用需要重新编译，不承诺直接二进制兼容。

## 开发入口

解压 `pxa-devkit-0.10.0-linux-x86_64.tar.gz`，将其 `bin` 加入 PATH：

```sh
pxa init hello
pxa run hello
pxa run hello --debug --watch
pxa run hello --profile sensecap-watcher
pxa build hello --target esp32s3,esp32s31,simulator --offline
pxa run hello --device /dev/ttyACM1 --baud 2000000
pxa publish hello/.pxa/variants/pxa-hello-esp32s3.pxa --check-only
pxa publish hello/.pxa/variants/pxa-hello-esp32s3.pxa --token-file /path/to/pxa-upload-token.json
```

当前工具的单目标构建默认写入 `dist/`，多目标构建按目标分别签名，文件写入 `.pxa/variants/`。原生包只含该目标的 AOT。旧版工具请逐个目标调用 `build --target TARGET --aot-only` 并指定不同的 `--output` 前缀。上架时另备独立的 Wasm 包。仅在用户明确要求合包时使用 `--allow-universal`。

每条 run 命令分别执行，关闭窗口或按 Ctrl+C 停止后再执行下一条。上传前先准备发布者身份及应用授权，不要直接照抄占位令牌路径。

`init` 创建普通 CMake C++26 工程，使用 `find_package(Pxa CONFIG REQUIRED)`。
设备命令读取真实 CPU 目标、安装签名包并核对实际激活状态。开发工具不替代
Host 的签名、Core、服务能力、资源预算及 AOT ABI 校验。

模拟器支持 `--duration-ms` 和 `--screenshot` 自动化。截图在正在运行的 Guest
画面上采集，随后退出；避免退出时覆盖成应用列表。模拟器不预测 ESP 的帧率。

使用 `pxa run hello --debug` 开启独立 PXADB 调试入口；命令会打印该实例的
`--simulator` 地址。`pxadb package run/stop/list` 操作当前 Host，并报告真实
活动状态；也可注入触摸和获取截图。普通运行不启动额外调试进程。

`--debug` 使用 Debug Wasm；桌面模拟器的 AOT 使用 O0，缩短反复修改时的编译等待。设备 AOT 和发布构建沿用目标默认优化。
两者保留相同的目标 ABI、代码模型与显式安全检查，并使用不同的构建和 AOT 缓存。交付前重建不带 `--debug` 的包，
再验证真实设备性能和内存；调试包的大小与运行速度不能代表发布包。

ESP32-S31 的 AOT 配方支持非对齐字访问。Guest 读取未对齐的 32 位字段时可用
`memcpy`，避免解引用未对齐的 C/C++ 指针。固定版本的 `wamrc` 可将 32 位字节翻转
生成为 `rev8`，也可将符合条件的 `a - (b << 1)` 和 `a - (b << 2)` 分别生成为
`esp.subx2` 和 `esp.subx4`。这些选择取决于目标指令集和优化后的表达式。

`--watch` 检查项目、相邻 common 目录和 SDK 文件的修改，合并连续保存。
先构建并验证完整新包，编译失败时继续运行原应用。模拟器成功更新会重启
Host/Guest；应用自己的文件存档保留，内存中的游戏状态不会自动迁移。

## 锁定、缓存与身份

首次构建生成可提交的 `pxa.lock`，包含 SDK 内容摘要、WASI 版本、Clang/wamrc
摘要、固定编译配方及 Core 要求，不含机器绝对路径、私钥或令牌。
已有项目不会随最新版本升级：只有 `pxa sdk update hello` 或显式
`--update-lock` 更新锁定。不同发行版本已安装时，工具自动选取锁定的 SDK；
相同版本内容不同时拒绝继续，避免把不同源码伪装为同一个正式版。

同一 CMake 配置只构建一次 Wasm。AOT 按 Wasm、编译器、CPU/flags 缓存，资源
缓存追踪实际声明的源文件与调色板；签名容器按完整清单、文件、SDK 和发布者
身份缓存。不变构建复用原签名包及其摘要；输出以完整 generation 原子切换。
`.pxa.build.json` 记录耗时、配置和摘要，`.pxa.provenance.json` 记录实际工具。

缓存在项目 `.pxa`，输出在 `dist`；SDK 安装目录可只读。自动生成的开发私钥
在用户数据目录 `pxa/identities/development.pem`，权限 0600，可用
`--signing-key` 或 `PXA_SIGNING_KEY` 指定既有发布身份。不要把临时开发身份当作
现有应用的升级身份。商城只接受已经登记/验证的发布者，上传令牌按应用授权，
可撤销、30 天过期，并随账户会话版本失效。发布命令验证包后逐块上传原文件，
不重签、不改 AOT、不重写清单；商城仍完成独立签名与发布身份审核。

`pxa clean hello --keep 2 --dry-run` 预览旧构建/包缓存，去掉 `--dry-run` 才清理；
`--aot` 可额外释放可重新生成的 AOT 缓存。它与构建共用锁，保留当前构建记录或
输出链接引用的目录、发布包、源码、锁、身份和模拟器数据。`--keep 0` 仍保留这些
引用项。缓存根目录是链接或构建记录损坏时会停止，避免误删待检查的数据。

## 在线与离线发行

```sh
pxa sdk install 0.10.0
pxa sdk install 0.10.0 --offline --manifest /media/0.10.0/distribution.json
```

两者读取同一份清单、签名及五个组件：sdk、devtools、runtime、toolchain、
simulator。内置分发公钥校验清单，再校验每个组件大小/SHA-256、安全解包并
原子安装到用户数据目录 `pxa/releases/0.10.0`。已安装版本不可覆盖。
首次完整包仍需通过可信官网/发行页取得，之后安装以其内置公钥为信任根。
App 发布者密钥和 DevKit 分发密钥是不同用途的身份，不随 SDK 分发私钥。

发行组装默认采用 `--toolchain-profile pxa`：保留 `wasm32-wasip1` 的 C/C++
头文件、库、编译/链接/归档及二进制检查工具，根据实际 ELF/PE 依赖保留所需库，
省去其他 WASI 目标、Clang C API 和独立调试器。`--toolchain-profile full` 保留
完整的上游工具链。裁剪只针对新组装的副本，保留许可证；Python 运行时只移除
构建期静态归档，保留编码、动态扩展和 sysconfig 信息。AOT 编译器移除不参与加载的
符号，编译器源码与维护者构建不受影响。不可在安装目录中手工裁剪来伪装同一发行版。

维护者使用产品工作区 `tools/release.py`，在固定 Ubuntu 24.04 镜像内构建、
测试和组装。普通 App 开发不编译 LLVM。`tools/release/metadata.py --check`
检查 VERSION 派生文件及商城协议目录；默认组装拒绝脏源码，临时验证才可
使用 `--allow-dirty`。清单记录系统/工作区提交，组件摘要、编译配方和宿主
支持范围；构建环境软件清单及许可文件随发行提供。

发布前验证空白环境、移动目录、带空格路径、只读安装、离线构建、缓存失效、
模拟器实际画面、真机激活以及商城迁移。所有文件上传完整后才公开发行；
正式版本和同名资产不覆盖。Linux x64 与 Windows x64 分别提供原生包；Windows
构建/组装入口在产品工作区的 `tools/portable/windows/`，发行清单标明 Windows
或 Wine 验证，Wine 检查不能声称为真实 Windows 实测。Linux ARM 与 macOS 可使用
受支持的容器开发流程；原生包需单独构建、封装并通过相同验收后发布。

应用使用 AI 工具时，从工作区 `.pxa/pxa` 启动；C 项目用 `init apps/demo --language c`。裸 DevKit 的 init 只创建 C++ 模板。迭代时保留 watch、锁与构建缓存，先测相关屏幕；交付时再做多目标构建和所需布局矩阵。详见[日常开发教程](https://pxa.doit.am/docs/dev-workflow/)。
