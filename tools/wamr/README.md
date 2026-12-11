# 维护 WAMR 依赖

`wamr` 子模块指向 WAMR 官方 `main`，构建使用子模块与
`config/wamr.json` 共同固定的提交。从已有工作树更新时先运行
`git submodule sync -- wamr`，再运行 `git submodule update --init wamr`。

构建脚本通过 `prepare_overlay.py` 在构建目录生成源码副本。
`patches/pxa-runtime.patch` 保存平台与运行时改动，桌面和 ESP 固件还会应用
各自的加载器与平台补丁。编译器在 `patches/pxa-compiler.patch` 之上应用
RISC-V 指令选择和 ESP32-S3 访存补丁。默认 `wamrc` 缓存同时标识 WAMR 提交、
LLVM 提交和编译器补丁内容。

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

升级时一并更新子模块提交与 `config/wamr.json`，按上述顺序重放补丁。
使用 `test_source_pin.py`、`test_overlay.py` 检查固定提交和补丁。
`check_esp_scalar.py` 验证 RISC-V 指令，`check_xtensa_linear_access.py`
验证 S3 指令和适用范围。运行后者时，通过 `--wamrc`、`--clang`、`--objdump`
分别传入新编译器、WASI Clang 和 Xtensa 反汇编工具。升级 WAMR 后还需验证桌面
AOT 加载与 ESP 固件构建。
