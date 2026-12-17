# ESP-IDF 集成

[English](README.md)

在 `EXTRA_COMPONENT_DIRS` 中加入仓库根目录，可以使用后端无关的 ESP-IDF
聚合组件。该组件包含 libpxa、系统核心、两种运行时、标准系统、参考布局和无界面渲染器。

自行组合系统的产品可在 `EXTRA_COMPONENT_DIRS` 中加入
`platforms/esp-idf/components/` 下所需的组件目录。目录名即组件名。
`pxa_system_pxa` 依赖产品提供的 `pxa` 组件，由该组件构建 libpxa 并接入所需的
ESP 适配。同一个构建选择一种接入方式。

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
