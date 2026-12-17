# 维护 WAMR 依赖

`wamr` 子模块指向 WAMR 官方 `main`，构建使用子模块与
`config/wamr.json` 共同固定的提交。从已有工作树更新时先运行
`git submodule sync -- wamr`，再运行 `git submodule update --init wamr`。

构建脚本通过 `prepare_overlay.py` 在构建目录生成源码副本。
`patches/pxa-runtime.patch` 保存平台与运行时改动，桌面和 ESP 固件还会应用
各自的加载器与平台补丁。编译器在 `patches/pxa-compiler.patch` 之上应用
RISC-V 指令选择和 ESP32-S3 访存补丁。默认 `wamrc` 缓存同时标识 WAMR 提交、
LLVM 提交和编译器补丁内容。

### ESP32-S31 编译器

ESP32-S31 单独使用 Espressif LLVM 23 的 RISC-V 后端。源码来自
[release/esp_23.x](https://github.com/espressif/llvm-project/tree/release/esp_23.x)，
构建使用 `config/wamr.json` 中 `llvm_esp32s31.commit` 指定的提交。
从源码构建时运行 `tools/package/build_wamrc.sh --esp32s31`，Windows 使用
`python tools/package/build_wamrc.py --esp32s31`。两条命令都输出可执行文件路径。
将 `--cached-only` 放在目标选项之后可检查离线缓存。DevKit 中的
`bin/wamrc-esp32s31` 可通过 `WAMRC_ESP32S31` 独立指定。打包会核对
`--llvm-version`、`--pxa-llvm-revision` 和 `--pxa-sched-model`，并把编译器摘要写入构建记录。
更新后需要重新生成应用 AOT，固件的 WAMR 引擎 ABI 不变。

目标配方使用 `--cpu=esp32s31-pxa`、`ilp32f` 和 `--opt-level=2`。
`llvm/RISCVSchedESP32S31.td` 定义了 HP 核的标量调度模型，继承上游
`esp32s31` 的指令集。专用模型默认启用 `TunePostRAScheduler`，在寄存器分配后
再按物理寄存器依赖调整指令顺序，覆盖分配阶段引入的栈访存。此步骤在编译主机
运行，无需在掌机增加任务或缓冲区。要单独评估此步骤，可保持 CPU 和其他参数
不变，在 `--cpu-features` 末尾追加 `,-use-postra-scheduler`。运行
`check_esp_scalar.py` 可对照显式开启、关闭及默认设置生成的指令。
原 CPU 名保留用于同一份 Wasm 的编译对照。修改模型会使
S31 编译器缓存失效。构建期间只在固定版本的 LLVM 工作树暂存 TableGen 定义，
结束后恢复源文件。如果已有本地修改，构建会拒绝覆盖。自定义 LLVM 目录应独占使用。
`--pxa-sched-model` 查询编译后的 LLVM MC 调度表，可用于检查离线编译器。
编译大型解释循环时，O3 的代码膨胀可能增加取指和栈访存成本。修改优化级别前，
请对比相同输入的模拟总耗时、长帧和生成代码大小。Guest 的 Wasm 优化级别独立设置。
该 CPU 的 `xespv` 对应 ESPV 2.2。
启用非对齐标量访存，显式关闭跳转表扩展 Zcmt 与硬件循环 Xesploop，
避免依赖当前运行时未管理的额外状态。通用 `WAMRC` 仍服务于 S3、P4 和桌面。
升级时需分别检查两个编译器，不能把旧版的 `xesppie` 直接传给 LLVM 23。

### 指令选择与验证

ESP32-S3 应用沿用 SDK 的 `esp32s3` 目标。重新构建应用包时，`wamrc` 会为
私有 Wasm 线性内存中可按字节寻址的 16 位和 32 位标量访问选择 Xtensa 指令。
例如，读取地址对齐情况未知的 32 位字段可以使用一条 `l32i`。浮点数据按原始
位模式搬运。Wasm 边界检查仍在访存前执行。共享内存、导入内存和原子操作
沿用原有编译路径。已安装应用在更新包含新 AOT 的应用包后使用这项优化。

ESP32-S31 和 ESP32-P4 使用 SDK 的 `esp32s31` 和 `esp32p4` 目标。重新构建
AOT 应用包时，优化编译会将 Wasm 的 `i32.trunc_sat_f32_s` 和
`i32.trunc_sat_f32_u` 分别映射到 RISC-V 单精度指令 `fcvt.w.s` 和
`fcvt.wu.s`。两者都向零取整，超出范围时取目标整数类型的边界值，NaN 返回 0。
普通 `i32.trunc_f32_s/u` 仍在 NaN 或溢出时触发 Wasm 陷阱。这项优化随应用包
生效，可以在支持原 AOT 目标的固件上使用。自定义构建若通过
`--disable-llvm-intrinsics` 选用 WAMR 运行时辅助函数，目标固件须提供对应函数。

编译器还会把单次使用的掩码移到索引左移之前。若掩码能用一条 `andi`
或 `zext.h` 表示，Zba 目标可用 `sh1add`、`sh2add`、`sh3add` 生成地址，
启用 PIE 时还可用 `esp.subx2`、`esp.subx4` 做减法。Zbb 目标可用
`rev8` 和 `zext.h` 提取字节反转后的低半字。上述转换按实际启用的指令集
选择，保留 Wasm 访存检查。修改补丁后通过 `tools/package/build_wamrc.sh`
重新构建编译器，再重新打包目标应用。

升级时一并更新子模块提交与 `config/wamr.json`，按上述顺序重放补丁。
使用 `test_source_pin.py`、`test_overlay.py` 检查固定提交和补丁。
`check_esp_scalar.py` 验证 RISC-V 指令。通过 `--wamrc` 传入 P4 编译器，
通过 `--wamrc-esp32s31` 传入 S31 编译器，并用 `--clang`、`--objdump` 指定
WASI Clang 和 Espressif RISC-V 反汇编工具。`check_xtensa_linear_access.py`
验证 S3 指令和适用范围。运行后者时，通过 `--wamrc`、`--clang`、`--objdump`
分别传入新编译器、WASI Clang 和 Xtensa 反汇编工具。升级 WAMR 后还需验证桌面
AOT 加载与 ESP 固件构建。
