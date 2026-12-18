# ESP-IDF 集成

[English](README.md)

在调用 ESP-IDF 的 `project()` 前，将 `platforms/esp-idf/components/` 下所需组件
的目录加入 `EXTRA_COMPONENT_DIRS`。目录名即组件名。原生运行时与标准系统的组合
可以使用下面的组件。

```cmake
set(pxsys_components "${PXA_SYSTEM_ROOT}/platforms/esp-idf/components")
list(APPEND EXTRA_COMPONENT_DIRS
    "${pxsys_components}/pxa_system_core"
    "${pxsys_components}/pxa_system_native"
    "${pxsys_components}/pxa_system_standard")
```

运行 Guest 应用时加入 `pxa_system_pxa`，并提供构建 libpxa 和 ESP 适配的产品 `pxa`
组件。按产品需求加入渲染器和系统界面组件。仓库根目录与可移植模块目录用于独立 CMake
构建和 `add_subdirectory()` 接入。

Host 与参考桌面共用 `pxa_lvgl_ime`。内置词典由该组件的 Kconfig 控制，已有 LVGL 界面无需链接桌面。

`pxa_system_reference_ui` 组件直接提供 Kconfig 菜单。需要启用参考 UI 的蓝牙功能时，
在载入该组件的注册脚本前将 ESP-IDF 构建属性 `PXA_BLUETOOTH_PROVIDER`
设置为 `ON`，缺省为 `OFF`。

板级服务、package 存储、产品 UI 与授权策略留在产品组件中。产品通过正常
provider/role 注册替换参考实现，不覆盖弱符号，也不让核心依赖 `app_pages`。

## WAMR

PXA 直接使用自身 `wamr/` 子模块中由 `config/wamr.json` 固定的提交。ESP-IDF
6.1 所需的声明兼容头位于
`platforms/esp-idf/wamr/wamr_espidf_compat.h`，不改变 WAMR 源码或 AOT ABI。

只校验提交固定关系而不进行 ESP 构建：

```sh
python3 tools/wamr/test_source_pin.py
```
