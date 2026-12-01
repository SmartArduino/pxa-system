# 维护 WAMR 依赖

`wamr` 子模块指向 WAMR 官方 `main`，构建使用子模块与
`config/wamr.json` 共同固定的提交。从已有工作树更新时先运行
`git submodule sync -- wamr`，再运行 `git submodule update --init wamr`。

构建脚本通过 `prepare_overlay.py` 在构建目录生成源码副本。
`patches/pxa-runtime.patch` 保存平台与运行时改动，桌面和 ESP 固件还会应用
各自的加载器与平台补丁。编译器配置应用 `patches/pxa-compiler.patch` 和
`patches/pxa-rv32-byte-swap.patch`。默认 `wamrc` 缓存同时标识 WAMR 提交、
LLVM 提交和编译器补丁内容。

升级时一并更新子模块提交与 `config/wamr.json`，按上述顺序重放补丁。
使用 `test_source_pin.py`、`test_overlay.py` 和 `check_esp_scalar.py`
检查固定提交、补丁套用和目标指令，再验证桌面 AOT 加载与 ESP 固件构建。
