# ESP-IDF Integration

[简体中文](README.zh-CN.md)

Add the desired directories under `platforms/esp-idf/components/` to
`EXTRA_COMPONENT_DIRS` before calling ESP-IDF's `project()`. Each directory
uses the product-facing component name. For example, the native runtime
and standard composition use these entries.

```cmake
set(pxsys_components "${PXA_SYSTEM_ROOT}/platforms/esp-idf/components")
list(APPEND EXTRA_COMPONENT_DIRS
    "${pxsys_components}/pxa_system_core"
    "${pxsys_components}/pxa_system_native"
    "${pxsys_components}/pxa_system_standard")
```

Add `pxa_system_pxa` for Guest apps and provide the product's `pxa` component,
which builds libpxa and supplies the ESP adapters. Add the renderer and UI
components used by the product. The repository root and portable module paths
serve standalone CMake builds and `add_subdirectory()` consumers.

The Host and reference UI share `pxa_lvgl_ime`. Its Kconfig controls the built-in dictionaries independently of the desktop.

The `pxa_system_reference_ui` component supplies its Kconfig menu directly.
To enable its Bluetooth UI, set the ESP-IDF build property
`PXA_BLUETOOTH_PROVIDER` to `ON` before including that component's
registration. It defaults to `OFF`.

Board services, package storage and a concrete system UI should be separate
product components. WAMR configuration and ESP32-S3 compatibility fixes belong
to this platform layer. Products may replace reference providers by normal
registration and policy, without overriding or weak-linking core symbols.

PXA uses its own `wamr/` submodule pinned by `config/wamr.json`. The ESP-IDF
declaration compatibility header lives at
`platforms/esp-idf/wamr/wamr_espidf_compat.h` and does not modify WAMR source
or the AOT ABI.

The WAMR compatibility layer applies the explicit patch list in
`wamr/patches/series` to a build-directory overlay. It maps WAMR's POSIX
abstractions to ESP-IDF's `poll`, `ioctl`, `struct pollfd` and `struct
timespec` APIs. The full project-owned executable-memory implementation lives
in `wamr/overrides`. The WAMR submodule stays unmodified throughout configure
and build; `tools/wamr/prepare_overlay.py` verifies both its pinned commit and
clean status.

The layer exports ESP libgcc's 32-bit division and remainder helpers through
WAMR's Xtensa relocation table. This supports AOT artifacts that emit calls to
these helpers instead of native division instructions.

ESP-IDF uses Xtensa's windowed ABI, so ESP32-S3 AOT packages must use the same
ABI when calling through WAMR's native bridge. The ESP32-S3 AOT toolchain is pinned to
Espressif LLVM 18.1.2 because LLVM 22 generated invalid return targets after
deep AOT-to-native callbacks in the current dynamically mapped instruction
window. The package tool selects `--cpu=esp32s3` explicitly to preserve its
windowed ABI while enabling the ESP32-S3 instruction model.

ESP32-S31 packages use a separate RISC-V compiler based on Espressif LLVM 23
with the native `esp32s31` CPU and ESPV 2.2. The ESP32-P4 and Xtensa recipes
keep the original compiler. See [WAMR toolchain](../../tools/wamr/README.md)
for build options and version checks.

The board disables FreeRTOS trace support, so WAMR cannot discover the native
thread stack boundary. Packages disable generated native-stack checks and rely
on the host's 12 KiB runtime stack. Memory bounds checks remain enabled, and
`--opt-level=3` keeps the performance optimization pipeline enabled. Regenerate
and deploy the packages after changing these code-generation options.
