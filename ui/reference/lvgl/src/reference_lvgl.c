#include "pxsys/reference_lvgl.h"
#include "pxa/lvgl/pxa_lvgl_default_app_icon.h"
#include "pxa/lvgl/pxa_lvgl_file_icon.h"
#include "pxa/lvgl/pxa_lvgl_symbol.h"
#include "pxsys/reference_ime.h"
#include "pxsys/lvgl_flags.h"
#include "pxa/lvgl/pxa_lvgl_back_indicator.h"
#include "pxa/lvgl/pxa_lvgl_button.h"
#include "pxa/lvgl/pxa_lvgl_dialog_style.h"
#include "pxa/lvgl/pxa_lvgl_label_motion.h"
#include "pxa/lvgl/pxa_lvgl_motion.h"
#include "pxa/lvgl/pxa_lvgl_motion_curves.h"
#include "pxa/lvgl/pxa_lvgl_page_header.h"
#include "reference_launcher_gear.h"
#include "src/core/lv_obj_class_private.h"
#include "src/core/lv_obj_private.h"
#include "src/indev/lv_indev_scroll.h"
#include "src/misc/lv_area_private.h"
#include "src/misc/lv_text_private.h"
#include "src/misc/cache/instance/lv_image_cache.h"

#ifndef PXA_ENABLE_PERMISSIONS
#define PXA_ENABLE_PERMISSIONS 1
#endif

/* Temporary bring-up switch: open the input method for the first application
 * text input even before it is focused. */
#ifndef PXSYS_REFERENCE_UI_DEBUG_INPUT_METHOD
#define PXSYS_REFERENCE_UI_DEBUG_INPUT_METHOD 0
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "pxsys/app_metadata.h"
#include "pxsys/reference_layout.h"

extern const lv_font_t pxsys_reference_lock_digits_72;

#ifndef PXSYS_REFERENCE_UI_BLUETOOTH
#define PXSYS_REFERENCE_UI_BLUETOOTH 1
#endif
#define REFERENCE_BT_SETTINGS (PXSYS_REFERENCE_UI_BLUETOOTH && PXSYS_REFERENCE_UI_BUILTIN_SETTINGS)

#define REFERENCE_MAGIC UINT32_C(0x50585255)
#define REFERENCE_APP_COUNT 8u
#define TRANSIENT_BAR_TIMEOUT_MS 2500u
#define CHROME_REVEALED_TRANSIENT 1u
#define CHROME_REVEALED_HIDDEN_STATUS 2u
#define CHROME_REVEALED_HIDDEN_NAVIGATION 4u
#define SHADE_TOUCH_SLOP 8u
#define NAVIGATION_GESTURE_COMMIT_DISTANCE 32
#define NAVIGATION_GESTURE_HOLD_MS 180u
#define NAVIGATION_GESTURE_MOTION_SLOP 4
#define NAVIGATION_BACK_TAP_SLOP 8
#define NAVIGATION_BACK_TAP_MS 450u
#define REFERENCE_RESOURCE_NAMESPACE "system.ui"
#define REFERENCE_TRANSLATION_SCRATCH_COUNT 12u
#define REFERENCE_TRANSLATION_SCRATCH_BYTES 96u

#ifndef PXSYS_REFERENCE_UI_LAUNCHER_COLUMNS
#define PXSYS_REFERENCE_UI_LAUNCHER_COLUMNS 4
#endif
#ifndef PXSYS_REFERENCE_UI_LAUNCHER_ROWS
#define PXSYS_REFERENCE_UI_LAUNCHER_ROWS 2
#endif
#if PXSYS_REFERENCE_UI_LAUNCHER_COLUMNS < 1 || \
    PXSYS_REFERENCE_UI_LAUNCHER_ROWS < 1
#error "Launcher columns and rows must be positive"
#endif

#define LAUNCHER_PER_PAGE (PXSYS_REFERENCE_UI_LAUNCHER_COLUMNS * PXSYS_REFERENCE_UI_LAUNCHER_ROWS)
#define LAUNCHER_ORDER_LINE_MAX (2u * PXSYS_PUBLISHER_ROOT_BYTES + 1u + 64u + 1u)

#define RESOURCE_ENTRY(key_value, text_value)                              \
    {{key_value, sizeof(key_value) - 1u}, {text_value, sizeof(text_value) - 1u}}

static const pxsys_resource_entry_t reference_en_resources[] = {
    RESOURCE_ENTRY("apps.empty", "No apps installed"),
    RESOURCE_ENTRY("recents.empty", "No recent apps"),
    RESOURCE_ENTRY("recents.background", "Background"),
    RESOURCE_ENTRY("recents.reopen", "Reopen"),
    RESOURCE_ENTRY("settings.title", "Settings"),
    RESOURCE_ENTRY("settings.wifi", "Wi-Fi"),
    RESOURCE_ENTRY("settings.mobile", "Mobile network"),
    RESOURCE_ENTRY("settings.appearance", "Appearance"),
    RESOURCE_ENTRY("settings.appearance.mode", "Display mode"),
    RESOURCE_ENTRY("settings.appearance.contrast", "High contrast"),
    RESOURCE_ENTRY("settings.appearance.colors", "Color palette"),
    RESOURCE_ENTRY("settings.display", "Display"),
    RESOURCE_ENTRY("settings.section.connections", "Connections"),
    RESOURCE_ENTRY("settings.section.personalization", "Personalization"),
    RESOURCE_ENTRY("settings.section.device", "Device"),
    RESOURCE_ENTRY("settings.section.system", "System"),
    RESOURCE_ENTRY("settings.section.developer", "Developer"),
    RESOURCE_ENTRY("settings.bluetooth", "Bluetooth audio"),
    RESOURCE_ENTRY("settings.bluetooth.detail", "Speakers, sources and local music"),
#if REFERENCE_BT_SETTINGS
    RESOURCE_ENTRY("bt.enable", "Turn on Bluetooth"),
    RESOURCE_ENTRY("bt.disable", "Turn off Bluetooth"),
    RESOURCE_ENTRY("bt.starting", "Turning on…"),
    RESOURCE_ENTRY("bt.stopping", "Turning off…"),
    RESOURCE_ENTRY("bt.le", "Scan for BLE devices"),
    RESOURCE_ENTRY("bt.classic", "Scan for Classic devices"),
    RESOURCE_ENTRY("bt.stop", "Scanning… Tap to stop"),
    RESOURCE_ENTRY("bt.scanning", "Scanning…"),
    RESOURCE_ENTRY("bt.results", "Found"),
    RESOURCE_ENTRY("bt.nearby", "Nearby devices"),
    RESOURCE_ENTRY("bt.unnamed", "Unnamed device"),
    RESOURCE_ENTRY("bt.adapter", "This device"),
    RESOURCE_ENTRY("bt.name", "Device name"),
    RESOURCE_ENTRY("bt.name.invalid", "Enter a name of 1–29 UTF-8 bytes"),
    RESOURCE_ENTRY("bt.visible", "Allow nearby discovery"),
    RESOURCE_ENTRY("bt.visible_on", "Discoverable · Tap to stop"),
    RESOURCE_ENTRY("bt.window", "2 min"),
    RESOURCE_ENTRY("bt.le_visible", "BLE visible"),
    RESOURCE_ENTRY("bt.le_link", "BLE links"),
    RESOURCE_ENTRY("bt.classic_visible", "Classic visible"),
    RESOURCE_ENTRY("bt.pending", "Applying…"),
    RESOURCE_ENTRY("bt.connect", "Connect"),
    RESOURCE_ENTRY("bt.connecting", "Connecting…"),
    RESOURCE_ENTRY("bt.connected", "Connected"),
    RESOURCE_ENTRY("bt.input_configuring", "Setting up gamepad…"),
    RESOURCE_ENTRY("bt.input_ready", "Gamepad ready"),
    RESOURCE_ENTRY("bt.input_unsupported", "Connected · No gamepad input"),
    RESOURCE_ENTRY("bt.input_failed", "Connected · Gamepad setup failed"),
    RESOURCE_ENTRY("bt.disconnect", "Disconnect"),
    RESOURCE_ENTRY("bt.disconnecting", "Disconnecting…"),
    RESOURCE_ENTRY("bt.failed", "Bluetooth operation failed"),
    RESOURCE_ENTRY("bt.busy", "Bluetooth is busy"),
    RESOURCE_ENTRY("bt.nomem", "Could not allocate memory"),
    RESOURCE_ENTRY("bt.timeout", "Bluetooth operation timed out"),
    RESOURCE_ENTRY("bt.gone", "Device is no longer available"),
#endif
    RESOURCE_ENTRY("settings.sound", "Sound & display"),
    RESOURCE_ENTRY("settings.sound.detail", "Volume, brightness and screen timeout"),
    RESOURCE_ENTRY("settings.sound.idle", "Display timeout"),
    RESOURCE_ENTRY("settings.sound.dim_after", "Dim after"),
    RESOURCE_ENTRY("settings.sound.dim_brightness", "Dim brightness"),
    RESOURCE_ENTRY("settings.sound.lock_after", "Lock after"),
    RESOURCE_ENTRY("settings.sound.seconds", "seconds"),
    RESOURCE_ENTRY("settings.sound.minute", "minute"),
    RESOURCE_ENTRY("settings.sound.minutes", "minutes"),
    RESOURCE_ENTRY("settings.alarm", "Alarms"),
    RESOURCE_ENTRY("settings.alarm.detail", "Create and manage alarms"),
    RESOURCE_ENTRY("settings.language", "Language"),
    RESOURCE_ENTRY("settings.language.detail", "System display language"),
    RESOURCE_ENTRY("settings.apps", "Apps"),
    RESOURCE_ENTRY("settings.apps.unavailable", "Unavailable"),
    RESOURCE_ENTRY("settings.apps.storage", "Storage"),
    RESOURCE_ENTRY("settings.apps.detail_title", "App details"),
    RESOURCE_ENTRY("settings.apps.package_size", "App files"),
    RESOURCE_ENTRY("settings.apps.data_size", "Private storage"),
    RESOURCE_ENTRY("settings.apps.integrated", "Included in firmware"),
    RESOURCE_ENTRY("settings.apps.detail", "Disable, uninstall and clear data"),
    RESOURCE_ENTRY("settings.files", "Files & storage"),
    RESOURCE_ENTRY("settings.files.detail", "Browse and organize device files"),
    RESOURCE_ENTRY("files.new_folder", "New folder"),
    RESOURCE_ENTRY("files.folder", "Folder"),
    RESOURCE_ENTRY("files.file", "File"),
    RESOURCE_ENTRY("files.size", "Size"),
    RESOURCE_ENTRY("files.calculating", "Calculating…"),
    RESOURCE_ENTRY("files.size_failed", "Could not calculate size"),
    RESOURCE_ENTRY("files.path", "Path"),
    RESOURCE_ENTRY("files.modified", "Modified"),
    RESOURCE_ENTRY("files.rename", "Rename"),
    RESOURCE_ENTRY("files.copy", "Copy"),
    RESOURCE_ENTRY("files.open_with", "Open with"),
    RESOURCE_ENTRY("files.always", "Always use the selected app"),
    RESOURCE_ENTRY("files.clear_default", "Clear default"),
    RESOURCE_ENTRY("files.open_failed", "Could not open this file"),
    RESOURCE_ENTRY("files.default_failed", "Could not save the default"),
    RESOURCE_ENTRY("files.move", "Move"),
    RESOURCE_ENTRY("files.paste", "Paste here"),
    RESOURCE_ENTRY("files.delete", "Delete"),
    RESOURCE_ENTRY("files.install", "Install app"),
    RESOURCE_ENTRY("files.install.confirm", "Install this app?"),
    RESOURCE_ENTRY("files.unsupported", "No app can open this file"),
    RESOURCE_ENTRY("files.name", "Name"),
    RESOURCE_ENTRY("files.invalid_name", "Enter a valid name without /"),
    RESOURCE_ENTRY("files.failed", "File operation failed"),
    RESOURCE_ENTRY("settings.about", "About device"),
    RESOURCE_ENTRY("settings.about.detail", "PXA version, hardware and storage"),
    RESOURCE_ENTRY("settings.performance.overlay", "Performance overlay"),
    RESOURCE_ENTRY("settings.performance.overlay.detail", "Show frame and render timing on screen"),
    RESOURCE_ENTRY("settings.performance.log", "Performance log"),
    RESOURCE_ENTRY("settings.performance.log.detail", "Write frame and render timing to the log"),
    RESOURCE_ENTRY("settings.pxadb", "PXADB"),
    RESOURCE_ENTRY("settings.pxadb.detail", "Allow USB debugging and diagnostics"),
    RESOURCE_ENTRY("settings.pxadb.lan", "Wi-Fi PXADB"),
    RESOURCE_ENTRY("settings.pxadb.lan.detail", "Allow a paired computer on this Wi-Fi network"),
    RESOURCE_ENTRY("settings.pxadb.lan.address", "Connection address"),
    RESOURCE_ENTRY("settings.pxadb.lan.pairing", "Pairing code"),
    RESOURCE_ENTRY("settings.wifi.networks", "Available networks"),
    RESOURCE_ENTRY("settings.wifi.scan", "Refresh"),
    RESOURCE_ENTRY("settings.wifi.searching", "Searching…"),
    RESOURCE_ENTRY("settings.wifi.none", "No networks found"),
    RESOURCE_ENTRY("settings.wifi.failed", "Scan failed. Try again"),
    RESOURCE_ENTRY("settings.wifi.password", "Enter Wi-Fi password"),
    RESOURCE_ENTRY("settings.wifi.add", "Add network manually"),
    RESOURCE_ENTRY("settings.wifi.ssid", "Network name (SSID)"),
    RESOURCE_ENTRY("settings.wifi.next", "Next"),
    RESOURCE_ENTRY("settings.wifi.connect", "Connect"),
    RESOURCE_ENTRY("settings.wifi.connected", "Connected network"),
    RESOURCE_ENTRY("settings.wifi.saved", "Saved networks"),
    RESOURCE_ENTRY("settings.wifi.saved.none", "No saved networks"),
    RESOURCE_ENTRY("settings.wifi.saved.detail", "Tap to forget"),
    RESOURCE_ENTRY("settings.wifi.saved.connect", "Tap to connect"),
    RESOURCE_ENTRY("settings.wifi.saved.connected_detail", "Connected · tap to forget"),
    RESOURCE_ENTRY("settings.wifi.forget.confirm", "Forget this network?"),
    RESOURCE_ENTRY("settings.wifi.forget.failed", "Could not forget network"),
    RESOURCE_ENTRY("settings.wifi.invalid_ssid", "Enter an SSID of 1–32 bytes"),
    RESOURCE_ENTRY("settings.wifi.connect_failed", "Could not start connection"),
    RESOURCE_ENTRY("settings.wifi.open", "Open network"),
    RESOURCE_ENTRY("settings.wifi.properties", "Network properties"),
    RESOURCE_ENTRY("settings.wifi.connecting", "Connecting…"),
    RESOURCE_ENTRY("settings.wifi.failure", "Last connection failure"),
    RESOURCE_ENTRY("settings.wifi.failure.auth", "Authentication failed. Check the password."),
    RESOURCE_ENTRY("settings.wifi.failure.handshake", "Key exchange timed out. Check the password and signal."),
    RESOURCE_ENTRY("settings.wifi.failure.not_found", "Network not found. Check the name and range."),
    RESOURCE_ENTRY("settings.wifi.failure.weak_signal", "The Wi-Fi signal is too weak."),
    RESOURCE_ENTRY("settings.wifi.failure.security", "Security settings are incompatible."),
    RESOURCE_ENTRY("settings.wifi.failure.ap_full", "The access point has reached its device limit."),
    RESOURCE_ENTRY("settings.wifi.failure.association", "Could not establish a link with the access point."),
    RESOURCE_ENTRY("settings.wifi.failure.timeout", "The access point did not respond in time."),
    RESOURCE_ENTRY("settings.wifi.failure.dhcp", "Timed out obtaining an IP address (DHCP)."),
    RESOURCE_ENTRY("settings.wifi.failure.switch", "Could not leave the previous network."),
    RESOURCE_ENTRY("settings.wifi.failure.credentials", "Saved network details are unavailable."),
    RESOURCE_ENTRY("settings.wifi.failure.configure", "Could not apply the Wi-Fi settings."),
    RESOURCE_ENTRY("settings.wifi.failure.start", "Could not start the Wi-Fi connection."),
    RESOURCE_ENTRY("settings.wifi.failure.other", "No further details from the Wi-Fi driver."),
    RESOURCE_ENTRY("settings.wifi.saved_network", "Saved"),
    RESOURCE_ENTRY("settings.wifi.band", "Band"),
    RESOURCE_ENTRY("settings.wifi.scan_bssid", "BSSID (scan match)"),
    RESOURCE_ENTRY("settings.wifi.protected_unknown", "Secured (type unknown)"),
    RESOURCE_ENTRY("settings.wifi.unknown_security", "Security unknown"),
    RESOURCE_ENTRY("settings.wifi.channel", "Channel"),
    RESOURCE_ENTRY("settings.wifi.security", "Security"),
    RESOURCE_ENTRY("settings.wifi.signal", "Signal"),
    RESOURCE_ENTRY("settings.wifi.unavailable", "No longer available"),
    RESOURCE_ENTRY("settings.wifi.done", "Done"),
    RESOURCE_ENTRY("settings.wifi.unknown", "Unknown"),
    RESOURCE_ENTRY("settings.wifi.secured", "Secured"),
    RESOURCE_ENTRY("language.title", "Language"),
    RESOURCE_ENTRY("input-method.title", "Input method"),
    RESOURCE_ENTRY("input-method.detail", "Keyboard, language and installed input methods"),
    RESOURCE_ENTRY("input-method.default", "Default input method"),
    RESOURCE_ENTRY("input-method.layout", "Keyboard layout"),
    RESOURCE_ENTRY("input-method.layout.auto", "Automatic"),
    RESOURCE_ENTRY("input-method.layout.full", "Full keyboard"),
    RESOURCE_ENTRY("input-method.layout.nine", "Nine key"),
    RESOURCE_ENTRY("input-method.language", "Starting language"),
    RESOURCE_ENTRY("input-method.language.chinese", "Chinese"),
    RESOURCE_ENTRY("input-method.language.english", "English"),
    RESOURCE_ENTRY("input-method.manage", "Manage installed input methods"),
    RESOURCE_ENTRY("input-method.manage.detail", "Enable, disable or uninstall input methods"),
    RESOURCE_ENTRY("input-method.apps.title", "Input method apps"),
    RESOURCE_ENTRY("input-method.apps.empty", "No installed input method apps"),
    RESOURCE_ENTRY("input-method.saved", "Saved; applies next time you open the keyboard"),
    RESOURCE_ENTRY("input-method.failed", "Could not save input method settings"),
    RESOURCE_ENTRY("state.connected", "Connected"),
    RESOURCE_ENTRY("state.on", "On"),
    RESOURCE_ENTRY("state.off", "Off"),
    RESOURCE_ENTRY("theme.light", "Light"),
    RESOURCE_ENTRY("theme.dark", "Dark"),
    RESOURCE_ENTRY("theme.blue", "Blue"),
    RESOURCE_ENTRY("theme.teal", "Teal"),
    RESOURCE_ENTRY("theme.violet", "Violet"),
    RESOURCE_ENTRY("theme.amber", "Amber"),
    RESOURCE_ENTRY("theme.coral", "Coral"),
    RESOURCE_ENTRY("theme.sage", "Sage"),
    RESOURCE_ENTRY("theme.rose", "Rose"),
    RESOURCE_ENTRY("theme.graphite", "Graphite"),
    RESOURCE_ENTRY("control.mobile", "Mobile"),
    RESOURCE_ENTRY("control.volume", "Volume"),
    RESOURCE_ENTRY("control.brightness", "Brightness"),
    RESOURCE_ENTRY("control.bluetooth", "Bluetooth"),
    RESOURCE_ENTRY("control.focus", "Focus"),
    RESOURCE_ENTRY("control.light", "Flashlight"),
    RESOURCE_ENTRY("control.theme", "Dark mode"),
    RESOURCE_ENTRY("control.theme.light", "Light mode"),
    RESOURCE_ENTRY("control.screenshot", "Screenshot"),
    RESOURCE_ENTRY("screenshot.saved", "Saved to Pictures / Screenshots"),
    RESOURCE_ENTRY("screenshot.failed", "Couldn't save screenshot"),
    RESOURCE_ENTRY("screenshot.no_space", "Not enough space for screenshot"),
    RESOURCE_ENTRY("screenshot.no_memory", "Not enough memory for screenshot"),
    RESOURCE_ENTRY("app.system-home.name", "System Home"),
    RESOURCE_ENTRY("app.system-home.description", "Standard system launcher"),
    RESOURCE_ENTRY("app.system-settings.name", "Settings"),
    RESOURCE_ENTRY("app.system-file-manager.name", "File Manager"),
    RESOURCE_ENTRY("app.system-file-manager.description", "Browse and organize device files"),
    RESOURCE_ENTRY("app.system-settings.description", "System and device settings"),
    RESOURCE_ENTRY("app.system-status-bar.name", "System Status Bar"),
    RESOURCE_ENTRY("app.system-navigation-bar.name", "System Navigation Bar"),
    RESOURCE_ENTRY("settings.sound.volume", "Volume"),
    RESOURCE_ENTRY("settings.sound.brightness", "Brightness"),
    RESOURCE_ENTRY("settings.sound.unsupported", "No adjustable levels"),
    RESOURCE_ENTRY("settings.about.section.hardware", "Hardware"),
    RESOURCE_ENTRY("settings.about.section.memory", "Memory & storage"),
    RESOURCE_ENTRY("settings.about.section.firmware", "Firmware"),
    RESOURCE_ENTRY("settings.about.model", "Device model"),
    RESOURCE_ENTRY("settings.about.processor", "Processor"),
    RESOURCE_ENTRY("settings.about.firmware.name", "Firmware name"),
    RESOURCE_ENTRY("settings.about.firmware.version", "Firmware version"),
    RESOURCE_ENTRY("settings.about.system.version", "System version"),
    RESOURCE_ENTRY("settings.about.display", "Display"),
    RESOURCE_ENTRY("settings.about.memory", "Memory"),
    RESOURCE_ENTRY("settings.about.storage", "Internal storage"),
    RESOURCE_ENTRY("settings.about.storage.removable", "Removable storage"),
    RESOURCE_ENTRY("settings.apps.empty", "No installed apps"),
    RESOURCE_ENTRY("settings.apps.system", "System app"),
    RESOURCE_ENTRY("settings.apps.user", "User app"),
    RESOURCE_ENTRY("settings.apps.app_id", "App ID"),
    RESOURCE_ENTRY("settings.apps.signer", "Signing key"),
    RESOURCE_ENTRY("settings.apps.disabled", "Disabled"),
    RESOURCE_ENTRY("settings.apps.archived", "Archived"),
    RESOURCE_ENTRY("settings.apps.enable", "Enable"),
    RESOURCE_ENTRY("settings.apps.disable", "Disable"),
    RESOURCE_ENTRY("settings.apps.clear", "Clear data"),
    RESOURCE_ENTRY("settings.apps.move", "Move app and data"),
    RESOURCE_ENTRY("settings.apps.move_archive", "Move saved data"),
    RESOURCE_ENTRY("settings.apps.upgrade_storage", "Upgrade storage layout"),
    RESOURCE_ENTRY("settings.apps.move_resources", "Move game resources"),
    RESOURCE_ENTRY("settings.apps.uninstall", "Uninstall"),
    RESOURCE_ENTRY("settings.apps.failed", "App operation failed"),
    RESOURCE_ENTRY("settings.apps.close", "Close"),
    RESOURCE_ENTRY("settings.apps.version", "Version"),
    RESOURCE_ENTRY("settings.apps.confirm.clear", "Clear all app data?"),
    RESOURCE_ENTRY("settings.apps.confirm.uninstall", "Uninstall this app?"),
    RESOURCE_ENTRY("settings.apps.permissions", "Permissions"),
    RESOURCE_ENTRY("settings.apps.permissions.empty", "No declared permissions"),
    RESOURCE_ENTRY("settings.apps.permissions.required", "Required"),
    RESOURCE_ENTRY("settings.apps.permissions.optional", "Optional"),
    RESOURCE_ENTRY("settings.files.up", "Up one level"),
    RESOURCE_ENTRY("settings.files.empty", "Empty folder"),
    RESOURCE_ENTRY("settings.files.folder", "Folder"),
    RESOURCE_ENTRY("settings.files.volume", "Storage volume"),
    RESOURCE_ENTRY("settings.files.delete", "Delete"),
    RESOURCE_ENTRY("settings.files.confirm.delete", "Delete this item?"),
    RESOURCE_ENTRY("settings.confirm", "Confirm"),
    RESOURCE_ENTRY("settings.cancel", "Cancel"),
    RESOURCE_ENTRY("recents.memory.available", "Free"),
    RESOURCE_ENTRY("lock.swipe", "Swipe up to unlock"),
    RESOURCE_ENTRY("lock.release", "Release to unlock"),
    RESOURCE_ENTRY("lock.time_unavailable", "Time unavailable"),
    RESOURCE_ENTRY("power.title", "Power menu"),
    RESOURCE_ENTRY("power.restart", "Restart"),
    RESOURCE_ENTRY("power.shutdown", "Power off"),
    RESOURCE_ENTRY("power.cancel", "Cancel"),
};

static const pxsys_resource_entry_t reference_zh_resources[] = {
    RESOURCE_ENTRY("apps.empty", "没有已安装的应用"),
    RESOURCE_ENTRY("recents.empty", "没有最近任务"),
    RESOURCE_ENTRY("recents.background", "后台"),
    RESOURCE_ENTRY("recents.reopen", "重新打开"),
    RESOURCE_ENTRY("settings.title", "设置"),
    RESOURCE_ENTRY("settings.wifi", "无线网络"),
    RESOURCE_ENTRY("settings.mobile", "移动网络"),
    RESOURCE_ENTRY("settings.appearance", "外观"),
    RESOURCE_ENTRY("settings.appearance.mode", "显示模式"),
    RESOURCE_ENTRY("settings.appearance.contrast", "高对比度"),
    RESOURCE_ENTRY("settings.appearance.colors", "主题配色"),
    RESOURCE_ENTRY("settings.display", "显示"),
    RESOURCE_ENTRY("settings.section.connections", "连接"),
    RESOURCE_ENTRY("settings.section.personalization", "个性化"),
    RESOURCE_ENTRY("settings.section.device", "设备"),
    RESOURCE_ENTRY("settings.section.system", "系统"),
    RESOURCE_ENTRY("settings.section.developer", "开发者选项"),
    RESOURCE_ENTRY("settings.bluetooth", "蓝牙音频"),
    RESOURCE_ENTRY("settings.bluetooth.detail", "音响、音源和本地音乐"),
#if REFERENCE_BT_SETTINGS
    RESOURCE_ENTRY("bt.enable", "打开蓝牙"),
    RESOURCE_ENTRY("bt.disable", "关闭蓝牙"),
    RESOURCE_ENTRY("bt.starting", "正在开启…"),
    RESOURCE_ENTRY("bt.stopping", "正在关闭…"),
    RESOURCE_ENTRY("bt.le", "扫描低功耗蓝牙设备"),
    RESOURCE_ENTRY("bt.classic", "扫描经典蓝牙设备"),
    RESOURCE_ENTRY("bt.stop", "正在扫描，点击停止"),
    RESOURCE_ENTRY("bt.scanning", "正在扫描…"),
    RESOURCE_ENTRY("bt.results", "设备数"),
    RESOURCE_ENTRY("bt.nearby", "附近设备"),
    RESOURCE_ENTRY("bt.unnamed", "未命名设备"),
    RESOURCE_ENTRY("bt.adapter", "本机"),
    RESOURCE_ENTRY("bt.name", "设备名称"),
    RESOURCE_ENTRY("bt.name.invalid", "名称须为 1 至 29 个 UTF-8 字节"),
    RESOURCE_ENTRY("bt.visible", "允许附近设备发现"),
    RESOURCE_ENTRY("bt.visible_on", "附近设备可发现 · 点按关闭"),
    RESOURCE_ENTRY("bt.window", "2 分钟"),
    RESOURCE_ENTRY("bt.le_visible", "BLE 可发现"),
    RESOURCE_ENTRY("bt.le_link", "BLE 可连接"),
    RESOURCE_ENTRY("bt.classic_visible", "经典可发现"),
    RESOURCE_ENTRY("bt.pending", "正在应用…"),
    RESOURCE_ENTRY("bt.connect", "连接"),
    RESOURCE_ENTRY("bt.connecting", "正在连接…"),
    RESOURCE_ENTRY("bt.connected", "已连接"),
    RESOURCE_ENTRY("bt.input_configuring", "正在配置手柄…"),
    RESOURCE_ENTRY("bt.input_ready", "手柄已就绪"),
    RESOURCE_ENTRY("bt.input_unsupported", "已连接 · 无手柄输入"),
    RESOURCE_ENTRY("bt.input_failed", "已连接 · 手柄配置失败"),
    RESOURCE_ENTRY("bt.disconnect", "断开连接"),
    RESOURCE_ENTRY("bt.disconnecting", "正在断开…"),
    RESOURCE_ENTRY("bt.failed", "蓝牙操作失败"),
    RESOURCE_ENTRY("bt.busy", "蓝牙正忙"),
    RESOURCE_ENTRY("bt.nomem", "内存不足"),
    RESOURCE_ENTRY("bt.timeout", "蓝牙操作超时"),
    RESOURCE_ENTRY("bt.gone", "设备已不可用"),
#endif
    RESOURCE_ENTRY("settings.sound", "声音与显示"),
    RESOURCE_ENTRY("settings.sound.detail", "音量、亮度和自动熄屏"),
    RESOURCE_ENTRY("settings.sound.idle", "自动暗屏与锁屏"),
    RESOURCE_ENTRY("settings.sound.dim_after", "自动暗屏时间"),
    RESOURCE_ENTRY("settings.sound.dim_brightness", "暗屏亮度"),
    RESOURCE_ENTRY("settings.sound.lock_after", "自动锁屏时间"),
    RESOURCE_ENTRY("settings.sound.seconds", "秒"),
    RESOURCE_ENTRY("settings.sound.minute", "分钟"),
    RESOURCE_ENTRY("settings.sound.minutes", "分钟"),
    RESOURCE_ENTRY("settings.alarm", "闹钟"),
    RESOURCE_ENTRY("settings.alarm.detail", "添加和管理闹钟"),
    RESOURCE_ENTRY("settings.language", "语言"),
    RESOURCE_ENTRY("settings.language.detail", "系统显示语言"),
    RESOURCE_ENTRY("settings.apps", "应用"),
    RESOURCE_ENTRY("settings.apps.unavailable", "暂不可用"),
    RESOURCE_ENTRY("settings.apps.storage", "空间占用"),
    RESOURCE_ENTRY("settings.apps.detail_title", "应用详情"),
    RESOURCE_ENTRY("settings.apps.package_size", "应用文件"),
    RESOURCE_ENTRY("settings.apps.data_size", "专用数据"),
    RESOURCE_ENTRY("settings.apps.integrated", "已集成到固件"),
    RESOURCE_ENTRY("settings.apps.detail", "停用、卸载与清除应用数据"),
    RESOURCE_ENTRY("settings.files", "文件与存储"),
    RESOURCE_ENTRY("settings.files.detail", "浏览和整理设备文件"),
    RESOURCE_ENTRY("files.new_folder", "新建文件夹"),
    RESOURCE_ENTRY("files.folder", "文件夹"),
    RESOURCE_ENTRY("files.file", "文件"),
    RESOURCE_ENTRY("files.size", "大小"),
    RESOURCE_ENTRY("files.calculating", "正在计算…"),
    RESOURCE_ENTRY("files.size_failed", "无法计算大小"),
    RESOURCE_ENTRY("files.path", "路径"),
    RESOURCE_ENTRY("files.modified", "修改时间"),
    RESOURCE_ENTRY("files.rename", "重命名"),
    RESOURCE_ENTRY("files.copy", "复制"),
    RESOURCE_ENTRY("files.open_with", "打开方式"),
    RESOURCE_ENTRY("files.always", "始终使用所选应用"),
    RESOURCE_ENTRY("files.clear_default", "清除默认应用"),
    RESOURCE_ENTRY("files.open_failed", "无法打开此文件"),
    RESOURCE_ENTRY("files.default_failed", "无法保存默认应用"),
    RESOURCE_ENTRY("files.move", "移动"),
    RESOURCE_ENTRY("files.paste", "粘贴到此处"),
    RESOURCE_ENTRY("files.delete", "删除"),
    RESOURCE_ENTRY("files.install", "安装应用"),
    RESOURCE_ENTRY("files.install.confirm", "安装此应用？"),
    RESOURCE_ENTRY("files.unsupported", "没有应用可以打开此文件"),
    RESOURCE_ENTRY("files.name", "名称"),
    RESOURCE_ENTRY("files.invalid_name", "请输入不含 / 的有效名称"),
    RESOURCE_ENTRY("files.failed", "文件操作失败"),
    RESOURCE_ENTRY("settings.about", "关于设备"),
    RESOURCE_ENTRY("settings.about.detail", "PXA 版本、硬件和存储信息"),
    RESOURCE_ENTRY("settings.performance.overlay", "性能浮层"),
    RESOURCE_ENTRY("settings.performance.overlay.detail", "在屏幕显示帧率和渲染耗时"),
    RESOURCE_ENTRY("settings.performance.log", "性能日志"),
    RESOURCE_ENTRY("settings.performance.log.detail", "在日志中输出帧率和渲染耗时"),
    RESOURCE_ENTRY("settings.pxadb", "PXADB 调试"),
    RESOURCE_ENTRY("settings.pxadb.detail", "允许 USB 调试和诊断连接"),
    RESOURCE_ENTRY("settings.pxadb.lan", "局域网 PXADB"),
    RESOURCE_ENTRY("settings.pxadb.lan.detail", "允许同一 Wi-Fi 局域网中的已配对电脑调试"),
    RESOURCE_ENTRY("settings.pxadb.lan.address", "连接地址"),
    RESOURCE_ENTRY("settings.pxadb.lan.pairing", "配对码"),
    RESOURCE_ENTRY("settings.wifi.networks", "可用网络"),
    RESOURCE_ENTRY("settings.wifi.scan", "刷新"),
    RESOURCE_ENTRY("settings.wifi.searching", "搜索中…"),
    RESOURCE_ENTRY("settings.wifi.none", "未发现无线网络"),
    RESOURCE_ENTRY("settings.wifi.failed", "扫描失败，请重试"),
    RESOURCE_ENTRY("settings.wifi.password", "输入无线网络密码"),
    RESOURCE_ENTRY("settings.wifi.add", "手动添加网络"),
    RESOURCE_ENTRY("settings.wifi.ssid", "网络名称（SSID）"),
    RESOURCE_ENTRY("settings.wifi.next", "下一步"),
    RESOURCE_ENTRY("settings.wifi.connect", "连接"),
    RESOURCE_ENTRY("settings.wifi.connected", "当前已连接"),
    RESOURCE_ENTRY("settings.wifi.saved", "已保存的网络"),
    RESOURCE_ENTRY("settings.wifi.saved.none", "没有已保存的网络"),
    RESOURCE_ENTRY("settings.wifi.saved.detail", "点击以删除保存信息"),
    RESOURCE_ENTRY("settings.wifi.saved.connect", "点击连接"),
    RESOURCE_ENTRY("settings.wifi.saved.connected_detail", "已连接 · 点击删除"),
    RESOURCE_ENTRY("settings.wifi.forget.confirm", "删除此网络的保存信息？"),
    RESOURCE_ENTRY("settings.wifi.forget.failed", "无法删除保存的网络"),
    RESOURCE_ENTRY("settings.wifi.invalid_ssid", "请输入 1–32 字节的网络名称"),
    RESOURCE_ENTRY("settings.wifi.connect_failed", "无法发起连接"),
    RESOURCE_ENTRY("settings.wifi.open", "开放网络"),
    RESOURCE_ENTRY("settings.wifi.properties", "网络属性"),
    RESOURCE_ENTRY("settings.wifi.connecting", "正在连接…"),
    RESOURCE_ENTRY("settings.wifi.failure", "上次连接失败"),
    RESOURCE_ENTRY("settings.wifi.failure.auth", "认证失败，请检查密码。"),
    RESOURCE_ENTRY("settings.wifi.failure.handshake", "密钥协商超时，请检查密码和信号。"),
    RESOURCE_ENTRY("settings.wifi.failure.not_found", "找不到此网络，请检查名称和距离。"),
    RESOURCE_ENTRY("settings.wifi.failure.weak_signal", "Wi-Fi 信号太弱。"),
    RESOURCE_ENTRY("settings.wifi.failure.security", "网络安全设置不兼容。"),
    RESOURCE_ENTRY("settings.wifi.failure.ap_full", "热点连接的设备已满。"),
    RESOURCE_ENTRY("settings.wifi.failure.association", "未能与热点建立连接。"),
    RESOURCE_ENTRY("settings.wifi.failure.timeout", "等待热点响应超时。"),
    RESOURCE_ENTRY("settings.wifi.failure.dhcp", "获取 IP 地址超时（DHCP）。"),
    RESOURCE_ENTRY("settings.wifi.failure.switch", "无法断开上一个网络。"),
    RESOURCE_ENTRY("settings.wifi.failure.credentials", "无法读取已保存的网络信息。"),
    RESOURCE_ENTRY("settings.wifi.failure.configure", "无法应用 Wi-Fi 配置。"),
    RESOURCE_ENTRY("settings.wifi.failure.start", "无法启动 Wi-Fi 连接。"),
    RESOURCE_ENTRY("settings.wifi.failure.other", "Wi-Fi 驱动未提供具体原因。"),
    RESOURCE_ENTRY("settings.wifi.saved_network", "已保存"),
    RESOURCE_ENTRY("settings.wifi.band", "频段"),
    RESOURCE_ENTRY("settings.wifi.scan_bssid", "BSSID（扫描匹配）"),
    RESOURCE_ENTRY("settings.wifi.protected_unknown", "已加密（类型未知）"),
    RESOURCE_ENTRY("settings.wifi.unknown_security", "安全类型未知"),
    RESOURCE_ENTRY("settings.wifi.channel", "信道"),
    RESOURCE_ENTRY("settings.wifi.security", "安全类型"),
    RESOURCE_ENTRY("settings.wifi.signal", "信号"),
    RESOURCE_ENTRY("settings.wifi.unavailable", "网络已不可用"),
    RESOURCE_ENTRY("settings.wifi.done", "完成"),
    RESOURCE_ENTRY("settings.wifi.unknown", "未知"),
    RESOURCE_ENTRY("settings.wifi.secured", "已加密"),
    RESOURCE_ENTRY("language.title", "语言"),
    RESOURCE_ENTRY("input-method.title", "输入法"),
    RESOURCE_ENTRY("input-method.detail", "键盘布局、默认语言与已安装输入法"),
    RESOURCE_ENTRY("input-method.default", "默认输入法"),
    RESOURCE_ENTRY("input-method.layout", "键盘布局"),
    RESOURCE_ENTRY("input-method.layout.auto", "自动适应屏幕"),
    RESOURCE_ENTRY("input-method.layout.full", "全键盘"),
    RESOURCE_ENTRY("input-method.layout.nine", "九键拼音"),
    RESOURCE_ENTRY("input-method.language", "默认输入语言"),
    RESOURCE_ENTRY("input-method.language.chinese", "中文"),
    RESOURCE_ENTRY("input-method.language.english", "英文"),
    RESOURCE_ENTRY("input-method.manage", "管理已安装输入法"),
    RESOURCE_ENTRY("input-method.manage.detail", "启用、停用或卸载已安装的输入法"),
    RESOURCE_ENTRY("input-method.apps.title", "输入法应用"),
    RESOURCE_ENTRY("input-method.apps.empty", "尚未安装输入法应用"),
    RESOURCE_ENTRY("input-method.saved", "已保存，下次打开键盘生效"),
    RESOURCE_ENTRY("input-method.failed", "输入法设置保存失败"),
    RESOURCE_ENTRY("state.connected", "已连接"),
    RESOURCE_ENTRY("state.on", "已开启"),
    RESOURCE_ENTRY("state.off", "已关闭"),
    RESOURCE_ENTRY("theme.light", "浅色"),
    RESOURCE_ENTRY("theme.dark", "深色"),
    RESOURCE_ENTRY("theme.blue", "蓝色"),
    RESOURCE_ENTRY("theme.teal", "青绿"),
    RESOURCE_ENTRY("theme.violet", "紫色"),
    RESOURCE_ENTRY("theme.amber", "琥珀色"),
    RESOURCE_ENTRY("theme.coral", "珊瑚"),
    RESOURCE_ENTRY("theme.sage", "鼠尾草"),
    RESOURCE_ENTRY("theme.rose", "玫瑰"),
    RESOURCE_ENTRY("theme.graphite", "石墨"),
    RESOURCE_ENTRY("control.mobile", "移动网络"),
    RESOURCE_ENTRY("control.volume", "音量"),
    RESOURCE_ENTRY("control.brightness", "亮度"),
    RESOURCE_ENTRY("control.bluetooth", "蓝牙"),
    RESOURCE_ENTRY("control.focus", "勿扰"),
    RESOURCE_ENTRY("control.light", "手电筒"),
    RESOURCE_ENTRY("control.theme", "深色模式"),
    RESOURCE_ENTRY("control.theme.light", "浅色模式"),
    RESOURCE_ENTRY("control.screenshot", "截屏"),
    RESOURCE_ENTRY("screenshot.saved", "已保存到图片 / 截屏"),
    RESOURCE_ENTRY("screenshot.failed", "截屏保存失败"),
    RESOURCE_ENTRY("screenshot.no_space", "存储空间不足，无法截屏"),
    RESOURCE_ENTRY("screenshot.no_memory", "可用内存不足，无法截屏"),
    RESOURCE_ENTRY("app.system-home.name", "系统桌面"),
    RESOURCE_ENTRY("app.system-home.description", "标准系统桌面"),
    RESOURCE_ENTRY("app.system-settings.name", "设置"),
    RESOURCE_ENTRY("app.system-file-manager.name", "文件管理"),
    RESOURCE_ENTRY("app.system-file-manager.description", "浏览和整理设备文件"),
    RESOURCE_ENTRY("app.system-settings.description", "系统与设备设置"),
    RESOURCE_ENTRY("app.system-status-bar.name", "系统状态栏"),
    RESOURCE_ENTRY("app.system-navigation-bar.name", "系统导航栏"),
    RESOURCE_ENTRY("settings.sound.volume", "音量"),
    RESOURCE_ENTRY("settings.sound.brightness", "亮度"),
    RESOURCE_ENTRY("settings.sound.unsupported", "暂无可调节项"),
    RESOURCE_ENTRY("settings.about.section.hardware", "设备硬件"),
    RESOURCE_ENTRY("settings.about.section.memory", "内存与存储"),
    RESOURCE_ENTRY("settings.about.section.firmware", "固件"),
    RESOURCE_ENTRY("settings.about.model", "设备型号"),
    RESOURCE_ENTRY("settings.about.processor", "处理器"),
    RESOURCE_ENTRY("settings.about.firmware.name", "固件名称"),
    RESOURCE_ENTRY("settings.about.firmware.version", "固件版本"),
    RESOURCE_ENTRY("settings.about.system.version", "系统版本"),
    RESOURCE_ENTRY("settings.about.display", "屏幕与界面密度"),
    RESOURCE_ENTRY("settings.about.memory", "内存"),
    RESOURCE_ENTRY("settings.about.storage", "内置存储"),
    RESOURCE_ENTRY("settings.about.storage.removable", "可移动存储"),
    RESOURCE_ENTRY("settings.apps.empty", "没有已安装的应用"),
    RESOURCE_ENTRY("settings.apps.system", "系统应用"),
    RESOURCE_ENTRY("settings.apps.user", "用户应用"),
    RESOURCE_ENTRY("settings.apps.app_id", "应用 ID"),
    RESOURCE_ENTRY("settings.apps.signer", "签名指纹"),
    RESOURCE_ENTRY("settings.apps.disabled", "已停用"),
    RESOURCE_ENTRY("settings.apps.archived", "已归档"),
    RESOURCE_ENTRY("settings.apps.enable", "启用"),
    RESOURCE_ENTRY("settings.apps.disable", "停用"),
    RESOURCE_ENTRY("settings.apps.clear", "清除数据"),
    RESOURCE_ENTRY("settings.apps.move", "移动应用与数据"),
    RESOURCE_ENTRY("settings.apps.move_archive", "移动归档数据"),
    RESOURCE_ENTRY("settings.apps.upgrade_storage", "升级存储布局"),
    RESOURCE_ENTRY("settings.apps.move_resources", "移动游戏资源"),
    RESOURCE_ENTRY("settings.apps.uninstall", "卸载"),
    RESOURCE_ENTRY("settings.apps.failed", "应用操作失败，请重试"),
    RESOURCE_ENTRY("settings.apps.close", "关闭"),
    RESOURCE_ENTRY("settings.apps.version", "版本"),
    RESOURCE_ENTRY("settings.apps.confirm.clear", "确认清除应用数据？"),
    RESOURCE_ENTRY("settings.apps.confirm.uninstall", "确认卸载该应用？"),
    RESOURCE_ENTRY("settings.apps.permissions", "权限"),
    RESOURCE_ENTRY("settings.apps.permissions.empty", "未声明权限"),
    RESOURCE_ENTRY("settings.apps.permissions.required", "必要"),
    RESOURCE_ENTRY("settings.apps.permissions.optional", "可选"),
    RESOURCE_ENTRY("settings.files.up", "返回上级目录"),
    RESOURCE_ENTRY("settings.files.empty", "空文件夹"),
    RESOURCE_ENTRY("settings.files.folder", "文件夹"),
    RESOURCE_ENTRY("settings.files.volume", "存储卷"),
    RESOURCE_ENTRY("settings.files.delete", "删除"),
    RESOURCE_ENTRY("settings.files.confirm.delete", "确认删除该项？"),
    RESOURCE_ENTRY("settings.confirm", "确认"),
    RESOURCE_ENTRY("settings.cancel", "取消"),
    RESOURCE_ENTRY("recents.memory.available", "可用"),
    RESOURCE_ENTRY("lock.swipe", "上滑解锁"),
    RESOURCE_ENTRY("lock.release", "松手解锁"),
    RESOURCE_ENTRY("lock.time_unavailable", "时间未同步"),
    RESOURCE_ENTRY("power.title", "电源菜单"),
    RESOURCE_ENTRY("power.restart", "重新启动"),
    RESOURCE_ENTRY("power.shutdown", "关机"),
    RESOURCE_ENTRY("power.cancel", "取消"),
};

static const pxsys_resource_catalog_t reference_catalog_en = {
    sizeof(pxsys_resource_catalog_t),
    {REFERENCE_RESOURCE_NAMESPACE, sizeof(REFERENCE_RESOURCE_NAMESPACE) - 1u},
    {"en", 2}, reference_en_resources,
    sizeof(reference_en_resources) / sizeof(reference_en_resources[0]), -100};
static const pxsys_resource_catalog_t reference_catalog_zh = {
    sizeof(pxsys_resource_catalog_t),
    {REFERENCE_RESOURCE_NAMESPACE, sizeof(REFERENCE_RESOURCE_NAMESPACE) - 1u},
    {"zh", 2}, reference_zh_resources,
    sizeof(reference_zh_resources) / sizeof(reference_zh_resources[0]), -100};

static const pxsys_reference_language_t reference_languages[] = {
    {{"en-US", 5}, {"English", 7}},
    {{"zh-CN", 5}, {"简体中文", sizeof("简体中文") - 1u}},
};

typedef enum {
    REFERENCE_PAGE_HOME = 0,
    REFERENCE_PAGE_SETTINGS,
    REFERENCE_PAGE_STATUS_BAR,
    REFERENCE_PAGE_NAVIGATION_BAR,
    REFERENCE_PAGE_SOUND_SETTINGS,
    REFERENCE_PAGE_DEVICE_INFO,
    REFERENCE_PAGE_APP_MANAGER,
    REFERENCE_PAGE_FILE_MANAGER,
    REFERENCE_PAGE_WIFI,
    REFERENCE_PAGE_APPEARANCE,
    REFERENCE_PAGE_INPUT_METHOD,
    REFERENCE_PAGE_INPUT_METHOD_APPS,
    REFERENCE_PAGE_BLUETOOTH,
    REFERENCE_PAGE_LANGUAGE,
    REFERENCE_PAGE_APP_DETAIL,
} reference_page_t;

enum {
    REFERENCE_SETTINGS_STATUS_NETWORK_VALUES = 1u,
    REFERENCE_SETTINGS_STATUS_LEVEL_SUPPORT = 2u,
    REFERENCE_SETTINGS_STATUS_NETWORK_LAYOUT = 4u,
};

/* Only scalar bookmarks survive a rebuild, including a bounded set of file
 * directories. No widget trees, screenshots or deleted object pointers. */
#define REFERENCE_NAVIGATION_STATE_COUNT 24u
typedef struct {
    uint32_t view_key;
    int32_t scroll_y;
    uint32_t focus_key;
} navigation_state_t;

typedef enum {
    NAVIGATION_ICON_BACK = 0,
    NAVIGATION_ICON_HOME,
    NAVIGATION_ICON_RECENTS,
} navigation_icon_t;

typedef struct {
    struct pxsys_reference_lvgl* ui;
    reference_page_t page;
} app_context_t;

typedef struct {
    struct pxsys_reference_lvgl* ui;
    pxsys_app_identity_t identity;
    char app_id[65];
    pxsys_reference_lvgl_app_icon_t icon;
    lv_obj_t* tile;
    lv_obj_t* remove_button;
    lv_obj_t* icon_marker;
    uint8_t icon_attempted;
    uint8_t system_app;
    uint16_t preview_row; /* one-based, zero for registry apps */
    uint8_t uninstallable;
    uint8_t tap_cancelled;
    uint8_t edit_styled;
    uint32_t slot;
    int32_t drag_start_x;
    int32_t drag_start_y;
} launcher_item_t;

typedef struct {
    struct pxsys_reference_lvgl* ui;
    pxsys_instance_ref_t instance;
    pxsys_app_identity_t identity;
    char app_id[65];
    char label[72];
    int32_t press_y;
    int32_t dismiss_threshold;
    int32_t preview_hit_x;
    int32_t preview_hit_y;
    int32_t preview_hit_width;
    int32_t preview_hit_height;
    uint8_t running;
    uint8_t dragging;
    uint8_t suppress_click;
} recent_item_t;

typedef struct {
    struct pxsys_reference_lvgl* ui;
    pxsys_network_type_t network;
} network_control_t;

#if PXSYS_REFERENCE_UI_WIFI || PXSYS_REFERENCE_UI_CELLULAR
typedef struct {
    lv_obj_t* toggle;
    lv_obj_t* detail;
} settings_network_row_t;
#endif

typedef struct {
    struct pxsys_reference_lvgl* ui;
    pxsys_level_control_t control;
} level_control_t;

typedef enum {
    SHADE_LEVEL_PENDING,
    SHADE_LEVEL_DRAGGING,
    SHADE_LEVEL_REJECTED,
} shade_level_gesture_t;

typedef struct {
    level_control_t level;
    lv_obj_t* readout;
    lv_obj_t* speaker;
    lv_indev_t* pointer;
    lv_point_t press;
    shade_level_gesture_t gesture;
    int32_t displayed_value;
    char text[5];
} shade_level_control_t;

typedef struct {
    lv_obj_t* button;
    lv_indev_t* pointer;
    lv_point_t origin;
} shade_button_press_t;

typedef struct {
    lv_obj_t* button;
    lv_obj_t* icon;
    lv_obj_t* title;
    lv_obj_t* detail;
} shade_tile_t;

typedef struct {
    struct pxsys_reference_lvgl* ui;
    pxsys_toggle_control_t control;
} toggle_control_t;

typedef struct {
    struct pxsys_reference_lvgl* ui;
    pxsys_reference_performance_option_t option;
} performance_control_t;

typedef struct {
    struct pxsys_reference_lvgl* ui;
    size_t index;
} wifi_network_control_t;


typedef struct {
    struct pxsys_reference_lvgl* ui;
    const char* role;
} settings_action_t;

typedef struct {
    const lv_font_t* title_font;
    const lv_font_t* subtitle_font;
    int32_t title_height;
    int32_t subtitle_height;
    int32_t subtitle_top;
    int32_t text_height;
    int32_t height;
    int32_t icon_size;
} settings_row_metrics_t;

#define REFERENCE_SETTINGS_ACTION_COUNT 7u

/* Recently used apps, kept after they stop so the switcher can relaunch. */
typedef struct {
    uint8_t publisher_root[PXSYS_PUBLISHER_ROOT_BYTES];
    char app_id[65];
} recent_app_t;

#define REFERENCE_RECENT_HISTORY 8u
#define REFERENCE_RECENT_ITEMS 12u
#define REFERENCE_PREVIEW_MAX_EDGE 448u

#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
typedef struct {
    size_t row_index;
    lv_obj_t* image;
    pxsys_reference_lvgl_app_icon_t icon;
} managed_app_icon_t;
#endif

#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
typedef struct {
    pxsys_instance_ref_t instance;
    recent_app_t app;
    lv_draw_buf_t* image;
    lv_draw_buf_t* card_image;
    pxsys_rect_t capture_bounds;
    uint32_t last_used;
    uint8_t transition_pending;
} task_preview_t;
#endif

#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
typedef struct {
    pxa_lvgl_motion_t timeline;
    pxsys_reference_lvgl_t* ui;
    uint8_t* visible;
} feedback_motion_t;
#endif

struct pxsys_reference_lvgl {
    uint32_t magic;
    pxsys_standard_system_t* system;
    pxsys_allocator_t allocator;
    lv_obj_t* parent;
    lv_obj_t* root;
    lv_obj_t* page_host;
    lv_obj_t* page_frame;
    lv_obj_t* page_opaque_section;
    lv_obj_t* content;
    lv_obj_t* title;
    lv_obj_t* page_indicator;
    lv_obj_t* status_bar;
    lv_obj_t* status_clock;
    lv_timer_t* status_refresh_timer;
    uint8_t status_refresh_pending;
    uint8_t status_rebuild_pending;
    uint8_t status_bar_rebuild_pending;
    uint8_t status_settings_pending;
    uint8_t rebuild_suspended;
    uint8_t rebuild_requested;
    lv_obj_t* navigation_bar;
    lv_obj_t* toast;
    lv_obj_t* volume_osd;
    lv_obj_t* volume_osd_icon;
    lv_obj_t* volume_osd_bar;
    lv_obj_t* volume_osd_value;
    lv_obj_t* notification_shade;
    lv_obj_t* notification_viewport;
    lv_obj_t* notification_panel;
    lv_obj_t* notification_grip;
    lv_obj_t* notification_content;
    lv_obj_t* notification_time;
    lv_obj_t* notification_date;
    lv_obj_t* notification_volume;
    lv_obj_t* notification_brightness;
#if REFERENCE_BT_SETTINGS
    lv_obj_t* settings_bluetooth_switch;
    bool settings_bluetooth_watch;
#endif
    lv_obj_t* settings_volume;
    lv_obj_t* settings_brightness;
    lv_obj_t* task_switcher;
    lv_obj_t* task_switcher_memory;
    lv_obj_t* lock_screen;
    lv_obj_t* lock_clock_card;
    lv_obj_t* lock_badge;
    lv_obj_t* lock_time;
    lv_obj_t* lock_date;
    lv_obj_t* lock_hint;
    lv_obj_t* lock_gesture_indicator;
    lv_obj_t* power_menu;
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    lv_obj_t* task_switcher_empty;
#endif
    lv_obj_t* navigation_handle;
    lv_obj_t* navigation_back_indicator;
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    int32_t navigation_back_distance;
    pxa_lvgl_motion_t navigation_back_motion;
#endif
    int32_t navigation_handle_width;
    lv_timer_t* toast_timer;
    lv_timer_t* screenshot_timer;
    void* screenshot_context;
    pxsys_status_t (*screenshot_start)(void*, uint16_t, uint16_t);
    pxsys_status_t (*screenshot_result)(void*);
    uint32_t screenshot_requested_at;
    bool screenshot_waiting_for_frame;
    lv_timer_t* volume_osd_timer;
    /* System input method for application text inputs. */
    lv_obj_t* app_ime;
    lv_obj_t* app_ime_target;
    lv_obj_t* key_text_activation;
    lv_timer_t* app_ime_timer;
#if REFERENCE_BT_SETTINGS
    const pxsys_bt_provider_t* bluetooth;
    struct bluetooth_page* bt_page;
#endif
    lv_timer_t* wifi_scan_timer;
    pxsys_reference_ime_t* app_ime_keypad;
    uint8_t app_ime_close_requested;
    lv_timer_t* transient_timer;
    const lv_font_t* text_font;
    const lv_font_t* title_font;
    const lv_font_t* fonts[PXSYS_TYPOGRAPHY_ROLE_COUNT];
    void* font_context;
    pxsys_reference_lvgl_resolve_font_fn resolve_font;
    void* app_icon_context;
    pxsys_reference_lvgl_resolve_app_icon_fn resolve_app_icon;
    void* app_metadata_context;
    pxsys_reference_lvgl_resolve_app_metadata_fn resolve_app_metadata;
    void* content_insets_context;
    pxsys_reference_lvgl_content_insets_fn content_insets_changed;
    uint16_t content_inset_top;
    uint16_t content_inset_bottom;
    uint32_t features;
    size_t max_launcher_apps;
    size_t launcher_count;
    launcher_item_t* launcher_items;
    launcher_item_t** launcher_slots;
    size_t launcher_window_first;
    size_t launcher_window_end;
    uint32_t launcher_width;
    uint32_t launcher_height;
    uint8_t launcher_keep_tiles;
    uint8_t launcher_updating;
    uint8_t launcher_styles_ready;
    uint8_t launcher_edit_style_ready;
    uint8_t started;
    lv_style_t launcher_tile_style;
    lv_style_t launcher_press_style;
    lv_style_t launcher_edit_style;
    lv_draw_buf_t* launcher_gear;
    lv_timer_t* launcher_icon_timer;
#if LV_USE_SNAPSHOT
    size_t launcher_thumbnail_bytes;
    size_t launcher_pool_bytes;
    void* launcher_pool;
    void* launcher_stash;
    uint32_t launcher_pool_side;
    int (*launcher_poll)(void*, const pxsys_app_descriptor_t*, size_t, uint32_t, const uint8_t**);
    bool (*launcher_raster)(void*, const pxsys_app_descriptor_t*, lv_draw_buf_t*, bool);
    uint64_t launcher_catalog_generation;
    size_t launcher_thumbnail_count;
    struct {
        size_t catalog_index;
        lv_draw_buf_t* raster;
    } launcher_thumbnails[LAUNCHER_PER_PAGE];
#endif
    size_t (*launcher_preview)(void*, size_t, pxsys_app_identity_t*, const char**, lv_draw_buf_t*);
    void (*launcher_page_ready)(size_t, bool);
    uint8_t launcher_preview_active, launcher_prefill;
    uint16_t launcher_page;
    uint8_t launcher_gap;
    char* launcher_order;
    size_t launcher_order_capacity;
    void* launcher_order_context;
    pxsys_reference_lvgl_launcher_save_fn launcher_order_save;
    uint8_t launcher_editing;
    uint8_t launcher_long_pressed;
    launcher_item_t* launcher_drag_item;
    lv_obj_t* launcher_drag_icon;
    lv_timer_t* launcher_edge_timer;
    uint16_t launcher_drag_start_page;
    int8_t launcher_drag_edge;
    recent_item_t* recent_items;
    recent_app_t* recent_history;
    size_t recent_history_count;
    pxsys_instance_ref_t pending_dismissals[12];
    size_t pending_dismissal_count;
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    uint32_t preview_clock;
    lv_timer_t* task_preview_timer;
    pxsys_instance_ref_t task_preview_target;
    uint8_t task_preview_attempts;
    lv_draw_buf_t* (*capture_task_preview)(void*, const pxsys_rect_t*, uint32_t);
    task_preview_t task_previews[PXSYS_REFERENCE_UI_TASK_PREVIEW_COUNT];
    lv_obj_t* task_transition_image;
    lv_obj_t* task_transition_target;
    task_preview_t* task_transition_preview;
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    pxa_lvgl_motion_t task_transition_motion;
#endif
#endif
    pxsys_app_identity_t identities[REFERENCE_APP_COUNT];
    app_context_t contexts[REFERENCE_APP_COUNT];
    char app_ids[REFERENCE_APP_COUNT][32];
    uint8_t publisher_root[PXSYS_PUBLISHER_ROOT_BYTES];
    uint8_t apps_registered;
    uint8_t roles_registered;
    uint8_t display_subscribed;
    uint8_t theme_subscribed;
    uint8_t status_subscribed;
    uint8_t toast_subscribed;
    uint8_t window_subscribed;
    uint8_t locale_subscribed;
    uint8_t resource_catalog_en_registered;
    uint8_t resource_catalog_zh_registered;
    uint8_t toast_visible;
    uint8_t volume_osd_visible;
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    feedback_motion_t toast_motion;
    feedback_motion_t volume_osd_motion;
#endif
    pxsys_toast_tone_t toast_tone;
    uint8_t active_chrome;
    uint8_t content_active;
    uint8_t notification_shade_open;
    uint8_t notification_dragging;
    uint8_t notification_drag_moved;
    uint8_t notification_close_armed;
    uint8_t notification_refresh_hook;
    uint8_t notification_motion_pending;
    uint8_t notification_overlay_pending;
    uint8_t notification_controls_pending;
    uint8_t notification_native_page;
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    pxa_lvgl_motion_t notification_settle_motion;
    lv_obj_t* notification_gesture_surface;
#endif
    uint8_t transient_revealed; /* CHROME_REVEALED_* bits; no extra state. */
    uint8_t navigation_dragging;
    uint8_t navigation_back_ready;
    uint8_t animations_enabled;
    uint8_t navigation_from_home;
    uint8_t task_switcher_handoff;
    uint8_t task_switcher_refresh_pending;
    uint8_t locked;
    uint8_t gamepad_consuming;
    uint32_t gamepad_buttons;
    uint8_t lock_dragging;
    int32_t lock_press_y;
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    int32_t lock_gesture_progress;
    int32_t lock_drag_origin;
    pxa_lvgl_motion_t lock_return_motion;
#endif
    int32_t notification_press_x;
    int32_t status_press_y;
    int32_t notification_drag_origin;
    int32_t notification_shade_height;
    int32_t notification_panel_height;
    int32_t notification_progress;
    int32_t notification_applied_progress;
    int32_t notification_scroll_y;
    shade_button_press_t notification_button_press;
    navigation_state_t navigation_states[REFERENCE_NAVIGATION_STATE_COUNT];
    uint32_t launcher_focus_key;
    reference_page_t content_owner;
    reference_page_t settings_resume_page;
    uint32_t rendered_view_key;
    int32_t navigation_press_x;
    int32_t navigation_press_y;
    int32_t navigation_last_x;
    int32_t navigation_last_y;
    int32_t navigation_back_press_x;
    int32_t navigation_back_press_y;
    uint32_t navigation_back_press_tick;
    lv_obj_t* navigation_back_tap_target;
    uint8_t navigation_back_tap_armed;
    uint8_t navigation_back_cancelled;
    uint32_t navigation_last_motion_tick;
    network_control_t network_controls[2];
#if PXSYS_REFERENCE_UI_WIFI || PXSYS_REFERENCE_UI_CELLULAR
    settings_network_row_t settings_network_rows[2];
#endif
    level_control_t level_controls[2];
    shade_level_control_t shade_levels[2];
    shade_tile_t shade_radios[2];
    shade_tile_t shade_toggles[3];
    toggle_control_t toggle_controls[4];
    performance_control_t performance_controls[4];
    wifi_network_control_t wifi_network_controls[PXSYS_REFERENCE_WIFI_NETWORK_MAX];
    wifi_network_control_t wifi_saved_controls[PXSYS_REFERENCE_WIFI_NETWORK_MAX];
    settings_action_t settings_actions[REFERENCE_SETTINGS_ACTION_COUNT];
    const pxsys_reference_language_t* languages;
    size_t language_count;
    void *input_method_context;
    pxsys_reference_input_method_list_fn input_method_list;
    pxsys_reference_input_method_select_fn input_method_select;
    pxsys_reference_input_method_preferences_fn input_method_preferences;
    bool (*input_method_managed)(void *, void *);
    bool (*input_method_focus)(void *, void *);
    const void* wallpaper_source;
    pxsys_navigation_mode_t navigation_mode;
    uint8_t back_gesture_enabled;
    uint8_t back_gesture_override;
    uint16_t back_gesture_edge_width;
    void* back_gesture_context;
    pxsys_reference_lvgl_back_gesture_fn back_gesture;
    void* device_info_context;
    pxsys_reference_lvgl_device_info_fn device_info;
    void* app_manager_context;
    pxsys_reference_lvgl_app_list_fn app_list;
    pxsys_reference_lvgl_app_detail_fn app_detail;
    pxsys_reference_lvgl_app_action_fn app_action;
    void* file_manager_context;
    pxsys_reference_lvgl_file_list_fn file_list;
    pxsys_reference_lvgl_file_default_load_fn file_default_load;
    pxsys_reference_lvgl_file_default_save_fn file_default_save;
    pxsys_reference_lvgl_file_action_fn file_action;
    bool (*file_install)(void *context, const char *path);
    pxsys_reference_lvgl_file_size_fn file_size;
    pxsys_reference_lvgl_file_size_fn app_data_size;
    uint64_t (*file_modified)(void* context, const char* path);
    pxsys_reference_idle_policy_t idle_policy;
    void* idle_context;
    pxsys_reference_lvgl_idle_save_fn idle_save;
    pxsys_reference_lvgl_idle_dim_fn idle_dim;
    pxsys_reference_lvgl_idle_lock_fn idle_lock;
    lv_timer_t* idle_timer;
    uint8_t idle_dimmed;
    uint8_t idle_lock_triggered;
    lv_obj_t* idle_brightness_value;
    void* memory_info_context;
    pxsys_reference_lvgl_memory_info_fn memory_info;
    void* preview_overlay_context;
    pxsys_reference_lvgl_preview_overlay_fn preview_overlay;
    void* system_overlay_context;
    pxsys_reference_lvgl_lock_changed_fn system_overlay_changed;
    void* system_overlay_objects_context;
    pxsys_reference_lvgl_overlay_objects_fn system_overlay_objects_changed;
    uint8_t system_overlay_visible;
    void* application_presentation_context;
    pxsys_reference_lvgl_capture_application_fn capture_application;
    pxsys_reference_lvgl_lock_changed_fn application_presentation_changed;
    lv_obj_t* application_motion_image;
    lv_draw_buf_t* application_motion_snapshot;
    void (*interrupt_launch_animation)(void);
    uint8_t application_motion_capture_attempted;
    uint8_t application_presentation_hidden;
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    pxa_lvgl_motion_t application_restore_motion;
#endif
    void* performance_context;
    pxsys_reference_lvgl_performance_get_fn performance_get;
    pxsys_reference_lvgl_performance_set_fn performance_set;
    bool (*pxadb_lan_endpoint)(char *address, size_t address_size,
                              char *pairing, size_t pairing_size);
    void* wifi_context;
    pxsys_reference_lvgl_wifi_scan_fn wifi_scan;
    pxsys_reference_lvgl_wifi_connect_fn wifi_connect;
    bool (*wifi_connect_saved)(void*, const char*);
    pxsys_reference_lvgl_wifi_scan_start_fn wifi_scan_start;
    pxsys_reference_lvgl_wifi_scan_start_fn wifi_scan_on_open;
    pxsys_reference_wifi_details_fn wifi_details;
    bool (*wifi_join_target)(void*, char* ssid, size_t capacity);
    pxsys_reference_wifi_join_status_fn wifi_join_status;
    pxsys_reference_wifi_failure_t wifi_failure;
    char wifi_join_ssid[PXSYS_REFERENCE_WIFI_SSID_MAX];
    uint32_t wifi_join_tick;
    lv_obj_t* wifi_status_icon;
    wifi_network_control_t wifi_current_control;
    pxsys_reference_lvgl_wifi_current_fn wifi_current;
    pxsys_reference_lvgl_wifi_saved_list_fn wifi_saved_list;
    pxsys_reference_lvgl_wifi_forget_fn wifi_forget;
#if PXA_ENABLE_PERMISSIONS
    void* app_permission_context;
    pxsys_reference_lvgl_app_permission_list_fn app_permission_list;
    pxsys_reference_lvgl_app_permission_set_fn app_permission_set;
#endif
    pxsys_reference_wifi_network_t wifi_networks[PXSYS_REFERENCE_WIFI_NETWORK_MAX];
    pxsys_reference_wifi_saved_t wifi_saved[PXSYS_REFERENCE_WIFI_NETWORK_MAX];
    size_t wifi_network_count;
    size_t wifi_saved_count;
    size_t wifi_scan_state;
    char pending_wifi_ssid[PXSYS_REFERENCE_WIFI_SSID_MAX];
    char wifi_input_draft[65];
    uint8_t wifi_input_stage;
    uint8_t wifi_forget_failed;
    lv_obj_t* wifi_password_input;
    lv_obj_t* wifi_input_prompt;
    lv_obj_t* wifi_input_ssid;
    lv_obj_t* wifi_input_error;
    lv_obj_t* wifi_network_list;
    lv_obj_t* wifi_live_icon;
    void* lock_changed_context;
    pxsys_reference_lvgl_lock_changed_fn lock_changed;
    void* power_action_context;
    pxsys_reference_lvgl_power_action_fn power_action;
    void* power_menu_changed_context;
    pxsys_reference_lvgl_lock_changed_fn power_menu_changed;
    pxsys_reference_managed_app_t* managed_apps;
    size_t managed_app_count;
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    lv_obj_t* managed_app_rows;
    lv_timer_t* managed_icon_timer;
    managed_app_icon_t* managed_icons;
    size_t managed_icon_capacity;
    settings_row_metrics_t list_metrics;
    int32_t list_row_pad;
    bool list_windowed;
    lv_style_t list_row_style;
    lv_style_t list_pressed_style;
    lv_style_t list_focus_style;
#endif
    lv_style_t settings_row_style;
    lv_style_t settings_row_pressed_style;
    bool settings_row_styles_initialized;
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    pxsys_reference_file_entry_t* file_entries;
    lv_obj_t* file_rows;
#endif
    pxsys_reference_file_entry_t file_selected;
    uint64_t chooser_epoch;
    pxsys_instance_ref_t chooser_source;
    size_t file_entry_count;
    char file_path[PXSYS_REFERENCE_FILE_PATH_MAX];
    char file_clipboard[PXSYS_REFERENCE_FILE_PATH_MAX];
    char file_edit_draft[PXSYS_REFERENCE_FILE_NAME_MAX];
    lv_obj_t* file_edit_input;
    lv_obj_t* file_edit_error;
    lv_obj_t* file_size_label;
    lv_timer_t* file_size_timer;
    uint8_t file_clipboard_action;
    uint8_t file_edit_mode;
    char pending_identity[PXSYS_REFERENCE_MANAGED_APP_IDENTITY_MAX];
    char pending_path[PXSYS_REFERENCE_FILE_PATH_MAX];
    uint8_t pending_action;
    uint8_t pending_kind;
    uint8_t managed_apps_loaded;
    size_t detail_index;
    lv_timer_t* app_data_timer;
    bool app_data_started;
    uint8_t file_entries_loaded;
    uint8_t developer_unlocked;
    uint8_t system_version_taps;
    uint32_t system_version_last_tap;
    lv_obj_t* app_dialog;
    lv_obj_t* confirm_dialog;
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    pxa_lvgl_label_motion_t settings_title_motion;
#endif
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS && PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    lv_obj_t* dismissing_dialog;
#endif
    reference_page_t active_page;
    reference_page_t rendered_page;
    pxsys_display_profile_t display;
    pxsys_theme_snapshot_t theme;
    pxsys_system_status_snapshot_t system_status;
    pxsys_window_snapshot_t window;
    pxsys_locale_snapshot_t locale;
    char translation_scratch[REFERENCE_TRANSLATION_SCRATCH_COUNT]
                            [REFERENCE_TRANSLATION_SCRATCH_BYTES];
    size_t translation_scratch_cursor;
};

static void rebuild(pxsys_reference_lvgl_t* ui);
static void rebuild_page(pxsys_reference_lvgl_t* ui);
static int status_interaction_active(pxsys_reference_lvgl_t* ui);
static void launcher_load_visible_icons(pxsys_reference_lvgl_t* ui);
static bool launcher_prepare_edit(pxsys_reference_lvgl_t* ui);
static bool launcher_materialize_all(pxsys_reference_lvgl_t* ui);
static void launcher_update_window(pxsys_reference_lvgl_t* ui);
static void launcher_clear_window(pxsys_reference_lvgl_t* ui);
static void launcher_release_tile(launcher_item_t* item);
static void rebuild_resume(pxsys_reference_lvgl_t* ui) {
    --ui->rebuild_suspended;
    if (!ui->rebuild_suspended && ui->rebuild_requested) rebuild(ui);
}
static int idle_policy_valid(const pxsys_reference_idle_policy_t* policy);
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
static void show_page_confirm(pxsys_reference_lvgl_t* ui,
                              const char* message);
#endif
static int instance_same(pxsys_instance_ref_t a, pxsys_instance_ref_t b);
static void navigation_back(pxsys_reference_lvgl_t* ui);
#if REFERENCE_BT_SETTINGS
static bool bluetooth_cancel_edit(pxsys_reference_lvgl_t* ui);
static lv_obj_t* bluetooth_editor(pxsys_reference_lvgl_t* ui);
#endif
static void build_task_switcher(pxsys_reference_lvgl_t* ui);
static void schedule_task_switcher_refresh(pxsys_reference_lvgl_t* ui);
static void close_task_switcher(pxsys_reference_lvgl_t* ui);
static int task_switcher_is_open(const pxsys_reference_lvgl_t* ui);
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
static void page_close_dialogs(pxsys_reference_lvgl_t* ui);
static void page_dismiss_dialog(pxsys_reference_lvgl_t* ui);
#endif
static void close_notification_shade(pxsys_reference_lvgl_t* ui);
static void toast_restack(pxsys_reference_lvgl_t* ui);
static void volume_osd_restack(pxsys_reference_lvgl_t* ui);
static void capture_current_task(pxsys_reference_lvgl_t* ui,
                                 int transition_pending);
static void dismiss_recent_item(pxsys_reference_lvgl_t* ui,
                                recent_item_t* item);
static void lock_screen_refresh(pxsys_reference_lvgl_t* ui);
static void lock_screen_layout(pxsys_reference_lvgl_t* ui);
static void lock_screen_destroy(pxsys_reference_lvgl_t* ui);
static int bar_is_visible(const pxsys_reference_lvgl_t* ui,
                          pxsys_window_bar_mode_t mode);
static int status_bar_is_visible(const pxsys_reference_lvgl_t* ui);
static int navigation_bar_is_visible(const pxsys_reference_lvgl_t* ui);

static void rebuild_async(void* context) {
    rebuild((pxsys_reference_lvgl_t*)context);
}

static int ui_valid(const pxsys_reference_lvgl_t* ui) {
    return ui != NULL && ui->magic == REFERENCE_MAGIC;
}

static bool notification_shade_visible(const pxsys_reference_lvgl_t* ui) {
    return ui->notification_shade != NULL && !lv_obj_is_hidden(ui->notification_shade);
}

int32_t pxsys_reference_lvgl_covered_top(const pxsys_reference_lvgl_t* ui) {
    if (!ui_valid(ui) || ui->notification_viewport == NULL ||
        ui->notification_progress <= 0 || lv_obj_is_hidden(ui->notification_shade))
        return 0;
    lv_obj_t* viewport = ui->notification_viewport;
    lv_display_t* display = lv_obj_get_display(viewport);
    lv_area_t area;
    lv_obj_get_coords(viewport, &area);
    if (lv_obj_get_screen(viewport) != lv_display_get_layer_top(display) ||
        area.x1 != 0 || area.y1 > 0 ||
        area.x2 != lv_display_get_horizontal_resolution(display) - 1)
        return 0;
    return area.y2 + 1;
}

static pxsys_window_bar_mode_t status_bar_mode(const pxsys_reference_lvgl_t* ui) {
    return ui->content_active ? PXSYS_WINDOW_BAR_VISIBLE
                              : ui->window.status_bar_mode;
}

static pxsys_window_bar_mode_t navigation_bar_mode(const pxsys_reference_lvgl_t* ui) {
    return ui->content_active ? PXSYS_WINDOW_BAR_VISIBLE
                              : ui->window.navigation_bar_mode;
}

static void update_system_overlay(pxsys_reference_lvgl_t* ui) {
    int visible;
    if (!ui_valid(ui)) return;
    ui->notification_overlay_pending = 0;
    if (ui->system_overlay_objects_changed != NULL) {
        lv_obj_t* objects[9];
        size_t count = 0;
        if (ui->status_bar != NULL &&
            status_bar_is_visible(ui) &&
            !lv_obj_is_hidden(ui->status_bar))
            objects[count++] = ui->status_bar;
        if (ui->navigation_bar != NULL &&
            navigation_bar_is_visible(ui) &&
            !lv_obj_is_hidden(ui->navigation_bar))
            objects[count++] = ui->navigation_bar;
        if (ui->volume_osd != NULL && !lv_obj_is_hidden(ui->volume_osd))
            objects[count++] = ui->volume_osd;
        if (ui->toast_visible && ui->toast != NULL &&
            !lv_obj_is_hidden(ui->toast))
            objects[count++] = ui->toast;
        if (ui->app_ime != NULL && !lv_obj_is_hidden(ui->app_ime))
            objects[count++] = ui->app_ime;
        /* Native pages already draw their shade into the LVGL scanout. The
         * alpha-plane snapshot is only needed over an application Surface. */
        if (ui->notification_viewport != NULL && ui->notification_progress > 0 &&
            !ui->notification_native_page &&
            ui->notification_shade != NULL &&
            !lv_obj_is_hidden(ui->notification_shade))
            objects[count++] = ui->notification_viewport;
        if (ui->navigation_back_indicator != NULL &&
            !lv_obj_is_hidden(ui->navigation_back_indicator))
            objects[count++] = ui->navigation_back_indicator;
        if (ui->chooser_epoch && ui->app_dialog) objects[count++] = ui->app_dialog;
        ui->system_overlay_objects_changed(
            ui->system_overlay_objects_context, objects, count);
    }
    if (ui->system_overlay_changed == NULL) return;
    visible = ui->chooser_epoch || ui->status_bar != NULL || ui->navigation_handle != NULL ||
              (ui->navigation_mode == PXSYS_NAVIGATION_BUTTONS &&
               ui->navigation_bar != NULL) ||
              ui->navigation_back_indicator != NULL || ui->toast_visible ||
              ui->volume_osd_visible ||
              (ui->app_ime != NULL &&
               !lv_obj_is_hidden(ui->app_ime)) ||
              (ui->notification_shade != NULL &&
               !lv_obj_is_hidden(ui->notification_shade));
    if (ui->system_overlay_visible == (uint8_t)visible) return;
    ui->system_overlay_visible = (uint8_t)visible;
    ui->system_overlay_changed(ui->system_overlay_context, visible != 0);
}

static int languages_valid(const pxsys_reference_language_t* languages,
                           size_t count) {
    size_t index;
    if (count == 0) return languages == NULL;
    if (languages == NULL) return 0;
    for (index = 0; index < count; ++index) {
        pxsys_locale_snapshot_t locale;
        if (pxsys_locale_snapshot_init(&locale, languages[index].locale) !=
                PXSYS_STATUS_OK ||
            locale.tag_size != languages[index].locale.size ||
            memcmp(locale.tag, languages[index].locale.data,
                   locale.tag_size) != 0 ||
            !pxsys_display_text_validate(languages[index].display_name, 64))
            return 0;
    }
    return 1;
}

static lv_color_t color_token(const pxsys_reference_lvgl_t* ui,
                              pxsys_color_token_t token) {
    return lv_color_hex(ui->theme.colors[token] & UINT32_C(0x00ffffff));
}

static uint32_t blend_bar_rgb(uint32_t foreground, uint32_t background,
                              uint32_t alpha) {
    uint32_t result = 0;
    for (unsigned shift = 0; shift < 24; shift += 8) {
        uint32_t channel = (((foreground >> shift) & 255u) * alpha +
            ((background >> shift) & 255u) * (255u - alpha) + 127u) / 255u;
        result |= channel << shift;
    }
    return result;
}

static lv_color_t bar_icon_color(const pxsys_reference_lvgl_t* ui, int navigation,
                                 pxsys_color_token_t token) {
    const pxsys_window_icon_style_t icons = navigation
        ? ui->window.navigation_bar_icons : ui->window.status_bar_icons;
    const uint32_t rgba = navigation
        ? ui->window.navigation_bar_color : ui->window.status_bar_color;
    if (ui->content_active || (icons == PXSYS_WINDOW_ICON_AUTO && !(rgba & 255u)))
        return color_token(ui, token);
    /* Transparent pixels may contain arbitrary Guest imagery. AUTO uses the
     * declared color over the theme background, without sampling app frames;
     * apps can choose LIGHT/DARK for a known scene or photograph. */
    const uint32_t backdrop = blend_bar_rgb(rgba >> 8,
        ui->theme.colors[PXSYS_COLOR_BACKGROUND] & UINT32_C(0xffffff), rgba & 255u);
    const uint32_t brightness = (((backdrop >> 16) & 255u) * 77u +
        ((backdrop >> 8) & 255u) * 150u + (backdrop & 255u) * 29u) >> 8;
    const uint32_t foreground = icons == PXSYS_WINDOW_ICON_LIGHT ||
        (icons == PXSYS_WINDOW_ICON_AUTO && brightness < 128u)
        ? UINT32_C(0xffffff) : 0u;
    const uint32_t alpha = token == PXSYS_COLOR_BORDER ? 77u :
        token == PXSYS_COLOR_TEXT_SECONDARY ? 204u : 255u;
    return lv_color_hex(blend_bar_rgb(foreground, backdrop, alpha));
}

static void style_bar_background(const pxsys_reference_lvgl_t* ui,
                                  lv_obj_t* object, int navigation) {
    if (ui->content_active) {
        lv_obj_set_style_bg_color(object, color_token(ui,
            navigation ? PXSYS_COLOR_SURFACE : PXSYS_COLOR_BACKGROUND), 0);
        lv_obj_set_style_bg_opa(object, LV_OPA_TRANSP, 0);
    } else {
        const uint32_t rgba = navigation
            ? ui->window.navigation_bar_color : ui->window.status_bar_color;
        lv_obj_set_style_bg_color(object, lv_color_hex(rgba >> 8), 0);
        lv_obj_set_style_bg_opa(object, (lv_opa_t)(rgba & 255u), 0);
    }
}

static int32_t ui_px(const pxsys_reference_lvgl_t* ui, uint16_t pixels) {
    return pxsys_reference_display_scale_px(&ui->display, pixels);
}

static const lv_font_t* typography_font(const pxsys_reference_lvgl_t* ui,
                                        pxsys_typography_role_t role) {
    const lv_font_t* resolved;
    if (role >= PXSYS_TYPOGRAPHY_ROLE_COUNT) return ui->text_font;
    if (ui->resolve_font != NULL) {
        resolved = ui->resolve_font(
            ui->font_context, role, ui->theme.typography_px[role],
            &ui->locale);
        if (resolved != NULL) return resolved;
    }
    if (ui->fonts[role] != NULL)
        return ui->fonts[role];
    if (role == PXSYS_TYPOGRAPHY_DISPLAY ||
        role == PXSYS_TYPOGRAPHY_HEADLINE || role == PXSYS_TYPOGRAPHY_TITLE)
        return ui->title_font;
    return ui->text_font;
}

static int32_t text_width(const char* text, const lv_font_t* font) {
    lv_point_t size;
    lv_text_get_size(&size, text, font ? font : LV_FONT_DEFAULT,
                     0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x;
}

static const char* translated(pxsys_reference_lvgl_t* ui, const char* key,
                              const char* fallback) {
    pxsys_string_t value;
    char* output;
    size_t size;
    if (pxsys_resource_resolve(
            pxsys_standard_system_resources(ui->system),
            pxsys_string_from_cstr(REFERENCE_RESOURCE_NAMESPACE),
            pxsys_string_from_cstr(key),
            pxsys_string(ui->locale.tag, ui->locale.tag_size), &value) !=
        PXSYS_STATUS_OK)
        return fallback;
    output = ui->translation_scratch[
        ui->translation_scratch_cursor++ % REFERENCE_TRANSLATION_SCRATCH_COUNT];
    size = value.size < REFERENCE_TRANSLATION_SCRATCH_BYTES - 1u
               ? value.size
               : REFERENCE_TRANSLATION_SCRATCH_BYTES - 1u;
    memcpy(output, value.data, size);
    output[size] = '\0';
    return output;
}

static pxsys_string_t localized_app_name(
    pxsys_reference_lvgl_t* ui, const pxsys_app_descriptor_t* app) {
    pxsys_app_metadata_t catalog_metadata = {0};
    pxsys_app_metadata_t platform_metadata = {0};
    pxsys_status_t catalog_status;
    if (ui == NULL || app == NULL) return pxsys_string(NULL, 0);
    catalog_metadata.struct_size = sizeof(catalog_metadata);
    catalog_status = pxsys_app_metadata_resolve(
        pxsys_standard_system_resources(ui->system), app,
        pxsys_string(ui->locale.tag, ui->locale.tag_size),
        &catalog_metadata);
    if (catalog_status == PXSYS_STATUS_OK &&
        (catalog_metadata.catalog_fields &
         PXSYS_APP_METADATA_CATALOG_DISPLAY_NAME) != 0) {
        return catalog_metadata.display_name;
    }
    platform_metadata.struct_size = sizeof(platform_metadata);
    if (ui->resolve_app_metadata != NULL &&
        ui->resolve_app_metadata(ui->app_metadata_context, app, &ui->locale,
                                 &platform_metadata) &&
        pxsys_display_text_validate(platform_metadata.display_name,
                                    SIZE_MAX)) {
        return platform_metadata.display_name;
    }
    if (catalog_status == PXSYS_STATUS_OK)
        return catalog_metadata.display_name;
    return app->display_name;
}

static const char* borrowed_text(pxsys_reference_lvgl_t* ui,
                                 pxsys_string_t value) {
    char* output = ui->translation_scratch[
        ui->translation_scratch_cursor++ % REFERENCE_TRANSLATION_SCRATCH_COUNT];
    size_t size = value.size < REFERENCE_TRANSLATION_SCRATCH_BYTES - 1u
                      ? value.size
                      : REFERENCE_TRANSLATION_SCRATCH_BYTES - 1u;
    if (size != 0) memcpy(output, value.data, size);
    output[size] = '\0';
    return output;
}

static uint32_t gesture_strip_height(const pxsys_reference_layout_t* layout) {
    return pxsys_reference_layout_gesture_strip_height(layout->size_class);
}

static bool has_navigation_bar(const pxsys_reference_lvgl_t* ui) {
    return (ui->active_chrome & PXSYS_REFERENCE_UI_NAVIGATION_BAR) &&
           navigation_bar_mode(ui) != PXSYS_WINDOW_BAR_HIDDEN;
}

static void expand_content_into_hidden_gesture_area(
    const pxsys_reference_lvgl_t* ui, pxsys_reference_layout_t* layout) {
    if (layout->round_bands) {
        const uint32_t diameter = ui->display.width;
        const bool home = ui->active_page == REFERENCE_PAGE_HOME;
        uint32_t top = home ? diameter / 5 : layout->status_bar.height + layout->outer_padding / 2;
        uint32_t bottom = diameter - (home ? diameter / 5 : diameter / 6);
        if (has_navigation_bar(ui) && ui->navigation_mode == PXSYS_NAVIGATION_BUTTONS)
            bottom = LV_MIN(bottom, (uint32_t)layout->navigation_bar.y);
        if (top < bottom)
            layout->content = pxsys_reference_circle_band(diameter, top, bottom - top,
                                                         layout->outer_padding / 2);
        return;
    }
    const bool no_navigation = !has_navigation_bar(ui);
    if (no_navigation || ui->navigation_mode == PXSYS_NAVIGATION_GESTURES) {
        int32_t content_bottom = layout->content.y +
                                 (int32_t)layout->content.height;
        int32_t safe_bottom = layout->safe_area.y +
                              (int32_t)layout->safe_area.height;
        int32_t vertical_padding = (int32_t)layout->outer_padding / 2;
        /* An absent navigation role reserves no strip. The display service's
         * safe area determines the page edge on every board. */
        int32_t wanted_bottom = safe_bottom - vertical_padding;
#if PXSYS_REFERENCE_UI_GESTURE_HANDLE
        if (!no_navigation) {
            wanted_bottom = (int32_t)ui->display.height -
                            (int32_t)gesture_strip_height(layout) - vertical_padding;
            if (wanted_bottom > safe_bottom - vertical_padding)
                wanted_bottom = safe_bottom - vertical_padding;
        }
#endif
        if (wanted_bottom > content_bottom)
            layout->content.height +=
                (uint32_t)(wanted_bottom - content_bottom);
    }
}

static void style_plain(lv_obj_t* object) {
    lv_obj_set_style_bg_opa(object, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(object, 0, 0);
    lv_obj_set_style_pad_all(object, 0, 0);
    lv_obj_set_style_radius(object, 0, 0);
    pxsys_lvgl_remove_flags(object,
                       LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
}

static void page_background_draw(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    lv_obj_t* section = ui->page_opaque_section;
    if (section == NULL || !ui->content_active ||
        lv_obj_is_hidden(section) || lv_obj_is_hidden(ui->content) ||
        lv_obj_get_style_transform_scale_x(ui->content, LV_PART_MAIN) != LV_SCALE_NONE ||
        lv_obj_get_style_transform_scale_y(ui->content, LV_PART_MAIN) != LV_SCALE_NONE)
        return;

    lv_layer_t* layer = lv_event_get_layer(event);
    lv_area_t opaque, viewport, strips[4];
    lv_obj_get_coords(section, &opaque);
    lv_obj_get_coords(ui->content, &viewport);
    const int32_t radius = LV_MIN(lv_obj_get_style_radius(section, LV_PART_MAIN),
        LV_MIN(lv_area_get_width(&opaque), lv_area_get_height(&opaque)) / 2);
    /* Only the solid middle of the list covers the page, and only where the
     * scroll viewport is visible. Keep the original paint behind its corners. */
    opaque.y1 += radius;
    opaque.y2 -= radius;
    if (!lv_area_intersect(&opaque, &opaque, &viewport)) return;
    if (ui->page_frame != NULL) {
        lv_obj_get_coords(ui->page_frame, &viewport);
        if (!lv_area_intersect(&opaque, &opaque, &viewport)) return;
    }
    if (!lv_area_intersect(&opaque, &opaque, &layer->_clip_area)) return;

    const int8_t count = lv_area_diff(strips, &layer->_clip_area, &opaque);
    if (count < 0) return;
    lv_event_stop_processing(event);
    lv_draw_rect_dsc_t background;
    lv_draw_rect_dsc_init(&background);
    lv_obj_init_draw_rect_dsc(ui->root, LV_PART_MAIN, &background);
    for (int8_t i = 0; i < count; ++i)
        lv_draw_rect(layer, &background, &strips[i]);
}

static void style_scrollbar(pxsys_reference_lvgl_t* ui, lv_obj_t* object) {
    /* Position the indicator against the viewport, independently of the
     * padding used to keep text and cards away from its edges. */
    lv_obj_set_style_width(object, ui_px(ui, 2), LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(object, ui_px(ui, 2), LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_left(object, ui_px(ui, 2), LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_top(object, ui_px(ui, 4), LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_bottom(object, ui_px(ui, 4), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(object, color_token(ui, PXSYS_COLOR_BORDER),
                              LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(object, LV_RADIUS_CIRCLE, LV_PART_SCROLLBAR);
}

static pxsys_status_t open_role(pxsys_reference_lvgl_t* ui, const char* role) {
    pxsys_intent_t intent = {0};
    pxsys_instance_ref_t instance;
    intent.struct_size = sizeof(intent);
    intent.action = pxsys_string_from_cstr("system.intent.main");
    /* Bring the role to the front without clearing the tasks above it: the
     * running applications stay alive and keep their place in recents. */
    intent.flags = PXSYS_INTENT_FLAG_SINGLE_TOP;
    /* Background/foreground/window notifications belong to one transition.
     * Build only its final tree, preserving the outgoing navigation bookmark. */
    ++ui->rebuild_suspended;
    pxsys_status_t status = pxsys_task_manager_start_role(
        pxsys_standard_system_tasks(ui->system),
        pxsys_standard_system_roles(ui->system), NULL,
        pxsys_string_from_cstr(role), &intent, &instance);
    rebuild_resume(ui);
    return status;
}

static uint32_t navigation_hash(uint32_t hash, uint32_t value) {
    return (hash ^ value) * UINT32_C(16777619);
}

static uint32_t navigation_text_key(const char* text) {
    uint32_t hash = UINT32_C(2166136261);
    for (const unsigned char* p = (const unsigned char*)text; *p; ++p)
        hash = navigation_hash(hash, *p);
    return hash != 0 ? hash : 1;
}

/* Store a scalar tag in an event descriptor rather than taking over the
 * widget's user_data, which belongs to its action handler. */
static void navigation_focus_tag(lv_event_t* event) { (void)event; }

static void navigation_add_focus_key(lv_obj_t* object, uint32_t key) {
    lv_obj_add_event_cb(object, navigation_focus_tag, LV_EVENT_FOCUSED,
                        (void*)(uintptr_t)key);
}

static void navigation_tag_focus(lv_obj_t* object, const char* key) {
    lv_obj_remove_event_cb(object, navigation_focus_tag);
    navigation_add_focus_key(object, navigation_text_key(key));
}

#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
typedef struct {
    lv_obj_t base;
    uint32_t focus_key;
} settings_list_row_t;
static const lv_obj_class_t settings_list_row_class;
#endif

static uint32_t navigation_object_key(lv_obj_t* content, lv_obj_t* object) {
    uint32_t hash = UINT32_C(2166136261);
    for (; object != NULL && object != content;
         object = lv_obj_get_parent(object)) {
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
        if (lv_obj_check_type(object, &settings_list_row_class))
            return navigation_hash(hash, ((settings_list_row_t*)object)->focus_key);
#endif
        for (uint32_t i = 0; i < lv_obj_get_event_count(object); ++i) {
            lv_event_dsc_t* event = lv_obj_get_event_dsc(object, i);
            if (lv_event_dsc_get_cb(event) == navigation_focus_tag)
                return navigation_hash(hash, (uint32_t)(uintptr_t)
                    lv_event_dsc_get_user_data(event));
        }
        hash = navigation_hash(hash, (uint32_t)lv_obj_get_index(object) + 1u);
    }
    return object == content ? navigation_hash(hash, UINT32_C(0x70616765)) : 0;
}

static uint32_t navigation_view_key(pxsys_reference_lvgl_t* ui) {
    const uint32_t key = (uint32_t)ui->active_page + 1u;
    if (ui->active_page == REFERENCE_PAGE_APP_DETAIL)
        return (navigation_text_key(ui->pending_identity) & ~UINT32_C(0xff)) | key;
    if (ui->active_page == REFERENCE_PAGE_FILE_MANAGER) {
        const uint32_t path = navigation_hash(key, navigation_text_key(ui->file_path));
        return (navigation_hash(path, ui->file_edit_mode) & ~UINT32_C(0xff)) | key;
    } else if (ui->active_page == REFERENCE_PAGE_WIFI) {
        return ((uint32_t)ui->wifi_input_stage << 8) | key;
    }
    return key;
}

static bool navigation_key_owned_by(uint32_t key, reference_page_t owner) {
    if (key == 0) return false;
    const reference_page_t page = (reference_page_t)((key & UINT32_C(0xff)) - 1u);
    return page == owner || (page == REFERENCE_PAGE_APP_DETAIL &&
        (owner == REFERENCE_PAGE_SETTINGS || owner == REFERENCE_PAGE_APP_MANAGER)) || (owner == REFERENCE_PAGE_SETTINGS &&
        (page == REFERENCE_PAGE_WIFI || page == REFERENCE_PAGE_BLUETOOTH || page == REFERENCE_PAGE_APPEARANCE ||
         page == REFERENCE_PAGE_LANGUAGE || page == REFERENCE_PAGE_INPUT_METHOD || page == REFERENCE_PAGE_INPUT_METHOD_APPS));
}

static const navigation_state_t* navigation_state_find(
    pxsys_reference_lvgl_t* ui, uint32_t view_key) {
    for (size_t i = 0; i < REFERENCE_NAVIGATION_STATE_COUNT; ++i)
        if (ui->navigation_states[i].view_key == view_key)
            return &ui->navigation_states[i];
    return NULL;
}

static lv_group_t* navigation_keypad_group(pxsys_reference_lvgl_t* ui) {
    for (lv_indev_t* device = lv_indev_get_next(NULL); device != NULL;
         device = lv_indev_get_next(device)) {
        const lv_indev_type_t type = lv_indev_get_type(device);
        if ((type == LV_INDEV_TYPE_KEYPAD || type == LV_INDEV_TYPE_ENCODER) &&
            lv_indev_get_display(device) == lv_obj_get_display(ui->root) &&
            lv_indev_get_group(device) != NULL)
            return lv_indev_get_group(device);
    }
    return NULL;
}

static lv_obj_t* navigation_page_root(const pxsys_reference_lvgl_t* ui) {
    return ui->page_frame != NULL ? ui->page_frame : ui->content;
}

static void navigation_state_capture(pxsys_reference_lvgl_t* ui) {
    if (ui->content == NULL || ui->rendered_view_key == 0) return;
    if (ui->rendered_view_key == (uint32_t)REFERENCE_PAGE_HOME + 1u) return;
    size_t index;
    for (index = 0; index + 1u < REFERENCE_NAVIGATION_STATE_COUNT; ++index)
        if (ui->navigation_states[index].view_key == ui->rendered_view_key) break;
    navigation_state_t state = ui->navigation_states[index];
    if (state.view_key != ui->rendered_view_key)
        state = (navigation_state_t){.view_key = ui->rendered_view_key};
    state.scroll_y = lv_obj_get_scroll_y(ui->content);
    lv_group_t* group = navigation_keypad_group(ui);
    lv_obj_t* focused = group != NULL ? lv_group_get_focused(group) : NULL;
    /* Modal focus must not replace the page's own bookmark. */
    if (focused != NULL) {
        lv_obj_t* page = navigation_page_root(ui);
        for (lv_obj_t* parent = focused; parent != NULL;
             parent = lv_obj_get_parent(parent)) {
            if (parent == page) {
                state.focus_key = navigation_object_key(page, focused);
                break;
            }
        }
    }
    memmove(&ui->navigation_states[1], &ui->navigation_states[0],
            index * sizeof(state));
    ui->navigation_states[0] = state;
}

static lv_obj_t* navigation_find_focus(lv_obj_t* content, lv_obj_t* object,
                                       uint32_t key) {
    if (lv_obj_is_hidden(object) || lv_obj_has_state(object, LV_STATE_DISABLED))
        return NULL;
    if (lv_obj_is_clickable(object) &&
        navigation_object_key(content, object) == key) return object;
    for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i) {
        lv_obj_t* found = navigation_find_focus(
            content, lv_obj_get_child(object, i), key);
        if (found != NULL) return found;
    }
    return NULL;
}

static void navigation_state_restore(pxsys_reference_lvgl_t* ui) {
    const bool home = ui->active_page == REFERENCE_PAGE_HOME;
    const navigation_state_t home_state = {
        .view_key = (uint32_t)REFERENCE_PAGE_HOME + 1u,
        .focus_key = ui->launcher_focus_key};
    /* Home is a persistent bookmark, not one of the evictable folder/page
     * entries. A long visit to Files must not reset the launcher selection. */
    const navigation_state_t* state = home
        ? &home_state : navigation_state_find(ui, ui->rendered_view_key);
    if (state == NULL) return;
    const bool restore_focus =
        (state->focus_key != 0 || home) &&
        !ui->locked && ui->power_menu == NULL && !ui->notification_shade_open &&
        !task_switcher_is_open(ui);
    lv_group_t* group = restore_focus ? navigation_keypad_group(ui) : NULL;
    /* A fresh page at its saved offset can wait for the normal render's layout. */
    if (!home && group == NULL && lv_obj_get_scroll_y(ui->content) == state->scroll_y) return;
    lv_obj_update_layout(ui->content);
    if (group != NULL) {
        lv_obj_t* page = navigation_page_root(ui);
        lv_obj_t* target = state->focus_key != 0
            ? navigation_find_focus(page, page, state->focus_key) : NULL;
        if (target == NULL && home && ui->launcher_count != 0) {
            size_t index = (size_t)ui->launcher_page *
                PXSYS_REFERENCE_UI_LAUNCHER_COLUMNS * PXSYS_REFERENCE_UI_LAUNCHER_ROWS;
            if (index >= ui->launcher_count) index = ui->launcher_count - 1u;
            target = lv_obj_get_child(ui->content, (int32_t)index);
        }
        if (target != NULL) {
            /* The product adapter will recollect the rest of the group. Giving
             * it the resolved live target preserves focus across that refresh. */
            const bool scroll_on_focus = lv_obj_is_scroll_on_focus(target);
            lv_obj_set_scroll_on_focus(target, false);
            lv_group_add_obj(group, target);
            lv_group_focus_obj(target);
            lv_obj_set_scroll_on_focus(target, scroll_on_focus);
        }
    }
    /* Focus can scroll automatically. Apply the saved viewport last; LVGL
     * clamps it when content has shrunk or display geometry has changed. */
    lv_obj_scroll_to_y(ui->content, state->scroll_y, LV_ANIM_OFF);
}

#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
static void settings_title_enter(pxsys_reference_lvgl_t* ui,
                                 reference_page_t previous_page) {
    if (!ui->animations_enabled || ui->title == NULL || ui->locked ||
        previous_page == REFERENCE_PAGE_HOME || previous_page == ui->active_page)
        return;

    const bool returning = ui->active_page == REFERENCE_PAGE_SETTINGS || previous_page == REFERENCE_PAGE_APP_DETAIL ||
        (previous_page == REFERENCE_PAGE_INPUT_METHOD_APPS &&
         ui->active_page == REFERENCE_PAGE_INPUT_METHOD);
    const bool rtl = lv_obj_get_style_base_dir(ui->title, LV_PART_MAIN) == LV_BASE_DIR_RTL;
    const int32_t distance = ui_px(ui, 12);

    (void)pxa_lvgl_label_slide_in(&ui->settings_title_motion, ui->title,
        returning != rtl ? -distance : distance, 150, lv_anim_path_ease_out);
}
#endif

static void back_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    if (!ui_valid(ui)) return;
    if (pxsys_reference_lvgl_dismiss_overlay(ui)) return;
    navigation_back(ui);
}

static void navigation_back_indicator_reset(pxsys_reference_lvgl_t* ui) {
    if (ui->navigation_back_indicator == NULL) return;
    lv_obj_delete(ui->navigation_back_indicator);
    ui->navigation_back_indicator = NULL;
    update_system_overlay(ui);
}

#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
static void navigation_back_retract_frame(void* context, const int32_t* values, size_t count) {
    (void)count;
    pxsys_reference_lvgl_t* ui = context;
    if (pxa_lvgl_back_indicator_move(ui->navigation_back_indicator, values[0], false))
        update_system_overlay(ui);
}

static void navigation_back_retract_done(void* context) {
    navigation_back_indicator_reset(context);
}
#endif

static void navigation_back_indicator_retract(pxsys_reference_lvgl_t* ui) {
    if (ui->navigation_back_indicator == NULL) return;
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    if (ui->animations_enabled) {
        const pxa_lvgl_motion_track_t width = {ui->navigation_back_distance, 0};
        const pxa_lvgl_motion_spec_t motion = {
            .tracks = &width, .count = 1, .duration_ms = 150,
            .easing = pxa_lvgl_motion_path_critical_damped,
            .frame = navigation_back_retract_frame, .completed = navigation_back_retract_done,
            .context = ui,
        };
        if (pxa_lvgl_motion_start(&ui->navigation_back_motion, ui->navigation_back_indicator, &motion))
            return;
    }
#endif
    navigation_back_indicator_reset(ui);
}

static int navigation_back_indicator_update(pxsys_reference_lvgl_t* ui,
                                            int32_t press_x,
                                            int32_t x, int32_t start_y) {
    const int32_t distance = x - press_x;
    if (distance <= 0) {
        navigation_back_indicator_reset(ui);
        return 0;
    }
    const bool ready = distance >= NAVIGATION_GESTURE_COMMIT_DISTANCE;
    if (ui->navigation_back_indicator == NULL) {
        const int32_t height = (int32_t)ui->display.height;
        const int32_t circle_radius = LV_MIN(height, (int32_t)ui->display.width) / 2;
        const bool round = ui->display.shape == PXSYS_DISPLAY_SHAPE_CIRCLE;
        ui->navigation_back_indicator = pxa_lvgl_back_indicator_create(
            ui->root, start_y, height, ui_px(ui, 52),
            round ? circle_radius : ui->display.corner_radii.top_left,
            round ? circle_radius : ui->display.corner_radii.bottom_left);
    }
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    ui->navigation_back_distance = distance;
#endif
    if (pxa_lvgl_back_indicator_move(ui->navigation_back_indicator, distance, ready))
        update_system_overlay(ui);
    return ready;
}

static bool close_open_dropdown(lv_obj_t* parent) {
    if (parent == NULL) return false;
    if (lv_obj_has_class(parent, &lv_dropdown_class) && lv_dropdown_is_open(parent)) {
        lv_dropdown_close(parent);
        return true;
    }
    for (uint32_t index = 0; index < lv_obj_get_child_count(parent); ++index)
        if (close_open_dropdown(lv_obj_get_child(parent, index))) return true;
    return false;
}

static reference_page_t app_detail_parent(const pxsys_reference_lvgl_t* ui) {
    return ui->content_owner == REFERENCE_PAGE_SETTINGS
        ? REFERENCE_PAGE_INPUT_METHOD_APPS : REFERENCE_PAGE_APP_MANAGER;
}

static bool content_back(pxsys_reference_lvgl_t* ui) {
    if (!ui->content_active) return false;
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    if (ui->confirm_dialog != NULL || ui->app_dialog != NULL) {
        page_dismiss_dialog(ui);
        return true;
    }
    if (ui->active_page == REFERENCE_PAGE_APP_DETAIL) {
        ui->active_page = app_detail_parent(ui);
        rebuild_page(ui);
        return true;
    }
    if (ui->active_page == REFERENCE_PAGE_FILE_MANAGER) {
        if (ui->file_edit_mode != 0) {
            ui->file_edit_mode = 0;
            ui->file_edit_draft[0] = '\0';
            rebuild_page(ui);
            return true;
        }
        if (ui->file_path[0] != '\0') {
            char* slash = strrchr(ui->file_path, '/');
            if (slash != NULL) *slash = '\0';
            else ui->file_path[0] = '\0';
            ui->file_entries_loaded = 0;
            rebuild_page(ui);
            return true;
        }
    }
#endif
    if (ui->active_page == REFERENCE_PAGE_WIFI) {
        if (ui->wifi_input_stage != 0) {
            ui->wifi_input_stage = 0;
            ui->wifi_input_draft[0] = '\0';
        } else {
            ui->active_page = REFERENCE_PAGE_SETTINGS;
        }
        rebuild_page(ui);
        return true;
    }
    if (ui->active_page == REFERENCE_PAGE_BLUETOOTH) {
#if REFERENCE_BT_SETTINGS
        if (!bluetooth_cancel_edit(ui))
#endif
        ui->active_page = REFERENCE_PAGE_SETTINGS;
        rebuild(ui);
        return true;
    }
    if (ui->active_page == REFERENCE_PAGE_INPUT_METHOD) {
        if (close_open_dropdown(ui->content)) return true;
        ui->active_page=REFERENCE_PAGE_SETTINGS;
        rebuild_page(ui); return true;
    }
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    if (ui->active_page == REFERENCE_PAGE_INPUT_METHOD_APPS) {
        if (ui->app_dialog || ui->confirm_dialog) page_close_dialogs(ui);
        else ui->active_page=REFERENCE_PAGE_INPUT_METHOD;
        rebuild_page(ui); return true;
    }
#endif
    if (ui->active_page == REFERENCE_PAGE_APPEARANCE || ui->active_page == REFERENCE_PAGE_LANGUAGE) {
        ui->active_page = REFERENCE_PAGE_SETTINGS;
        rebuild_page(ui);
        return true;
    }
    return false;
}

static void navigation_back(pxsys_reference_lvgl_t* ui) {
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    if (ui->chooser_epoch) { page_close_dialogs(ui); return; }
#endif
    pxsys_back_result_t result;
    if (!ui_valid(ui)) return;
    /* A committed edge swipe is an explicit Back action. Do not consume it
     * merely to reveal transient system bars in a fullscreen app. */
    if (ui->power_menu != NULL) {
        pxsys_reference_lvgl_hide_power_menu(ui);
        return;
    }
    if (ui->locked) return;
    if (ui->interrupt_launch_animation != NULL) ui->interrupt_launch_animation();
    if (task_switcher_is_open(ui)) {
        close_task_switcher(ui);
        return;
    }
    if (notification_shade_visible(ui)) {
        if (ui->notification_shade_open) close_notification_shade(ui);
        return;
    }
    if (content_back(ui)) return;
    ++ui->rebuild_suspended;
    (void)pxsys_task_manager_back(pxsys_standard_system_tasks(ui->system),
                                  &result);
    rebuild_resume(ui);
}

static void navigation_back_tap_deleted(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    ui->navigation_back_tap_target = NULL;
    ui->navigation_back_tap_armed = 0;
}
static void navigation_back_tap_clear(pxsys_reference_lvgl_t* ui) {
    lv_obj_t* target = ui->navigation_back_tap_target;
    ui->navigation_back_tap_target = NULL;
    ui->navigation_back_tap_armed = 0;
    if (target != NULL && lv_obj_is_valid(target))
        lv_obj_remove_event_cb_with_user_data(target, navigation_back_tap_deleted, ui);
}
static void navigation_back_replay_deleted(lv_event_t* event) {
    bool* alive = lv_event_get_user_data(event);
    *alive = false;
}

/* Use LVGL's normal hit-testing order while excluding only the Back catcher.
 * Capture a target at press, but replay a short tap only after release. A Back
 * swipe never sends a speculative press/click into the foreground application. */
static lv_obj_t* navigation_back_tap_target(lv_obj_t* catcher, lv_indev_t* indev,
                                          lv_point_t point) {
    lv_display_t* display = lv_indev_get_display(indev);
    lv_obj_t* layers[] = {lv_display_get_layer_sys(display),
        lv_display_get_layer_top(display), lv_display_get_screen_active(display),
        lv_display_get_layer_bottom(display)};
    lv_obj_t* target = NULL;
    pxsys_lvgl_remove_flags(catcher, LV_OBJ_FLAG_CLICKABLE);
    for (unsigned i = 0; i < sizeof(layers)/sizeof(layers[0]) && target == NULL; ++i)
        if (layers[i] != NULL) target = lv_indev_search_obj(layers[i], &point);
    pxsys_lvgl_add_flags(catcher, LV_OBJ_FLAG_CLICKABLE);
    return target;
}
static void navigation_back_tap_replay(pxsys_reference_lvgl_t* ui,
    lv_obj_t* catcher, lv_indev_t* indev, lv_point_t point) {
    lv_obj_t* target = ui->navigation_back_tap_target;
    navigation_back_tap_clear(ui);
    if (target == NULL || !lv_obj_is_valid(target) ||
        lv_obj_has_state(target, LV_STATE_DISABLED) ||
        navigation_back_tap_target(catcher, indev, point) != target) return;
    bool alive = true;
    if (lv_obj_add_event_cb(target, navigation_back_replay_deleted,
                           LV_EVENT_DELETE, &alive) == NULL) return;
    if (lv_obj_get_group(target) != NULL &&
        lv_obj_is_click_focusable(target)) lv_group_focus_obj(target);
    const lv_event_code_t events[] = {LV_EVENT_PRESSED, LV_EVENT_RELEASED,
        LV_EVENT_SHORT_CLICKED, LV_EVENT_CLICKED};
    for (unsigned i = 0; i < sizeof(events)/sizeof(events[0]); ++i) {
        if (!alive || !lv_obj_is_valid(target) || lv_obj_has_state(target, LV_STATE_DISABLED)) break;
        if (lv_obj_send_event(target, events[i], indev) == LV_RESULT_INVALID) break;
    }
    if (alive) lv_obj_remove_event_cb_with_user_data(target, navigation_back_replay_deleted, &alive);
}

static void navigation_back_gesture_event(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    lv_indev_t* indev = lv_event_get_indev(event);
    lv_point_t point;
    lv_event_code_t code;
    int32_t horizontal;
    if (!ui_valid(ui) || indev == NULL) return;
    lv_indev_get_point(indev, &point);
    code = lv_event_get_code(event);
    lv_obj_t* catcher = lv_event_get_target(event);
    if (code == LV_EVENT_PRESSED) {
        navigation_back_indicator_reset(ui);
        navigation_back_tap_clear(ui);
        ui->navigation_back_press_x = point.x;
        ui->navigation_back_press_y = point.y;
        ui->navigation_back_press_tick = lv_tick_get();
        ui->navigation_back_tap_target = navigation_back_tap_target(catcher, indev, point);
        ui->navigation_back_tap_armed = ui->navigation_back_tap_target != NULL &&
            lv_obj_add_event_cb(ui->navigation_back_tap_target,
                navigation_back_tap_deleted, LV_EVENT_DELETE, ui) != NULL;
        ui->navigation_back_cancelled = 0;
    } else if (code == LV_EVENT_PRESS_LOST ||
        abs(point.x-ui->navigation_back_press_x) > NAVIGATION_BACK_TAP_SLOP ||
        abs(point.y-ui->navigation_back_press_y) > NAVIGATION_BACK_TAP_SLOP) {
        navigation_back_tap_clear(ui);
    }

    if (ui->back_gesture != NULL) {
        pxsys_reference_back_gesture_phase_t phase;
        bool commit = false;
        switch (code) {
            case LV_EVENT_PRESSED:
                phase = PXSYS_REFERENCE_BACK_GESTURE_PRESS;
                break;
            case LV_EVENT_PRESSING:
                phase = PXSYS_REFERENCE_BACK_GESTURE_MOVE;
                break;
            case LV_EVENT_RELEASED:
                phase = PXSYS_REFERENCE_BACK_GESTURE_RELEASE;
                break;
            case LV_EVENT_PRESS_LOST:
                phase = PXSYS_REFERENCE_BACK_GESTURE_CANCEL;
                break;
            default:
                return;
        }
        if (!ui->back_gesture_override) {
            if (phase != PXSYS_REFERENCE_BACK_GESTURE_PRESS) return;
            if (ui->back_gesture(ui->back_gesture_context, phase, point.x,
                                 point.y, &commit)) {
                ui->back_gesture_override = 1;
            }
            if (ui->back_gesture_override) {navigation_back_tap_clear(ui);return;}
        } else {
            (void)ui->back_gesture(ui->back_gesture_context, phase, point.x,
                                   point.y, &commit);
            if (phase == PXSYS_REFERENCE_BACK_GESTURE_RELEASE) {
                ui->back_gesture_override = 0;
                if (commit) navigation_back(ui);
            } else if (phase == PXSYS_REFERENCE_BACK_GESTURE_CANCEL) {
                ui->back_gesture_override = 0;
            }
            return;
        }
    }
#if !PXSYS_REFERENCE_UI_BACK_GESTURE
    return;
#endif
    if (code == LV_EVENT_PRESSED) {
        ui->navigation_back_press_x = point.x;
        ui->navigation_back_ready = 0;
        return;
    }
    if ((code == LV_EVENT_PRESSING || code == LV_EVENT_RELEASED) &&
        abs(point.y-ui->navigation_back_press_y) > NAVIGATION_BACK_TAP_SLOP &&
        abs(point.y-ui->navigation_back_press_y) > abs(point.x-ui->navigation_back_press_x))
        ui->navigation_back_cancelled = 1;
    if (ui->navigation_back_cancelled) {
        ui->navigation_back_ready = 0;
        navigation_back_indicator_reset(ui);
        return;
    }
    if (code == LV_EVENT_PRESSING) {
        ui->navigation_back_ready = (uint8_t)navigation_back_indicator_update(
            ui, ui->navigation_back_press_x, point.x,
            ui->navigation_back_press_y);
        return;
    }
    if (code == LV_EVENT_PRESS_LOST) {
        ui->navigation_back_ready = 0;
        navigation_back_indicator_reset(ui);
        return;
    }
    if (code != LV_EVENT_RELEASED) return;
    /* Some touch drivers retain the last valid point on release while others
     * report a final edge value. Preserve the readiness that was rendered on
     * the last move, but also accept a valid release point crossing the limit. */
    horizontal = point.x - ui->navigation_back_press_x;
    if (horizontal >= NAVIGATION_GESTURE_COMMIT_DISTANCE)
        ui->navigation_back_ready = 1;
    if (!ui->navigation_back_ready) {
        const bool tap = ui->navigation_back_tap_armed &&
            lv_tick_elaps(ui->navigation_back_press_tick) <= NAVIGATION_BACK_TAP_MS;
        ui->navigation_back_tap_armed = 0;
        if (tap) {
            navigation_back_indicator_reset(ui);
            navigation_back_tap_replay(ui, catcher, indev, point);
        } else {
            navigation_back_tap_clear(ui);
            navigation_back_indicator_retract(ui);
        }
        return;
    }
    navigation_back_indicator_reset(ui);
    navigation_back_tap_clear(ui);
    ui->navigation_back_ready = 0;
    navigation_back(ui);
}

/* Only inspect the small set of chrome-root children when opening the shade;
 * retain the existing Back target without another object or cached pointer. */
static void navigation_back_restack(pxsys_reference_lvgl_t* ui) {
    for (uint32_t i = 0; i < lv_obj_get_child_count(ui->root); ++i) {
        lv_obj_t* child = lv_obj_get_child(ui->root, i);
        for (uint32_t j = 0; j < lv_obj_get_event_count(child); ++j) {
            if (lv_event_dsc_get_cb(lv_obj_get_event_dsc(child, j)) ==
                navigation_back_gesture_event) {
                lv_obj_move_foreground(child);
                return;
            }
        }
    }
}

static const char* accent_name(const pxsys_theme_snapshot_t* theme) {
    for (int palette = PXSYS_THEME_PALETTE_TEAL;
         palette < PXSYS_THEME_PALETTE_COUNT; ++palette) {
        const char* name = pxsys_theme_palette_name((pxsys_theme_palette_t)palette);
        if (theme->theme_id_size == strlen(name) &&
            memcmp(theme->theme_id, name, theme->theme_id_size) == 0)
            return name;
    }
    return pxsys_theme_palette_name(PXSYS_THEME_PALETTE_BLUE);
}

static void theme_apply_accent(pxsys_theme_snapshot_t* theme, const char* name) {
    pxsys_theme_palette_t palette = PXSYS_THEME_PALETTE_BLUE;
    for (int index = PXSYS_THEME_PALETTE_TEAL;
         index < PXSYS_THEME_PALETTE_COUNT; ++index) {
        if (strcmp(name, pxsys_theme_palette_name((pxsys_theme_palette_t)index)) == 0) {
            palette = (pxsys_theme_palette_t)index;
            break;
        }
    }
    (void)pxsys_theme_snapshot_apply_palette(theme, palette);
}

static void theme_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    if (!ui_valid(ui)) return;
    ui->active_page = REFERENCE_PAGE_APPEARANCE;
    rebuild_page(ui);
}

static void launcher_clicked(lv_event_t* event) {
    launcher_item_t* item = (launcher_item_t*)lv_event_get_user_data(event);
    if (item == NULL || !ui_valid(item->ui)) return;
    if (item->preview_row) {
        if (!item->tap_cancelled && item->tile && item->icon_marker) {
            lv_obj_t* label = lv_obj_get_child(item->tile, 1);
            if (label && lv_obj_has_class(label, &lv_label_class))
                lv_label_set_text(label, !strncmp(item->ui->locale.tag, "zh", 2)
                                  ? "正在检查…" : "Checking…");
        }
        return;
    }
    if (item->tap_cancelled || item->ui->launcher_drag_item != NULL) return;
    if (item->ui->launcher_long_pressed) {
        item->ui->launcher_long_pressed = 0;
        return;
    }
    if (item->ui->launcher_editing) {
        item->ui->launcher_editing = 0;
        rebuild(item->ui);
        return;
    }
    pxsys_reference_lvgl_t* ui = item->ui;
    pxsys_task_manager_t* tasks = pxsys_standard_system_tasks(ui->system);
    /* Resume an existing task without clearing the launcher or other apps
     * above it. Otherwise its next exit can leave no Home task to restore. */
    ++ui->rebuild_suspended;
    if (pxsys_task_manager_resume_app(tasks, &item->identity) == PXSYS_STATUS_NOT_FOUND) {
        pxsys_intent_t intent = {
            .struct_size = sizeof(intent),
            .target = &item->identity,
            .action = pxsys_string_from_cstr("system.intent.main"),
            .flags = PXSYS_INTENT_FLAG_SINGLE_TOP,
        };
        pxsys_instance_ref_t instance;
        (void)pxsys_task_manager_start(tasks, &intent, &instance);
    }
    rebuild_resume(ui);
}

static void launcher_position_tile(pxsys_reference_lvgl_t* ui, lv_obj_t* tile,
                                   uint32_t index, uint32_t width, uint32_t height) {
    const uint32_t columns = PXSYS_REFERENCE_UI_LAUNCHER_COLUMNS;
    const uint32_t rows = PXSYS_REFERENCE_UI_LAUNCHER_ROWS;
    const uint32_t per_page = columns * rows;
    const uint32_t gap = ui->launcher_gap;
    if (width == 0 || height == 0) return;
    const uint32_t tile_width = width > (columns - 1u) * gap
        ? (width - (columns - 1u) * gap) / columns : 1u;
    const uint32_t tile_height = height > (rows - 1u) * gap
        ? (height - (rows - 1u) * gap) / rows : 1u;
    const uint32_t slot = index % per_page;
    const uint32_t page = index / per_page;
    lv_obj_set_pos(tile,
        (int32_t)(page * width + (slot % columns) * (tile_width + gap)),
        (int32_t)((slot / columns) * (tile_height + gap)));
    lv_obj_set_size(tile, (lv_coord_t)tile_width, (lv_coord_t)tile_height);
}

static void launcher_position_tiles(pxsys_reference_lvgl_t* ui, uint32_t width,
                                     uint32_t height) {
    if (ui->content == NULL) return;
    for (size_t index = 0; index < ui->launcher_count; ++index) {
        lv_obj_t* tile = lv_obj_get_child(ui->content, (int32_t)index);
        if (tile == NULL) break;
        launcher_position_tile(ui, tile, (uint32_t)index, width, height);
    }
}

static void launcher_save_order(pxsys_reference_lvgl_t* ui) {
    size_t position = 0;
    size_t index;
    if (ui->launcher_order == NULL) {
        ui->launcher_order = ui->allocator.allocate(ui->allocator.context,
                                                      ui->launcher_order_capacity);
        if (ui->launcher_order == NULL) return;
    }
    ui->launcher_order[0] = '\0';
    for (index = 0; index < ui->launcher_count; ++index) {
        lv_obj_t* tile = lv_obj_get_child(ui->content, (int32_t)index);
        const launcher_item_t* item = tile ? lv_obj_get_user_data(tile) : NULL;
        if (!item || item->tile != tile) continue;
        const size_t id_size = strlen(item->app_id);
        const size_t root_chars = PXSYS_PUBLISHER_ROOT_BYTES * 2u;
        if (root_chars + 1u + id_size + 2u > ui->launcher_order_capacity - position)
            break;
        static const char digits[] = "0123456789abcdef";
        for (size_t byte = 0; byte < PXSYS_PUBLISHER_ROOT_BYTES; ++byte) {
            ui->launcher_order[position++] = digits[item->identity.publisher_root[byte] >> 4];
            ui->launcher_order[position++] = digits[item->identity.publisher_root[byte] & 15u];
        }
        ui->launcher_order[position++] = ':';
        memcpy(ui->launcher_order + position, item->app_id, id_size);
        position += id_size;
        ui->launcher_order[position++] = '\n';
        ui->launcher_order[position] = '\0';
    }
    if (ui->launcher_order_save != NULL)
        ui->launcher_order_save(ui->launcher_order_context, ui->launcher_order);
}

static int launcher_identity_matches(const launcher_item_t* item,
                                     const char* identity, size_t size) {
    static const char digits[] = "0123456789abcdef";
    size_t app_id_size = strlen(item->app_id);
    size_t index;
    if (size == app_id_size && memcmp(identity, item->app_id, size) == 0)
        return 1;
    if (size != PXSYS_PUBLISHER_ROOT_BYTES * 2u + 1u + app_id_size ||
        identity[PXSYS_PUBLISHER_ROOT_BYTES * 2u] != ':' ||
        memcmp(identity + PXSYS_PUBLISHER_ROOT_BYTES * 2u + 1u,
               item->app_id, app_id_size) != 0)
        return 0;
    for (index = 0; index < PXSYS_PUBLISHER_ROOT_BYTES; ++index) {
        if (identity[index * 2u] !=
                digits[item->identity.publisher_root[index] >> 4] ||
            identity[index * 2u + 1u] !=
                digits[item->identity.publisher_root[index] & 15u])
            return 0;
    }
    return 1;
}

static void launcher_remove_clicked(lv_event_t* event) {
    launcher_item_t* item = lv_event_get_user_data(event);
    pxsys_reference_lvgl_t* ui;
    static const char digits[] = "0123456789abcdef";
    size_t index;
    if (item == NULL || !ui_valid(item->ui) || !item->uninstallable) return;
    if (item->tap_cancelled) return;
    ui = item->ui;
    for (index = 0; index < PXSYS_PUBLISHER_ROOT_BYTES; ++index) {
        ui->pending_identity[index * 2u] = digits[item->identity.publisher_root[index] >> 4];
        ui->pending_identity[index * 2u + 1u] =
            digits[item->identity.publisher_root[index] & 15u];
    }
    ui->pending_identity[PXSYS_PUBLISHER_ROOT_BYTES * 2u] = ':';
    snprintf(ui->pending_identity + PXSYS_PUBLISHER_ROOT_BYTES * 2u + 1u,
             sizeof(ui->pending_identity) - PXSYS_PUBLISHER_ROOT_BYTES * 2u - 1u,
             "%s", item->app_id);
    ui->pending_kind = 0;
    ui->pending_action = PXSYS_REFERENCE_APP_ACTION_UNINSTALL;
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    show_page_confirm(ui, translated(ui, "settings.apps.confirm.uninstall",
                                     "Uninstall this app?"));
#else
    /* The product owns app management and its trusted confirmation UI. */
    (void)open_role(ui, PXSYS_ROLE_APP_MANAGER);
#endif
}

static void launcher_fill_icon(pxsys_reference_lvgl_t* ui, lv_obj_t* marker,
                               const launcher_item_t* item, int32_t size);

static void launcher_edge_tick(lv_timer_t* timer) {
    pxsys_reference_lvgl_t* ui = lv_timer_get_user_data(timer);
    if (ui->launcher_drag_item == NULL || ui->launcher_count == 0) {
        lv_timer_pause(timer);
        return;
    }
    const size_t per_page = PXSYS_REFERENCE_UI_LAUNCHER_COLUMNS * PXSYS_REFERENCE_UI_LAUNCHER_ROWS;
    const int32_t page = (int32_t)ui->launcher_page + ui->launcher_drag_edge;
    const int32_t last = (int32_t)((ui->launcher_count - 1u) / per_page);
    if (page < 0 || page > last) {
        lv_timer_pause(timer);
        return;
    }
    ui->launcher_page = (uint16_t)page;
    launcher_update_window(ui);
    lv_obj_scroll_to_x(ui->content, page * lv_obj_get_width(ui->content), LV_ANIM_OFF);
}

static void launcher_drag_move(pxsys_reference_lvgl_t* ui, lv_point_t point) {
    lv_area_t root, viewport;
    lv_obj_get_coords(ui->root, &root);
    lv_obj_get_coords(ui->content, &viewport);
    const int32_t size = lv_obj_get_style_width(ui->launcher_drag_icon, 0);
    const int32_t x = LV_CLAMP(0, point.x - root.x1 - size / 2,
                              LV_MAX(0, lv_area_get_width(&root) - size));
    const int32_t y = LV_CLAMP(0, point.y - root.y1 - size / 2,
                              LV_MAX(0, lv_area_get_height(&root) - size));
    if (x != lv_obj_get_style_x(ui->launcher_drag_icon, 0) ||
        y != lv_obj_get_style_y(ui->launcher_drag_icon, 0))
        lv_obj_set_pos(ui->launcher_drag_icon, x, y);
    const int32_t edge_width = ui_px(ui, 24);
    int8_t edge = 0;
    if (point.y >= viewport.y1 && point.y <= viewport.y2) {
        if (point.x < viewport.x1 + edge_width) edge = -1;
        else if (point.x > viewport.x2 - edge_width) edge = 1;
    }
    if (edge == ui->launcher_drag_edge) return;
    ui->launcher_drag_edge = edge;
    if (ui->launcher_edge_timer == NULL) return;
    if (edge == 0) lv_timer_pause(ui->launcher_edge_timer);
    else {
        lv_timer_reset(ui->launcher_edge_timer);
        lv_timer_resume(ui->launcher_edge_timer);
    }
}

static void launcher_drag_finish(pxsys_reference_lvgl_t* ui, const lv_point_t* drop) {
    launcher_item_t* item = ui->launcher_drag_item;
    if (item == NULL) return;
    const int32_t columns = PXSYS_REFERENCE_UI_LAUNCHER_COLUMNS;
    const int32_t rows = PXSYS_REFERENCE_UI_LAUNCHER_ROWS;
    const int32_t per_page = columns * rows;
    lv_area_t viewport;
    lv_obj_get_coords(ui->content, &viewport);
    const bool inside = drop != NULL && drop->x >= viewport.x1 && drop->x <= viewport.x2 &&
        drop->y >= viewport.y1 && drop->y <= viewport.y2;
    int32_t destination = (int32_t)lv_obj_get_index(item->tile);
    if (inside) {
        const int32_t column = LV_MIN(columns - 1, (drop->x - viewport.x1 + ui->launcher_gap / 2) /
            (lv_obj_get_width(item->tile) + ui->launcher_gap));
        const int32_t row = LV_MIN(rows - 1, (drop->y - viewport.y1 + ui->launcher_gap / 2) /
            (lv_obj_get_height(item->tile) + ui->launcher_gap));
        destination = LV_MIN((int32_t)ui->launcher_count - 1,
                             ui->launcher_page * per_page + row * columns + column);
    } else {
        ui->launcher_page = ui->launcher_drag_start_page;
    }
    if (ui->launcher_edge_timer != NULL) {
        lv_timer_delete(ui->launcher_edge_timer);
        ui->launcher_edge_timer = NULL;
    }
    ui->launcher_drag_edge = 0;
    lv_obj_delete(ui->launcher_drag_icon);
    ui->launcher_drag_icon = NULL;
    ui->launcher_drag_item = NULL;
    lv_obj_set_hidden(item->icon_marker, false);
    lv_obj_set_hidden(lv_obj_get_child(item->tile, 1), false);
    lv_obj_set_scrollable(ui->content, ui->launcher_count > (size_t)per_page);
    if (destination != (int32_t)lv_obj_get_index(item->tile)) {
        launcher_clear_window(ui);
        lv_obj_move_to_index(item->tile, destination);
        launcher_position_tiles(ui, (uint32_t)lv_obj_get_width(ui->content),
                                (uint32_t)lv_obj_get_height(ui->content));
        lv_obj_update_layout(ui->content);
        launcher_save_order(ui);
    }
    launcher_update_window(ui);
    /* Keep the release from launching the tile or letting a scroll snap
     * overwrite the selected destination page. */
    ui->launcher_long_pressed = 1;
    const size_t original_slot = lv_obj_get_index(item->tile);
    if (original_slot < ui->launcher_window_first || original_slot >= ui->launcher_window_end)
        launcher_release_tile(item);
    lv_obj_scroll_to_x(ui->content, ui->launcher_page * lv_obj_get_width(ui->content), LV_ANIM_OFF);
}

static void launcher_gesture(lv_event_t* event) {
    launcher_item_t* item = lv_event_get_user_data(event);
    pxsys_reference_lvgl_t* ui;
    lv_event_code_t code;
    lv_point_t point;
    lv_indev_t* indev;
    if (item == NULL || !ui_valid(item->ui)) return;
    ui = item->ui;
    code = lv_event_get_code(event);
    if (code == LV_EVENT_PRESSED) {
        if (ui->launcher_drag_item != NULL) return;
        ui->launcher_long_pressed = 0;
        item->tap_cancelled = ui->content != NULL &&
                              lv_obj_is_scrolling(ui->content);
        indev = lv_event_get_indev(event);
        if (indev != NULL) {
            lv_indev_get_point(indev, &point);
            item->drag_start_x = point.x;
            item->drag_start_y = point.y;
        }
        return;
    }
    if (code == LV_EVENT_PRESS_LOST) {
        item->tap_cancelled = 1;
        if (ui->launcher_drag_item == item && lv_event_get_current_target(event) == item->tile)
            launcher_drag_finish(ui, NULL);
        return;
    }
    if (code == LV_EVENT_PRESSING || code == LV_EVENT_RELEASED ||
        code == LV_EVENT_LONG_PRESSED) {
        indev = lv_event_get_indev(event);
        if (indev != NULL && lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER) {
            int32_t slop = pxsys_reference_display_scale_px(&ui->display, 8);
            if (slop < 6) slop = 6;
            lv_indev_get_point(indev, &point);
            /* Keep cancellation latched even when the pointer returns to its
             * origin. LVGL may still emit CLICKED at a page boundary or for
             * movement along the launcher's non-scrollable vertical axis. */
            if (LV_ABS(point.x - item->drag_start_x) >= slop ||
                LV_ABS(point.y - item->drag_start_y) >= slop)
                item->tap_cancelled = 1;
        }
    }
    /* The delete target shares tap cancellation, but never starts a tile drag
     * or changes the editing mode on a long press. */
    if (lv_event_get_current_target(event) == item->remove_button) return;
    if (ui->launcher_preview_active) return; /* wait to edit a complete catalog */
    if (code == LV_EVENT_LONG_PRESSED) {
        if (item->tap_cancelled || ui->launcher_drag_item != NULL) return;
        indev = lv_event_get_indev(event);
        if (indev == NULL || lv_indev_get_type(indev) != LV_INDEV_TYPE_POINTER) return;
        lv_indev_get_point(indev, &point);
        item->drag_start_x = point.x;
        item->drag_start_y = point.y;
        if (!ui->launcher_editing) {
            ui->launcher_editing = 1;
            if (!launcher_prepare_edit(ui)) {
                ui->launcher_editing = 0;
                return;
            }
        }
        ui->launcher_long_pressed = 1;
        ui->launcher_drag_item = item;
        ui->launcher_drag_start_page = ui->launcher_page;
        lv_obj_set_scrollable(ui->content, false);
        const int32_t size = lv_obj_get_style_width(item->icon_marker, 0);
        ui->launcher_drag_icon = lv_obj_create(ui->root);
        style_plain(ui->launcher_drag_icon);
        lv_obj_set_size(ui->launcher_drag_icon, size, size);
        launcher_fill_icon(ui, ui->launcher_drag_icon, item, size);
        lv_obj_set_hidden(item->icon_marker, true);
        lv_obj_set_hidden(lv_obj_get_child(item->tile, 1), true);
        ui->launcher_edge_timer = lv_timer_create(launcher_edge_tick, 420, ui);
        if (ui->launcher_edge_timer != NULL) lv_timer_pause(ui->launcher_edge_timer);
        launcher_drag_move(ui, point);
        return;
    }
    if (ui->launcher_drag_item != item ||
        (code != LV_EVENT_PRESSING && code != LV_EVENT_RELEASED)) return;
    indev = lv_event_get_indev(event);
    if (indev == NULL) return;
    lv_indev_get_point(indev, &point);
    if (code == LV_EVENT_PRESSING) launcher_drag_move(ui, point);
    else launcher_drag_finish(ui, &point);
}

static void launcher_background_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    if (!ui_valid(ui) || !ui->launcher_editing || ui->launcher_drag_item != NULL ||
        lv_event_get_target(event) != ui->content) return;
    ui->launcher_editing = 0;
    ui->launcher_long_pressed = 0;
    rebuild(ui);
}

static void launcher_page_selected(pxsys_reference_lvgl_t* ui) {
    const size_t slot = (size_t)ui->launcher_page * LAUNCHER_PER_PAGE;
    /* An adjacent page is already drawable. Do its eviction/prefetch after
     * the input frame. Direct focus jumps still get a complete destination. */
    if (ui->launcher_icon_timer == NULL || slot < ui->launcher_window_first ||
        slot >= ui->launcher_window_end)
        launcher_update_window(ui);
    if (ui->launcher_icon_timer != NULL) lv_timer_resume(ui->launcher_icon_timer);
}

static void launcher_scroll_event(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    if (!ui_valid(ui) || ui->content == NULL ||
        lv_event_get_current_target(event) != ui->content ||
        ui->launcher_count == 0 || ui->launcher_drag_item != NULL ||
        ui->launcher_updating) return;
    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_SCROLL) {
        if (ui->launcher_icon_timer != NULL) {
            lv_timer_reset(ui->launcher_icon_timer);
            lv_timer_resume(ui->launcher_icon_timer);
        }
        return;
    }
    if (code == LV_EVENT_SCROLL_BEGIN) {
        lv_anim_t* animation = lv_event_get_param(event);
        if (animation != NULL)
            lv_anim_set_duration(animation, ui->animations_enabled ? 130 : 0);
        else
            launcher_update_window(ui);
        return;
    }
    const int32_t width = lv_obj_get_width(ui->content);
    if (width <= 0) return;
    const size_t per_page = PXSYS_REFERENCE_UI_LAUNCHER_COLUMNS *
                            PXSYS_REFERENCE_UI_LAUNCHER_ROWS;
    const size_t last_page = (ui->launcher_count - 1u) / per_page;
    const int32_t scroll_x = lv_obj_get_scroll_x(ui->content);
    if (code == LV_EVENT_SCROLL_THROW_BEGIN) {
        const uint16_t previous_page = ui->launcher_page;
        int32_t offset = scroll_x - (int32_t)ui->launcher_page * width;
        /* Use release velocity only to choose a page. Do not run a long
         * inertial coast followed by a second snap animation. */
        lv_indev_t* indev = lv_event_get_param(event);
        int32_t prediction = lv_indev_scroll_throw_predict(indev, LV_DIR_HOR);
        prediction = LV_CLAMP(-width / 4, prediction, width / 4);
        offset -= prediction;
        if (offset > width / 5 && ui->launcher_page < last_page)
            ui->launcher_page++;
        else if (offset < -width / 5 && ui->launcher_page > 0)
            ui->launcher_page--;
        if (ui->launcher_page != previous_page) {
            ui->launcher_focus_key = 0;
            launcher_page_selected(ui);
        }
        return;
    }
    const int32_t target_x = (int32_t)ui->launcher_page * width;
    if (scroll_x != target_x)
        lv_obj_scroll_to_x(ui->content, target_x,
                           ui->animations_enabled ? LV_ANIM_ON : LV_ANIM_OFF);
}

static void launcher_focused(lv_event_t* event) {
    launcher_item_t* item = lv_event_get_user_data(event);
    if (item == NULL || !ui_valid(item->ui)) return;
    pxsys_reference_lvgl_t* ui = item->ui;
    if (ui->content == NULL || ui->launcher_drag_item != NULL || ui->launcher_updating ||
        lv_obj_get_parent(item->tile) != ui->content ||
        ui->rendered_view_key != (uint32_t)REFERENCE_PAGE_HOME + 1u) return;
    const int32_t width = lv_obj_get_width(ui->content);
    if (width <= 0) return;
    const size_t per_page = PXSYS_REFERENCE_UI_LAUNCHER_COLUMNS *
                            PXSYS_REFERENCE_UI_LAUNCHER_ROWS;
    /* Focus can cross pages without a pointer throw event. Set the snap page
     * before scrolling, otherwise SCROLL_END restores the previous page. The
     * current child slot also follows user-reordered launcher icons. */
    const uint32_t slot = ui->launcher_keep_tiles
        ? (uint32_t)lv_obj_get_index(item->tile) : item->slot;
    const uint16_t page = (uint16_t)(slot / per_page);
    ui->launcher_focus_key = navigation_object_key(ui->content, item->tile);
    const int32_t target_x = (int32_t)page * width;
    const int32_t offset = lv_obj_get_scroll_x(ui->content);
    const bool scrolling = lv_obj_is_scrolling(ui->content);
    if (ui->launcher_page == page && offset == target_x && !scrolling) return;
    ui->launcher_page = page;
    launcher_page_selected(ui);
    if (scrolling || lv_obj_get_style_base_dir(ui->content, LV_PART_MAIN) == LV_BASE_DIR_RTL) {
        lv_obj_scroll_to_x(ui->content, target_x, LV_ANIM_OFF);
    } else {
        /* The selected tile and the page extent give an in-bounds target.
         * Moving straight there avoids measuring every tile in LVGL. */
        lv_obj_scroll_by(ui->content, offset - target_x, 0, LV_ANIM_OFF);
    }
}

static void launcher_configure_paging(pxsys_reference_lvgl_t* ui) {
    lv_obj_set_scroll_dir(ui->content, LV_DIR_HOR);
    lv_obj_set_scroll_momentum(ui->content, false);
    lv_obj_set_scroll_elastic(ui->content, false);
    lv_obj_set_scrollbar_mode(ui->content, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_event_cb(ui->content, launcher_scroll_event,
                        LV_EVENT_SCROLL, ui);
    lv_obj_add_event_cb(ui->content, launcher_scroll_event,
                        LV_EVENT_SCROLL_BEGIN, ui);
    lv_obj_add_event_cb(ui->content, launcher_scroll_event,
                        LV_EVENT_SCROLL_THROW_BEGIN, ui);
    lv_obj_add_event_cb(ui->content, launcher_scroll_event,
                        LV_EVENT_SCROLL_END, ui);
}

static lv_obj_t* make_label(lv_obj_t* parent, const char* text,
                            const lv_font_t* font, lv_color_t color) {
    lv_obj_t* label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_color(label, color, 0);
    if (font != NULL) lv_obj_set_style_text_font(label, font, 0);
    return label;
}

static void center_symbol(lv_obj_t* label, uint32_t codepoint) {
    const lv_font_t* font = lv_obj_get_style_text_font(label, 0);
    lv_font_glyph_dsc_t glyph;
    if (!lv_font_get_glyph_dsc(font, &glyph, codepoint, 0)) {
        lv_obj_center(label);
        return;
    }
    /* Center the painted glyph rather than its advance and line box. */
    const int32_t width = text_width(lv_label_get_text(label), font);
    const int32_t glyph_top = (int32_t)font->line_height - font->base_line -
                              glyph.box_h - glyph.ofs_y;
    lv_obj_align(label, LV_ALIGN_CENTER,
                 (width - glyph.box_w) / 2 - glyph.ofs_x,
                 ((int32_t)font->line_height - glyph.box_h) / 2 - glyph_top);
}

static void center_settings_symbol(lv_obj_t* label, const char* symbol,
                                   int32_t size) {
    const lv_font_t* font = lv_obj_get_style_text_font(label, 0);
    lv_font_glyph_dsc_t glyph;
    const uint32_t codepoint = lv_text_encoded_next(symbol, NULL);
    const bool found = lv_font_get_glyph_dsc(font, &glyph, codepoint, 0);
    const int32_t top = found ? font->line_height - font->base_line - glyph.box_h - glyph.ofs_y : 0;
    const int32_t height = found ? glyph.box_h : font->line_height;
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_style_pad_top(label, LV_MAX(0, (size - height) / 2 - top), 0);
    if (found) {
        const int32_t left = (size - (int32_t)glyph.box_w) / 2 - glyph.ofs_x;
        lv_obj_set_style_pad_left(label, LV_MAX(0, left), 0);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_LEFT, 0);
    } else {
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    }
}

#if !(PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && \
      LV_USE_SNAPSHOT)
static lv_obj_t* make_button(pxsys_reference_lvgl_t* ui, lv_obj_t* parent,
                             const char* text, lv_event_cb_t clicked,
                             void* user_data) {
    lv_obj_t* button = pxa_lvgl_button_create(parent);
    lv_obj_set_style_radius(button, ui->theme.base_radius_px * 2u, 0);
    lv_obj_set_style_bg_color(button, color_token(ui, PXSYS_COLOR_SURFACE), 0);
    lv_obj_set_style_bg_color(button, color_token(ui, PXSYS_COLOR_BORDER),
                              LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_set_style_border_width(button, 1, 0);
    lv_obj_set_style_border_color(button, color_token(ui, PXSYS_COLOR_BORDER), 0);
    lv_obj_set_style_pad_all(button, 8, 0);
    pxsys_lvgl_remove_flags(button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t* label = make_label(button, text, ui->text_font,
                                 color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
    pxa_lvgl_dialog_center_action_label(label);
    if (clicked != NULL)
        lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, user_data);
    return button;
}
#endif

static lv_obj_t* make_navigation_action(pxsys_reference_lvgl_t* ui,
                                        lv_obj_t* parent,
                                        navigation_icon_t icon,
                                        lv_event_cb_t clicked) {
    static const lv_point_precise_t back_points[] = {
        {10, 0}, {0, 7}, {10, 14}, {10, 0}};
    lv_obj_t* button = pxa_lvgl_button_create(parent);
    lv_obj_t* glyph;
    lv_obj_set_style_bg_opa(button, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(button, bar_icon_color(ui, 1, PXSYS_COLOR_BORDER),
                              LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_40, LV_STATE_PRESSED);
    lv_obj_set_style_border_width(button, 0, 0);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_set_style_radius(button, ui->theme.base_radius_px, 0);
    lv_obj_set_style_pad_all(button, 0, 0);
    pxsys_lvgl_remove_flags(button, LV_OBJ_FLAG_SCROLLABLE);
    if (icon == NAVIGATION_ICON_BACK) {
        glyph = lv_line_create(button);
        lv_line_set_points(glyph, back_points,
                           sizeof(back_points) / sizeof(back_points[0]));
        lv_obj_set_style_line_width(glyph, 2, 0);
        lv_obj_set_style_line_rounded(glyph, true, 0);
        lv_obj_set_style_line_color(
            glyph, bar_icon_color(ui, 1, PXSYS_COLOR_TEXT_PRIMARY), 0);
    } else {
        glyph = lv_obj_create(button);
        style_plain(glyph);
        lv_obj_set_size(glyph, icon == NAVIGATION_ICON_HOME ? 15 : 14,
                        icon == NAVIGATION_ICON_HOME ? 15 : 14);
        lv_obj_set_style_bg_opa(glyph, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(glyph, 2, 0);
        lv_obj_set_style_border_color(
            glyph, bar_icon_color(ui, 1, PXSYS_COLOR_TEXT_PRIMARY), 0);
        lv_obj_set_style_radius(
            glyph, icon == NAVIGATION_ICON_HOME ? LV_RADIUS_CIRCLE : 2, 0);
    }
    lv_obj_center(glyph);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, ui);
    return button;
}

static lv_obj_t* application_root(const pxsys_reference_lvgl_t* ui) {
    lv_display_t* display = lv_obj_get_display(ui->root);
    if (ui->content_active && ui->content != NULL) return ui->content;
    return display == NULL ? NULL : lv_display_get_screen_active(display);
}

static void application_backdrop_apply(pxsys_reference_lvgl_t* ui) {
    lv_display_t* display = lv_obj_get_display(ui->root);
    lv_obj_t* app =
        display == NULL ? NULL : lv_display_get_screen_active(display);
    lv_obj_t* backdrop;
    if (app == NULL) return;
    /* LVGL draws the active screen before layer_top, so the covered
     * background fills would still run on every native scroll frame. A
     * centered product viewport can expose those backgrounds at its edges. */
    const bool native_covers_display = ui->content_active &&
        lv_obj_get_parent(ui->root) == lv_display_get_layer_top(display) &&
        ui->display.width == (uint32_t)lv_display_get_horizontal_resolution(display) &&
        ui->display.height == (uint32_t)lv_display_get_vertical_resolution(display);
    const lv_opa_t opacity = native_covers_display ? LV_OPA_TRANSP : LV_OPA_COVER;
    backdrop = lv_display_get_layer_bottom(display);
    if (backdrop != NULL) {
        lv_obj_set_style_bg_color(
            backdrop, color_token(ui, PXSYS_COLOR_BACKGROUND), 0);
        lv_obj_set_style_bg_opa(backdrop, opacity, 0);
    }
    lv_obj_set_style_bg_color(app, color_token(ui, PXSYS_COLOR_BACKGROUND), 0);
    lv_obj_set_style_bg_opa(app, opacity, 0);
}

static void application_scale_set(void* object, int32_t value) {
    lv_obj_set_style_transform_scale_x((lv_obj_t*)object, value, 0);
    lv_obj_set_style_transform_scale_y((lv_obj_t*)object, value, 0);
}

static void application_y_set(void* object, int32_t value) {
    lv_obj_t* app = (lv_obj_t*)object;
    if (lv_obj_get_parent(app) == NULL)
        lv_obj_set_y(app, value);
    else
        lv_obj_set_style_translate_y(app, value, 0);
}

static void application_x_set(void* object, int32_t value) {
    lv_obj_t* app = (lv_obj_t*)object;
    if (lv_obj_get_parent(app) == NULL)
        lv_obj_set_x(app, value);
    else
        lv_obj_set_style_translate_x(app, value, 0);
}

#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS || \
    (PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && \
     LV_USE_SNAPSHOT)
static int32_t application_x_get(const lv_obj_t* app) {
    return lv_obj_get_parent(app) == NULL
               ? lv_obj_get_style_x(app, LV_PART_MAIN)
               : lv_obj_get_style_translate_x(app, LV_PART_MAIN);
}

static int32_t application_y_get(const lv_obj_t* app) {
    return lv_obj_get_parent(app) == NULL
               ? lv_obj_get_style_y(app, LV_PART_MAIN)
               : lv_obj_get_style_translate_y(app, LV_PART_MAIN);
}
#endif

static void application_presentation_update(pxsys_reference_lvgl_t* ui) {
    const uint8_t hidden = ui->application_motion_image != NULL ||
                           task_switcher_is_open(ui);
    if (hidden == ui->application_presentation_hidden) return;
    ui->application_presentation_hidden = hidden;
    if (ui->application_presentation_changed != NULL)
        ui->application_presentation_changed(ui->application_presentation_context,
                                              hidden == 0);
}

#if LV_USE_SNAPSHOT
static void application_motion_image_deleted(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    ui->application_motion_image = NULL;
    if (ui->application_motion_snapshot != NULL) {
        lv_image_cache_drop(ui->application_motion_snapshot);
        lv_draw_buf_destroy(ui->application_motion_snapshot);
    }
    ui->application_motion_snapshot = NULL;
    application_presentation_update(ui);
}
#endif

static void application_motion_capture(pxsys_reference_lvgl_t* ui, lv_obj_t* app) {
#if LV_USE_SNAPSHOT
    lv_draw_buf_t* snapshot;
    lv_obj_t* image;
    int32_t ext;
    if (ui->capture_application == NULL || ui->application_motion_capture_attempted) return;
    ui->application_motion_capture_attempted = 1;
    snapshot = ui->capture_application(ui->application_presentation_context, app);
    if (snapshot == NULL) return;
    image = lv_image_create(app);
    if (image == NULL) { lv_draw_buf_destroy(snapshot); return; }
    ext = ((int32_t)snapshot->header.w - lv_obj_get_width(app)) / 2;
    if (ext < 0) ext = 0;
    lv_image_set_src(image, snapshot);
    lv_obj_set_pos(image, -ext, -ext);
    pxsys_lvgl_remove_flags(image, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_move_foreground(image);
    ui->application_motion_image = image;
    ui->application_motion_snapshot = snapshot;
    lv_obj_add_event_cb(image, application_motion_image_deleted, LV_EVENT_DELETE, ui);
    application_presentation_update(ui);
#else
    (void)ui;
    (void)app;
#endif
}

static void application_motion_set(pxsys_reference_lvgl_t* ui, int32_t scale,
                                   int32_t translate_x, int32_t translate_y,
                                   int32_t radius) {
    lv_obj_t* app = application_root(ui);
    if (app == NULL) return;
    if (scale != 256 || translate_x != 0 || translate_y != 0)
        application_motion_capture(ui, app);
    lv_obj_set_style_transform_pivot_x(app, lv_obj_get_width(app) / 2, 0);
    lv_obj_set_style_transform_pivot_y(app, lv_obj_get_height(app) / 2, 0);
    application_scale_set(app, scale);
    application_x_set(app, translate_x);
    application_y_set(app, translate_y);
    lv_obj_set_style_radius(app, radius, 0);
    lv_obj_set_style_clip_corner(app, radius > 0, 0);
}

static void application_scale_reset(pxsys_reference_lvgl_t* ui) {
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    pxa_lvgl_motion_detach(&ui->application_restore_motion);
#endif
    application_motion_set(ui, 256, 0, 0, 0);
    if (ui->application_motion_image != NULL)
        lv_obj_delete(ui->application_motion_image);
    ui->application_motion_capture_attempted = 0;
    application_presentation_update(ui);
}

#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
static void application_restore_frame(void* context, const int32_t* values, size_t count) {
    (void)count;
    pxsys_reference_lvgl_t* ui = context;
    lv_obj_t* app = ui->application_restore_motion.owner;
    if (lv_obj_get_style_transform_scale_x(app, LV_PART_MAIN) != values[0] ||
        lv_obj_get_style_transform_scale_y(app, LV_PART_MAIN) != values[0])
        application_scale_set(app, values[0]);
    if (application_x_get(app) != values[1]) application_x_set(app, values[1]);
    if (application_y_get(app) != values[2]) application_y_set(app, values[2]);
}

static void application_restore_completed(void* context) {
    pxsys_reference_lvgl_t* ui = context;
    if (ui_valid(ui)) application_scale_reset(ui);
}
#endif

static void return_to_home(pxsys_reference_lvgl_t* ui) {
    (void)pxsys_reference_lvgl_home(ui);
}

static void animate_application(pxsys_reference_lvgl_t* ui,
                                int32_t target_scale, int32_t target_x,
                                int32_t target_y) {
    lv_obj_t* app = application_root(ui);
    if (app == NULL) return;
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    if (ui->animations_enabled) {
        pxa_lvgl_motion_t* motion = &ui->application_restore_motion;
        const int32_t targets[] = {target_scale, target_x, target_y};
        if (motion->owner == app && pxa_lvgl_motion_is_running(motion) &&
            pxa_lvgl_motion_retarget(motion, targets, 3, 180, NULL)) return;
        const pxa_lvgl_motion_track_t tracks[] = {
            {lv_obj_get_style_transform_scale_x(app, LV_PART_MAIN), target_scale},
            {application_x_get(app), target_x},
            {application_y_get(app), target_y},
        };
        const pxa_lvgl_motion_spec_t transition = {
            .tracks = tracks, .count = 3, .duration_ms = 180,
            .frame = application_restore_frame, .completed = application_restore_completed,
            .context = ui,
        };
        if (pxa_lvgl_motion_start(motion, app, &transition)) return;
    }
#else
    (void)target_scale;
    (void)target_x;
    (void)target_y;
#endif
    application_scale_reset(ui);
}

static int app_is_system_home(
    pxsys_reference_lvgl_t* ui, const pxsys_app_descriptor_t* app) {
    const pxsys_app_descriptor_t* home = NULL;
    if (app == NULL ||
        pxsys_role_resolve(pxsys_standard_system_roles(ui->system),
                           pxsys_string_from_cstr(PXSYS_ROLE_HOME), &home) !=
            PXSYS_STATUS_OK ||
        home == NULL)
        return 0;
    return pxsys_app_identity_equal(&app->identity, &home->identity);
}

#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
static void clear_task_transition(pxsys_reference_lvgl_t* ui);

static int instance_equal(pxsys_instance_ref_t left,
                          pxsys_instance_ref_t right) {
    return left.slot == right.slot && left.generation == right.generation;
}

static bool preview_matches_app(const recent_app_t* app,
                                const pxsys_app_identity_t* identity) {
    const size_t length = identity->app_id.size;
    return length < sizeof(app->app_id) && app->app_id[length] == '\0' &&
        memcmp(app->app_id, identity->app_id.data, length) == 0 &&
        memcmp(app->publisher_root, identity->publisher_root,
               PXSYS_PUBLISHER_ROOT_BYTES) == 0;
}

static task_preview_t* find_task_preview(pxsys_reference_lvgl_t* ui,
                                        const pxsys_app_identity_t* identity) {
    for (size_t i = 0; i < PXSYS_REFERENCE_UI_TASK_PREVIEW_COUNT; ++i) {
        task_preview_t* preview = &ui->task_previews[i];
        if (preview->image != NULL && preview_matches_app(&preview->app, identity))
            return preview;
    }
    return NULL;
}

static void detach_task_preview_images(pxsys_reference_lvgl_t* ui,
                                       const task_preview_t* preview) {
    if (ui->task_switcher != NULL) {
        lv_obj_t* panel = lv_obj_get_child(ui->task_switcher, 0);
        lv_obj_t* strip = panel != NULL ? lv_obj_get_child(panel, 0) : NULL;
        for (uint32_t i = 0; strip != NULL && i < lv_obj_get_child_count(strip); ++i) {
            lv_obj_t* card = lv_obj_get_child(strip, (int32_t)i);
            lv_obj_t* area = lv_obj_get_child(card, 0);
            lv_obj_t* image = area != NULL ? lv_obj_get_child(area, 0) : NULL;
            const void* source = image != NULL ? lv_image_get_src(image) : NULL;
            if (source != NULL && (source == preview->image || source == preview->card_image)) {
                lv_image_set_src(image, NULL);
                lv_obj_set_hidden(image, true);
            }
        }
    }
}

static void release_task_card_image(task_preview_t* preview) {
    if (preview->card_image == NULL) return;
    lv_image_cache_drop(preview->card_image);
    lv_draw_buf_destroy(preview->card_image);
    preview->card_image = NULL;
}

static void release_task_preview(pxsys_reference_lvgl_t* ui, task_preview_t* preview) {
    if (preview->image == NULL) return;
    if (ui->task_transition_preview == preview) clear_task_transition(ui);
    detach_task_preview_images(ui, preview);
    release_task_card_image(preview);
    lv_image_cache_drop(preview->image);
    lv_draw_buf_destroy(preview->image);
    *preview = (task_preview_t){0};
}

static void prune_task_previews(pxsys_reference_lvgl_t* ui) {
    pxsys_app_registry_t* apps = pxsys_standard_system_apps(ui->system);
    for (size_t i = 0; i < PXSYS_REFERENCE_UI_TASK_PREVIEW_COUNT; ++i) {
        task_preview_t* preview = &ui->task_previews[i];
        if (preview->image == NULL) continue;
        pxsys_app_identity_t identity = {
            .app_id = pxsys_string_from_cstr(preview->app.app_id)};
        memcpy(identity.publisher_root, preview->app.publisher_root,
               sizeof(identity.publisher_root));
        const pxsys_app_descriptor_t* app = pxsys_app_registry_find(apps, &identity);
        if (app == NULL || !(app->flags & PXSYS_APP_FLAG_ENABLED))
            release_task_preview(ui, preview);
    }
}

static int preview_memory_available(pxsys_reference_lvgl_t* ui) {
    uint64_t available = 0;
    uint64_t total = 0;
    const uint64_t needed = (uint64_t)ui->display.width *
                            ui->display.height * 6u + 262144u;
    return ui->memory_info == NULL ||
           !ui->memory_info(ui->memory_info_context, &available, &total) ||
           available >= needed;
}

static lv_draw_buf_t* capture_transformed_application(
    pxsys_reference_lvgl_t* ui, pxsys_rect_t* capture_bounds) {
    lv_obj_t* app = application_root(ui);
    lv_area_t transformed;
    lv_area_t display_area;
    lv_area_t clipped;
    lv_area_t untransformed = {0};
    lv_draw_buf_t* source = ui->application_motion_snapshot;
    const bool borrowed = source != NULL;
    lv_draw_buf_t* result;
    int32_t scale;
    int32_t translate_x;
    int32_t translate_y;
    int32_t radius;
    int32_t source_width;
    int32_t source_height;
    int32_t ext;
    int32_t transformed_width;
    int32_t transformed_height;
    int32_t result_width;
    int32_t result_height;
    int32_t x;
    int32_t y;
    if (app == NULL || capture_bounds == NULL) return NULL;

    lv_obj_update_layout(app);
    lv_obj_get_coords(app, &transformed);
    lv_obj_get_transformed_area(app, &transformed,
                                LV_OBJ_POINT_TRANSFORM_FLAG_NONE);
    display_area.x1 = 0;
    display_area.y1 = 0;
    display_area.x2 = (int32_t)ui->display.width - 1;
    display_area.y2 = (int32_t)ui->display.height - 1;
    clipped = transformed;
    if (clipped.x1 < display_area.x1) clipped.x1 = display_area.x1;
    if (clipped.y1 < display_area.y1) clipped.y1 = display_area.y1;
    if (clipped.x2 > display_area.x2) clipped.x2 = display_area.x2;
    if (clipped.y2 > display_area.y2) clipped.y2 = display_area.y2;
    if (clipped.x1 > clipped.x2 || clipped.y1 > clipped.y2) return NULL;

    scale = lv_obj_get_style_transform_scale_x(app, LV_PART_MAIN);
    translate_x = application_x_get(app);
    translate_y = application_y_get(app);
    radius = lv_obj_get_style_radius(app, LV_PART_MAIN);
    source_width = lv_obj_get_width(app);
    source_height = lv_obj_get_height(app);

    if (source_width <= 0 || source_height <= 0) return NULL;
    capture_bounds->x = clipped.x1;
    capture_bounds->y = clipped.y1;
    capture_bounds->width = (uint32_t)lv_area_get_width(&clipped);
    capture_bounds->height = (uint32_t)lv_area_get_height(&clipped);
    const uint32_t sample = (LV_MAX(capture_bounds->width, capture_bounds->height) +
        REFERENCE_PREVIEW_MAX_EDGE - 1) / REFERENCE_PREVIEW_MAX_EDGE;
    if (!borrowed && scale == LV_SCALE_NONE && translate_x == 0 && translate_y == 0 &&
        ui->capture_task_preview != NULL) {
        result = ui->capture_task_preview(ui->application_presentation_context,
                                          capture_bounds, sample);
        if (result != NULL) return result;
    }
    /* A Surface app may already have a clean frame from the drag. Reuse it
     * for the card instead of rendering the whole app off-screen again. */
    if (!borrowed) {
        /* An empty Guest scene has no useful pixels yet. Preserve the last
         * valid thumbnail and let the bounded startup retry catch first paint. */
        if (lv_obj_get_child_count(app) == 0 || !preview_memory_available(ui))
            return NULL;
        const bool transformed_app = scale != LV_SCALE_NONE ||
            translate_x != 0 || translate_y != 0 || radius != 0;
        if (transformed_app) application_motion_set(ui, LV_SCALE_NONE, 0, 0, 0);
        lv_obj_get_coords(app, &untransformed);
        source = lv_snapshot_take(app, LV_COLOR_FORMAT_RGB565);
        if (transformed_app) application_motion_set(ui, scale, translate_x, translate_y, radius);
    }
    if (source == NULL) return NULL;
    ext = ((int32_t)source->header.w - source_width) / 2;
    if (ext < 0) ext = 0;
    if (!borrowed && ui->preview_overlay != NULL)
        ui->preview_overlay(ui->preview_overlay_context, source,
                            untransformed.x1, untransformed.y1,
                            (uint32_t)source_width, (uint32_t)source_height,
                            (uint32_t)ext, ui->display.width,
                            ui->display.height);

    transformed_width = lv_area_get_width(&transformed);
    transformed_height = lv_area_get_height(&transformed);
    result_width = lv_area_get_width(&clipped);
    result_height = lv_area_get_height(&clipped);
    if (sample == 1 && !borrowed && ext == 0 && source->header.w == (uint32_t)result_width &&
        source->header.h == (uint32_t)result_height && scale == LV_SCALE_NONE)
        return source;
    result_width = (result_width + sample - 1) / sample;
    result_height = (result_height + sample - 1) / sample;
    result = lv_draw_buf_create((uint32_t)result_width,
                                (uint32_t)result_height,
                                LV_COLOR_FORMAT_RGB565, LV_STRIDE_AUTO);
    if (result == NULL) {
        if (!borrowed) lv_draw_buf_destroy(source);
        return NULL;
    }

    const int64_t first_x = (int64_t)(clipped.x1 - transformed.x1) * source_width;
    const int32_t start_x = ext + (int32_t)(first_x / transformed_width);
    const int32_t start_remainder = (int32_t)(first_x % transformed_width);
    const int64_t source_step = (int64_t)source_width * sample;
    const int32_t pixel_step = (int32_t)(source_step / transformed_width);
    const int32_t remainder_step = (int32_t)(source_step % transformed_width);
    for (y = 0; y < result_height; ++y) {
        int32_t source_y = ext +
            (int32_t)(((int64_t)(clipped.y1 + y * sample - transformed.y1) *
                       source_height) / transformed_height);
        uint16_t* destination_row =
            (uint16_t*)lv_draw_buf_goto_xy(result, 0, (uint32_t)y);
        const uint16_t* source_row;
        if (source_y < ext) source_y = ext;
        if (source_y >= ext + source_height)
            source_y = ext + source_height - 1;
        source_row = (const uint16_t*)lv_draw_buf_goto_xy(
            source, 0, (uint32_t)source_y);
        if (sample == 1 && transformed_width == source_width) {
            memcpy(destination_row, source_row + start_x,
                   (size_t)result_width * sizeof(*destination_row));
            continue;
        }
        int32_t source_x = start_x;
        int32_t remainder = start_remainder;
        for (x = 0; x < result_width; ++x) {
            destination_row[x] = source_row[LV_CLAMP(ext, source_x, ext + source_width - 1)];
            source_x += pixel_step;
            remainder += remainder_step;
            if (remainder >= transformed_width) {
                remainder -= transformed_width;
                ++source_x;
            }
        }
    }
    if (!borrowed) lv_draw_buf_destroy(source);
    return result;
}
#endif

static void record_recent_history(pxsys_reference_lvgl_t* ui,
                                  const pxsys_app_identity_t* app) {
    const pxsys_string_t id = app->app_id;
    size_t index;
    size_t match;
    if (id.size == 0 || id.size >= sizeof(ui->recent_history[0].app_id))
        return;
    if (ui->recent_history == NULL) {
        ui->recent_history = ui->allocator.allocate(
            ui->allocator.context, REFERENCE_RECENT_HISTORY * sizeof(*ui->recent_history));
        if (ui->recent_history == NULL) return;
    }
    match = ui->recent_history_count;
    for (index = 0; index < ui->recent_history_count; ++index) {
        if (memcmp(ui->recent_history[index].publisher_root,
                   app->publisher_root,
                   PXSYS_PUBLISHER_ROOT_BYTES) == 0 &&
            strncmp(ui->recent_history[index].app_id, id.data, id.size) == 0 &&
            ui->recent_history[index].app_id[id.size] == '\0') {
            match = index;
            break;
        }
    }
    if (match == 0 && ui->recent_history_count != 0) return;
    if (match == ui->recent_history_count) {
        if (ui->recent_history_count < REFERENCE_RECENT_HISTORY) {
            ui->recent_history_count++;
        } else {
            match = REFERENCE_RECENT_HISTORY - 1u; /* reuse the oldest slot */
        }
    }
    if (match != 0)
        memmove(&ui->recent_history[1], &ui->recent_history[0],
                match * sizeof(ui->recent_history[0]));
    memcpy(ui->recent_history[0].publisher_root, app->publisher_root,
           PXSYS_PUBLISHER_ROOT_BYTES);
    memcpy(ui->recent_history[0].app_id, id.data, id.size);
    ui->recent_history[0].app_id[id.size] = '\0';
}

static void capture_current_task(pxsys_reference_lvgl_t* ui,
                                 int transition_pending) {
    pxsys_task_manager_t* tasks;
    pxsys_instance_ref_t current;
    pxsys_instance_snapshot_t snapshot = {0};
    if (!ui_valid(ui) || (ui->content_active && ui->active_page == REFERENCE_PAGE_HOME)) return;
    tasks = pxsys_standard_system_tasks(ui->system);
    snapshot.struct_size = sizeof(snapshot);
    if (pxsys_task_manager_task(tasks, 0, &current, &snapshot) !=
            PXSYS_STATUS_OK ||
        snapshot.lifecycle.state != PXSYS_APP_FOREGROUND ||
        snapshot.app == NULL || app_is_system_home(ui, snapshot.app))
        return;
    record_recent_history(ui, &snapshot.app->identity);
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && \
    LV_USE_SNAPSHOT
    {
        const pxsys_app_identity_t* identity = &snapshot.app->identity;
        if (identity->app_id.size == 0 ||
            identity->app_id.size >= sizeof(ui->task_previews[0].app.app_id))
            return;
        task_preview_t* preview = find_task_preview(ui, identity);
        lv_draw_buf_t* image;
        pxsys_rect_t capture_bounds = {0};
        size_t index;
        for (index = 0; index < PXSYS_REFERENCE_UI_TASK_PREVIEW_COUNT;
             ++index)
            ui->task_previews[index].transition_pending = 0;
        if (preview == NULL) {
            for (index = 0; index < PXSYS_REFERENCE_UI_TASK_PREVIEW_COUNT;
                 ++index) {
                if (ui->task_previews[index].image == NULL) {
                    preview = &ui->task_previews[index];
                    break;
                }
                if (preview == NULL || ui->task_previews[index].last_used <
                                           preview->last_used)
                    preview = &ui->task_previews[index];
            }
        }
        if (preview == NULL) return;
        image = capture_transformed_application(ui, &capture_bounds);
        if (image == NULL) return;
        release_task_preview(ui, preview);
        preview->image = image;
        preview->capture_bounds = capture_bounds;
        preview->instance = current;
        memcpy(preview->app.publisher_root, identity->publisher_root,
               sizeof(preview->app.publisher_root));
        memcpy(preview->app.app_id, identity->app_id.data, identity->app_id.size);
        preview->app.app_id[identity->app_id.size] = '\0';
        preview->last_used = ++ui->preview_clock;
        preview->transition_pending = transition_pending != 0;
    }
#else
    (void)transition_pending;
#endif
}

#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
static void stop_task_preview_timer(pxsys_reference_lvgl_t* ui) {
    if (ui->task_preview_timer == NULL) return;
    lv_timer_delete(ui->task_preview_timer);
    ui->task_preview_timer = NULL;
}

static void prepare_task_preview(lv_timer_t* timer) {
    pxsys_reference_lvgl_t* ui = lv_timer_get_user_data(timer);
    pxsys_instance_snapshot_t snapshot = {.struct_size = sizeof(snapshot)};
    pxsys_instance_ref_t current;
    if (ui->locked ||
        pxsys_task_manager_task(pxsys_standard_system_tasks(ui->system), 0,
            &current, &snapshot) != PXSYS_STATUS_OK ||
        !instance_equal(current, ui->task_preview_target) ||
        snapshot.lifecycle.state != PXSYS_APP_FOREGROUND || snapshot.app == NULL) {
        stop_task_preview_timer(ui);
        return;
    }
    if (task_switcher_is_open(ui)) {
        lv_obj_t* panel = lv_obj_get_child(ui->task_switcher, 0);
        lv_obj_t* strip = lv_obj_get_child(panel, 0);
        if (strip != NULL && lv_obj_is_scrolling(strip)) return;
    }
    capture_current_task(ui, 0);
    task_preview_t* preview = find_task_preview(ui, &snapshot.app->identity);
    if (preview != NULL && instance_equal(preview->instance, current)) {
        stop_task_preview_timer(ui);
        if (task_switcher_is_open(ui)) schedule_task_switcher_refresh(ui);
    } else if (--ui->task_preview_attempts == 0) {
        stop_task_preview_timer(ui);
    }
}

static void queue_task_preview(pxsys_reference_lvgl_t* ui,
                               pxsys_instance_ref_t instance) {
    stop_task_preview_timer(ui);
    ui->task_preview_target = instance;
    ui->task_preview_attempts = 6;
    ui->task_preview_timer = lv_timer_create(prepare_task_preview, 200, ui);
}

static void clear_task_transition(pxsys_reference_lvgl_t* ui) {
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    pxa_lvgl_motion_detach(&ui->task_transition_motion);
#endif
    if (ui->task_transition_preview != NULL)
        ui->task_transition_preview->transition_pending = 0;
    lv_obj_t* image = ui->task_transition_image;
    if (ui->task_transition_target != NULL)
        lv_obj_set_hidden(ui->task_transition_target, false);
    ui->task_transition_image = NULL;
    ui->task_transition_target = NULL;
    ui->task_transition_preview = NULL;
    if (image != NULL) lv_obj_delete(image);
}

#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
static void task_transition_frame(void* context, const int32_t* values, size_t count) {
    (void)count;
    pxsys_reference_lvgl_t* ui = context;
    lv_obj_t* image = ui->task_transition_motion.owner;
    lv_obj_set_pos(image, values[0], values[1]);
    if (lv_image_get_scale(image) != values[2]) lv_image_set_scale(image, values[2]);
}

static void task_transition_completed(void* context) {
    pxsys_reference_lvgl_t* ui = context;
    if (!ui_valid(ui)) return;
    clear_task_transition(ui);
}
#endif

static int start_task_transition(pxsys_reference_lvgl_t* ui) {
    lv_obj_t* target = ui->task_transition_target;
    task_preview_t* preview = ui->task_transition_preview;
    lv_area_t target_area;
    lv_obj_t* image;
    int32_t target_scale;
    if (target == NULL || preview == NULL || preview->image == NULL) {
        clear_task_transition(ui);
        return 0;
    }
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    if (ui->animations_enabled) {
        lv_obj_update_layout(ui->task_switcher);
        lv_obj_get_coords(target, &target_area);
        lv_obj_get_transformed_area(target, &target_area,
                                    LV_OBJ_POINT_TRANSFORM_FLAG_NONE);
        target_scale = lv_area_get_width(&target_area) * LV_SCALE_NONE /
                       (int32_t)preview->image->header.w;
        image = lv_image_create(ui->task_switcher);
        if (image == NULL) {
            clear_task_transition(ui);
            return 0;
        }
        lv_image_set_src(image, preview->image);
        lv_image_set_pivot(image, 0, 0);
        lv_obj_move_foreground(image);
        ui->task_transition_image = image;

        const int32_t start_scale = preview->capture_bounds.width * 256u / preview->image->header.w;
        const pxa_lvgl_motion_track_t tracks[] = {
            {preview->capture_bounds.x, target_area.x1},
            {preview->capture_bounds.y, target_area.y1},
            {start_scale, target_scale},
        };
        const pxa_lvgl_motion_spec_t transition = {
            .tracks = tracks, .count = 3, .duration_ms = 180,
            .frame = task_transition_frame, .completed = task_transition_completed,
            .context = ui,
        };
        if (pxa_lvgl_motion_start(&ui->task_transition_motion, image, &transition))
            return pxa_lvgl_motion_is_running(&ui->task_transition_motion);
    }
#else
    (void)target_area;
    (void)image;
    (void)target_scale;
#endif
    clear_task_transition(ui);
    return 0;
}
#endif

static void delete_task_switcher(pxsys_reference_lvgl_t* ui) {
    if (ui->task_switcher != NULL) lv_obj_delete(ui->task_switcher);
    ui->task_switcher = NULL;
    ui->task_switcher_memory = NULL;
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    ui->task_switcher_empty = NULL;
#endif
    if (ui->recent_items != NULL) ui->allocator.release(ui->allocator.context, ui->recent_items);
    ui->recent_items = NULL;
}

static void release_closed_task_switcher(void* context) {
    pxsys_reference_lvgl_t* ui = context;
    if (!ui_valid(ui) || task_switcher_is_open(ui)) return;
    delete_task_switcher(ui);
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    for (size_t i = 0; i < PXSYS_REFERENCE_UI_TASK_PREVIEW_COUNT; ++i)
        release_task_card_image(&ui->task_previews[i]);
#endif
}

static void close_task_switcher(pxsys_reference_lvgl_t* ui) {
    if (!task_switcher_is_open(ui)) return;
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && \
    LV_USE_SNAPSHOT
    clear_task_transition(ui);
    prune_task_previews(ui);
#endif
    /* Input dispatch can still hold the clicked card. Retire the tree on
     * the LVGL owner after that dispatch unwinds. */
    pxsys_lvgl_add_flags(ui->task_switcher, LV_OBJ_FLAG_HIDDEN);
    (void)lv_async_call(release_closed_task_switcher, ui);
    application_scale_reset(ui);
}

static int task_switcher_is_open(const pxsys_reference_lvgl_t* ui) {
    return ui->task_switcher != NULL &&
           !lv_obj_is_hidden(ui->task_switcher);
}

void pxsys_reference_lvgl_task_foregrounded(pxsys_reference_lvgl_t* ui,
    const pxsys_app_identity_t* app, pxsys_instance_ref_t instance) {
    if (!ui_valid(ui) || app == NULL || app->app_id.data == NULL) return;
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    if (ui->chooser_epoch && !instance_same(instance,ui->chooser_source)) page_close_dialogs(ui);
#endif
    record_recent_history(ui, app);
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    const task_preview_t* preview = find_task_preview(ui, app);
    if (preview == NULL || !instance_equal(preview->instance, instance))
        queue_task_preview(ui, instance);
#else
    (void)instance;
#endif
    if (task_switcher_is_open(ui)) {
        /* A Guest can become ready after Recents was opened over its launch. */
        ui->task_switcher_handoff = 1;
        schedule_task_switcher_refresh(ui);
    }
}

static void recent_clicked(lv_event_t* event) {
    recent_item_t* item = (recent_item_t*)lv_event_get_user_data(event);
    if (item == NULL || !ui_valid(item->ui)) return;
    if (item->suppress_click) {
        item->suppress_click = 0;
        return;
    }
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    {
        lv_indev_t* indev = lv_event_get_indev(event);
        lv_obj_t* card = lv_event_get_current_target(event);
        lv_area_t area;
        lv_point_t point;
        if (indev != NULL && lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER &&
            card != NULL) {
            lv_indev_get_point(indev, &point);
            lv_obj_get_coords(card, &area);
            point.x -= area.x1;
            point.y -= area.y1;
            if (point.x < item->preview_hit_x ||
                point.x >= item->preview_hit_x + item->preview_hit_width ||
                point.y < item->preview_hit_y ||
                point.y >= item->preview_hit_y + item->preview_hit_height) {
                close_task_switcher(item->ui);
                return;
            }
        }
    }
#endif
    pxsys_reference_lvgl_t* ui = item->ui;
    if (item->running) {
        ++ui->rebuild_suspended;
        const pxsys_status_t status = pxsys_task_manager_activate(
            pxsys_standard_system_tasks(ui->system), item->instance);
        rebuild_resume(ui);
        if (status == PXSYS_STATUS_OK) close_task_switcher(ui);
        if (status != PXSYS_STATUS_NOT_FOUND) return;
    }
    /* A retained card can outlive its instance. Fall back to a cold start
     * rather than trying to activate an invalid instance reference. */
    {
        pxsys_intent_t intent = {0};
        pxsys_instance_ref_t instance;
        pxsys_status_t status;
        intent.struct_size = sizeof(intent);
        intent.target = &item->identity;
        intent.action = pxsys_string_from_cstr("system.intent.main");
        ++ui->rebuild_suspended;
        status = pxsys_task_manager_start(
            pxsys_standard_system_tasks(ui->system), &intent, &instance);
        rebuild_resume(ui);
        if (status != PXSYS_STATUS_OK && status != PXSYS_STATUS_PENDING)
            return;
    }
    close_task_switcher(ui);
}

static int instance_same(pxsys_instance_ref_t left,
                         pxsys_instance_ref_t right) {
    return left.slot == right.slot && left.generation == right.generation;
}

static int dismissal_pending(const pxsys_reference_lvgl_t* ui,
                             pxsys_instance_ref_t instance) {
    size_t index;
    for (index = 0; index < ui->pending_dismissal_count; ++index) {
        if (instance_same(ui->pending_dismissals[index], instance)) return 1;
    }
    return 0;
}

static void remember_pending_dismissal(pxsys_reference_lvgl_t* ui,
                                       pxsys_instance_ref_t instance) {
    size_t capacity = sizeof(ui->pending_dismissals) /
                      sizeof(ui->pending_dismissals[0]);
    if (dismissal_pending(ui, instance)) return;
    if (ui->pending_dismissal_count < capacity) {
        ui->pending_dismissals[ui->pending_dismissal_count++] = instance;
        return;
    }
    memmove(&ui->pending_dismissals[0], &ui->pending_dismissals[1],
            (capacity - 1u) * sizeof(ui->pending_dismissals[0]));
    ui->pending_dismissals[capacity - 1u] = instance;
}

static void recent_history_remove(pxsys_reference_lvgl_t* ui,
                                  const recent_item_t* item) {
    size_t index;
    for (index = 0; index < ui->recent_history_count; ++index) {
        if (memcmp(ui->recent_history[index].publisher_root,
                   item->identity.publisher_root,
                   PXSYS_PUBLISHER_ROOT_BYTES) == 0 &&
            strcmp(ui->recent_history[index].app_id, item->app_id) == 0) {
            memmove(&ui->recent_history[index], &ui->recent_history[index + 1u],
                    (ui->recent_history_count - index - 1u) *
                        sizeof(recent_app_t));
            ui->recent_history_count--;
            if (ui->recent_history_count == 0) {
                ui->allocator.release(ui->allocator.context, ui->recent_history);
                ui->recent_history = NULL;
            }
            return;
        }
    }
}

static void refresh_task_switcher_async(void* context) {
    pxsys_reference_lvgl_t* ui = context;
    if (!ui_valid(ui)) return;
    ui->task_switcher_refresh_pending = 0;
    if (task_switcher_is_open(ui)) build_task_switcher(ui);
}

static void schedule_task_switcher_refresh(pxsys_reference_lvgl_t* ui) {
    if (ui->task_switcher_refresh_pending || !task_switcher_is_open(ui)) return;
    if (lv_async_call(refresh_task_switcher_async, ui) == LV_RESULT_OK)
        ui->task_switcher_refresh_pending = 1;
    else
        close_task_switcher(ui);
}

void pxsys_reference_lvgl_task_destroyed(pxsys_reference_lvgl_t* ui,
                                         pxsys_instance_ref_t instance) {
    if (!ui_valid(ui)) return;
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    if (instance_equal(ui->task_preview_target, instance))
        stop_task_preview_timer(ui);
#endif
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    if (ui->chooser_epoch && instance_same(instance,ui->chooser_source)) page_close_dialogs(ui);
#endif
    for (size_t i = 0; i < ui->pending_dismissal_count; ++i) {
        if (!instance_same(ui->pending_dismissals[i], instance)) continue;
        --ui->pending_dismissal_count;
        memmove(&ui->pending_dismissals[i], &ui->pending_dismissals[i + 1u],
                (ui->pending_dismissal_count - i) * sizeof(ui->pending_dismissals[0]));
        break;
    }
    if (task_switcher_is_open(ui)) {
        ui->task_switcher_handoff = 1;
        schedule_task_switcher_refresh(ui);
    }
}

static void dismiss_recent_item(pxsys_reference_lvgl_t* ui,
                                recent_item_t* item) {
    if (!ui_valid(ui) || item == NULL) return;
    if (item->running) {
        ++ui->rebuild_suspended;
        pxsys_status_t status = pxsys_task_manager_finish_instance(
            pxsys_standard_system_tasks(ui->system), item->instance,
            PXSYS_STOP_NORMAL);
        rebuild_resume(ui);
        if (status != PXSYS_STATUS_OK && status != PXSYS_STATUS_PENDING)
            return;
        if (status == PXSYS_STATUS_PENDING)
            remember_pending_dismissal(ui, item->instance);
    }
    recent_history_remove(ui, item);
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    task_preview_t* preview = find_task_preview(ui, &item->identity);
    if (preview != NULL) release_task_preview(ui, preview);
#endif
    /* Refresh the bounded card slots in place. This removes the dismissed
     * card without deleting the switcher tree during an input event. Delay
     * the refresh so a trailing CLICKED event still sees suppress_click. */
    ui->task_switcher_handoff = 1;
    schedule_task_switcher_refresh(ui);
}

static void recent_key(lv_event_t* event) {
    recent_item_t* item = lv_event_get_user_data(event);
    if (item == NULL || !ui_valid(item->ui) || lv_event_get_key(event) != LV_KEY_DEL)
        return;
    item->suppress_click = 1;
    dismiss_recent_item(item->ui, item);
}

#if !(PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && \
      LV_USE_SNAPSHOT)
static void close_clicked(lv_event_t* event) {
    recent_item_t* item = (recent_item_t*)lv_event_get_user_data(event);
    if (item == NULL || !ui_valid(item->ui)) return;
    dismiss_recent_item(item->ui, item);
}
#endif

static void home_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    if (!ui_valid(ui)) return;
    if (ui->notification_shade_open) close_notification_shade(ui);
    return_to_home(ui);
}

static void open_task_switcher(pxsys_reference_lvgl_t* ui) {
    if (!ui_valid(ui)) return;
    if (ui->interrupt_launch_animation != NULL) ui->interrupt_launch_animation();
    if (ui->notification_shade_open) close_notification_shade(ui);
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    /* Show the cached cards first. Reading an uncached Guest frame can then
     * run outside the click handler and away from a card swipe. */
    if (!ui->content_active || ui->active_page != REFERENCE_PAGE_HOME) {
        pxsys_instance_ref_t instance;
        if (pxsys_task_manager_current(pxsys_standard_system_tasks(ui->system), &instance) ==
            PXSYS_STATUS_OK)
            queue_task_preview(ui, instance);
    }
#else
    capture_current_task(ui, 0);
#endif
    build_task_switcher(ui);
}

static void recents_clicked(lv_event_t* event) {
    open_task_switcher((pxsys_reference_lvgl_t*)lv_event_get_user_data(event));
}

static void task_switcher_background_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    if (ui_valid(ui) &&
        lv_event_get_target(event) == lv_event_get_current_target(event))
        close_task_switcher(ui);
}

#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
static void recent_card_event(lv_event_t* event) {
    recent_item_t* item = (recent_item_t*)lv_event_get_user_data(event);
    lv_obj_t* card;
    lv_indev_t* indev;
    lv_point_t point;
    int32_t drag;
    if (item == NULL || !ui_valid(item->ui)) return;
    card = lv_event_get_current_target(event);
    indev = lv_event_get_indev(event);
    if (indev == NULL) return;
    lv_indev_get_point(indev, &point);
    switch (lv_event_get_code(event)) {
    case LV_EVENT_PRESSED:
        item->press_y = point.y;
        item->dragging = 1;
        item->suppress_click = 0;
        break;
    case LV_EVENT_PRESSING:
        if (!item->dragging) break;
        drag = item->press_y - point.y;
        if (drag < 0) drag = 0;
        if (lv_obj_get_style_translate_y(card, LV_PART_MAIN) != -drag)
            lv_obj_set_style_translate_y(card, (lv_coord_t)-drag, 0);
        break;
    case LV_EVENT_RELEASED:
    case LV_EVENT_PRESS_LOST:
        item->dragging = 0;
        drag = item->press_y - point.y;
        if (drag >= item->dismiss_threshold) {
            item->suppress_click = 1;
            dismiss_recent_item(item->ui, item);
        } else {
            lv_obj_set_style_translate_y(card, 0, 0);
        }
        break;
    default:
        break;
    }
}

static const lv_draw_buf_t* render_task_card_image(pxsys_reference_lvgl_t* ui,
    task_preview_t* preview, uint32_t width, uint32_t height) {
    lv_draw_buf_t* source = preview->image;
    if (width == source->header.w && height == source->header.h) return source;
    if (preview->card_image != NULL &&
        preview->card_image->header.w == width && preview->card_image->header.h == height)
        return preview->card_image;
    lv_draw_buf_t* scaled = lv_draw_buf_create(width, height, LV_COLOR_FORMAT_RGB565,
                                              LV_STRIDE_AUTO);
    if (scaled == NULL) return NULL;
    const uint32_t x_step = ((uint32_t)source->header.w << 16) / width;
    const uint32_t y_step = ((uint32_t)source->header.h << 16) / height;
    uint32_t previous_y = UINT32_MAX;
    const uint16_t* previous_row = NULL;
    uint32_t y_phase = y_step / 2;
    for (uint32_t y = 0; y < height; ++y, y_phase += y_step) {
        const uint32_t sy = y_phase >> 16;
        uint16_t* output = lv_draw_buf_goto_xy(scaled, 0, y);
        if (sy == previous_y) {
            memcpy(output, previous_row, width * sizeof(*output));
            continue;
        }
        const uint16_t* input = lv_draw_buf_goto_xy(source, 0, sy);
        uint32_t x_phase = x_step / 2;
        for (uint32_t x = 0; x < width; ++x, x_phase += x_step)
            output[x] = input[x_phase >> 16];
        previous_y = sy;
        previous_row = output;
    }
    lv_draw_buf_flush_cache(scaled, NULL);
    if (preview->card_image != NULL) {
        detach_task_preview_images(ui, preview);
        release_task_card_image(preview);
    }
    preview->card_image = scaled;
    return scaled;
}

static void update_recent_card(pxsys_reference_lvgl_t* ui, lv_obj_t* card,
                               recent_item_t* item, int32_t card_width,
                               int32_t card_height, uint32_t padding) {
    task_preview_t* preview = find_task_preview(ui, &item->identity);
    lv_obj_t* preview_area = lv_obj_get_child(card, 0);
    lv_obj_t* label = lv_obj_get_child(card, 1);
    lv_obj_t* image = lv_obj_get_child(preview_area, 0);
    lv_obj_t* placeholder = lv_obj_get_child(preview_area, 1);
    int32_t label_height = ui->text_font != NULL
                               ? (int32_t)ui->text_font->line_height + 6
                               : 22;
    int32_t preview_height = card_height - label_height - (int32_t)padding;
    pxsys_lvgl_remove_flags(card, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_translate_y(card, 0, 0);
    lv_obj_set_size(card, card_width, card_height);
    lv_obj_set_size(preview_area, card_width, preview_height);
    lv_obj_set_width(label, card_width);
    lv_obj_set_height(label, label_height);
    if (strcmp(lv_label_get_text(label), item->label) != 0)
        lv_label_set_text(label, item->label);
    item->preview_hit_x = 0;
    item->preview_hit_y = 0;
    item->preview_hit_width = card_width;
    item->preview_hit_height = card_height;
    item->dismiss_threshold = card_height / 4;
    if (item->dismiss_threshold < 32) item->dismiss_threshold = 32;
    if (preview != NULL && preview->image != NULL &&
        preview->image->header.w != 0 && preview->image->header.h != 0) {
        uint32_t scale_x = (uint32_t)card_width * 256u /
                           preview->image->header.w;
        uint32_t scale_y = (uint32_t)preview_height * 256u /
                           preview->image->header.h;
        int32_t scale = (int32_t)LV_MIN(scale_x, scale_y);
        const int32_t rendered_width =
            (int32_t)((uint32_t)preview->image->header.w * scale / LV_SCALE_NONE);
        const int32_t rendered_height =
            (int32_t)((uint32_t)preview->image->header.h * scale / LV_SCALE_NONE);
        const lv_draw_buf_t* card_source = NULL;
        if (rendered_width > 0 && rendered_height > 0)
            card_source = render_task_card_image(ui, preview, rendered_width, rendered_height);
        if (card_source != NULL) scale = LV_SCALE_NONE;
        else card_source = preview->image;
        if (lv_image_get_src(image) != card_source)
            lv_image_set_src(image, card_source);
        if (lv_image_get_scale(image) != scale) lv_image_set_scale(image, scale);
        lv_obj_center(image);
        lv_obj_set_style_bg_opa(preview_area, LV_OPA_TRANSP, 0);
        lv_obj_set_hidden(placeholder, true);
        pxsys_lvgl_remove_flags(image, LV_OBJ_FLAG_HIDDEN);
        item->preview_hit_x = (card_width - rendered_width) / 2;
        item->preview_hit_y = (preview_height - rendered_height) / 2;
        item->preview_hit_width = rendered_width;
        /* Keep the app name associated with the card actionable, while the
         * letterboxed area to either side remains background and closes the
         * switcher. */
        item->preview_hit_height = card_height - item->preview_hit_y;
        if (preview->transition_pending) {
            ui->task_transition_target = image;
            ui->task_transition_preview = preview;
            pxsys_lvgl_add_flags(image, LV_OBJ_FLAG_HIDDEN);
        }
    } else {
        lv_image_set_src(image, NULL);
        pxsys_lvgl_add_flags(image, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_bg_opa(preview_area, LV_OPA_COVER, 0);
        lv_obj_set_hidden(placeholder, false);
    }
}

static lv_obj_t* make_recent_card(pxsys_reference_lvgl_t* ui,
                                  lv_obj_t* parent, recent_item_t* item,
                                  int32_t card_width, int32_t card_height,
                                  uint32_t padding) {
    lv_obj_t* card = pxa_lvgl_button_create(parent);
    lv_obj_t* preview_area;
    lv_obj_t* image;
    lv_obj_t* label;
    int32_t label_height = ui->text_font != NULL
                               ? (int32_t)ui->text_font->line_height + 6
                               : 22;
    int32_t preview_height = card_height - label_height - (int32_t)padding;
    lv_obj_set_size(card, card_width, card_height);
    lv_obj_set_style_radius(card, 0, 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_shadow_width(card, 0, 0);
    lv_obj_set_style_pad_all(card, 0, 0);
    pxsys_lvgl_remove_flags(card, LV_OBJ_FLAG_SCROLLABLE);
    pxsys_lvgl_add_flags(card, LV_OBJ_FLAG_SNAPPABLE);

    preview_area = lv_obj_create(card);
    style_plain(preview_area);
    lv_obj_set_pos(preview_area, 0, 0);
    lv_obj_set_size(preview_area, card_width, preview_height);
    lv_obj_set_style_radius(preview_area, ui->theme.base_radius_px * 3u, 0);
    lv_obj_set_style_bg_color(preview_area,
                              color_token(ui, PXSYS_COLOR_SURFACE), 0);
    image = lv_image_create(preview_area);
    pxsys_lvgl_add_flags(image, LV_OBJ_FLAG_HIDDEN);
    lv_obj_t* placeholder = make_label(preview_area, LV_SYMBOL_IMAGE, ui->text_font,
                                     color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
    lv_obj_center(placeholder);

    label = make_label(card, item->label, ui->text_font,
                       color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
    lv_obj_set_width(label, card_width);
    lv_obj_set_height(label, label_height);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(label, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_event_cb(card, recent_clicked, LV_EVENT_CLICKED, item);
    lv_obj_add_event_cb(card, recent_key, LV_EVENT_KEY, item);
    lv_obj_add_event_cb(card, recent_card_event, LV_EVENT_PRESSED, item);
    lv_obj_add_event_cb(card, recent_card_event, LV_EVENT_PRESSING, item);
    lv_obj_add_event_cb(card, recent_card_event, LV_EVENT_RELEASED, item);
    lv_obj_add_event_cb(card, recent_card_event, LV_EVENT_PRESS_LOST, item);
    update_recent_card(ui, card, item, card_width, card_height, padding);
    return card;
}
#endif

static int format_recents_memory(pxsys_reference_lvgl_t* ui, char* output,
                                 size_t capacity) {
    uint64_t available = 0;
    uint64_t total = 0;
    double divisor;
    const char* unit;
    if (output == NULL || capacity == 0) return 0;
    output[0] = '\0';
    if (ui->memory_info == NULL ||
        !ui->memory_info(ui->memory_info_context, &available, &total) ||
        total == 0)
        return 0;
    if (available > total) available = total;
    if (total >= UINT64_C(1024) * 1024 * 1024) {
        divisor = 1024.0 * 1024.0 * 1024.0;
        unit = "GB";
    } else if (total >= UINT64_C(1024) * 1024) {
        divisor = 1024.0 * 1024.0;
        unit = "MB";
    } else {
        divisor = 1024.0;
        unit = "KB";
    }
    snprintf(output, capacity, "%s %.1f / %.1f %s",
             translated(ui, "recents.memory.available", "Free"),
             (double)available / divisor, (double)total / divisor, unit);
    return output[0] != '\0';
}

static void build_task_switcher(pxsys_reference_lvgl_t* ui) {
    pxsys_reference_layout_t layout;
    pxsys_task_manager_t* tasks;
    lv_obj_t* panel;
    char memory_text[64];
    int32_t panel_x;
    int32_t panel_y;
    int32_t panel_width;
    int32_t panel_height;
    int32_t header_height = 0;
    size_t count;
    size_t index;
    int handoff;
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    int retained;
#endif
    if (!ui_valid(ui) ||
        pxsys_reference_layout_compute(&ui->display, &layout) != PXSYS_STATUS_OK)
        return;
    handoff = ui->task_switcher_handoff != 0;
    ui->task_switcher_handoff = 0;
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && \
    LV_USE_SNAPSHOT
    clear_task_transition(ui);
    prune_task_previews(ui);
    retained = ui->task_switcher != NULL;
#else
    delete_task_switcher(ui);
#endif
    tasks = pxsys_standard_system_tasks(ui->system);
    count = pxsys_task_manager_count(tasks);
    if (ui->task_switcher == NULL) {
        ui->task_switcher = lv_obj_create(ui->parent);
        style_plain(ui->task_switcher);
        lv_obj_set_size(ui->task_switcher, (lv_coord_t)ui->display.width,
                        (lv_coord_t)ui->display.height);
        /* Solid backdrop so the cards do not blend with the page behind them;
         * a product may replace this with a wallpaper later. */
        lv_obj_set_style_bg_color(ui->task_switcher,
                                  color_token(ui, PXSYS_COLOR_BACKGROUND), 0);
        lv_obj_set_style_bg_opa(ui->task_switcher, LV_OPA_COVER, 0);
        pxsys_lvgl_add_flags(ui->task_switcher, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(ui->task_switcher,
                            task_switcher_background_clicked,
                            LV_EVENT_CLICKED, ui);
        panel = lv_obj_create(ui->task_switcher);
        style_plain(panel);
        lv_obj_set_style_bg_opa(panel, LV_OPA_TRANSP, 0);
        pxsys_lvgl_add_flags(panel, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(panel, task_switcher_background_clicked,
                            LV_EVENT_CLICKED, ui);
    } else {
        panel = lv_obj_get_child(ui->task_switcher, 0);
        pxsys_lvgl_remove_flags(ui->task_switcher, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_set_size(ui->task_switcher, (lv_coord_t)ui->display.width,
                    (lv_coord_t)ui->display.height);
    panel_x = (int32_t)layout.safe_area.x + (int32_t)layout.outer_padding;
    panel_y = (int32_t)layout.safe_area.y + (int32_t)layout.outer_padding;
    panel_width = (int32_t)layout.safe_area.width -
                  (int32_t)layout.outer_padding * 2;
    panel_height = (int32_t)layout.safe_area.height -
                   (int32_t)layout.outer_padding * 2;
    if (format_recents_memory(ui, memory_text, sizeof(memory_text))) {
        const lv_font_t* font = typography_font(ui, PXSYS_TYPOGRAPHY_CAPTION);
        header_height = font != NULL ? (int32_t)font->line_height + 6 : 18;
        if (ui->task_switcher_memory == NULL) {
            ui->task_switcher_memory = make_label(
                ui->task_switcher, memory_text, font,
                color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
        } else {
            lv_label_set_text(ui->task_switcher_memory, memory_text);
            pxsys_lvgl_remove_flags(ui->task_switcher_memory, LV_OBJ_FLAG_HIDDEN);
        }
        if (ui->task_switcher_memory != NULL) {
            lv_obj_set_pos(ui->task_switcher_memory, panel_x, panel_y);
            lv_obj_set_size(ui->task_switcher_memory, panel_width,
                            header_height);
            lv_obj_set_style_text_align(ui->task_switcher_memory,
                                        LV_TEXT_ALIGN_RIGHT, 0);
        }
    } else if (ui->task_switcher_memory != NULL) {
        pxsys_lvgl_add_flags(ui->task_switcher_memory, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_set_pos(panel, panel_x, panel_y + header_height);
    lv_obj_set_size(panel, panel_width, panel_height - header_height);
    {
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
        lv_obj_t* strip = NULL;
#endif
        uint32_t added = 0;
        if (ui->recent_items == NULL &&
            (count > 1 || ui->recent_history_count != 0 ||
             (count == 1 && !(ui->content_active && ui->active_page == REFERENCE_PAGE_HOME))))
            ui->recent_items = ui->allocator.allocate(
                ui->allocator.context, REFERENCE_RECENT_ITEMS * sizeof(*ui->recent_items));
        const size_t item_capacity = ui->recent_items != NULL ? REFERENCE_RECENT_ITEMS : 0;
        size_t hindex;
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
        int32_t card_width = panel_width * 4 / 5;
        int32_t card_height = panel_height;
        card_height -= header_height;
        uint32_t card_padding = layout.outer_padding > 8
                                    ? 8u : layout.outer_padding;
        if (card_width < 96) card_width = 96;
        if (card_height < 96) card_height = 96;
        if (retained) {
            strip = lv_obj_get_child(panel, 0);
        } else {
            strip = lv_obj_create(panel);
            style_plain(strip);
            lv_obj_set_style_bg_opa(strip, LV_OPA_TRANSP, 0);
            lv_obj_set_flex_flow(strip, LV_FLEX_FLOW_ROW);
            lv_obj_set_scroll_dir(strip, LV_DIR_HOR);
            lv_obj_set_scroll_snap_x(strip, LV_SCROLL_SNAP_CENTER);
            pxsys_lvgl_add_flags(strip,
                            LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE |
                                LV_OBJ_FLAG_SCROLL_ONE);
            lv_obj_add_event_cb(strip, task_switcher_background_clicked,
                                LV_EVENT_CLICKED, ui);
        }
        lv_obj_set_pos(strip, 0, 0);
        lv_obj_set_size(strip, panel_width, card_height);
        lv_obj_set_style_pad_left(strip, (panel_width - card_width) / 2, 0);
        lv_obj_set_style_pad_right(strip, (panel_width - card_width) / 2, 0);
        lv_obj_set_style_pad_column(strip, layout.item_gap, 0);
#else
        lv_obj_set_style_pad_top(panel, 0, 0);
        lv_obj_set_style_pad_row(panel, layout.item_gap, 0);
        lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
#endif
        for (index = 0; index < count && added < item_capacity; ++index) {
            pxsys_instance_snapshot_t snapshot = {0};
            recent_item_t* item = &ui->recent_items[added];
            pxsys_string_t display_name;
            snapshot.struct_size = sizeof(snapshot);
            memset(item, 0, sizeof(*item));
            item->ui = ui;
            if (pxsys_task_manager_task(tasks, index, &item->instance,
                                        &snapshot) != PXSYS_STATUS_OK ||
                snapshot.app == NULL ||
                (snapshot.lifecycle.state != PXSYS_APP_FOREGROUND &&
                 snapshot.lifecycle.state != PXSYS_APP_BACKGROUND) ||
                app_is_system_home(ui, snapshot.app) ||
                dismissal_pending(ui, item->instance))
                continue;
            display_name = localized_app_name(ui, snapshot.app);
            if (snapshot.lifecycle.state == PXSYS_APP_BACKGROUND)
                snprintf(item->label, sizeof(item->label), "%.*s · %s",
                         (int)display_name.size, display_name.data,
                         translated(ui, "recents.background", "Background"));
            else
                snprintf(item->label, sizeof(item->label), "%.*s",
                         (int)display_name.size, display_name.data);
            memcpy(item->app_id, snapshot.app->identity.app_id.data,
                   snapshot.app->identity.app_id.size);
            item->app_id[snapshot.app->identity.app_id.size] = '\0';
            item->identity = snapshot.app->identity;
            item->identity.app_id = pxsys_string_from_cstr(item->app_id);
            item->running = 1;
            added++;
        }
        /* Then recently used apps which are not running anymore; tapping them
         * performs a cold start. */
        for (hindex = 0;
             hindex < ui->recent_history_count && added < item_capacity;
             ++hindex) {
            recent_app_t* entry = &ui->recent_history[hindex];
            recent_item_t* item;
            const pxsys_app_descriptor_t* app;
            pxsys_string_t display_name;
            int duplicate = 0;
            for (index = 0; index < added; ++index) {
                recent_item_t* known = &ui->recent_items[index];
                if (memcmp(known->identity.publisher_root,
                           entry->publisher_root,
                           PXSYS_PUBLISHER_ROOT_BYTES) == 0 &&
                    strcmp(known->app_id, entry->app_id) == 0) {
                    duplicate = 1;
                    break;
                }
            }
            if (duplicate) continue;
            item = &ui->recent_items[added];
            memset(item, 0, sizeof(*item));
            item->ui = ui;
            item->instance = pxsys_instance_ref_invalid();
            memcpy(item->app_id, entry->app_id, sizeof(item->app_id));
            memcpy(item->identity.publisher_root, entry->publisher_root,
                   PXSYS_PUBLISHER_ROOT_BYTES);
            item->identity.app_id = pxsys_string_from_cstr(item->app_id);
            app = pxsys_app_registry_find(
                pxsys_standard_system_apps(ui->system), &item->identity);
            if (app == NULL || !(app->flags & PXSYS_APP_FLAG_ENABLED)) continue;
            display_name = localized_app_name(ui, app);
            snprintf(item->label, sizeof(item->label), "%.*s · %s",
                     (int)display_name.size, display_name.data,
                     translated(ui, "recents.reopen", "Reopen"));
            item->running = 0;
            added++;
        }
        for (index = 0; index < added; ++index) {
            recent_item_t* item = &ui->recent_items[index];
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
            lv_obj_t* card = lv_obj_get_child(strip, (int32_t)index);
            if (card == NULL)
                card = make_recent_card(ui, strip, item, card_width,
                                        card_height, card_padding);
            else
                update_recent_card(ui, card, item, card_width, card_height,
                                   card_padding);
#else
            {
                lv_obj_t* row = lv_obj_create(panel);
                lv_obj_t* button;
                lv_obj_t* close;
                lv_obj_t* close_label;
                int32_t row_height =
                    layout.size_class == PXSYS_UI_SIZE_COMPACT ? 38 : 48;
                style_plain(row);
                lv_obj_set_size(row, LV_PCT(100), (lv_coord_t)row_height);
                lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
                lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START,
                                      LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
                lv_obj_set_style_pad_column(row, layout.item_gap, 0);
                button = make_button(ui, row, item->label, recent_clicked, item);
                lv_obj_add_event_cb(button, recent_key, LV_EVENT_KEY, item);
                lv_obj_set_flex_grow(button, 1);
                lv_obj_set_height(button, LV_PCT(100));
                close = make_button(ui, row, "X", NULL, NULL);
                lv_obj_set_size(close, (lv_coord_t)row_height,
                                (lv_coord_t)row_height);
                close_label = lv_obj_get_child(close, 0);
                if (close_label != NULL)
                    lv_obj_set_style_text_color(
                        close_label,
                        color_token(ui, PXSYS_COLOR_TEXT_SECONDARY), 0);
                lv_obj_add_event_cb(close, close_clicked, LV_EVENT_CLICKED,
                                    item);
            }
#endif
        }
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
        for (index = added; index < lv_obj_get_child_count(strip); ++index) {
            lv_obj_t* card = lv_obj_get_child(strip, (int32_t)index);
            if (card != NULL) pxsys_lvgl_add_flags(card, LV_OBJ_FLAG_HIDDEN);
        }
        if (added == 0) {
            if (ui->task_switcher_empty == NULL) {
                ui->task_switcher_empty = make_label(
                    panel, translated(ui, "recents.empty", "No recent apps"),
                    typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
                    color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
                lv_obj_center(ui->task_switcher_empty);
            } else {
                lv_label_set_text(
                    ui->task_switcher_empty,
                    translated(ui, "recents.empty", "No recent apps"));
                pxsys_lvgl_remove_flags(ui->task_switcher_empty,
                                   LV_OBJ_FLAG_HIDDEN);
            }
        } else if (ui->task_switcher_empty != NULL) {
            pxsys_lvgl_add_flags(ui->task_switcher_empty, LV_OBJ_FLAG_HIDDEN);
        }
#else
        if (added == 0) {
            lv_obj_t* empty;
            lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_CENTER,
                                  LV_FLEX_ALIGN_CENTER,
                                  LV_FLEX_ALIGN_CENTER);
            empty = make_label(panel,
                               translated(ui, "recents.empty",
                                          "No recent apps"),
                               typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
                               color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
            lv_obj_center(empty);
        }
#endif
    }
    lv_obj_move_foreground(ui->task_switcher);
    application_presentation_update(ui);
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && \
    LV_USE_SNAPSHOT
    if (start_task_transition(ui)) handoff = 1;
#endif
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS && \
    !(PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT)
    if (ui->animations_enabled && !handoff)
        lv_obj_fade_in(panel, 120, 0);
#else
    (void)handoff;
#endif
}

static void launcher_fill_icon(pxsys_reference_lvgl_t* ui, lv_obj_t* marker,
                               const launcher_item_t* item, int32_t size) {
    if (item->icon.source != NULL) {
        lv_obj_t* image = lv_image_create(marker);
        lv_obj_set_size(image, LV_PCT(100), LV_PCT(100));
        lv_image_set_src(image, item->icon.source);
        lv_image_set_inner_align(image, LV_IMAGE_ALIGN_CONTAIN);
        lv_obj_center(image);
        return;
    }
    const bool settings = strcmp(item->app_id, "system.settings") == 0;
    const bool files = item->system_app && strcmp(item->app_id, "system.file-manager") == 0;
    if (!settings && !files) {
        pxa_lvgl_default_app_icon_create(marker, size,
            color_token(ui, PXSYS_COLOR_PRIMARY_CONTAINER),
            color_token(ui, PXSYS_COLOR_PRIMARY));
        return;
    }
    lv_obj_t* icon = lv_obj_create(marker);
    style_plain(icon);
    lv_obj_set_size(icon, size, size);
    lv_obj_set_style_radius(icon, settings ? LV_RADIUS_CIRCLE : size / 3, 0);
    lv_obj_set_style_bg_color(icon, color_token(ui, settings
        ? PXSYS_COLOR_PRIMARY_CONTAINER : PXSYS_COLOR_TERTIARY_CONTAINER), 0);
    lv_obj_set_style_bg_opa(icon, LV_OPA_COVER, 0);
    if (settings) {
        lv_obj_t* gear = lv_image_create(icon);
        /* Fit the 32 px artwork at native size on the 42 px compact tile. */
        const int32_t gear_size = 2 * (size * 2 / 5);
        const void* source = &launcher_gear_image;
        if (gear_size > (int32_t)launcher_gear_image.header.w) {
            if (ui->launcher_gear == NULL)
                ui->launcher_gear = launcher_gear_rasterize((uint32_t)gear_size);
            if (ui->launcher_gear != NULL) source = ui->launcher_gear;
        }
        lv_image_set_src(gear, source);
        lv_obj_set_style_image_recolor(gear, color_token(ui, PXSYS_COLOR_ON_PRIMARY_CONTAINER), 0);
        lv_obj_set_style_image_recolor_opa(gear, LV_OPA_COVER, 0);
        lv_obj_center(gear);
        return;
    }
    lv_obj_t* folder = make_label(icon, LV_SYMBOL_DIRECTORY,
        typography_font(ui, PXSYS_TYPOGRAPHY_TITLE),
        color_token(ui, PXSYS_COLOR_ON_TERTIARY_CONTAINER));
    center_symbol(folder, 0xF07B);
}

static void launcher_add_remove_button(pxsys_reference_lvgl_t* ui, launcher_item_t* item) {
    lv_obj_t* remove_button = pxa_lvgl_button_create(item->tile);
    const int32_t hit_size = ui->display.width < 360 ? 40 :
        pxsys_reference_display_scale_px(&ui->display, 40);
    const int32_t disc_size = ui->display.width < 360 ? 32 :
        pxsys_reference_display_scale_px(&ui->display, 30);
    lv_obj_set_size(remove_button, hit_size, hit_size);
    lv_obj_align(remove_button, LV_ALIGN_TOP_RIGHT, 0, -1);
    lv_obj_set_style_radius(remove_button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(remove_button, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(remove_button, 0, 0);
    lv_obj_set_style_shadow_width(remove_button, 0, 0);
    lv_obj_set_style_pad_all(remove_button, 0, 0);
    pxsys_lvgl_remove_flags(remove_button,
        LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    pxsys_lvgl_add_flags(remove_button, LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_t* disc = lv_obj_create(remove_button);
    style_plain(disc);
    lv_obj_set_size(disc, disc_size, disc_size);
    lv_obj_set_style_radius(disc, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(disc,
                              color_token(ui, PXSYS_COLOR_ERROR_CONTAINER), 0);
    lv_obj_set_style_bg_opa(disc, LV_OPA_COVER, 0);
    lv_obj_center(disc);
    lv_obj_t* remove_icon = make_label(disc, LV_SYMBOL_CLOSE,
        typography_font(ui, PXSYS_TYPOGRAPHY_LABEL),
        color_token(ui, PXSYS_COLOR_ON_ERROR_CONTAINER));
    lv_obj_center(remove_icon);
    lv_obj_add_event_cb(remove_button, launcher_gesture, LV_EVENT_ALL, item);
    lv_obj_add_event_cb(remove_button, launcher_remove_clicked,
                        LV_EVENT_CLICKED, item);
    lv_obj_add_event_cb(remove_button, launcher_focused, LV_EVENT_FOCUSED, item);
    item->remove_button = remove_button;
}

static void launcher_apply_edit_style(pxsys_reference_lvgl_t* ui, launcher_item_t* item) {
    if (!ui->launcher_editing || item->icon_marker == NULL) return;
    if (!ui->launcher_edit_style_ready) {
        lv_style_init(&ui->launcher_edit_style);
        lv_style_set_border_width(&ui->launcher_edit_style, 1);
        lv_style_set_border_color(&ui->launcher_edit_style, color_token(ui, PXSYS_COLOR_OUTLINE_VARIANT));
        lv_style_set_bg_color(&ui->launcher_edit_style, color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_LOW));
        lv_style_set_bg_opa(&ui->launcher_edit_style, LV_OPA_20);
        ui->launcher_edit_style_ready = 1;
    }
    if (!item->edit_styled) {
        lv_obj_add_style(item->tile, &ui->launcher_edit_style, LV_PART_MAIN);
        item->edit_styled = 1;
    }
    if (item->uninstallable && item->remove_button == NULL)
        launcher_add_remove_button(ui, item);
}

static pxsys_reference_managed_app_t* read_managed_apps(
    pxsys_reference_lvgl_t* ui, pxsys_reference_app_filter_t filter, size_t* read_count) {
    *read_count = 0;
    if (ui->app_list == NULL) return NULL;
    const size_t capacity = ui->app_list(ui->app_manager_context, NULL, 0, filter);
    if (capacity == 0 || capacity > INT32_MAX || capacity > SIZE_MAX / sizeof(pxsys_reference_managed_app_t))
        return NULL;
    pxsys_reference_managed_app_t* apps = ui->allocator.allocate(
        ui->allocator.context, capacity * sizeof(*apps));
    if (apps != NULL) {
        const size_t count = ui->app_list(ui->app_manager_context, apps, capacity, filter);
        *read_count = LV_MIN(capacity, count);
    }
    return apps;
}

static void release_managed_apps(pxsys_reference_lvgl_t* ui) {
    if (ui->managed_apps != NULL)
        ui->allocator.release(ui->allocator.context, ui->managed_apps);
    ui->managed_apps = NULL;
    ui->managed_app_count = 0;
    ui->managed_apps_loaded = 0;
}

static bool launcher_prepare_edit(pxsys_reference_lvgl_t* ui) {
    /* Reordering uses LVGL child order, including across an edge drag. */
    if (!launcher_materialize_all(ui)) return false;
    bool needs_app_list = false;
    for (size_t i = 0; i < ui->launcher_count; ++i) {
        const launcher_item_t* item = &ui->launcher_items[i];
        if (!item->system_app && !item->uninstallable) {
            needs_app_list = true;
            break;
        }
    }
    if (needs_app_list && ui->app_action && ui->app_list) {
        size_t count;
        pxsys_reference_managed_app_t* apps =
            read_managed_apps(ui, PXSYS_REFERENCE_APPS_ALL, &count);
        for (size_t i = 0; i < ui->launcher_count; ++i) {
            launcher_item_t* item = &ui->launcher_items[i];
            if (item->system_app || item->uninstallable) continue;
            for (size_t m = 0; m < count; ++m) {
                const pxsys_reference_managed_app_t* app = &apps[m];
                if (app->installed && !app->built_in &&
                    launcher_identity_matches(item, app->identity, strlen(app->identity))) {
                    item->uninstallable = 1;
                    break;
                }
            }
        }
        if (apps != NULL) ui->allocator.release(ui->allocator.context, apps);
    }
    if (ui->rendered_view_key == (uint32_t)REFERENCE_PAGE_HOME + 1u)
        launcher_update_window(ui);
    for (size_t i = 0; i < ui->launcher_count; ++i)
        launcher_apply_edit_style(ui, &ui->launcher_items[i]);
    return true;
}

#if LV_USE_SNAPSHOT
static void release_icon_raster(void* data) {
    lv_image_cache_drop(data);
    lv_draw_buf_destroy(data);
}

/* One allocation contains all descriptors and aligned pixel slots. The
 * allocation is owned by Home, never by an individual tile or the decoder. */
static size_t launcher_slot_bytes(uint32_t side) {
    return sizeof(lv_draw_buf_t) + LV_DRAW_BUF_ALIGN - 1u +
        (size_t)lv_draw_buf_width_to_stride(side, LV_COLOR_FORMAT_ARGB8888) * side;
}

static void* launcher_pool_create(pxsys_reference_lvgl_t* ui, size_t count, uint32_t side,
                                  size_t budget) {
    if (!count || !side || side > 64 || !budget) return NULL;
    const size_t slot = launcher_slot_bytes(side);
    if (count > budget / slot) return NULL;
    return ui->allocator.allocate(ui->allocator.context, count * slot);
}

static lv_draw_buf_t* launcher_pool_slot(void* pool, size_t count, size_t index, uint32_t side) {
    lv_draw_buf_t* buffers = pool;
    const size_t span = launcher_slot_bytes(side) - sizeof(*buffers);
    uint8_t* data = (uint8_t*)(buffers + count) + index * span;
    const uint32_t stride = lv_draw_buf_width_to_stride(side, LV_COLOR_FORMAT_ARGB8888);
    if (lv_draw_buf_init(&buffers[index], side, side, LV_COLOR_FORMAT_ARGB8888, stride,
                         lv_draw_buf_align(data, LV_COLOR_FORMAT_ARGB8888), side * stride) != LV_RESULT_OK)
        return NULL;
    return &buffers[index];
}

static void release_pool_slot(void* data) {
    lv_image_cache_drop(data);
}

static lv_draw_buf_t* launcher_buffer(pxsys_reference_lvgl_t* ui, launcher_item_t* item, uint32_t side) {
    if (!ui->launcher_pool)
        return lv_draw_buf_create(side, side, LV_COLOR_FORMAT_ARGB8888, LV_STRIDE_AUTO);
    if (side != ui->launcher_pool_side) return NULL;
    return launcher_pool_slot(ui->launcher_pool, ui->launcher_count,
                              (size_t)(item - ui->launcher_items), side);
}

static void launcher_discard_thumbnails(pxsys_reference_lvgl_t* ui) {
    if (ui->launcher_stash) {
        ui->allocator.release(ui->allocator.context, ui->launcher_stash);
        ui->launcher_stash = NULL;
    } else {
        for (size_t i = 0; i < ui->launcher_thumbnail_count; ++i)
            release_icon_raster(ui->launcher_thumbnails[i].raster);
    }
    ui->launcher_thumbnail_count = 0;
    ui->launcher_catalog_generation = 0;
}

static void launcher_restore_thumbnail(pxsys_reference_lvgl_t* ui, launcher_item_t* item, uint32_t size) {
    const size_t index = (size_t)(item - ui->launcher_items);
    for (size_t i = 0; i < ui->launcher_thumbnail_count; ++i) {
        if (ui->launcher_thumbnails[i].catalog_index != index) continue;
        lv_draw_buf_t* raster = ui->launcher_thumbnails[i].raster;
        ui->launcher_thumbnails[i] = ui->launcher_thumbnails[--ui->launcher_thumbnail_count];
        if (raster->header.w != size || raster->header.h != size) {
            if (!ui->launcher_stash) release_icon_raster(raster);
            return;
        }
        if (ui->launcher_stash || ui->launcher_pool) {
            lv_draw_buf_t* buf = launcher_buffer(ui, item, size);
            if (buf) memcpy(buf->data, raster->data, (size_t)size * raster->header.stride);
            if (!ui->launcher_stash) release_icon_raster(raster);
            else if (!ui->launcher_thumbnail_count) {
                ui->allocator.release(ui->allocator.context, ui->launcher_stash);
                ui->launcher_stash = NULL;
            }
            if (!buf) return;
            raster = buf;
        }
        item->icon = (pxsys_reference_lvgl_app_icon_t){raster,
            ui->launcher_pool ? release_pool_slot : release_icon_raster, raster};
        item->icon_attempted = 1;
        return;
    }
}
#endif

#if LV_USE_SNAPSHOT
/* An asynchronous tile is always exactly the marker size. Draw it in
 * place: arrivals only invalidate pixels, never remove an image widget,
 * rebuild styles, or force a layout of the scroll container. */
static void launcher_draw_raster(lv_event_t* event) {
    launcher_item_t* item = lv_event_get_user_data(event);
    lv_area_t area;
    lv_obj_get_coords(lv_event_get_current_target(event), &area);
    lv_layer_t* layer = lv_event_get_layer(event);
    if (!item->icon.source) {
        pxa_lvgl_draw_default_app_icon(layer, &area,
            color_token(item->ui, PXSYS_COLOR_PRIMARY_CONTAINER),
            color_token(item->ui, PXSYS_COLOR_PRIMARY));
        return;
    }
    lv_draw_image_dsc_t image;
    lv_draw_image_dsc_init(&image);
    image.src = item->icon.source;
    lv_draw_image(layer, &image, &area);
}
#endif

static void launcher_decorate_tile(pxsys_reference_lvgl_t* ui, launcher_item_t* item,
                                    const char* name) {
    lv_obj_t* tile = item->tile;
    lv_obj_t* marker;
    lv_obj_t* label;
    const int32_t icon_size = ui_px(ui, ui->display.width < 360 ? 42 : 50);
    const int32_t label_gap = ui->display.width < 360 ? 5 : 6;
    marker = lv_obj_create(tile);
    item->icon_marker = marker;
    style_plain(marker);
    lv_obj_set_size(marker, icon_size, icon_size);
#if LV_USE_SNAPSHOT
    if (ui->launcher_thumbnail_count) launcher_restore_thumbnail(ui, item, (uint32_t)icon_size);
    if (ui->launcher_poll && !item->system_app)
        lv_obj_add_event_cb(marker, launcher_draw_raster, LV_EVENT_DRAW_MAIN, item);
    else
#endif
        launcher_fill_icon(ui, marker, item, icon_size);
    const lv_font_t* font = typography_font(ui, PXSYS_TYPOGRAPHY_CAPTION);
    label = make_label(tile, name, font,
                       color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
    lv_obj_set_width(label, LV_PCT(100));
    const int32_t label_height = font != NULL ? (int32_t)font->line_height + 2 : 16;
    lv_obj_set_height(label, label_height);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    /* Center the icon and caption as one block, without another container. */
    const int32_t group_height = icon_size + label_gap + label_height;
    lv_obj_align(marker, LV_ALIGN_CENTER, 0, -(group_height - icon_size) / 2);
    lv_obj_align(label, LV_ALIGN_CENTER, 0, (group_height - label_height + 1) / 2);
    launcher_apply_edit_style(ui, item);
}

static lv_obj_t* make_launcher_tile(pxsys_reference_lvgl_t* ui,
                                    const char* name,
                                    launcher_item_t* item) {
    lv_obj_t* tile = pxa_lvgl_button_create(ui->content);
    if (tile == NULL) return NULL;
    if (!ui->launcher_styles_ready) {
        lv_style_init(&ui->launcher_tile_style);
        lv_style_set_radius(&ui->launcher_tile_style, ui->theme.base_radius_px * 2u);
        lv_style_set_bg_opa(&ui->launcher_tile_style, LV_OPA_TRANSP);
        lv_style_set_shadow_width(&ui->launcher_tile_style, 0);
        lv_style_set_border_width(&ui->launcher_tile_style, 0);
        lv_style_set_pad_all(&ui->launcher_tile_style, 3);
        lv_style_init(&ui->launcher_press_style);
        lv_style_set_bg_color(&ui->launcher_press_style, color_token(ui, PXSYS_COLOR_SURFACE));
        lv_style_set_bg_opa(&ui->launcher_press_style, LV_OPA_40);
        ui->launcher_styles_ready = 1;
    }
    lv_obj_add_style(tile, &ui->launcher_tile_style, LV_PART_MAIN);
    lv_obj_add_style(tile, &ui->launcher_press_style, LV_STATE_PRESSED);
    pxsys_lvgl_remove_flags(tile, LV_OBJ_FLAG_SCROLLABLE);
    pxsys_lvgl_add_flags(tile, LV_OBJ_FLAG_PRESS_LOCK);
    pxsys_lvgl_remove_flags(tile, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    item->tile = tile;
    lv_obj_set_user_data(tile, item);

    lv_obj_add_event_cb(tile, launcher_gesture, LV_EVENT_PRESSED, item);
    lv_obj_add_event_cb(tile, launcher_gesture, LV_EVENT_LONG_PRESSED, item);
    lv_obj_add_event_cb(tile, launcher_gesture, LV_EVENT_PRESSING, item);
    lv_obj_add_event_cb(tile, launcher_gesture, LV_EVENT_RELEASED, item);
    lv_obj_add_event_cb(tile, launcher_gesture, LV_EVENT_PRESS_LOST, item);
    lv_obj_add_event_cb(tile, launcher_clicked, LV_EVENT_CLICKED, item);
    lv_obj_add_event_cb(tile, launcher_focused, LV_EVENT_FOCUSED, item);
    /* A stable full-identity bookmark survives app reordering and rejects a
     * different publisher with the same App ID. This is never display text. */
    uint32_t focus_key = UINT32_C(2166136261);
    for (size_t i = 0; i < PXSYS_PUBLISHER_ROOT_BYTES; ++i)
        focus_key = navigation_hash(focus_key, item->identity.publisher_root[i]);
    for (const unsigned char* p = (const unsigned char*)item->app_id; *p; ++p)
        focus_key = navigation_hash(focus_key, *p);
    navigation_add_focus_key(tile, focus_key);
    if (name != NULL) launcher_decorate_tile(ui, item, name);
    return tile;
}

static void launcher_release_tile(launcher_item_t* item) {
    if (item->tile == NULL) return;
    if (!item->ui->launcher_keep_tiles) {
        lv_obj_delete(item->tile);
        item->tile = NULL;
        item->edit_styled = 0;
    } else if (item->icon_marker != NULL) {
        lv_obj_clean(item->tile);
        if (item->edit_styled) {
            lv_obj_remove_style(item->tile, &item->ui->launcher_edit_style, LV_PART_MAIN);
            item->edit_styled = 0;
        }
    }
    item->icon_marker = NULL;
    item->remove_button = NULL;
    if (item->icon.release != NULL) item->icon.release(item->icon.release_context);
    item->icon = (pxsys_reference_lvgl_app_icon_t){0};
    item->icon_attempted = 0;
}

static launcher_item_t* launcher_item_at(const pxsys_reference_lvgl_t* ui, size_t slot) {
    return ui->launcher_keep_tiles
        ? lv_obj_get_user_data(lv_obj_get_child(ui->content, (int32_t)slot))
        : ui->launcher_slots[slot];
}

#if LV_USE_SNAPSHOT
static void launcher_keep_visible_thumbnails(pxsys_reference_lvgl_t* ui) {
    if (!ui->launcher_count || !ui->launcher_thumbnail_bytes) return;
    const uint64_t generation = ui->launcher_catalog_generation;
    launcher_discard_thumbnails(ui);
    if (generation != pxsys_app_registry_generation(pxsys_standard_system_apps(ui->system))) return;
    ui->launcher_catalog_generation = generation;
    const size_t first = (size_t)ui->launcher_page * LAUNCHER_PER_PAGE;
    const size_t end = LV_MIN(ui->launcher_count, first + LAUNCHER_PER_PAGE);
    size_t remaining = ui->launcher_thumbnail_bytes;
    if (ui->launcher_pool) {
        ui->launcher_stash = launcher_pool_create(ui, LAUNCHER_PER_PAGE,
                                                  ui->launcher_pool_side, remaining);
        if (!ui->launcher_stash) return;
    }
    for (size_t slot = first; slot < end; ++slot) {
        launcher_item_t* item = launcher_item_at(ui, slot);
        if (!item || item->icon.release !=
            (ui->launcher_pool ? release_pool_slot : release_icon_raster)) continue;
        lv_draw_buf_t* raster = item->icon.release_context;
        const size_t bytes = sizeof(*raster) + raster->data_size;
        if (bytes > remaining) continue;
        remaining -= bytes;
        const size_t i = ui->launcher_thumbnail_count;
        if (ui->launcher_stash) {
            lv_draw_buf_t* copy = launcher_pool_slot(ui->launcher_stash, LAUNCHER_PER_PAGE, i,
                                                      ui->launcher_pool_side);
            if (!copy) continue;
            memcpy(copy->data, raster->data, copy->data_size);
            raster = copy;
        } else {
            item->icon = (pxsys_reference_lvgl_app_icon_t){0};
        }
        ui->launcher_thumbnails[i].catalog_index = (size_t)(item - ui->launcher_items);
        ui->launcher_thumbnails[i].raster = raster;
        ++ui->launcher_thumbnail_count;
    }
}
#endif

static bool launcher_materialize_all(pxsys_reference_lvgl_t* ui) {
    if (ui->launcher_keep_tiles) return true;
    const bool reorder = lv_obj_get_child_count(ui->content) != 0;
    size_t i;
    for (i = 0; i < ui->launcher_count; ++i) {
        launcher_item_t* item = ui->launcher_slots[i];
        if (item->tile != NULL) continue;
        if (make_launcher_tile(ui, NULL, item) == NULL) break;
        launcher_position_tile(ui, item->tile, (uint32_t)i,
                               ui->launcher_width, ui->launcher_height);
    }
    if (i != ui->launcher_count) {
        /* Keep the live window intact if a focus or edit transition runs
         * out of memory halfway through constructing its off-page buttons. */
        for (size_t j = 0; j < i; ++j) {
            if (j >= ui->launcher_window_first && j < ui->launcher_window_end) continue;
            launcher_item_t* item = ui->launcher_slots[j];
            lv_obj_delete(item->tile);
            item->tile = NULL;
        }
        return false;
    }
    if (reorder) {
        for (size_t j = 0; j < i; ++j)
            lv_obj_move_to_index(ui->launcher_slots[j]->tile, (int32_t)j);
    }
    ui->launcher_keep_tiles = 1;
    return true;
}

static void launcher_clear_window(pxsys_reference_lvgl_t* ui) {
    ui->launcher_updating = 1;
    for (size_t i = ui->launcher_window_first; i < ui->launcher_window_end; ++i)
        launcher_release_tile(launcher_item_at(ui, i));
    ui->launcher_window_first = ui->launcher_window_end = 0;
    ui->launcher_updating = 0;
}

static void launcher_set_window(pxsys_reference_lvgl_t* ui, size_t first,
                                size_t end) {
#if LV_USE_SNAPSHOT
    /* When the whole catalog fits, keep decorated tiles until Home closes.
     * No delete/create of eight label trees when a swipe crosses a page. */
    if (ui->launcher_pool && ui->launcher_window_end) {
        first = LV_MIN(first, ui->launcher_window_first);
        end = LV_MAX(end, ui->launcher_window_end);
    }
#endif
    if (ui->launcher_updating ||
        (first == ui->launcher_window_first && end == ui->launcher_window_end))
        return;
    ui->launcher_updating = 1;
    for (size_t i = ui->launcher_window_first; i < ui->launcher_window_end; ++i) {
        if (i >= first && i < end) continue;
        launcher_item_t* item = launcher_item_at(ui, i);
        if (item != ui->launcher_drag_item) launcher_release_tile(item);
    }
    ui->launcher_window_first = first;
    ui->launcher_window_end = end;
    pxsys_app_registry_t* registry = pxsys_standard_system_apps(ui->system);
    for (size_t i = first; i < end; ++i) {
        launcher_item_t* item = launcher_item_at(ui, i);
        if (item->icon_marker != NULL) continue;
        if (item->tile == NULL) {
            if (make_launcher_tile(ui, NULL, item) == NULL) continue;
            launcher_position_tile(ui, item->tile, (uint32_t)i,
                                   ui->launcher_width, ui->launcher_height);
        }
        const pxsys_app_descriptor_t* app = pxsys_app_registry_find(registry, &item->identity);
        char name[96];
        const char* preview_name = NULL;
        if (item->preview_row)
            ui->launcher_preview(ui->app_icon_context, item->preview_row - 1, NULL, &preview_name, NULL);
        const pxsys_string_t title = app != NULL ? localized_app_name(ui, app)
            : pxsys_string_from_cstr(preview_name && *preview_name ? preview_name : item->app_id);
        const size_t length = LV_MIN(title.size, sizeof(name) - 1u);
        memcpy(name, title.data, length);
        name[length] = '\0';
        launcher_decorate_tile(ui, item, name);
    }
    ui->launcher_updating = 0;
}

static void launcher_update_window(pxsys_reference_lvgl_t* ui) {
    const size_t page = ui->launcher_page;
    launcher_set_window(ui, (page ? page - 1u : 0u) * LAUNCHER_PER_PAGE,
        LV_MIN(ui->launcher_count, (page + 2u) * LAUNCHER_PER_PAGE));
}

#if LV_USE_SNAPSHOT
static void rasterize_icon(lv_obj_t* image, pxsys_reference_lvgl_app_icon_t* icon, lv_obj_t* marker);
#endif

static size_t launcher_load_icons(pxsys_reference_lvgl_t* ui, size_t page,
                                  size_t distance, size_t remaining, bool cache_only) {
    const size_t per_page = PXSYS_REFERENCE_UI_LAUNCHER_COLUMNS *
                            PXSYS_REFERENCE_UI_LAUNCHER_ROWS;
    pxsys_app_registry_t* registry = pxsys_standard_system_apps(ui->system);
    const size_t first = (page > distance ? page - distance : 0) * per_page;
    const size_t end = LV_MIN(ui->launcher_count, (page + distance + 1u) * per_page);
    for (size_t i = first; i < end && remaining != 0; ++i) {
        launcher_item_t* item = launcher_item_at(ui, i);
        if (item->icon_marker == NULL || item->icon_attempted) continue;
        item->icon_attempted = 1;
#if LV_USE_SNAPSHOT
        /* The platform draws its own Settings and Files icons. */
        if (ui->launcher_poll && item->system_app) continue;
#endif
        --remaining;
        const pxsys_app_descriptor_t* app = pxsys_app_registry_find(registry, &item->identity);
        bool cached = false;
#if LV_USE_SNAPSHOT
        if (!item->system_app && ui->launcher_poll && !cache_only) {
            const int32_t size = lv_obj_get_style_width(item->icon_marker, 0);
            const uint8_t* pixels = NULL;
            int status = size > 0 && size <= 64
                ? ui->launcher_poll(ui->app_icon_context, app, item->preview_row, (uint32_t)size, &pixels)
                : -1;
            if (status == 0) {
                item->icon_attempted = 0;
                return 0;
            }
            if (status < 0 || !pixels) continue;
            lv_draw_buf_t* buf = launcher_buffer(ui, item, (uint32_t)size);
            if (!buf) continue;
            for (int32_t y = 0; y < size; ++y)
                memcpy(buf->data + y * buf->header.stride, pixels + y * size * 4, (size_t)size * 4);
            item->icon = (pxsys_reference_lvgl_app_icon_t){buf,
                ui->launcher_pool ? release_pool_slot : release_icon_raster, buf};
            cached = true;
        } else if ((item->preview_row || (app && ui->launcher_raster)) && !item->system_app) {
            int32_t size = lv_obj_get_style_width(item->icon_marker, 0);
            if (size > 0 && size <= 128) {
                lv_draw_buf_t* buf = launcher_buffer(ui, item, (uint32_t)size);
                if (buf && (item->preview_row
                        ? ui->launcher_preview(ui->app_icon_context, item->preview_row - 1, NULL, NULL, buf)
                        : ui->launcher_raster(ui->app_icon_context, app, buf, false))) {
                    item->icon = (pxsys_reference_lvgl_app_icon_t){buf,
                        ui->launcher_pool ? release_pool_slot : release_icon_raster, buf};
                    cached = true;
                } else if (buf && !ui->launcher_pool) lv_draw_buf_destroy(buf);
            }
        }
#endif
        if (!cached && cache_only && !item->preview_row) {
            item->icon_attempted = 0; /* normal idle loader handles PNG misses */
            continue;
        }
        if (!cached && (item->preview_row || app == NULL ||
            !ui->resolve_app_icon(ui->app_icon_context, app, &item->icon))) {
            memset(&item->icon, 0, sizeof(item->icon));
            continue;
        }
        if (item->icon.source == NULL) continue;
        lv_obj_t* marker = item->icon_marker;
#if LV_USE_SNAPSHOT
        if (ui->launcher_poll && cached) {
            lv_obj_invalidate(marker);
            continue;
        }
#endif
        lv_obj_clean(marker);
        launcher_fill_icon(ui, marker, item, lv_obj_get_style_width(marker, 0));
#if LV_USE_SNAPSHOT
        /* Replace a downscaled source before it reaches the next scroll
         * frame, while only one icon's source and thumbnail coexist. */
        if (!cached) {
            rasterize_icon(lv_obj_get_child(marker, 0), &item->icon,
                           (ui->launcher_thumbnail_bytes || ui->launcher_raster) ? marker : NULL);
            if (ui->launcher_raster && !item->system_app && item->icon.release == release_icon_raster)
                (void)ui->launcher_raster(ui->app_icon_context, app, item->icon.release_context, true);
        }
#endif
    }
    if (ui->launcher_page_ready && !page && !distance) {
        size_t count = 0;
        bool preview = false;
        for (size_t i = first; i < end; ++i) {
            const launcher_item_t* item = launcher_item_at(ui, i);
            if (item->system_app) continue;
            if (!item->icon.source) return remaining;
            ++count;
            preview |= item->preview_row != 0;
        }
        if (count) ui->launcher_page_ready(count, preview);
    }
    return remaining;
}

#if LV_USE_SNAPSHOT
static void rasterize_icon(lv_obj_t* image, pxsys_reference_lvgl_app_icon_t* icon, lv_obj_t* marker) {
    if (image == NULL || !lv_obj_has_class(image, &lv_image_class)) return;
    lv_obj_update_layout(image);
    const int32_t width = lv_obj_get_width(image);
    const int32_t height = lv_obj_get_height(image);
    if (width <= 0 || height <= 0 || width > 128 || height > 128 ||
        (marker == NULL && lv_image_get_scale(image) >= LV_SCALE_NONE))
        return;
    /* Icons use CONTAIN and an alpha background. Rasterize at their desktop
     * size once so paging can blend native pixels without resampling a PNG. */
    /* The marker clips an upscaled image to the actual tile size. Taking a
     * snapshot of that image alone can include a much larger transform margin. */
    lv_draw_buf_t* raster = lv_snapshot_take(marker ? marker : image, LV_COLOR_FORMAT_ARGB8888);
    if (raster == NULL) return;
    if (raster->header.w != (uint32_t)width || raster->header.h != (uint32_t)height) {
        lv_draw_buf_destroy(raster);
        return;
    }
    lv_image_set_src(image, raster);
    if (icon->release != NULL)
        icon->release(icon->release_context);
    else
        lv_image_cache_drop(icon->source);
    *icon = (pxsys_reference_lvgl_app_icon_t){
        .source = raster, .release = release_icon_raster,
        .release_context = raster};
}
#endif

static void launcher_icons_idle(lv_timer_t* timer) {
    pxsys_reference_lvgl_t* ui = lv_timer_get_user_data(timer);
    if (ui->launcher_drag_item != NULL || status_interaction_active(ui) ||
        lv_obj_is_scrolling(ui->content)) return;
    /* Bring the visible page to its final appearance before prefetching
     * off-screen objects or opening any of their icon files. */
    if (ui->resolve_app_icon != NULL && launcher_load_icons(ui, ui->launcher_page, 0, 1, false) == 0) {
#if LV_USE_SNAPSHOT
        if (ui->launcher_thumbnail_bytes) lv_timer_set_period(timer, 16);
#endif
        return;
    }
#if LV_USE_SNAPSHOT
    if (ui->launcher_poll) lv_timer_set_period(timer, 12);
    else if (ui->launcher_thumbnail_bytes) lv_timer_set_period(timer, 32);
    if (ui->launcher_pool && ui->launcher_poll) {
        /* Split the neighboring label trees over idle ticks. In particular,
         * returning from an app must not create 16 offscreen tiles at once. */
        const size_t page = ui->launcher_page;
        const size_t left = (page ? page - 1u : 0) * LAUNCHER_PER_PAGE;
        const size_t right = LV_MIN(ui->launcher_count, (page + 2u) * LAUNCHER_PER_PAGE);
        if (ui->launcher_window_end < right)
            launcher_set_window(ui, ui->launcher_window_first,
                                LV_MIN(ui->launcher_window_end + 2u, right));
        else if (ui->launcher_window_first > left)
            launcher_set_window(ui, ui->launcher_window_first -
                LV_MIN(ui->launcher_window_first - left, 2u), ui->launcher_window_end);
        if (ui->launcher_window_first > left || ui->launcher_window_end < right) return;
    } else
#endif
        launcher_update_window(ui);
    if (ui->resolve_app_icon == NULL) {
        lv_timer_pause(timer);
        return;
    }
    /* Give adjacent pages priority before warming the rest of a small
     * catalog. Bind at most one new raster per idle tick. */
    if (launcher_load_icons(ui, ui->launcher_page, 1, 1, false) == 0)
        return;
#if LV_USE_SNAPSHOT
    if (ui->launcher_pool && ui->launcher_poll && !ui->launcher_preview_active) {
        /* Grow the window one tile at a time, and only while idle. */
        if (ui->launcher_window_end < ui->launcher_count)
            launcher_set_window(ui, ui->launcher_window_first, ui->launcher_window_end + 1);
        else if (ui->launcher_window_first)
            launcher_set_window(ui, ui->launcher_window_first - 1, ui->launcher_window_end);
        if (!launcher_load_icons(ui, ui->launcher_page, ui->launcher_count, 1, false)) return;
        if (ui->launcher_window_first || ui->launcher_window_end < ui->launcher_count) return;
    }
    if (ui->launcher_poll) ui->launcher_poll(ui->app_icon_context, NULL, 0, 0, NULL);
#endif
    lv_timer_pause(timer);
}

static void launcher_load_visible_icons(pxsys_reference_lvgl_t* ui) {
    if (ui->content == NULL || !ui->content_active ||
        ui->rendered_view_key != (uint32_t)REFERENCE_PAGE_HOME + 1u) return;
    const size_t per_page = PXSYS_REFERENCE_UI_LAUNCHER_COLUMNS *
                            PXSYS_REFERENCE_UI_LAUNCHER_ROWS;
    /* Complete the cached page in one frame, including the handover to
     * live entries. Do not synchronously open any package on a miss. */
    if (ui->launcher_prefill && ui->resolve_app_icon)
        launcher_load_icons(ui, ui->launcher_page, 0, per_page, true);
    if (ui->launcher_count > per_page ||
        (ui->launcher_count != 0 && ui->resolve_app_icon != NULL))
        ui->launcher_icon_timer = lv_timer_create(launcher_icons_idle, 32, ui);
    if (ui->launcher_icon_timer == NULL && ui->resolve_app_icon != NULL)
        launcher_load_icons(ui, ui->launcher_page, 0, per_page, false);
}

static void release_launcher_icons(pxsys_reference_lvgl_t* ui) {
    size_t index;
    if (ui->launcher_styles_ready) {
        lv_style_reset(&ui->launcher_tile_style);
        lv_style_reset(&ui->launcher_press_style);
        ui->launcher_styles_ready = 0;
    }
    if (ui->launcher_edit_style_ready) {
        lv_style_reset(&ui->launcher_edit_style);
        ui->launcher_edit_style_ready = 0;
    }
    if (ui->launcher_icon_timer != NULL) {
        lv_timer_delete(ui->launcher_icon_timer);
        ui->launcher_icon_timer = NULL;
    }
    if (ui->launcher_gear != NULL) {
        lv_image_cache_drop(ui->launcher_gear);
        lv_draw_buf_destroy(ui->launcher_gear);
        ui->launcher_gear = NULL;
    }
    for (index = 0; index < ui->launcher_count; ++index) {
        pxsys_reference_lvgl_app_icon_t* icon = &ui->launcher_items[index].icon;
        if (icon->release != NULL) icon->release(icon->release_context);
        memset(icon, 0, sizeof(*icon));
    }
#if LV_USE_SNAPSHOT
    if (ui->launcher_poll && ui->launcher_count)
        ui->launcher_poll(ui->app_icon_context, NULL, 0, 0, NULL);
    if (ui->launcher_pool) {
        ui->allocator.release(ui->allocator.context, ui->launcher_pool);
        ui->launcher_pool = NULL;
    }
#endif
    ui->launcher_count = 0;
    ui->launcher_slots = NULL;
    ui->launcher_keep_tiles = 0;
    ui->launcher_window_first = ui->launcher_window_end = 0;
    if (ui->launcher_items != NULL) {
        ui->allocator.release(ui->allocator.context, ui->launcher_items);
        ui->launcher_items = NULL;
    }
}

static int radio_has_explicit_capabilities(
    const pxsys_system_status_snapshot_t* status) {
    return status->wifi_supported || status->cellular_supported;
}

#if PXSYS_REFERENCE_UI_WIFI || PXSYS_REFERENCE_UI_CELLULAR
static int radio_supported(const pxsys_reference_lvgl_t* ui,
                           pxsys_network_type_t network) {
    if (radio_has_explicit_capabilities(&ui->system_status)) {
        return network == PXSYS_NETWORK_WIFI
                   ? ui->system_status.wifi_supported
                   : ui->system_status.cellular_supported;
    }
    return ui->system_status.network_type == network;
}

#endif

static int radio_enabled(const pxsys_reference_lvgl_t* ui,
                         pxsys_network_type_t network) {
    if (radio_has_explicit_capabilities(&ui->system_status)) {
        return network == PXSYS_NETWORK_WIFI
                   ? ui->system_status.wifi_enabled
                   : ui->system_status.cellular_enabled;
    }
    return ui->system_status.network_type == network;
}

static int radio_connected(const pxsys_reference_lvgl_t* ui,
                           pxsys_network_type_t network) {
    if (radio_has_explicit_capabilities(&ui->system_status)) {
        return network == PXSYS_NETWORK_WIFI
                   ? ui->system_status.wifi_connected
                   : ui->system_status.cellular_connected;
    }
    return ui->system_status.network_type == network &&
           ui->system_status.network_connected;
}

#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS || PXSYS_REFERENCE_UI_WIFI || PXSYS_REFERENCE_UI_CELLULAR
static uint8_t radio_signal_level(const pxsys_reference_lvgl_t* ui,
                                  pxsys_network_type_t network) {
    if (radio_has_explicit_capabilities(&ui->system_status)) {
        return network == PXSYS_NETWORK_WIFI
                   ? ui->system_status.wifi_signal_level
                   : ui->system_status.cellular_signal_level;
    }
    return ui->system_status.network_type == network
               ? ui->system_status.network_signal_level : 0;
}
#endif

static int settings_role_available(pxsys_reference_lvgl_t* ui,
                                   const char* role) {
    const pxsys_app_descriptor_t* app;
    return role != NULL &&
           pxsys_role_resolve(pxsys_standard_system_roles(ui->system),
                              pxsys_string_from_cstr(role), &app) ==
               PXSYS_STATUS_OK;
}

static lv_obj_t* make_settings_row(pxsys_reference_lvgl_t* ui,
                                   const pxsys_reference_layout_t* layout,
                                   lv_obj_t* section, const char* symbol,
                                   pxsys_color_token_t icon_color,
                                   const char* title, const char* subtitle,
                                   lv_event_cb_t clicked, void* user_data);
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS && (PXSYS_REFERENCE_UI_WIFI || PXSYS_REFERENCE_UI_CELLULAR)
static void wifi_settings_clicked(lv_event_t* event);
#endif

static void settings_action_clicked(lv_event_t* event) {
    settings_action_t* action =
        (settings_action_t*)lv_event_get_user_data(event);
    if (action == NULL || !ui_valid(action->ui) || action->role == NULL) return;
    (void)open_role(action->ui, action->role);
}

#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
static void performance_switch_changed(lv_event_t* event) {
    performance_control_t* control =
        (performance_control_t*)lv_event_get_user_data(event);
    lv_obj_t* toggle = lv_event_get_current_target(event);
    const bool enabled = toggle != NULL &&
        lv_obj_has_state(toggle, LV_STATE_CHECKED);
    if (control == NULL || !ui_valid(control->ui) ||
        control->ui->performance_set == NULL ||
        !control->ui->performance_set(control->ui->performance_context,
                                      control->option, enabled)) {
        if (toggle != NULL) {
            if (enabled) lv_obj_remove_state(toggle, LV_STATE_CHECKED);
            else lv_obj_add_state(toggle, LV_STATE_CHECKED);
        }
    } else if (control->option == PXSYS_REFERENCE_PXADB_LAN ||
               (control->option == PXSYS_REFERENCE_PXADB &&
                control->ui->pxadb_lan_endpoint != NULL)) {
        rebuild(control->ui);
    }
}

static void make_performance_setting(
    pxsys_reference_lvgl_t* ui, const pxsys_reference_layout_t* layout,
    lv_obj_t* section, pxsys_reference_performance_option_t option,
    const char* title, const char* subtitle, performance_control_t* control) {
    lv_obj_t* row = make_settings_row(ui, layout, section, LV_SYMBOL_SETTINGS,
                                      PXSYS_COLOR_SECONDARY, title, subtitle,
                                      NULL, NULL);
    lv_obj_t* toggle = lv_switch_create(row);
    lv_obj_set_size(toggle, ui_px(ui, 42), ui_px(ui, 24));
    lv_obj_align(toggle, LV_ALIGN_RIGHT_MID, -10, 0);
    lv_obj_set_style_bg_color(toggle, color_token(ui, PXSYS_COLOR_BORDER),
                              LV_PART_MAIN);
    lv_obj_set_style_bg_color(toggle, color_token(ui, PXSYS_COLOR_ACCENT),
                              LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(toggle, color_token(ui, PXSYS_COLOR_ON_ACCENT),
                              LV_PART_KNOB);
    if (ui->performance_get != NULL &&
        ui->performance_get(ui->performance_context, option))
        lv_obj_add_state(toggle, LV_STATE_CHECKED);
    control->ui = ui;
    control->option = option;
    lv_obj_add_event_cb(toggle, performance_switch_changed,
                        LV_EVENT_VALUE_CHANGED, control);
}

#endif

static int32_t page_row_gap(const pxsys_reference_lvgl_t* ui,
                            const pxsys_reference_layout_t* layout) {
    return ui_px(ui, layout->size_class == PXSYS_UI_SIZE_COMPACT ? 8 : 12);
}

static void page_scroll_begin(lv_event_t* event) {
    lv_indev_t* device = lv_indev_active();
    if (device == NULL || lv_indev_get_type(device) != LV_INDEV_TYPE_POINTER ||
        lv_event_get_param(event) != NULL)
        return;
    lv_obj_t* content = lv_event_get_current_target(event);
    lv_timer_t* refresh = lv_display_get_refr_timer(lv_obj_get_display(content));
    if (refresh != NULL) lv_timer_ready(refresh);
}

static void page_content_init(pxsys_reference_lvgl_t* ui,
                              const pxsys_reference_layout_t* layout) {
    lv_obj_set_layout(ui->content, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(ui->content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(ui->content, page_row_gap(ui, layout), 0);
    lv_obj_set_style_pad_bottom(ui->content,
        LV_MAX(ui_px(ui, 10), lv_obj_get_style_pad_bottom(ui->content, 0)), 0);
    pxsys_lvgl_add_flags(ui->content,
                    LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(ui->content, LV_DIR_VER);
    lv_obj_set_scroll_elastic(ui->content, false);
    lv_obj_set_scrollbar_mode(ui->content, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_add_event_cb(ui->content, page_scroll_begin, LV_EVENT_SCROLL_BEGIN, NULL);
}

static pxa_lvgl_page_header_style_t reference_page_header_style(
    const pxsys_reference_lvgl_t* ui, const lv_font_t* title_font) {
    return (pxa_lvgl_page_header_style_t){
        .foreground = color_token(ui, PXSYS_COLOR_TEXT_PRIMARY),
        .action_background = color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_HIGH),
        .action_pressed_background = color_token(ui, PXSYS_COLOR_PRIMARY_CONTAINER),
        .title_font = title_font,
        .action_size = ui_px(ui, 38),
        .gap = ui_px(ui, 10),
    };
}

#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
static lv_obj_t* make_settings_header_action(pxsys_reference_lvgl_t* ui,
        lv_obj_t* parent, const char* symbol, uint32_t codepoint,
        lv_event_cb_t clicked) {
    const pxa_lvgl_page_header_style_t style = reference_page_header_style(ui, NULL);
    lv_obj_t* button = pxa_lvgl_page_header_action_create(parent, &style, clicked, ui);
    lv_obj_t* label = make_label(button, symbol, typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
                                style.foreground);
    center_symbol(label, codepoint);
    return button;
}
#endif

enum { SETTINGS_CARD_INSET = 3, SETTINGS_ROW_INSET = 10 };

static void make_settings_heading(pxsys_reference_lvgl_t* ui, lv_obj_t* parent, const char* title) {
    lv_obj_t* label = make_label(parent, title, typography_font(ui, PXSYS_TYPOGRAPHY_LABEL),
                                 color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
    lv_obj_set_width(label, LV_PCT(100));
    lv_obj_set_style_pad_left(label, ui_px(ui, SETTINGS_CARD_INSET) + ui_px(ui, SETTINGS_ROW_INSET), 0);
}

static lv_obj_t* make_settings_section(pxsys_reference_lvgl_t* ui,
                                       lv_obj_t* parent, const char* title) {
    if (title != NULL) {
        lv_obj_t* group = lv_obj_create(parent);
        style_plain(group);
        lv_obj_set_width(group, LV_PCT(100));
        lv_obj_set_height(group, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(group, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(group, ui_px(ui, 5), 0);
        make_settings_heading(ui, group, title);
        parent = group;
    }
    lv_obj_t* section = lv_obj_create(parent);
    style_plain(section);
    lv_obj_set_width(section, LV_PCT(100));
    lv_obj_set_height(section, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(section, color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_LOW), 0);
    lv_obj_set_style_bg_opa(section, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(section, ui_px(ui, 8), 0);
    lv_obj_set_style_pad_all(section, ui_px(ui, SETTINGS_CARD_INSET), 0);
    /* Rows stay inside the section bounds, so clipping every child through a
     * rounded mask only adds software blending work while the list scrolls. */
    lv_obj_set_style_clip_corner(section, false, 0);
    lv_obj_set_flex_flow(section, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(section, 0, 0);
    if (parent == ui->content &&
        (ui->active_page == REFERENCE_PAGE_FILE_MANAGER ||
         ui->active_page == REFERENCE_PAGE_APP_MANAGER ||
         ui->active_page == REFERENCE_PAGE_INPUT_METHOD_APPS))
        ui->page_opaque_section = section;
    return section;
}

static void make_cellular_glyph(lv_obj_t* parent, int32_t x, int32_t y,
                                lv_color_t color) {
    uint8_t index;
    for (index = 0; index < 4; ++index) {
        const int32_t bar_height = 5 + (int32_t)index * 3;
        lv_obj_t* bar = lv_obj_create(parent);
        style_plain(bar);
        lv_obj_set_pos(bar, x + (int32_t)index * 4, y + 14 - bar_height);
        lv_obj_set_size(bar, 3, bar_height);
        lv_obj_set_style_radius(bar, 2, 0);
        lv_obj_set_style_bg_color(bar, color, 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    }
}

static lv_color_t settings_divider_color(const pxsys_reference_lvgl_t* ui) {
    const lv_color_t outline = color_token(ui, PXSYS_COLOR_OUTLINE_VARIANT);
    return ui->theme.contrast == PXSYS_CONTRAST_HIGH ? outline :
        lv_color_mix(outline, color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_LOW), LV_OPA_60);
}

static void apply_settings_row_styles(pxsys_reference_lvgl_t* ui, lv_obj_t* row) {
    if (!ui->settings_row_styles_initialized) {
        const int32_t padding = ui_px(ui, SETTINGS_ROW_INSET);
        lv_style_t* normal = &ui->settings_row_style;
        lv_style_init(normal);
        lv_style_set_width(normal, LV_PCT(100));
        lv_style_set_pad_hor(normal, padding);
        lv_style_set_pad_ver(normal, 0);
        lv_style_set_pad_column(normal, padding);
        lv_style_set_layout(normal, LV_LAYOUT_FLEX);
        lv_style_set_flex_flow(normal, LV_FLEX_FLOW_ROW);
        lv_style_set_flex_main_place(normal, LV_FLEX_ALIGN_START);
        lv_style_set_flex_cross_place(normal, LV_FLEX_ALIGN_CENTER);
        lv_style_set_flex_track_place(normal, LV_FLEX_ALIGN_CENTER);
        /* Straight separators avoid rounded-border blending during scroll. */
        lv_style_set_radius(normal, 0);
        lv_style_set_bg_opa(normal, LV_OPA_TRANSP);
        lv_style_set_border_width(normal, 1);
        lv_style_set_border_side(normal, LV_BORDER_SIDE_TOP);
        lv_style_set_border_color(normal, settings_divider_color(ui));

        lv_style_t* pressed = &ui->settings_row_pressed_style;
        lv_style_init(pressed);
        lv_style_set_radius(pressed, ui_px(ui, 8));
        lv_style_set_bg_color(pressed, color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_HIGH));
        lv_style_set_bg_opa(pressed, LV_OPA_COVER);
        lv_style_set_border_width(pressed, 0);
        ui->settings_row_styles_initialized = true;
    }
    lv_obj_add_style(row, &ui->settings_row_style, LV_PART_MAIN);
    lv_obj_add_style(row, &ui->settings_row_pressed_style, LV_STATE_PRESSED);
    if (lv_obj_get_child_count(lv_obj_get_parent(row)) == 1)
        lv_obj_set_style_border_side(row, LV_BORDER_SIDE_NONE, LV_PART_MAIN);
    pxsys_lvgl_remove_flags(row, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
}

static void release_settings_row_styles(pxsys_reference_lvgl_t* ui) {
    if (!ui->settings_row_styles_initialized) return;
    /* Rows borrow these styles until the old view has been deleted. */
    lv_style_reset(&ui->settings_row_style);
    lv_style_reset(&ui->settings_row_pressed_style);
    ui->settings_row_styles_initialized = false;
}

static settings_row_metrics_t settings_row_metrics(
    const pxsys_reference_lvgl_t* ui, const pxsys_reference_layout_t* layout,
    bool has_subtitle) {
    settings_row_metrics_t metrics;
    metrics.title_font = typography_font(ui, PXSYS_TYPOGRAPHY_BODY);
    metrics.subtitle_font = typography_font(ui, PXSYS_TYPOGRAPHY_CAPTION);
    metrics.title_height = (metrics.title_font ? metrics.title_font : LV_FONT_DEFAULT)->line_height;
    metrics.subtitle_height = (metrics.subtitle_font ? metrics.subtitle_font : LV_FONT_DEFAULT)->line_height;
    metrics.subtitle_top = metrics.title_height + ui_px(ui, 3);
    metrics.text_height = has_subtitle ? metrics.subtitle_top + metrics.subtitle_height
                                       : metrics.title_height;
    const bool compact = layout->size_class == PXSYS_UI_SIZE_COMPACT;
    metrics.height = LV_MAX(ui_px(ui, compact ? 46 : 50), metrics.text_height + ui_px(ui, 12));
    metrics.icon_size = ui_px(ui, compact ? 28 : 30);
    return metrics;
}

static pxsys_color_token_t settings_badge_ink(pxsys_color_token_t role) {
    switch (role) {
        case PXSYS_COLOR_PRIMARY: return PXSYS_COLOR_ON_PRIMARY;
        case PXSYS_COLOR_SECONDARY: return PXSYS_COLOR_ON_SECONDARY;
        case PXSYS_COLOR_TERTIARY: return PXSYS_COLOR_ON_TERTIARY;
        default: return role;
    }
}

static lv_obj_t* build_settings_row_contents(pxsys_reference_lvgl_t* ui, lv_obj_t* row,
                                             const settings_row_metrics_t* metrics,
                                             const char* symbol, lv_event_cb_t draw_icon,
                                             pxsys_color_token_t icon_color,
                                             const char* title, const char* subtitle,
                                             bool wrap_subtitle) {
    lv_obj_t* icon_background = NULL;
    const int32_t icon_size = metrics->icon_size;
    const bool badge = ui->active_page != REFERENCE_PAGE_FILE_MANAGER &&
                       ui->active_page != REFERENCE_PAGE_APP_MANAGER &&
                       ui->active_page != REFERENCE_PAGE_INPUT_METHOD_APPS;
    const pxsys_color_token_t ink_role = badge && ui->theme.effective_scheme == PXSYS_COLOR_SCHEME_LIGHT
        ? settings_badge_ink(icon_color) : icon_color;
    const lv_color_t ink = color_token(ui, ink_role);
    if (symbol != NULL) {
        const lv_font_t* font = metrics->title_font ? metrics->title_font : LV_FONT_DEFAULT;
        icon_background = make_label(row, symbol, font, ink);
        if (*symbol) center_settings_symbol(icon_background, symbol, icon_size);
    } else if (draw_icon != NULL || ui->active_page != REFERENCE_PAGE_DEVICE_INFO) {
        icon_background = lv_obj_create(row);
        style_plain(icon_background);
        if (draw_icon != NULL) {
            lv_obj_set_style_text_color(icon_background, ink, 0);
            lv_obj_add_event_cb(icon_background, draw_icon, LV_EVENT_DRAW_MAIN_END, NULL);
        } else {
            make_cellular_glyph(icon_background, (icon_size - 15) / 2,
                                (icon_size - 14) / 2, ink);
        }
    }
    if (icon_background != NULL) {
        lv_obj_set_size(icon_background, icon_size, icon_size);
        lv_obj_set_style_min_width(icon_background, icon_size, 0);
        if (badge) {
            const lv_color_t tone = color_token(ui, icon_color);
            const lv_color_t surface = color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_LOW);
            const lv_opa_t strength = ink_role == icon_color ? LV_OPA_20 :
                ui->theme.contrast == PXSYS_CONTRAST_HIGH ? LV_OPA_COVER : LV_OPA_90;
            lv_obj_set_style_radius(icon_background, ui_px(ui, 8), 0);
            const lv_color_t background = icon_color == PXSYS_COLOR_TEXT_SECONDARY
                ? color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER) : lv_color_mix(tone, surface, strength);
            lv_obj_set_style_bg_color(icon_background, background, 0);
            lv_obj_set_style_bg_opa(icon_background, LV_OPA_COVER, 0);
        }
    }
    lv_obj_t* text = lv_obj_create(row);
    style_plain(text);
    lv_obj_set_width(text, 0);
    lv_obj_set_height(text, wrap_subtitle ? LV_SIZE_CONTENT : metrics->text_height);
    lv_obj_set_flex_grow(text, 1);
    lv_obj_t* label = make_label(text, title, metrics->title_font,
                                 color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
    lv_obj_set_size(label, LV_PCT(100), metrics->title_height);
    if (subtitle != NULL) {
        label = make_label(text, subtitle, metrics->subtitle_font,
                           color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
        lv_obj_set_size(label, LV_PCT(100), metrics->subtitle_height);
        lv_obj_set_y(label, metrics->subtitle_top);
        if (wrap_subtitle) {
            lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
            lv_obj_set_height(label, LV_SIZE_CONTENT);
        }
        return label;
    }
    return NULL;
}

static lv_obj_t* make_settings_row_with_detail(
    pxsys_reference_lvgl_t* ui, const pxsys_reference_layout_t* layout,
    lv_obj_t* section, const char* symbol, lv_event_cb_t draw_icon, pxsys_color_token_t icon_color,
    const char* title, const char* subtitle, lv_event_cb_t clicked,
    void* user_data, lv_obj_t** detail) {
    const settings_row_metrics_t metrics = settings_row_metrics(ui, layout, subtitle != NULL);
    const bool wrap_subtitle = ui->active_page == REFERENCE_PAGE_DEVICE_INFO && subtitle != NULL;
    lv_obj_t* row = lv_obj_create(section);
    navigation_tag_focus(row, title);
    apply_settings_row_styles(ui, row);
    lv_obj_set_height(row, wrap_subtitle ? LV_SIZE_CONTENT : metrics.height);
    if (wrap_subtitle) {
        lv_obj_set_style_min_height(row, metrics.height, 0);
        lv_obj_set_style_pad_ver(row, ui_px(ui, 6), 0);
    }
    if (clicked != NULL) {
        pxsys_lvgl_add_flags(row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(row, clicked, LV_EVENT_CLICKED, user_data);
    }
    lv_obj_t* label = build_settings_row_contents(
        ui, row, &metrics, symbol, draw_icon, icon_color, title, subtitle, wrap_subtitle);
    if (detail != NULL) *detail = label;
    return row;
}

static lv_obj_t* make_settings_row(pxsys_reference_lvgl_t* ui,
                                   const pxsys_reference_layout_t* layout,
                                   lv_obj_t* section, const char* symbol,
                                   pxsys_color_token_t icon_color,
                                   const char* title, const char* subtitle,
                                   lv_event_cb_t clicked, void* user_data) {
    return make_settings_row_with_detail(ui, layout, section, symbol, NULL, icon_color,
                                         title, subtitle, clicked, user_data, NULL);
}

static void draw_settings_indicator(lv_event_t* event) {
    lv_obj_t* object = lv_event_get_current_target(event);
    lv_area_t box;
    lv_obj_get_coords(object, &box);
    const pxa_lvgl_symbol_t symbol = lv_event_get_user_data(event) ? PXA_LVGL_SYMBOL_CHECK : PXA_LVGL_SYMBOL_RIGHT;
    pxa_lvgl_draw_symbol(lv_event_get_layer(event), &box, (lv_area_get_width(&box)*3+2)/4,
                         symbol, lv_obj_get_style_text_color(object, 0));
}

static lv_obj_t* make_settings_indicator(pxsys_reference_lvgl_t* ui, lv_obj_t* row, bool check) {
    lv_obj_t* object = lv_obj_create(row);
    lv_obj_remove_style_all(object);
    pxsys_lvgl_remove_flags(object, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    const int32_t size = ui_px(ui, 16);
    lv_obj_set_size(object, size, size);
    lv_obj_set_style_text_color(object, color_token(ui, check ? PXSYS_COLOR_ACCENT : PXSYS_COLOR_TEXT_SECONDARY), 0);
    lv_obj_add_event_cb(object, draw_settings_indicator, LV_EVENT_DRAW_MAIN, check ? ui : NULL);
    return object;
}

static void add_settings_chevron(pxsys_reference_lvgl_t* ui, lv_obj_t* row) {
    make_settings_indicator(ui, row, false);
}

static int add_settings_role(pxsys_reference_lvgl_t* ui,
                             const pxsys_reference_layout_t* layout,
                             lv_obj_t* section, size_t action_index,
                             const char* role, const char* symbol,
                             pxsys_color_token_t icon_color,
                             const char* title, const char* subtitle) {
    lv_obj_t* row;
    settings_action_t* action;
    if (action_index >= REFERENCE_SETTINGS_ACTION_COUNT ||
        !settings_role_available(ui, role))
        return 0;
    action = &ui->settings_actions[action_index];
    action->ui = ui;
    action->role = role;
    row = make_settings_row(ui, layout, section, symbol, icon_color, title,
                            subtitle, settings_action_clicked, action);
    navigation_tag_focus(row, role);
    add_settings_chevron(ui, row);
    return 1;
}

#if PXSYS_REFERENCE_UI_WIFI || PXSYS_REFERENCE_UI_CELLULAR || REFERENCE_BT_SETTINGS
static lv_obj_t* make_settings_switch(pxsys_reference_lvgl_t* ui, lv_obj_t* row) {
    lv_obj_t* toggle = lv_switch_create(row);
    lv_obj_set_size(toggle, ui_px(ui, 42), ui_px(ui, 24));
    lv_obj_align(toggle, LV_ALIGN_RIGHT_MID, -10, 0);
    lv_obj_set_style_bg_color(toggle, color_token(ui, PXSYS_COLOR_BORDER),
                              LV_PART_MAIN);
    lv_obj_set_style_bg_color(toggle, color_token(ui, PXSYS_COLOR_ACCENT),
                              LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(toggle,
                              color_token(ui, PXSYS_COLOR_ON_ACCENT),
                              LV_PART_KNOB);
    return toggle;
}
#endif

#if PXSYS_REFERENCE_UI_WIFI || PXSYS_REFERENCE_UI_CELLULAR
#if PXSYS_REFERENCE_UI_WIFI
static const char* wifi_connected_ssid(pxsys_reference_lvgl_t* ui,
                                      char ssid[PXSYS_REFERENCE_WIFI_SSID_MAX]) {
    if (radio_connected(ui, PXSYS_NETWORK_WIFI) && ui->wifi_current != NULL &&
        ui->wifi_current(ui->wifi_context, ssid, PXSYS_REFERENCE_WIFI_SSID_MAX) && ssid[0] != '\0')
        return ssid;
    return NULL;
}
#endif

static void settings_network_row_refresh(pxsys_reference_lvgl_t* ui, size_t index) {
    settings_network_row_t* row = &ui->settings_network_rows[index];
    if (row->toggle == NULL) return;
    const pxsys_network_type_t network = ui->network_controls[index].network;
    const bool enabled = radio_enabled(ui, network);
    const char* detail = NULL;
#if PXSYS_REFERENCE_UI_WIFI
    char ssid[PXSYS_REFERENCE_WIFI_SSID_MAX] = {0};
    if (network == PXSYS_NETWORK_WIFI)
        detail = ui->wifi_join_ssid[0] ? translated(ui, "settings.wifi.connecting", "Connecting…")
                                       : wifi_connected_ssid(ui, ssid);
#endif
    if (detail == NULL) {
        detail = radio_connected(ui, network) ? translated(ui, "state.connected", "Connected")
            : enabled ? translated(ui, "state.on", "On") : translated(ui, "state.off", "Off");
    }
    lv_obj_set_state(row->toggle, LV_STATE_CHECKED, enabled);
    if (strcmp(lv_label_get_text(row->detail), detail) != 0)
        lv_label_set_text(row->detail, detail);
}

static void network_switch_changed(lv_event_t* event) {
    network_control_t* control =
        (network_control_t*)lv_event_get_user_data(event);
    lv_obj_t* toggle = lv_event_get_current_target(event);
    uint8_t enabled;
    pxsys_status_t status;
    if (control == NULL || !ui_valid(control->ui) || toggle == NULL) return;
    enabled = lv_obj_has_state(toggle, LV_STATE_CHECKED) ? 1 : 0;
    status = pxsys_system_status_service_set_network_enabled(
        pxsys_standard_system_status(control->ui->system), control->network,
        enabled);
    if (status != PXSYS_STATUS_OK) {
        if (enabled)
            lv_obj_remove_state(toggle, LV_STATE_CHECKED);
        else
            lv_obj_add_state(toggle, LV_STATE_CHECKED);
    }
}

#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
static void set_live_wifi_icon(pxsys_reference_lvgl_t* ui, lv_obj_t* row);
#endif

static void make_network_setting(pxsys_reference_lvgl_t* ui,
                                 const pxsys_reference_layout_t* layout,
                                 lv_obj_t* section,
                                 pxsys_network_type_t network,
                                 settings_action_t* details) {
    const size_t index = network == PXSYS_NETWORK_WIFI ? 0u : 1u;
    settings_network_row_t* widgets = &ui->settings_network_rows[index];
    network_control_t* control = &ui->network_controls[index];
    lv_event_cb_t clicked = details == NULL ? NULL : settings_action_clicked;
    void* clicked_context = details;
    const bool wifi = network == PXSYS_NETWORK_WIFI;
    const char* title = wifi ? translated(ui, "settings.wifi", "Wi-Fi")
                             : translated(ui, "settings.mobile", "Mobile network");
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    if (network == PXSYS_NETWORK_WIFI && ui->wifi_scan != NULL &&
        ui->wifi_connect != NULL) {
        clicked = wifi_settings_clicked;
        clicked_context = ui;
    }
#endif
    lv_obj_t* row = make_settings_row_with_detail(
        ui, layout, section, wifi ? (PXSYS_REFERENCE_UI_BUILTIN_SETTINGS ? "" : LV_SYMBOL_WIFI) : NULL, NULL, PXSYS_COLOR_ACCENT,
        title, "", clicked, clicked_context, &widgets->detail);
    if (layout->content.width < (uint32_t)ui_px(ui, 240)) {
        lv_obj_set_style_pad_hor(row, ui_px(ui, 8), 0);
        lv_obj_set_style_pad_column(row, ui_px(ui, 6), 0);
    }
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    if (network == PXSYS_NETWORK_WIFI) set_live_wifi_icon(ui, row);
#endif
    navigation_tag_focus(row, wifi ? "settings.wifi" : "settings.mobile");
    widgets->toggle = make_settings_switch(ui, row);
    control->ui = ui;
    control->network = network;
    settings_network_row_refresh(ui, index);
    lv_obj_add_event_cb(widgets->toggle, network_switch_changed,
                        LV_EVENT_VALUE_CHANGED, control);
}
#endif

static const pxsys_reference_language_t* current_language(
    const pxsys_reference_lvgl_t* ui) {
    size_t index;
    for (index = 0; index < ui->language_count; ++index) {
        const pxsys_reference_language_t* language = &ui->languages[index];
        if (language->locale.size == ui->locale.tag_size &&
            memcmp(language->locale.data, ui->locale.tag,
                   ui->locale.tag_size) == 0)
            return language;
    }
    return NULL;
}

static void language_selected(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    lv_obj_t* row = lv_event_get_current_target(event);
    size_t index;
    pxsys_locale_snapshot_t locale;
    if (!ui_valid(ui) || row == NULL) return;
    index = (size_t)(uintptr_t)lv_obj_get_user_data(row);
    if (index >= ui->language_count ||
        pxsys_locale_snapshot_init(&locale, ui->languages[index].locale) !=
            PXSYS_STATUS_OK)
        return;
    if (current_language(ui) == &ui->languages[index]) return;
    (void)pxsys_locale_service_update(
        pxsys_standard_system_locale(ui->system), &locale);
}

typedef struct {
    pxsys_reference_lvgl_t *ui;
    const pxsys_reference_layout_t *layout;
    lv_obj_t *list;
} input_method_list_t;
typedef struct { pxsys_reference_lvgl_t *ui; char identity[]; } input_method_row_t;
static void input_method_open(pxsys_reference_lvgl_t *ui);
static void input_method_notice(pxsys_reference_lvgl_t *ui,bool success);
static void input_method_row_deleted(lv_event_t *event) { lv_free(lv_event_get_user_data(event)); }
static void input_method_selected(lv_event_t *event) {
    input_method_row_t *row = lv_event_get_user_data(event);
    pxsys_reference_lvgl_t *ui=row->ui;
    if (ui->input_method_select && ui->input_method_select(ui->input_method_context,row->identity)) {
        rebuild(ui);
    } else input_method_notice(ui,false);
}
static void input_method_emit(void *context, const char *identity, pxsys_string_t name, bool selected) {
    input_method_list_t *list = context;
    if (!identity || !pxsys_display_text_validate(name,128)) return;
    size_t bytes = strlen(identity);
    input_method_row_t *data = lv_malloc(sizeof(*data)+bytes+1);
    if (!data) return;
    data->ui=list->ui; memcpy(data->identity,identity,bytes+1);
    lv_obj_t *row = make_settings_row(list->ui,list->layout,list->list,LV_SYMBOL_KEYBOARD,
        selected ? PXSYS_COLOR_ACCENT : PXSYS_COLOR_TEXT_SECONDARY,
        borrowed_text(list->ui,name),NULL,input_method_selected,data);
    if (!row) { lv_free(data); return; }
    if (selected)
        make_settings_indicator(list->ui, row, true);
    lv_obj_add_event_cb(row,input_method_row_deleted,LV_EVENT_DELETE,data);
}
static void language_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    ui->active_page = REFERENCE_PAGE_LANGUAGE;
    rebuild_page(ui);
}

static void build_language_page(pxsys_reference_lvgl_t* ui,
                                const pxsys_reference_layout_t* layout) {
    page_content_init(ui, layout);
    lv_obj_t* list = make_settings_section(ui, ui->content, NULL);
    size_t index;
    for (index = 0; index < ui->language_count; ++index) {
        const pxsys_reference_language_t* language = &ui->languages[index];
        int selected = language->locale.size == ui->locale.tag_size &&
                       memcmp(language->locale.data, ui->locale.tag,
                              ui->locale.tag_size) == 0;
        lv_obj_t* row = make_settings_row(
            ui, layout, list, LV_SYMBOL_EDIT, selected ? PXSYS_COLOR_ACCENT : PXSYS_COLOR_TEXT_SECONDARY,
            borrowed_text(ui, language->display_name),
            borrowed_text(ui, language->locale), language_selected, ui);
        lv_obj_set_user_data(row, (void*)(uintptr_t)index);
        lv_obj_set_style_bg_color(row, color_token(ui, PXSYS_COLOR_PRIMARY_CONTAINER), 0);
        lv_obj_set_style_bg_opa(row, selected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_radius(row, ui_px(ui, 12), 0);
        lv_obj_set_style_border_width(row, 0, 0);
        if (selected) make_settings_indicator(ui, row, true);
    }
}

static void input_method_notice(pxsys_reference_lvgl_t *ui,bool success) {
    pxsys_toast_message_t toast;
    pxsys_toast_message_init(&toast,pxsys_string_from_cstr(translated(ui,
        success?"input-method.saved":"input-method.failed",
        success?"Saved":"Could not save settings")));
    toast.tone=success?PXSYS_TOAST_SUCCESS:PXSYS_TOAST_ERROR;
    (void)pxsys_toast_service_post(pxsys_standard_system_toasts(ui->system),&toast);
}
static void input_method_manage_clicked(lv_event_t *event) {
    pxsys_reference_lvgl_t *ui=lv_event_get_user_data(event);
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    ui->active_page=REFERENCE_PAGE_INPUT_METHOD_APPS;
    ui->managed_apps_loaded=0;
    rebuild_page(ui);
#else
    (void)open_role(ui,PXSYS_ROLE_APP_MANAGER);
#endif
}
static void input_method_preferences_changed(lv_event_t *event) {
    pxsys_reference_lvgl_t *ui=lv_event_get_user_data(event);
    lv_obj_t *dropdown=lv_event_get_current_target(event);
    pxsys_reference_input_method_preferences_t previous={0},value;
    if (!ui->input_method_preferences ||
        !ui->input_method_preferences(ui->input_method_context,&previous,false)) return;
    value=previous;
    bool language=(uintptr_t)lv_obj_get_user_data(dropdown)!=0;
    uint16_t selected=lv_dropdown_get_selected(dropdown);
    if (language) value.language=(uint8_t)selected; else value.layout=(uint8_t)selected;
    bool success=pxsys_reference_input_method_preferences_valid(value) &&
        ui->input_method_preferences(ui->input_method_context,&value,true);
    if (!success) lv_dropdown_set_selected(dropdown,language?previous.language:previous.layout);
    input_method_notice(ui,success);
}
/* Dropdown lists live on the rectangular screen. Keep them inside the
 * page's safe viewport, allowing scrolling for long option lists. */
static void input_method_popup_fit(pxsys_reference_lvgl_t *ui,lv_obj_t *dropdown) {
    if (ui->active_page!=REFERENCE_PAGE_INPUT_METHOD || !ui->content || !lv_dropdown_is_open(dropdown)) return;
    lv_obj_t *popup=lv_dropdown_get_list(dropdown);
    lv_obj_update_layout(ui->content); lv_obj_update_layout(popup);
    lv_area_t safe,area;
    lv_obj_get_coords(ui->content,&safe);
    safe.x1+=lv_obj_get_style_pad_left(ui->content,0);
    safe.x2-=lv_obj_get_style_pad_right(ui->content,0);
    lv_obj_get_coords(popup,&area);
    int x=area.x1,y=area.y1;
    if (area.x2>safe.x2) x-=area.x2-safe.x2;
    if (area.y2>safe.y2) y-=area.y2-safe.y2;
    if (x<safe.x1) x=safe.x1;
    if (y<safe.y1) y=safe.y1;
    lv_obj_set_pos(popup,x,y);
}
static void input_method_popup_event(lv_event_t *event) {
    pxsys_reference_lvgl_t *ui=lv_event_get_user_data(event);
    lv_obj_t *dropdown=lv_event_get_current_target(event);
    if (lv_event_get_code(event)==LV_EVENT_READY && ui->content) {
        lv_obj_update_layout(ui->content);
        lv_obj_t *popup=lv_dropdown_get_list(dropdown);
        lv_obj_set_style_max_height(popup,lv_obj_get_height(ui->content),0);
        lv_obj_set_style_max_width(popup,lv_obj_get_content_width(ui->content),0);
    } else if (lv_event_get_code(event)==LV_EVENT_RELEASED ||
               lv_event_get_code(event)==LV_EVENT_KEY) input_method_popup_fit(ui,dropdown);
}
static void input_method_preference(pxsys_reference_lvgl_t *ui,lv_obj_t *list,
    const char *title,const char *options,unsigned value,bool language) {
    lv_obj_t *label=make_label(list,title,typography_font(ui,PXSYS_TYPOGRAPHY_LABEL),color_token(ui,PXSYS_COLOR_TEXT_PRIMARY));
    lv_obj_set_width(label,LV_PCT(100));
    lv_obj_t *dropdown=lv_dropdown_create(list);
    lv_dropdown_set_options(dropdown,options); lv_dropdown_set_selected(dropdown,value);
    lv_obj_set_width(dropdown,LV_PCT(100));
    lv_obj_set_style_text_font(dropdown,typography_font(ui,PXSYS_TYPOGRAPHY_BODY),0);
    lv_obj_set_style_bg_color(dropdown,color_token(ui,PXSYS_COLOR_SURFACE_CONTAINER_HIGHEST),0);
    lv_obj_set_style_radius(dropdown,ui->theme.base_radius_px*2u,0);
    lv_obj_set_style_shadow_width(dropdown,0,0);
    lv_obj_set_style_text_color(dropdown,color_token(ui,PXSYS_COLOR_TEXT_PRIMARY),0);
    lv_obj_set_style_border_width(dropdown,1,0);
    lv_obj_set_style_border_color(dropdown,color_token(ui,PXSYS_COLOR_OUTLINE_VARIANT),0);
    lv_obj_set_style_outline_color(dropdown,color_token(ui,PXSYS_COLOR_ACCENT),LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_color(dropdown,color_token(ui,PXSYS_COLOR_ACCENT),LV_STATE_EDITED);
    lv_obj_set_style_bg_color(dropdown,color_token(ui,PXSYS_COLOR_PRIMARY_CONTAINER),LV_STATE_PRESSED);
    lv_obj_set_style_text_color(dropdown,color_token(ui,PXSYS_COLOR_ON_PRIMARY_CONTAINER),LV_STATE_PRESSED);
    lv_obj_t *popup=lv_dropdown_get_list(dropdown);
    lv_obj_set_style_text_font(popup,typography_font(ui,PXSYS_TYPOGRAPHY_BODY),0);
    lv_obj_set_style_text_color(popup,color_token(ui,PXSYS_COLOR_TEXT_PRIMARY),0);
    lv_obj_set_style_bg_color(popup,color_token(ui,PXSYS_COLOR_SURFACE),0);
    lv_obj_set_style_radius(popup,ui->theme.base_radius_px*2u,0);
    lv_obj_set_style_shadow_width(popup,0,0);
    lv_obj_set_style_border_width(popup,1,0);
    lv_obj_set_style_border_color(popup,color_token(ui,PXSYS_COLOR_OUTLINE_VARIANT),0);
    /* LVGL's selected-row defaults include white. Theme both the resting
     * selection and the pressed/checked states drawn by the dropdown. */
    const lv_state_t selected_states[]={LV_STATE_DEFAULT,LV_STATE_CHECKED,LV_STATE_PRESSED};
    for (unsigned i=0;i<sizeof(selected_states)/sizeof(selected_states[0]);++i) {
        lv_style_selector_t selector=LV_PART_SELECTED|selected_states[i];
        lv_obj_set_style_bg_color(popup,color_token(ui,PXSYS_COLOR_PRIMARY_CONTAINER),selector);
        lv_obj_set_style_text_color(popup,color_token(ui,PXSYS_COLOR_ON_PRIMARY_CONTAINER),selector);
    }
    lv_obj_set_user_data(dropdown,(void *)(uintptr_t)language);
    lv_obj_add_event_cb(dropdown,input_method_preferences_changed,LV_EVENT_VALUE_CHANGED,ui);
    lv_obj_add_event_cb(dropdown,input_method_popup_event,LV_EVENT_ALL,ui);
}
static void input_method_open(pxsys_reference_lvgl_t *ui) {
    if (!ui_valid(ui)) return;
    ui->active_page=REFERENCE_PAGE_INPUT_METHOD;
    rebuild_page(ui);
}
static void build_input_method_page(pxsys_reference_lvgl_t *ui,const pxsys_reference_layout_t *layout) {
    page_content_init(ui, layout);
    if (ui->input_method_list) {
        lv_obj_t* list = make_settings_section(ui, ui->content,
            translated(ui, "input-method.default", "Default input method"));
        input_method_list_t methods={ui,layout,list};
        ui->input_method_list(ui->input_method_context,input_method_emit,&methods);
    }
    pxsys_reference_input_method_preferences_t value={0};
    if (ui->input_method_preferences && ui->input_method_preferences(ui->input_method_context,&value,false) && pxsys_reference_input_method_preferences_valid(value)) {
        lv_obj_t* list = make_settings_section(ui, ui->content, NULL);
        lv_obj_set_style_pad_all(list, ui_px(ui, 10), 0);
        lv_obj_set_style_pad_row(list, ui_px(ui, 7), 0);
        char options[128];
        snprintf(options,sizeof(options),"%s\n%s\n%s",
            translated(ui,"input-method.layout.auto","Automatic"),
            translated(ui,"input-method.layout.full","Full keyboard"),
            translated(ui,"input-method.layout.nine","Nine key"));
        input_method_preference(ui,list,translated(ui,"input-method.layout","Keyboard layout"),options,value.layout,false);
        snprintf(options,sizeof(options),"%s\n%s",
            translated(ui,"input-method.language.chinese","Chinese"),
            translated(ui,"input-method.language.english","English"));
        input_method_preference(ui,list,translated(ui,"input-method.language","Starting language"),options,value.language,true);
    }
    if (ui->app_list && ui->app_action) {
        lv_obj_t* list = make_settings_section(ui, ui->content, NULL);
        lv_obj_t *manage=make_settings_row(ui,layout,list,LV_SYMBOL_LIST,PXSYS_COLOR_ACCENT,
            translated(ui,"input-method.manage","Manage installed input methods"),
            translated(ui,"input-method.manage.detail","Enable, disable or uninstall input methods"),
            input_method_manage_clicked,ui);
        add_settings_chevron(ui, manage);
    }
}
static void input_method_clicked(lv_event_t *event) {
    input_method_open(lv_event_get_user_data(event));
}

#if PXSYS_REFERENCE_UI_ENABLE_WALLPAPER
static void make_wallpaper_shape(pxsys_reference_lvgl_t* ui,
                                 lv_obj_t* wallpaper, int32_t x, int32_t y,
                                 int32_t width, int32_t height,
                                 int32_t rotation,
                                 pxsys_color_token_t color, lv_opa_t opacity) {
    lv_obj_t* shape = lv_obj_create(wallpaper);
    style_plain(shape);
    lv_obj_set_pos(shape, x, y);
    lv_obj_set_size(shape, width, height);
    lv_obj_set_style_radius(shape, ui->theme.base_radius_px * 4u, 0);
    lv_obj_set_style_bg_color(shape, color_token(ui, color), 0);
    lv_obj_set_style_bg_opa(shape, opacity, 0);
    lv_obj_set_style_transform_pivot_x(shape, width / 2, 0);
    lv_obj_set_style_transform_pivot_y(shape, height / 2, 0);
    lv_obj_set_style_transform_rotation(shape, rotation, 0);
}

static void build_home_wallpaper(pxsys_reference_lvgl_t* ui) {
    lv_obj_t* wallpaper = lv_obj_create(ui->root);
    style_plain(wallpaper);
    lv_obj_set_pos(wallpaper, 0, 0);
    lv_obj_set_size(wallpaper, (lv_coord_t)ui->display.width,
                    (lv_coord_t)ui->display.height);
    lv_obj_set_style_bg_color(wallpaper,
                              color_token(ui, PXSYS_COLOR_BACKGROUND), 0);
    lv_obj_set_style_bg_opa(wallpaper, LV_OPA_COVER, 0);
    lv_obj_set_style_clip_corner(wallpaper, true, 0);
    if (ui->wallpaper_source != NULL) {
        lv_obj_t* image = lv_image_create(wallpaper);
        lv_obj_set_size(image, LV_PCT(100), LV_PCT(100));
        lv_image_set_src(image, ui->wallpaper_source);
        lv_image_set_inner_align(image, LV_IMAGE_ALIGN_COVER);
        pxsys_lvgl_remove_flags(image,
                           LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        return;
    }
    make_wallpaper_shape(
        ui, wallpaper, -(int32_t)ui->display.width / 3,
        -(int32_t)ui->display.height / 5,
        (int32_t)ui->display.width, (int32_t)ui->display.height / 2,
        120, PXSYS_COLOR_ACCENT, LV_OPA_20);
    make_wallpaper_shape(
        ui, wallpaper, (int32_t)ui->display.width / 2,
        (int32_t)ui->display.height / 4,
        (int32_t)ui->display.width * 3 / 4,
        (int32_t)ui->display.height * 2 / 3,
        -180, PXSYS_COLOR_SUCCESS, LV_OPA_10);
    make_wallpaper_shape(
        ui, wallpaper, -(int32_t)ui->display.width / 5,
        (int32_t)ui->display.height * 3 / 4,
        (int32_t)ui->display.width * 4 / 5,
        (int32_t)ui->display.height / 4,
        -80, PXSYS_COLOR_SURFACE, LV_OPA_50);
}
#endif

static void build_home(pxsys_reference_lvgl_t* ui,
                       const pxsys_reference_layout_t* layout) {
    pxsys_app_registry_t* registry = pxsys_standard_system_apps(ui->system);
#if LV_USE_SNAPSHOT
    const uint64_t generation = pxsys_app_registry_generation(registry);
    if (generation != ui->launcher_catalog_generation) launcher_discard_thumbnails(ui);
    ui->launcher_catalog_generation = generation;
#endif
    const size_t columns = PXSYS_REFERENCE_UI_LAUNCHER_COLUMNS;
    const size_t rows = PXSYS_REFERENCE_UI_LAUNCHER_ROWS;
    size_t page_count;
    ui->launcher_gap = layout->size_class == PXSYS_UI_SIZE_COMPACT ? 4u : 8u;
    ui->launcher_width = layout->content.width;
    ui->launcher_height = layout->content.height;
    lv_obj_set_layout(ui->content, LV_LAYOUT_NONE);
    pxsys_lvgl_add_flags(ui->content, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui->content, launcher_background_clicked,
                        LV_EVENT_CLICKED, ui);

    const size_t previews = ui->launcher_preview
        ? LV_MIN(ui->launcher_preview(ui->app_icon_context, 0, NULL, NULL, NULL), UINT16_MAX) : 0;
    ui->launcher_prefill = previews || ui->launcher_preview_active;
    ui->launcher_preview_active = previews != 0;
    size_t capacity = LV_MIN(ui->max_launcher_apps, pxsys_app_registry_count(registry));
    capacity += LV_MIN(previews, ui->max_launcher_apps - capacity);
    const size_t max_pages = layout->content.width != 0
        ? LV_MIN((size_t)LV_COORD_MAX / layout->content.width, (size_t)UINT16_MAX) : 0;
    capacity = LV_MIN(capacity, max_pages * LAUNCHER_PER_PAGE);
    if (capacity != 0)
        ui->launcher_items = ui->allocator.allocate(ui->allocator.context,
            capacity * (sizeof(*ui->launcher_items) + sizeof(*ui->launcher_slots)));
    if (ui->launcher_items != NULL) {
        ui->launcher_slots = (launcher_item_t**)(ui->launcher_items + capacity);
        size_t cursor = 0;
        const pxsys_app_descriptor_t* app;
        const uint32_t flags = PXSYS_APP_FLAG_ENABLED | PXSYS_APP_FLAG_LAUNCHER;
        while (ui->launcher_count < capacity &&
               (app = pxsys_app_registry_next(registry, &cursor)) != NULL) {
            launcher_item_t* item = &ui->launcher_items[ui->launcher_count];
            if ((app->flags & flags) != flags ||
                app->identity.app_id.size >= sizeof(item->app_id))
                continue;
            *item = (launcher_item_t){.ui = ui, .identity = app->identity,
                .system_app = (app->flags & PXSYS_APP_FLAG_SYSTEM) != 0,
                .uninstallable = ui->app_action != NULL &&
                    (app->flags & (PXSYS_APP_FLAG_REMOVABLE | PXSYS_APP_FLAG_SYSTEM)) ==
                        PXSYS_APP_FLAG_REMOVABLE};
            memcpy(item->app_id, app->identity.app_id.data, app->identity.app_id.size);
            item->app_id[app->identity.app_id.size] = '\0';
            item->identity.app_id.data = item->app_id;
            ui->launcher_slots[ui->launcher_count] = item;
            ui->launcher_count++;
        }

        for (size_t i = 0; i < previews && ui->launcher_count < capacity; ++i) {
            pxsys_app_identity_t id = {0};
            launcher_item_t* item = &ui->launcher_items[ui->launcher_count];
            if (!ui->launcher_preview(ui->app_icon_context, i, &id, NULL, NULL) ||
                !id.app_id.data || !id.app_id.size || id.app_id.size >= sizeof(item->app_id) ||
                pxsys_app_registry_find(registry, &id)) continue;
            *item = (launcher_item_t){.ui = ui, .identity = id, .preview_row = (uint16_t)(i + 1)};
            memcpy(item->app_id, id.app_id.data, id.app_id.size);
            item->identity.app_id.data = item->app_id;
            ui->launcher_slots[ui->launcher_count++] = item;
        }

        if (ui->launcher_order != NULL && ui->launcher_order[0]) {
            launcher_item_t** ordered = ui->launcher_slots;
            const char* line = ui->launcher_order;
            size_t next = 0;
            while (*line != '\0' && next < ui->launcher_count) {
                const char* end = strchr(line, '\n');
                const size_t length = end != NULL ? (size_t)(end - line) : strlen(line);
                for (size_t i = next; i < ui->launcher_count; ++i) {
                    launcher_item_t* item = ordered[i];
                    if (!launcher_identity_matches(item, line, length)) continue;
                    memmove(&ordered[next + 1u], &ordered[next], (i - next) * sizeof(*ordered));
                    ordered[next++] = item;
                    break;
                }
                if (end == NULL) break;
                line = end + 1;
            }
        }
        for (size_t i = 0; i < ui->launcher_count; ++i)
            ui->launcher_slots[i]->slot = (uint32_t)i;
    }
#if LV_USE_SNAPSHOT
    ui->launcher_pool_side = (uint32_t)ui_px(ui, ui->display.width < 360 ? 42 : 50);
    ui->launcher_pool = launcher_pool_create(ui, ui->launcher_count, ui->launcher_pool_side,
                                             ui->launcher_pool_bytes);
#endif
    /* Touch only needs the visible page and its neighbors. Keyboard
     * navigation keeps button objects for the board's ordered LVGL group. */
    if (ui->launcher_editing) {
        if (!launcher_prepare_edit(ui)) ui->launcher_editing = 0;
    } else if (navigation_keypad_group(ui) != NULL) {
        (void)launcher_materialize_all(ui);
    }
    page_count = ui->launcher_count == 0 ? 1u :
        (ui->launcher_count + columns * rows - 1u) / (columns * rows);
    if (page_count > 1u) {
        pxsys_lvgl_add_flags(ui->content, LV_OBJ_FLAG_SCROLLABLE);
        launcher_configure_paging(ui);
        /* Keep the last page scrollable even when it has only one icon. */
        lv_obj_t* end = lv_obj_create(ui->content);
        style_plain(end);
        lv_obj_set_pos(end, (int32_t)(page_count * layout->content.width - 1u), 0);
        lv_obj_set_size(end, 1, 1);
    }
    if (ui->launcher_count == 0) {
        lv_obj_t* empty = make_label(
            ui->content, translated(ui, "apps.empty", "No apps installed"),
            typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
                                    color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
        lv_obj_center(empty);
    }
    if (ui->launcher_page >= page_count)
        ui->launcher_page = (uint16_t)(page_count - 1u);
    /* Home can draw as soon as its own page is bound. The idle timer or
     * the start of a swipe materializes its neighbors. */
    const size_t page_first = (size_t)ui->launcher_page * LAUNCHER_PER_PAGE;
    launcher_set_window(ui, page_first, LV_MIN(ui->launcher_count, page_first + LAUNCHER_PER_PAGE));
    ui->launcher_updating = 1;
    lv_obj_update_layout(ui->content);
    lv_obj_scroll_to_x(ui->content,
        (int32_t)ui->launcher_page * (int32_t)layout->content.width,
        LV_ANIM_OFF);
    ui->launcher_updating = 0;
}

static void make_settings_columns(pxsys_reference_lvgl_t* ui,
                                  const pxsys_reference_layout_t* layout,
                                  bool split, lv_obj_t* columns[2]) {
    columns[0] = columns[1] = ui->content;
    if (!split || layout->content.width < (uint32_t)ui_px(ui, 520)) return;
    lv_obj_t* grid = lv_obj_create(ui->content);
    style_plain(grid);
    lv_obj_set_size(grid, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(grid, ui_px(ui, 12), 0);
    for (size_t index = 0; index < 2; ++index) {
        lv_obj_t* column = lv_obj_create(grid);
        style_plain(column);
        lv_obj_set_size(column, 0, LV_SIZE_CONTENT);
        lv_obj_set_flex_grow(column, 1);
        lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(column, ui_px(ui, 12), 0);
        columns[index] = column;
    }
}

#if REFERENCE_BT_SETTINGS
static void settings_bluetooth_refresh(pxsys_reference_lvgl_t* ui) {
    if (!ui->settings_bluetooth_switch) return;
    pxsys_bt_snapshot_t snapshot;
    ui->bluetooth->read(ui->bluetooth->context, 0, &snapshot, NULL, 0);
    const bool changing = snapshot.power == PXSYS_BT_STARTING || snapshot.power == PXSYS_BT_STOPPING;
    const bool enabled = snapshot.power == PXSYS_BT_ON || snapshot.power == PXSYS_BT_STARTING;
    lv_obj_set_state(ui->settings_bluetooth_switch, LV_STATE_CHECKED, enabled);
    lv_obj_set_state(ui->settings_bluetooth_switch, LV_STATE_DISABLED, changing);
    ui->settings_bluetooth_watch = changing;
}

static void settings_bluetooth_switch_changed(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    lv_obj_t* toggle = lv_event_get_current_target(event);
    const bool enabled = lv_obj_has_state(toggle, LV_STATE_CHECKED);
    (void)pxsys_system_status_service_set_toggle(pxsys_standard_system_status(ui->system),
                                                PXSYS_TOGGLE_BLUETOOTH, enabled);
    settings_bluetooth_refresh(ui);
}

static void open_bluetooth_settings(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    ui->active_page = REFERENCE_PAGE_BLUETOOTH;
    rebuild(ui);
}
#endif

static void build_settings(pxsys_reference_lvgl_t* ui,
                           const pxsys_reference_layout_t* layout) {
    lv_obj_t* section;
    lv_obj_t* row;
    settings_action_t* network_action = NULL;
    const pxsys_reference_language_t* selected_language;
    const char* language_detail;
    int has_wifi = 0;
    int has_cellular = 0;
    int has_bluetooth = settings_role_available(ui, PXSYS_ROLE_BLUETOOTH_SETTINGS);
    int has_sound = settings_role_available(ui, PXSYS_ROLE_SOUND_SETTINGS);
    int has_alarm = settings_role_available(ui, PXSYS_ROLE_ALARM_SETTINGS);
    int has_apps = settings_role_available(ui, PXSYS_ROLE_APP_MANAGER);
    int has_files = settings_role_available(ui, PXSYS_ROLE_FILE_MANAGER);
    int has_about = settings_role_available(ui, PXSYS_ROLE_DEVICE_INFO);
    page_content_init(ui, layout);
    lv_obj_t* columns[2];
    make_settings_columns(ui, layout,
                          has_sound || has_alarm || has_apps || has_files || has_about,
                          columns);
#if PXSYS_REFERENCE_UI_WIFI
    has_wifi = radio_supported(ui, PXSYS_NETWORK_WIFI);
#endif
#if PXSYS_REFERENCE_UI_CELLULAR
    has_cellular = radio_supported(ui, PXSYS_NETWORK_CELLULAR);
#endif
    if ((has_wifi || has_cellular) &&
        settings_role_available(ui, PXSYS_ROLE_NETWORK_SETTINGS)) {
        network_action = &ui->settings_actions[0];
        network_action->ui = ui;
        network_action->role = PXSYS_ROLE_NETWORK_SETTINGS;
    }
#if REFERENCE_BT_SETTINGS
    const bool builtin_bt = !has_bluetooth && ui->bluetooth && ui->system_status.bluetooth_supported;
    has_bluetooth |= builtin_bt;
#endif
    if (has_wifi || has_cellular || has_bluetooth) {
        section = make_settings_section(
            ui, columns[0], translated(ui, "settings.section.connections", "Connections"));
#if PXSYS_REFERENCE_UI_WIFI
        if (has_wifi)
            make_network_setting(ui, layout, section, PXSYS_NETWORK_WIFI, network_action);
#endif
#if PXSYS_REFERENCE_UI_CELLULAR
        if (has_cellular)
            make_network_setting(ui, layout, section, PXSYS_NETWORK_CELLULAR, network_action);
#endif
#if REFERENCE_BT_SETTINGS
        if (builtin_bt) {
            row = make_settings_row(ui, layout, section, LV_SYMBOL_BLUETOOTH, PXSYS_COLOR_ACCENT,
                translated(ui, "control.bluetooth", "Bluetooth"), NULL, open_bluetooth_settings, ui);
            navigation_tag_focus(row, PXSYS_ROLE_BLUETOOTH_SETTINGS);
            ui->settings_bluetooth_switch = make_settings_switch(ui, row);
            lv_obj_add_event_cb(ui->settings_bluetooth_switch, settings_bluetooth_switch_changed,
                                LV_EVENT_VALUE_CHANGED, ui);
            settings_bluetooth_refresh(ui);
        } else
#endif
        (void)add_settings_role(
            ui, layout, section, 1, PXSYS_ROLE_BLUETOOTH_SETTINGS,
            LV_SYMBOL_BLUETOOTH, PXSYS_COLOR_ACCENT,
            translated(ui, "settings.bluetooth", "Bluetooth audio"),
            translated(ui, "settings.bluetooth.detail",
                       "Speakers, sources and local music"));
    }

    section = make_settings_section(
        ui, columns[0], translated(ui, "settings.section.personalization",
                       "Personalization"));
    const char* appearance_detail =
        ui->theme.effective_scheme == PXSYS_COLOR_SCHEME_DARK
                  ? translated(ui, "theme.dark", "Dark")
                  : translated(ui, "theme.light", "Light");
    row = make_settings_row(
        ui, layout, section, LV_SYMBOL_TINT, PXSYS_COLOR_TERTIARY,
        translated(ui, "settings.appearance", "Appearance"), appearance_detail,
        theme_clicked, ui);
    navigation_tag_focus(row, "settings.appearance");
    add_settings_chevron(ui, row);
    selected_language = current_language(ui);
    language_detail = selected_language == NULL
                          ? borrowed_text(ui, pxsys_string(
                                                  ui->locale.tag,
                                                  ui->locale.tag_size))
                          : borrowed_text(ui, selected_language->display_name);
    row = make_settings_row(
        ui, layout, section, LV_SYMBOL_EDIT, PXSYS_COLOR_TERTIARY,
        translated(ui, "settings.language", "Language"), language_detail,
        language_clicked, ui);
    navigation_tag_focus(row, "settings.language");
    add_settings_chevron(ui, row);
    if (ui->input_method_list || ui->input_method_preferences) {
        row = make_settings_row(ui, layout, section, LV_SYMBOL_KEYBOARD, PXSYS_COLOR_TERTIARY,
            translated(ui, "input-method.title", "Input method"),
            translated(ui, "input-method.detail", "Keyboard, language and installed input methods"),
            input_method_clicked, ui);
        add_settings_chevron(ui, row);
    }

    if (has_sound || has_alarm) {
        section = make_settings_section(
            ui, columns[1], translated(ui, "settings.section.device", "Device"));
        (void)add_settings_role(
            ui, layout, section, 2, PXSYS_ROLE_SOUND_SETTINGS,
            LV_SYMBOL_VOLUME_MAX, PXSYS_COLOR_SECONDARY,
            translated(ui, "settings.sound", "Sound & display"),
            translated(ui, "settings.sound.detail",
                       "Volume, brightness and screen timeout"));
        (void)add_settings_role(
            ui, layout, section, 3, PXSYS_ROLE_ALARM_SETTINGS,
            LV_SYMBOL_BELL, PXSYS_COLOR_SECONDARY,
            translated(ui, "settings.alarm", "Alarms"),
            translated(ui, "settings.alarm.detail",
                       "Create and manage alarms"));
    }

    if (has_apps || has_files || has_about) {
        section = make_settings_section(
            ui, columns[1], translated(ui, "settings.section.system", "System"));
        (void)add_settings_role(
            ui, layout, section, 4, PXSYS_ROLE_APP_MANAGER, LV_SYMBOL_LIST,
            PXSYS_COLOR_SECONDARY, translated(ui, "settings.apps", "Apps"),
            translated(ui, "settings.apps.detail",
                       "Disable, uninstall and clear data"));
        (void)add_settings_role(
            ui, layout, section, 5, PXSYS_ROLE_FILE_MANAGER,
            LV_SYMBOL_DIRECTORY, PXSYS_COLOR_SECONDARY,
            translated(ui, "settings.files", "Files & storage"),
            translated(ui, "settings.files.detail",
                       "Browse and organize device files"));
        (void)add_settings_role(
            ui, layout, section, 6, PXSYS_ROLE_DEVICE_INFO,
            LV_SYMBOL_SETTINGS, PXSYS_COLOR_SECONDARY,
            translated(ui, "settings.about", "About device"),
            translated(ui, "settings.about.detail",
                        "PXA version, hardware and storage"));
    }
}

static void appearance_apply_preferences(pxsys_reference_lvgl_t* ui,
                                         pxsys_color_scheme_t scheme,
                                         const char* accent,
                                         pxsys_contrast_t contrast) {
    pxsys_theme_snapshot_t next;
    pxsys_theme_snapshot_init(&next, scheme);
    pxsys_reference_theme_adapt_display(&ui->display, &next);
    next.contrast = contrast;
    next.motion_scale_per_mille = ui->theme.motion_scale_per_mille;
    theme_apply_accent(&next, accent);
    if (next.effective_scheme == ui->theme.effective_scheme &&
        next.configured_mode == ui->theme.configured_mode &&
        next.contrast == ui->theme.contrast &&
        strcmp(next.theme_id, ui->theme.theme_id) == 0 &&
        memcmp(next.colors, ui->theme.colors, sizeof(next.colors)) == 0)
        return;
    (void)pxsys_theme_service_update(pxsys_standard_system_theme(ui->system),
                                     &next);
}

static void appearance_apply(pxsys_reference_lvgl_t* ui,
                             pxsys_color_scheme_t scheme, const char* accent) {
    appearance_apply_preferences(ui, scheme, accent, ui->theme.contrast);
}

static void appearance_contrast_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    if (!ui_valid(ui)) return;
    appearance_apply_preferences(ui, ui->theme.effective_scheme,
                                 accent_name(&ui->theme),
                                 ui->theme.contrast == PXSYS_CONTRAST_HIGH
                                     ? PXSYS_CONTRAST_NORMAL : PXSYS_CONTRAST_HIGH);
}

static void quick_theme_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    if (!ui_valid(ui)) return;
    appearance_apply(ui,
                     ui->theme.effective_scheme == PXSYS_COLOR_SCHEME_DARK
                         ? PXSYS_COLOR_SCHEME_LIGHT : PXSYS_COLOR_SCHEME_DARK,
                     accent_name(&ui->theme));
}

static void appearance_scheme_selected(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    lv_obj_t* row = lv_event_get_current_target(event);
    if (!ui_valid(ui) || row == NULL) return;
    appearance_apply(ui, (pxsys_color_scheme_t)(uintptr_t)lv_obj_get_user_data(row),
                     accent_name(&ui->theme));
}

static void appearance_accent_selected(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    lv_obj_t* card = lv_event_get_current_target(event);
    if (!ui_valid(ui) || card == NULL) return;
    appearance_apply(ui, ui->theme.effective_scheme,
                     (const char*)lv_obj_get_user_data(card));
}

static lv_area_t appearance_glyph_bounds(lv_obj_t* badge) {
    lv_area_t box;
    lv_obj_get_coords(badge, &box);
    const int32_t inset = lv_area_get_width(&box) / 5;
    lv_area_increase(&box, -inset, -inset);
    return box;
}

static void appearance_light_draw(lv_event_t* event) {
    lv_obj_t* badge = lv_event_get_current_target(event);
    lv_layer_t* layer = lv_event_get_layer(event);
    const lv_area_t box = appearance_glyph_bounds(badge);
    const int32_t size = lv_area_get_width(&box);
    const int32_t x = box.x1 + size / 2;
    const int32_t y = box.y1 + size * 3 / 5;
    const int32_t stroke = LV_MAX(1, (size + 5) / 12);
    const lv_color_t ink = lv_obj_get_style_text_color(badge, 0);

    /* A half-disc above a separate horizon distinguishes day mode from brightness. */
    lv_draw_arc_dsc_t sun;
    lv_draw_arc_dsc_init(&sun);
    sun.center = (lv_point_t){x, y};
    sun.radius = LV_MAX(2, size / 4);
    sun.width = sun.radius;
    sun.start_angle = 180;
    sun.end_angle = 360;
    sun.color = ink;
    lv_draw_arc(layer, &sun);

    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = ink;
    line.width = stroke;
    line.round_start = line.round_end = true;
    const int32_t horizon = y + stroke + 1;
    line.p1 = (lv_point_precise_t){box.x1 + stroke / 2, horizon};
    line.p2 = (lv_point_precise_t){box.x2 - stroke / 2, horizon};
    lv_draw_line(layer, &line);

    const int32_t inner = sun.radius + stroke + 1;
    const int32_t outer = inner + LV_MAX(1, size / 9);
    for (int32_t direction = -1; direction <= 1; ++direction) {
        const int32_t from = direction == 0 ? inner : (inner * 3 + 2) / 4;
        const int32_t to = direction == 0 ? outer : (outer * 3 + 2) / 4;
        line.p1 = (lv_point_precise_t){x + direction * from, y - from};
        line.p2 = (lv_point_precise_t){x + direction * to, y - to};
        lv_draw_line(layer, &line);
    }
}

static void appearance_dark_draw(lv_event_t* event) {
    lv_obj_t* badge = lv_event_get_current_target(event);
    lv_layer_t* layer = lv_event_get_layer(event);
    lv_area_t disc = appearance_glyph_bounds(badge);
    lv_draw_rect_dsc_t fill;
    lv_draw_rect_dsc_init(&fill);
    fill.radius = LV_RADIUS_CIRCLE;
    fill.bg_color = lv_obj_get_style_text_color(badge, 0);
    lv_draw_rect(layer, &fill, &disc);
    /* Offset a smaller disc towards the upper right to form the crescent. */
    const int32_t radius = lv_area_get_width(&disc) / 2;
    lv_area_increase(&disc, -radius / 6, -radius / 6);
    lv_area_move(&disc, radius / 2, -radius / 3);
    fill.bg_color = lv_obj_get_style_bg_color(badge, 0);
    lv_draw_rect(layer, &fill, &disc);
}

static void appearance_contrast_draw(lv_event_t* event) {
    lv_obj_t* badge = lv_event_get_current_target(event);
    lv_layer_t* layer = lv_event_get_layer(event);
    const lv_area_t box = appearance_glyph_bounds(badge);
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.radius = lv_area_get_width(&box) / 2;
    arc.center = (lv_point_t){box.x1 + arc.radius, box.y1 + arc.radius};
    arc.color = lv_obj_get_style_text_color(badge, 0);
    arc.width = arc.radius;
    arc.start_angle = 90;
    arc.end_angle = 270;
    lv_draw_arc(layer, &arc);
    arc.width = LV_MAX(1, (arc.radius + 3) / 6);
    arc.start_angle = 0;
    arc.end_angle = 360;
    lv_draw_arc(layer, &arc);
}

static lv_obj_t* make_appearance_option(pxsys_reference_lvgl_t* ui,
                                        const pxsys_reference_layout_t* layout,
                                        lv_obj_t* section, lv_event_cb_t draw_icon,
                                        bool selected, const char* title, lv_event_cb_t clicked) {
    return make_settings_row_with_detail(ui, layout, section, NULL, draw_icon,
        selected ? PXSYS_COLOR_ACCENT : PXSYS_COLOR_TEXT_SECONDARY,
        title, NULL, clicked, ui, NULL);
}

static void build_appearance_page(pxsys_reference_lvgl_t* ui,
                                  const pxsys_reference_layout_t* layout) {
    static const struct {
        pxsys_theme_palette_t palette;
        const char* label;
        const char* fallback;
    } options[] = {
        {PXSYS_THEME_PALETTE_BLUE, "theme.blue", "Blue"},
        {PXSYS_THEME_PALETTE_TEAL, "theme.teal", "Teal"},
        {PXSYS_THEME_PALETTE_VIOLET, "theme.violet", "Violet"},
        {PXSYS_THEME_PALETTE_AMBER, "theme.amber", "Amber"},
        {PXSYS_THEME_PALETTE_CORAL, "theme.coral", "Coral"},
        {PXSYS_THEME_PALETTE_SAGE, "theme.sage", "Sage"},
        {PXSYS_THEME_PALETTE_ROSE, "theme.rose", "Rose"},
        {PXSYS_THEME_PALETTE_GRAPHITE, "theme.graphite", "Graphite"},
    };
    lv_obj_t* section;
    lv_obj_t* row;
    lv_obj_t* cards;
    const char* selected = accent_name(&ui->theme);
    const size_t dark = ui->theme.effective_scheme == PXSYS_COLOR_SCHEME_DARK;
    page_content_init(ui, layout);
    section = make_settings_section(
        ui, ui->content, translated(ui, "settings.appearance.mode", "Display mode"));
    for (size_t index = 0; index < 2; ++index) {
        row = make_appearance_option(
            ui, layout, section, index ? appearance_dark_draw : appearance_light_draw,
            dark == index,
            translated(ui, index ? "theme.dark" : "theme.light",
                       index ? "Dark" : "Light"), appearance_scheme_selected);
        lv_obj_set_user_data(row, (void*)(uintptr_t)
                             (index ? PXSYS_COLOR_SCHEME_DARK :
                                      PXSYS_COLOR_SCHEME_LIGHT));
        if (dark == index) make_settings_indicator(ui, row, true);
    }
    const bool high_contrast = ui->theme.contrast == PXSYS_CONTRAST_HIGH;
    row = make_appearance_option(ui, layout, section, appearance_contrast_draw, high_contrast,
        translated(ui, "settings.appearance.contrast", "High contrast"), appearance_contrast_clicked);
    const char* contrast_state = high_contrast ? translated(ui, "state.on", "On")
                                              : translated(ui, "state.off", "Off");
    make_label(row, contrast_state, typography_font(ui, PXSYS_TYPOGRAPHY_LABEL),
               color_token(ui, high_contrast ? PXSYS_COLOR_ACCENT
                                             : PXSYS_COLOR_TEXT_SECONDARY));
    make_settings_heading(ui, ui->content, translated(ui, "settings.appearance.colors", "Color palette"));
    cards = lv_obj_create(ui->content);
    style_plain(cards);
    lv_obj_set_width(cards, LV_PCT(100));
    lv_obj_set_height(cards, LV_SIZE_CONTENT);
    lv_obj_set_layout(cards, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(cards, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_row(cards, ui_px(ui, 8), 0);
    lv_obj_set_style_pad_column(cards, ui_px(ui, 8), 0);
    const int32_t available_width = (int32_t)layout->content.width;
    const int32_t gap = ui_px(ui, 8);
    const int32_t card_columns = LV_CLAMP(1, (available_width + gap) /
                                            (ui_px(ui, 104) + gap), 4);
    const int32_t card_width = (available_width - (card_columns - 1) * gap) / card_columns;
    for (size_t index = 0; index < sizeof(options) / sizeof(options[0]); ++index) {
        lv_obj_t* card = pxa_lvgl_button_create(cards);
        lv_obj_t* caption;
        pxsys_theme_snapshot_t palette;
        const char* name = pxsys_theme_palette_name(options[index].palette);
        navigation_tag_focus(card, name);
        const int selected_card = strcmp(selected, name) == 0;
        pxsys_theme_snapshot_init(&palette, ui->theme.effective_scheme);
        palette.contrast = ui->theme.contrast;
        (void)pxsys_theme_snapshot_apply_palette(&palette, options[index].palette);
        lv_obj_set_size(card, card_width, ui_px(ui, 70));
        lv_obj_set_style_pad_all(card, 0, 0);
        lv_obj_set_style_pad_hor(card, ui_px(ui, 6), 0);
        lv_obj_set_style_bg_color(card, color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_LOW), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(card, ui_px(ui, 12), 0);
        lv_obj_set_style_shadow_width(card, 0, 0);
        lv_obj_set_style_border_width(card, 2, 0);
        lv_obj_set_style_border_opa(card, selected_card ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_color(card, color_token(ui, PXSYS_COLOR_ACCENT), 0);
        lv_obj_set_user_data(card, (void*)name);
        lv_obj_add_event_cb(card, appearance_accent_selected, LV_EVENT_CLICKED, ui);
        lv_obj_t* preview = lv_obj_create(card);
        style_plain(preview);
        lv_obj_set_size(preview, LV_PCT(100), ui_px(ui, 33));
        lv_obj_align(preview, LV_ALIGN_TOP_MID, 0, ui_px(ui, 5));
        lv_obj_set_style_radius(preview, ui_px(ui, 7), 0);
        lv_obj_set_style_bg_color(preview, lv_color_hex(palette.colors[PXSYS_COLOR_BACKGROUND]), 0);
        lv_obj_set_style_bg_opa(preview, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(preview, lv_color_hex(palette.colors[PXSYS_COLOR_OUTLINE_VARIANT]), 0);
        lv_obj_set_style_border_width(preview, 1, 0);
        lv_obj_t* sample = make_label(preview, "Aa", typography_font(ui, PXSYS_TYPOGRAPHY_LABEL),
            lv_color_hex(palette.colors[PXSYS_COLOR_TEXT_SECONDARY]));
        lv_obj_align(sample, LV_ALIGN_LEFT_MID, ui_px(ui, 6), 0);
        lv_obj_t* swatch = lv_obj_create(preview);
        style_plain(swatch);
        lv_obj_set_size(swatch, LV_PCT(28), ui_px(ui, 12));
        lv_obj_align(swatch, LV_ALIGN_RIGHT_MID, -ui_px(ui, 6), 0);
        lv_obj_set_style_radius(swatch, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(swatch, lv_color_hex(palette.colors[PXSYS_COLOR_ACCENT]), 0);
        lv_obj_set_style_bg_opa(swatch, LV_OPA_COVER, 0);
        caption = make_label(card, translated(ui, options[index].label,
                                               options[index].fallback),
                             typography_font(ui, PXSYS_TYPOGRAPHY_LABEL),
                             color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
        lv_obj_set_width(caption, card_width - ui_px(ui, selected_card ? 40 : 20));
        lv_obj_align(caption, LV_ALIGN_BOTTOM_LEFT, ui_px(ui, 2), -ui_px(ui, 6));
        if (selected_card) {
            lv_obj_t* check = make_settings_indicator(ui, card, true);
            lv_obj_align(check, LV_ALIGN_BOTTOM_RIGHT, -ui_px(ui, 2), -ui_px(ui, 6));
        }
    }
}

static void notification_invalidate_overlap(lv_obj_t* shade, lv_area_t area,
                                            int32_t overlap_bottom) {
    if (area.y2 > overlap_bottom) area.y2 = overlap_bottom;
    if (area.y1 <= area.y2) lv_obj_invalidate_area(shade, &area);
}

static bool notification_drawer_set(pxsys_reference_lvgl_t* ui,
                                    int32_t progress) {
    lv_obj_t* shade = ui->notification_shade;
    lv_obj_t* viewport = ui->notification_viewport;
    lv_obj_t* panel = ui->notification_panel;
    lv_obj_t* grip = ui->notification_grip;
    lv_display_t* display = lv_obj_get_display(shade);
    lv_area_t reveal, old_panel, old_grip, moved;
    const int32_t height = (int32_t)((int64_t)ui->notification_shade_height *
                                    progress / 256);
    /* Keep the viewport anchored at the top. Once the native controls settle,
     * revealing more rows only resizes the clip and moves its bottom grip. */
    const int32_t y = ui->notification_native_page
        ? LV_MIN(0, height / 8 - ui_px(ui, 12))
        : LV_MIN(0, height - ui->notification_panel_height);
    lv_obj_update_layout(shade);
    const int32_t previous = lv_obj_get_height(viewport);
    const int32_t previous_y = lv_obj_get_y(panel);
    if (height == previous && y == previous_y) return false;
    lv_obj_get_coords(shade, &reveal);
    lv_obj_get_coords(panel, &old_panel);
    if (grip != NULL) lv_obj_get_coords(grip, &old_grip);

    /* The full-width backdrop only needs the strip that changed coverage.
     * Restrict movement damage inside the overlap to the controls and grip. */
    lv_display_enable_invalidation(display, false);
    lv_obj_set_height(viewport, height);
    if (y != previous_y) lv_obj_set_y(panel, y);
    lv_obj_update_layout(shade);
    lv_display_enable_invalidation(display, true);

    const int32_t overlap = height < previous ? height : previous;
    const int32_t top = reveal.y1;
    const int32_t overlap_bottom = top + overlap - 1;
    if (height != previous) {
        reveal.y1 += overlap;
        reveal.y2 = top + LV_MAX(height, previous) - 1;
        lv_obj_invalidate_area(shade, &reveal);
    }
    if (overlap == 0) return true;
    if (y != previous_y) {
        lv_obj_get_coords(panel, &moved);
        if (old_panel.y1 < moved.y1) moved.y1 = old_panel.y1;
        if (old_panel.y2 > moved.y2) moved.y2 = old_panel.y2;
        notification_invalidate_overlap(shade, moved, overlap_bottom);
    }
    if (height != previous && grip != NULL) {
        lv_obj_get_coords(grip, &moved);
        notification_invalidate_overlap(shade, old_grip, overlap_bottom);
        notification_invalidate_overlap(shade, moved, overlap_bottom);
    }
    return true;
}

static void notification_shade_progress_set(void* object, int32_t progress) {
    pxsys_reference_lvgl_t* ui = (pxsys_reference_lvgl_t*)object;
    if (!ui_valid(ui) || ui->notification_shade == NULL ||
        ui->notification_panel == NULL || ui->notification_panel_height <= 0)
        return;
    if (progress < 0) progress = 0;
    if (progress > 256) progress = 256;
    ui->notification_motion_pending = 0;
    ui->notification_progress = progress;
    const bool changed = ui->notification_applied_progress != progress &&
                         notification_drawer_set(ui, progress);
    ui->notification_applied_progress = progress;
    if (changed || ui->notification_overlay_pending) update_system_overlay(ui);
}

static void notification_refresh_event(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    if (ui->notification_motion_pending)
        notification_shade_progress_set(ui, ui->notification_progress);
    else if (ui->notification_overlay_pending)
        update_system_overlay(ui);
}

static void notification_content_changed(pxsys_reference_lvgl_t* ui) {
    if (ui->system_overlay_objects_changed == NULL ||
        !ui->notification_shade_open || ui->notification_progress == 0 ||
        ui->notification_shade == NULL ||
        lv_obj_is_hidden(ui->notification_shade))
        return;
    if (!ui->notification_refresh_hook) {
        update_system_overlay(ui);
        return;
    }
    /* The game compositor uses a cached alpha plane. Publish changes at
     * most once per LVGL refresh, even when several touch samples arrive. */
    ui->notification_overlay_pending = 1;
}

static void notification_drag_progress(pxsys_reference_lvgl_t* ui, int32_t progress) {
    if (!ui->notification_refresh_hook) {
        notification_shade_progress_set(ui, progress);
        return;
    }
    progress = LV_CLAMP(0, progress, 256);
    if (progress == ui->notification_progress) return;
    /* Touch can arrive several times between frames. Only lay out and
     * composite the most recent position before LVGL renders. */
    ui->notification_progress = progress;
    if (ui->notification_motion_pending) return;
    ui->notification_motion_pending = 1;
    lv_display_send_event(lv_obj_get_display(ui->root), LV_EVENT_REFR_REQUEST, NULL);
}

static void close_notification_shade(pxsys_reference_lvgl_t* ui) {
    if (!ui_valid(ui) || ui->notification_shade == NULL) return;
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    pxa_lvgl_motion_cancel(&ui->notification_settle_motion);
    if (ui->notification_gesture_surface != NULL)
        lv_obj_set_clickable(ui->notification_gesture_surface, false);
#endif
    if (ui->notification_panel != NULL)
        notification_drawer_set(ui, 0);
    ui->notification_shade_open = 0;
    ui->notification_dragging = 0;
    ui->notification_drag_moved = 0;
    ui->notification_close_armed = 0;
    ui->notification_button_press.button = NULL;
    ui->notification_motion_pending = 0;
    ui->notification_progress = 0;
    ui->notification_applied_progress = 0;
    ui->notification_scroll_y = 0;
    if (ui->status_settings_pending) ui->status_refresh_pending = 1;
    /* Only the empty transparent input catcher remains. Hiding it has
     * no pixel effect and should not invalidate the whole screen. */
    lv_display_t* display = lv_obj_get_display(ui->notification_shade);
    lv_display_enable_invalidation(display, false);
    pxsys_lvgl_add_flags(ui->notification_shade, LV_OBJ_FLAG_HIDDEN);
    lv_display_enable_invalidation(display, true);
    update_system_overlay(ui);
}

static void screenshot_frame_ready(lv_event_t* event);

static void screenshot_clear(pxsys_reference_lvgl_t* ui) {
    if (ui->screenshot_waiting_for_frame) {
        ui->screenshot_waiting_for_frame = false;
        lv_display_remove_event_cb_with_user_data(lv_obj_get_display(ui->root),
                                                  screenshot_frame_ready, ui);
    }
    if (ui->screenshot_timer != NULL) {
        lv_timer_delete(ui->screenshot_timer);
        ui->screenshot_timer = NULL;
    }
}

static void screenshot_finished(pxsys_reference_lvgl_t* ui, pxsys_status_t result) {
    screenshot_clear(ui);
    if (ui->locked || result == PXSYS_STATUS_BUSY || result == PXSYS_STATUS_CANCELLED)
        return;
    const char* text;
    switch (result) {
    case PXSYS_STATUS_OK:
        text = translated(ui, "screenshot.saved", "Saved to Pictures / Screenshots");
        break;
    case PXSYS_STATUS_RESOURCE_LIMIT:
        text = translated(ui, "screenshot.no_space", "Not enough space for screenshot");
        break;
    case PXSYS_STATUS_NO_MEMORY:
        text = translated(ui, "screenshot.no_memory", "Not enough memory for screenshot");
        break;
    default:
        text = translated(ui, "screenshot.failed", "Couldn't save screenshot");
        break;
    }
    pxsys_toast_message_t toast;
    pxsys_toast_message_init(&toast, pxsys_string_from_cstr(text));
    toast.tone = result == PXSYS_STATUS_OK ? PXSYS_TOAST_SUCCESS : PXSYS_TOAST_ERROR;
    toast.duration_ms = result == PXSYS_STATUS_OK ? 1500 : 2500;
    (void)pxsys_toast_service_post(pxsys_standard_system_toasts(ui->system), &toast);
}

static pxsys_status_t screenshot_start(pxsys_reference_lvgl_t* ui) {
    const pxsys_status_t result = ui->screenshot_start(ui->screenshot_context,
        (uint16_t)ui->display.width, (uint16_t)ui->display.height);
    if (result != PXSYS_STATUS_PENDING) screenshot_finished(ui, result);
    return result;
}

static void screenshot_frame_ready(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    if (!ui_valid(ui) || !ui->screenshot_waiting_for_frame) return;
    if (ui->locked || ui->notification_shade_open || ui->notification_progress != 0) {
        screenshot_finished(ui, PXSYS_STATUS_CANCELLED);
        return;
    }
    ui->screenshot_waiting_for_frame = false;
    lv_display_remove_event_cb_with_user_data(lv_obj_get_display(ui->root),
                                              screenshot_frame_ready, ui);
    (void)screenshot_start(ui);
}

static void screenshot_poll(lv_timer_t* timer) {
    pxsys_reference_lvgl_t* ui = lv_timer_get_user_data(timer);
    if (ui->screenshot_waiting_for_frame) {
        if (ui->locked || lv_tick_elaps(ui->screenshot_requested_at) >= 1000)
            screenshot_finished(ui, ui->locked ? PXSYS_STATUS_CANCELLED : PXSYS_STATUS_TIMEOUT);
        return;
    }
    const pxsys_status_t result = ui->screenshot_result(ui->screenshot_context);
    if (result != PXSYS_STATUS_PENDING) screenshot_finished(ui, result);
}

pxsys_status_t pxsys_reference_lvgl_take_screenshot(pxsys_reference_lvgl_t* ui) {
    if (!ui_valid(ui) || ui->root == NULL) return PXSYS_STATUS_INVALID_ARGUMENT;
    if (ui->locked) return PXSYS_STATUS_DENIED;
    if (ui->screenshot_start == NULL || ui->screenshot_result == NULL)
        return PXSYS_STATUS_UNSUPPORTED;
    if (ui->screenshot_timer != NULL) return PXSYS_STATUS_BUSY;
    ui->screenshot_timer = lv_timer_create(screenshot_poll, 50, ui);
    if (ui->screenshot_timer == NULL) {
        screenshot_finished(ui, PXSYS_STATUS_NO_MEMORY);
        return PXSYS_STATUS_NO_MEMORY;
    }
    if (!ui->notification_shade_open && ui->notification_progress == 0)
        return screenshot_start(ui);

    lv_display_t* display = lv_obj_get_display(ui->root);
    if (lv_display_add_event_cb(display, screenshot_frame_ready, LV_EVENT_REFR_READY, ui) == NULL) {
        screenshot_finished(ui, PXSYS_STATUS_NO_MEMORY);
        return PXSYS_STATUS_NO_MEMORY;
    }
    ui->screenshot_waiting_for_frame = true;
    ui->screenshot_requested_at = lv_tick_get();
    close_notification_shade(ui);
    lv_timer_t* refresh = lv_display_get_refr_timer(display);
    if (refresh != NULL) lv_timer_ready(refresh);
    return PXSYS_STATUS_PENDING;
}

#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
/* A short swipe still has room for intermediate frames. Map the remaining
 * fraction t to t * (2 - t), preserving zero and the full-travel duration. */
static uint16_t gesture_settle_ms(uint16_t full_ms, uint16_t distance) {
    const uint16_t travel = distance + (distance * (256u - distance) + 128u) / 256u;
    return pxa_tween_remaining_ms(full_ms, travel, 256);
}

static void notification_settle_frame(void* context, const int32_t* values, size_t count) {
    (void)count;
    notification_drag_progress(context, values[0]);
}

static void notification_settle_completed(void* context) {
    pxsys_reference_lvgl_t* ui = context;
    if (ui->notification_gesture_surface != NULL)
        lv_obj_set_clickable(ui->notification_gesture_surface, false);
    if (ui->notification_shade_open)
        notification_shade_progress_set(ui, 256);
    else
        close_notification_shade(ui);
}

/* While the drawer is settling, a new press anywhere in its visible bounds
 * belongs to the drag, including presses over a slider or scrollable list.
 * The input-only child bubbles to the viewport's existing drag callbacks. */
static void notification_capture_settle_drag(pxsys_reference_lvgl_t* ui) {
    lv_obj_t* surface = ui->notification_gesture_surface;
    if (surface == NULL) {
        surface = lv_obj_create(ui->notification_viewport);
        if (surface == NULL) return;
        ui->notification_gesture_surface = surface;
        lv_obj_remove_style_all(surface);
        pxsys_lvgl_remove_flags(surface, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICK_FOCUSABLE);
        pxsys_lvgl_add_flags(surface, LV_OBJ_FLAG_FLOATING | LV_OBJ_FLAG_EVENT_BUBBLE |
                                      LV_OBJ_FLAG_PRESS_LOCK);
        lv_obj_set_size(surface, lv_pct(100), lv_pct(100));
    }
    lv_obj_set_clickable(surface, true);
}
#endif

static void settle_notification_shade(pxsys_reference_lvgl_t* ui,
                                      int32_t target_progress) {
    if (!ui_valid(ui) || ui->notification_shade == NULL) return;
    target_progress = target_progress == 0 ? 0 : 256;
    ui->notification_shade_open = target_progress != 0;
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    pxa_lvgl_motion_t* motion = &ui->notification_settle_motion;
    if (pxa_lvgl_motion_is_running(motion) && motion->tracks[0].to == target_progress)
        return;
    if (ui->animations_enabled &&
        ui->notification_progress != target_progress) {
        const int32_t delta = ui->notification_progress - target_progress;
        const uint32_t distance = (uint32_t)(delta < 0 ? -delta : delta);
        const pxa_lvgl_motion_track_t track = {ui->notification_progress, target_progress};
        const pxa_lvgl_motion_spec_t spec = {
            .tracks = &track, .count = 1, .duration_ms = gesture_settle_ms(220, (uint16_t)distance),
            .easing = pxa_lvgl_motion_path_critical_damped,
            .frame = notification_settle_frame, .completed = notification_settle_completed,
            .context = ui,
        };
        if (pxa_lvgl_motion_start(motion, ui->notification_shade, &spec)) {
            if (pxa_lvgl_motion_is_running(motion)) notification_capture_settle_drag(ui);
            return;
        }
    }
    pxa_lvgl_motion_cancel(motion);
    if (ui->notification_gesture_surface != NULL)
        lv_obj_set_clickable(ui->notification_gesture_surface, false);
#endif
    if (target_progress == 0) close_notification_shade(ui);
    else notification_shade_progress_set(ui, target_progress);
}

static int has_transient_chrome(const pxsys_reference_lvgl_t* ui) {
    return status_bar_mode(ui) == PXSYS_WINDOW_BAR_TRANSIENT ||
           navigation_bar_mode(ui) == PXSYS_WINDOW_BAR_TRANSIENT;
}

static int bar_is_visible(const pxsys_reference_lvgl_t* ui,
                          pxsys_window_bar_mode_t mode) {
    return mode == PXSYS_WINDOW_BAR_VISIBLE ||
           (mode == PXSYS_WINDOW_BAR_TRANSIENT &&
            (ui->transient_revealed & CHROME_REVEALED_TRANSIENT));
}

static int status_bar_is_visible(const pxsys_reference_lvgl_t* ui) {
    return bar_is_visible(ui, status_bar_mode(ui)) ||
           (status_bar_mode(ui) == PXSYS_WINDOW_BAR_HIDDEN &&
            (ui->transient_revealed & CHROME_REVEALED_HIDDEN_STATUS));
}

static int navigation_bar_is_visible(const pxsys_reference_lvgl_t* ui) {
    return bar_is_visible(ui, navigation_bar_mode(ui)) ||
           (navigation_bar_mode(ui) == PXSYS_WINDOW_BAR_HIDDEN &&
            (ui->transient_revealed & CHROME_REVEALED_HIDDEN_NAVIGATION));
}

static void transient_timeout(lv_timer_t* timer) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_timer_get_user_data(timer);
    if (!ui_valid(ui)) return;
    /* Keep the gesture target alive until the held pointer is released.
     * Rebuilding the transient navigation bar here would emit PRESS_LOST and
     * discard the pending Home/Recents action. */
    if (ui->navigation_dragging || ui->notification_dragging ||
        ui->notification_shade_open) {
        lv_timer_reset(timer);
        return;
    }
    lv_timer_pause(timer);
    if (!ui->transient_revealed) return;
    ui->transient_revealed = 0;
    close_notification_shade(ui);
    rebuild(ui);
}

static void reveal_chrome(pxsys_reference_lvgl_t* ui, uint8_t revealed) {
    if (!ui_valid(ui)) return;
    ui->transient_revealed |= revealed;
    if (ui->transient_timer == NULL) {
        ui->transient_timer =
            lv_timer_create(transient_timeout, TRANSIENT_BAR_TIMEOUT_MS, ui);
    } else {
        lv_timer_set_period(ui->transient_timer, TRANSIENT_BAR_TIMEOUT_MS);
        lv_timer_reset(ui->transient_timer);
        lv_timer_resume(ui->transient_timer);
    }
    if (lv_async_call(rebuild_async, ui) != LV_RESULT_OK) rebuild(ui);
}

static void reveal_transient_chrome(pxsys_reference_lvgl_t* ui) {
    if (!ui_valid(ui) || !has_transient_chrome(ui)) return;
    reveal_chrome(ui, CHROME_REVEALED_TRANSIENT);
}

static void shade_close_clicked(lv_event_t* event) {
    settle_notification_shade(
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event), 0);
}

static void shade_panel_event(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    lv_indev_t* indev = lv_event_get_indev(event);
    lv_point_t point;
    if (!ui_valid(ui) || indev == NULL) return;
    lv_indev_get_point(indev, &point);
    if (lv_event_get_code(event) == LV_EVENT_PRESSED) {
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
        if (pxa_lvgl_motion_is_running(&ui->notification_settle_motion)) {
            pxa_lvgl_motion_cancel(&ui->notification_settle_motion);
            ui->notification_progress = ui->notification_applied_progress;
            ui->notification_motion_pending = 0;
        }
#endif
        ui->notification_shade_open = 1;
        ui->notification_drag_origin = ui->notification_progress;
        ui->status_press_y = point.y;
        ui->notification_dragging = 1;
        ui->notification_drag_moved = 0;
        ui->notification_close_armed = 1;
    } else if (!ui->notification_dragging) {
        return;
    } else if (lv_event_get_code(event) == LV_EVENT_PRESSING) {
        int32_t distance = point.y - ui->status_press_y;
        int32_t progress;
        if (distance > -4 && (distance < 4 || ui->notification_drag_origin == 256) &&
            !ui->notification_drag_moved) return;
        ui->notification_drag_moved = 1;
        progress = ui->notification_drag_origin +
            (int32_t)((int64_t)distance * 256 /
                      ui->notification_shade_height);
        notification_drag_progress(ui, progress);
    } else if (lv_event_get_code(event) == LV_EVENT_RELEASED ||
               lv_event_get_code(event) == LV_EVENT_PRESS_LOST) {
        const int32_t threshold = ui->notification_drag_origin == 256 ? 216 : 128;
        int32_t target = lv_event_get_code(event) == LV_EVENT_RELEASED &&
                                 ui->notification_drag_moved &&
                                 ui->notification_progress < threshold
                             ? 0 : 256;
        ui->notification_dragging = 0;
        ui->notification_close_armed = 0;
        settle_notification_shade(ui, target);
    }
}

static void shade_body_event(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    lv_obj_t* body = lv_event_get_current_target(event);
    lv_indev_t* indev = lv_event_get_indev(event);
    lv_point_t point;
    lv_event_code_t code = lv_event_get_code(event);
    if (!ui_valid(ui) || body == NULL) return;
    if (code == LV_EVENT_SCROLL) {
        notification_content_changed(ui);
        return;
    }
    if (indev == NULL) return;
    lv_indev_get_point(indev, &point);
    if (code == LV_EVENT_PRESSED) {
        lv_obj_t* target = lv_event_get_target(event);
        ui->notification_close_armed =
            target != ui->notification_volume &&
            target != ui->notification_brightness &&
            lv_obj_get_scroll_bottom(body) <= 1;
        ui->notification_dragging = 0;
        ui->notification_drag_moved = 0;
        ui->notification_scroll_y = lv_obj_get_scroll_y(body);
        ui->notification_press_x = point.x;
        ui->status_press_y = point.y;
        return;
    }
    if (code == LV_EVENT_PRESSING && ui->notification_close_armed) {
        int32_t distance = ui->status_press_y - point.y;
        int32_t horizontal = point.x - ui->notification_press_x;
        int32_t progress;
        if (horizontal < 0) horizontal = -horizontal;
        if (!ui->notification_drag_moved &&
            (distance < ui_px(ui, SHADE_TOUCH_SLOP) || distance <= horizontal)) return;
        ui->notification_dragging = 1;
        ui->notification_drag_moved = 1;
        if (lv_obj_get_scroll_y(body) != ui->notification_scroll_y)
            lv_obj_scroll_to_y(body, ui->notification_scroll_y, LV_ANIM_OFF);
        progress = 256 -
            (int32_t)((int64_t)distance * 256 /
                      ui->notification_shade_height);
        notification_drag_progress(ui, progress);
        return;
    }
    if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        int32_t target = ui->notification_close_armed &&
                                 ui->notification_drag_moved &&
                                 code == LV_EVENT_RELEASED &&
                                 ui->notification_progress < 216
                             ? 0 : 256;
        ui->notification_dragging = 0;
        ui->notification_close_armed = 0;
        if (ui->notification_drag_moved)
            settle_notification_shade(ui, target);
        ui->notification_drag_moved = 0;
    }
}

static void shade_enable_pointer_bubble(lv_obj_t* parent) {
    uint32_t index;
    uint32_t count = lv_obj_get_child_count(parent);
    for (index = 0; index < count; ++index) {
        lv_obj_t* child = lv_obj_get_child(parent, (int32_t)index);
        pxsys_lvgl_add_flags(child, LV_OBJ_FLAG_EVENT_BUBBLE);
        shade_enable_pointer_bubble(child);
    }
}

static void shade_scroll_to_focus(lv_event_t* event) {
    lv_obj_t* control = lv_event_get_current_target(event);
    if (lv_event_get_target(event) != control) return;
    lv_indev_t* indev = lv_indev_active();
    if (indev == NULL) indev = lv_event_get_indev(event);
    if (indev == NULL || lv_indev_get_type(indev) != LV_INDEV_TYPE_POINTER)
        lv_obj_scroll_to_view_recursive(control, LV_ANIM_ON);
}

static void shade_bind_focus(lv_obj_t* control) {
    /* A touch on a clipped control must keep its position during the gesture. */
    lv_obj_set_scroll_on_focus(control, false);
    lv_obj_add_event_cb(control, shade_scroll_to_focus, LV_EVENT_FOCUSED, NULL);
}

static void shade_button_guard(lv_event_t* event) {
    lv_indev_t* indev = lv_event_get_param(event);
    lv_obj_t* button = lv_event_get_current_target(event);
    if (indev == NULL || lv_indev_get_type(indev) != LV_INDEV_TYPE_POINTER ||
        lv_event_get_target(event) != button)
        return;
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    shade_button_press_t* press = &ui->notification_button_press;
    const lv_event_code_t code = lv_event_get_code(event);
    const bool stable = ui->notification_shade_open && !ui->notification_dragging &&
        ui->notification_progress == 256 && ui->notification_applied_progress == 256;
    if (code == LV_EVENT_PRESSED) {
        press->button = stable ? button : NULL;
        press->pointer = indev;
        lv_indev_get_point(indev, &press->origin);
        return;
    }

    const bool owned = press->button == button && press->pointer == indev;
    if (!owned) {
        if (code == LV_EVENT_CLICKED) lv_event_stop_processing(event);
        return;
    }
    lv_point_t point;
    lv_indev_get_point(indev, &point);
    const int32_t slop = ui_px(ui, SHADE_TOUCH_SLOP);
    const bool tap = stable && lv_indev_get_scroll_obj(indev) == NULL &&
        LV_ABS(point.x - press->origin.x) < slop &&
        LV_ABS(point.y - press->origin.y) < slop;
    if (code == LV_EVENT_CLICKED) {
        press->button = NULL;
        if (!tap || lv_indev_search_obj(ui->notification_shade, &point) != button)
            lv_event_stop_processing(event);
    } else if (!tap || code == LV_EVENT_PRESS_LOST || code == LV_EVENT_INDEV_RESET) {
        press->button = NULL;
        lv_obj_remove_state(button, LV_STATE_PRESSED);
    }
}

static void shade_bind_button(pxsys_reference_lvgl_t* ui, lv_obj_t* button,
                              lv_event_cb_t clicked, void* context) {
    shade_bind_focus(button);
    /* LVGL can still send CLICKED after a drag with no scroll target. */
    static const lv_event_code_t events[] = {
        LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_PRESS_LOST,
        LV_EVENT_INDEV_RESET, LV_EVENT_CLICKED,
    };
    for (size_t i = 0; i < sizeof(events) / sizeof(events[0]); ++i)
        lv_obj_add_event_cb(button, shade_button_guard, events[i] | LV_EVENT_PREPROCESS, ui);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, context);
}

static void shade_settings_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    if (!ui_valid(ui)) return;
    close_notification_shade(ui);
    (void)open_role(ui, PXSYS_ROLE_SETTINGS);
}

static void shade_screenshot_clicked(lv_event_t* event) {
    (void)pxsys_reference_lvgl_take_screenshot(lv_event_get_user_data(event));
}

static void make_shade_settings_button(pxsys_reference_lvgl_t* ui, int32_t x, int32_t y) {
    lv_obj_t* button = pxa_lvgl_button_create(ui->notification_panel);
    const bool light = ui->theme.effective_scheme == PXSYS_COLOR_SCHEME_LIGHT;
    lv_obj_set_pos(button, x, y);
    lv_obj_set_size(button, ui_px(ui, 42), ui_px(ui, 42));
    lv_obj_set_style_bg_color(button, color_token(ui, light ? PXSYS_COLOR_SURFACE_CONTAINER_LOW
                                                            : PXSYS_COLOR_PRIMARY_CONTAINER), 0);
    lv_obj_set_style_bg_color(button, color_token(ui, light ? PXSYS_COLOR_SURFACE_CONTAINER_HIGHEST
                                                            : PXSYS_COLOR_BORDER), LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_set_style_border_width(button, 0, 0);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_all(button, 0, 0);
    pxsys_lvgl_remove_flags(button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t* label = make_label(button, LV_SYMBOL_SETTINGS,
        typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
        color_token(ui, light ? PXSYS_COLOR_TEXT_PRIMARY : PXSYS_COLOR_ON_PRIMARY_CONTAINER));
    center_symbol(label, 0xF013);
    shade_bind_button(ui, button, shade_settings_clicked, ui);
}

static void control_network_clicked(lv_event_t* event) {
    network_control_t* control =
        (network_control_t*)lv_event_get_user_data(event);
    if (control == NULL || !ui_valid(control->ui)) return;
    (void)pxsys_system_status_service_set_network_enabled(
        pxsys_standard_system_status(control->ui->system), control->network,
        radio_enabled(control->ui, control->network) ? 0 : 1);
}

#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
static void control_level_released(lv_event_t* event) {
    level_control_t* control =
        (level_control_t*)lv_event_get_user_data(event);
    lv_obj_t* slider = lv_event_get_current_target(event);
    if (control == NULL || !ui_valid(control->ui) || slider == NULL) return;
    (void)pxsys_system_status_service_set_level(
        pxsys_standard_system_status(control->ui->system), control->control,
        (uint8_t)lv_slider_get_value(slider));
}
#endif

static int toggle_enabled(const pxsys_reference_lvgl_t* ui,
                          pxsys_toggle_control_t control) {
    switch (control) {
    case PXSYS_TOGGLE_BLUETOOTH:
        return ui->system_status.bluetooth_enabled;
    case PXSYS_TOGGLE_DO_NOT_DISTURB:
        return ui->system_status.do_not_disturb_enabled;
    case PXSYS_TOGGLE_FLASHLIGHT:
        return ui->system_status.flashlight_enabled;
    case PXSYS_TOGGLE_AIRPLANE_MODE:
        return ui->system_status.airplane_mode_enabled;
    }
    return 0;
}

static void control_toggle_clicked(lv_event_t* event) {
    toggle_control_t* control =
        (toggle_control_t*)lv_event_get_user_data(event);
    if (control == NULL || !ui_valid(control->ui)) return;
    (void)pxsys_system_status_service_set_toggle(
        pxsys_standard_system_status(control->ui->system), control->control,
        toggle_enabled(control->ui, control->control) ? 0 : 1);
}

static void shade_tile_style(pxsys_reference_lvgl_t* ui, lv_obj_t* tile) {
    const bool light = ui->theme.effective_scheme == PXSYS_COLOR_SCHEME_LIGHT;
    lv_obj_set_style_bg_color(tile, color_token(ui, light ? PXSYS_COLOR_SURFACE_CONTAINER_LOW
                                                          : PXSYS_COLOR_SURFACE_CONTAINER_HIGH), 0);
    lv_obj_set_style_bg_color(tile, color_token(ui, PXSYS_COLOR_PRIMARY_CONTAINER), LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(tile, color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_HIGHEST),
                              LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(tile, color_token(ui, PXSYS_COLOR_SECONDARY_CONTAINER),
                              LV_STATE_CHECKED | LV_STATE_PRESSED);
    lv_obj_set_style_border_width(tile, 0, 0);
    lv_obj_set_style_shadow_width(tile, 0, 0);
    lv_obj_set_style_radius(tile, ui_px(ui, 18), 0);
    lv_obj_set_style_pad_all(tile, 0, 0);
    pxsys_lvgl_remove_flags(tile, LV_OBJ_FLAG_SCROLLABLE);
}

static lv_obj_t* shade_tile_icon(pxsys_reference_lvgl_t* ui, lv_obj_t* tile,
                                 const char* symbol, lv_event_cb_t draw_icon,
                                 int32_t size, int32_t inset) {
    const bool light = ui->theme.effective_scheme == PXSYS_COLOR_SCHEME_LIGHT;
    const lv_color_t color = color_token(ui, light ? PXSYS_COLOR_TEXT_SECONDARY
                                                   : PXSYS_COLOR_ON_PRIMARY_CONTAINER);
    lv_obj_t* icon;
    if (symbol != NULL) {
        const lv_font_t* font = typography_font(ui, PXSYS_TYPOGRAPHY_LABEL);
        if (font == NULL) font = LV_FONT_DEFAULT;
        icon = make_label(tile, symbol, font, color);
        lv_obj_set_style_text_align(icon, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_pad_top(icon, LV_MAX(0, (size - font->line_height) / 2), 0);
    } else {
        icon = lv_obj_create(tile);
        style_plain(icon);
        if (draw_icon != NULL) {
            lv_obj_set_style_text_color(icon, color, 0);
            lv_obj_add_event_cb(icon, draw_icon, LV_EVENT_DRAW_MAIN_END, NULL);
        } else {
            make_cellular_glyph(icon, (size - 16) / 2, (size - 12) / 2, color);
        }
    }
    lv_obj_set_size(icon, size, size);
    lv_obj_align(icon, LV_ALIGN_LEFT_MID, inset, 0);
    if (!light) {
        lv_obj_set_style_bg_color(icon, color_token(ui, PXSYS_COLOR_PRIMARY_CONTAINER), 0);
        lv_obj_set_style_bg_opa(icon, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(icon, LV_RADIUS_CIRCLE, 0);
    }
    return icon;
}

static bool shade_tile_update(pxsys_reference_lvgl_t* ui, const shade_tile_t* tile,
                              bool active, const char* title, const char* detail) {
    if (tile->button == NULL) return false;
    bool changed = false;
    if (active != lv_obj_has_state(tile->button, LV_STATE_CHECKED)) {
        if (active) lv_obj_add_state(tile->button, LV_STATE_CHECKED);
        else lv_obj_remove_state(tile->button, LV_STATE_CHECKED);
        if (ui->theme.effective_scheme == PXSYS_COLOR_SCHEME_LIGHT) {
            const lv_color_t ink = color_token(ui, active ? PXSYS_COLOR_ON_PRIMARY_CONTAINER
                                                          : PXSYS_COLOR_TEXT_SECONDARY);
            lv_obj_set_style_text_color(tile->icon, ink, 0);
            /* Cellular signal bars use filled rectangles. */
            for (uint32_t i = 0; i < lv_obj_get_child_count(tile->icon); ++i)
                lv_obj_set_style_bg_color(lv_obj_get_child(tile->icon, i), ink, 0);
        }
        lv_obj_set_style_text_color(tile->title, color_token(ui,
            active ? PXSYS_COLOR_ON_PRIMARY_CONTAINER : PXSYS_COLOR_TEXT_PRIMARY), 0);
        if (tile->detail != NULL)
            lv_obj_set_style_text_color(tile->detail, color_token(ui,
                active ? PXSYS_COLOR_ON_PRIMARY_CONTAINER : PXSYS_COLOR_TEXT_SECONDARY), 0);
        changed = true;
    }
    if (title != NULL && strcmp(lv_label_get_text(tile->title), title) != 0) {
        lv_label_set_text(tile->title, title);
        changed = true;
    }
    if (detail != NULL && strcmp(lv_label_get_text(tile->detail), detail) != 0) {
        lv_label_set_text(tile->detail, detail);
        changed = true;
    }
    return changed;
}

static shade_tile_t make_control_tile(pxsys_reference_lvgl_t* ui,
                                   lv_obj_t* parent, int32_t x, int32_t y,
                                   int32_t width, int32_t height,
                                   const char* symbol,
                                   lv_event_cb_t clicked, void* user_data) {
    lv_obj_t* tile = pxa_lvgl_button_create(parent);
    const lv_font_t* title_font = typography_font(ui, PXSYS_TYPOGRAPHY_BODY);
    const lv_font_t* state_font = typography_font(ui, PXSYS_TYPOGRAPHY_CAPTION);
    const int32_t title_height = title_font ? title_font->line_height : ui_px(ui, 18);
    const int32_t state_height = state_font ? state_font->line_height : ui_px(ui, 16);
    const int32_t text_gap = ui_px(ui, 2);
    const int32_t title_y = (height - title_height - state_height - text_gap) / 2;
    const int32_t state_y = title_y + title_height + text_gap;
    const int32_t label_x = ui_px(ui, 50);
    const int32_t label_width = LV_MAX(1, width - label_x - ui_px(ui, 10));
    lv_obj_set_pos(tile, x, y);
    lv_obj_set_size(tile, width, height);
    shade_tile_style(ui, tile);
    lv_obj_t* icon = shade_tile_icon(ui, tile, symbol, NULL, ui_px(ui, 32), ui_px(ui, 10));
    lv_obj_t* title = make_label(tile, "", title_font, color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
    lv_obj_set_pos(title, label_x, title_y);
    lv_obj_set_size(title, label_width, title_height);
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    lv_obj_t* detail = make_label(tile, "", state_font, color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
    lv_obj_set_pos(detail, label_x, state_y);
    lv_obj_set_size(detail, label_width, state_height);
    lv_label_set_long_mode(detail, LV_LABEL_LONG_DOT);
    shade_bind_button(ui, tile, clicked, user_data);
    return (shade_tile_t){tile, icon, title, detail};
}

static bool shade_level_readout(lv_obj_t* slider, shade_level_control_t* control) {
    const int32_t value = lv_slider_get_value(slider);
    if (control->displayed_value == value) return false;
    const int32_t previous = control->displayed_value;
    control->displayed_value = value;
    snprintf(control->text, sizeof(control->text), "%u%%", (unsigned)value);
    lv_label_set_text_static(control->readout, control->text);
    if (control->speaker != NULL && (previous < 0 || (previous == 0) != (value == 0))) {
        lv_label_set_text_static(control->speaker, value == 0 ? LV_SYMBOL_MUTE : LV_SYMBOL_VOLUME_MAX);
        center_symbol(control->speaker, value == 0 ? 0xF026 : 0xF028);
    }
    return true;
}

static void shade_level_refresh(lv_obj_t* slider, shade_level_control_t* control,
                               bool state_changed) {
    if (shade_level_readout(slider, control) || state_changed) {
        notification_content_changed(control->level.ui);
        /* The track is custom drawn and extends beyond the readout label. */
        lv_obj_invalidate(slider);
    }
}

static void shade_level_draw(lv_event_t* event) {
    lv_obj_t* slider = lv_event_get_current_target(event);
    const pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    lv_layer_t* layer = lv_event_get_layer(event);
    lv_area_t track;
    lv_obj_get_coords(slider, &track);
    const lv_color_t accent = color_token(ui, PXSYS_COLOR_ACCENT);
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.radius = LV_RADIUS_CIRCLE;
    rect.bg_opa = LV_OPA_COVER;
    rect.bg_color = color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_HIGH);
    lv_draw_rect(layer, &rect, &track);

    const int32_t minimum = lv_slider_get_min_value(slider);
    const int32_t range = lv_slider_get_max_value(slider) - minimum;
    const int32_t value = lv_slider_get_value(slider) - minimum;
    const int32_t width = (lv_area_get_width(&track) * value + range / 2) / range;
    if (width > 0) {
        lv_area_t fill = track;
        const int32_t shrink = LV_MAX(0, lv_area_get_height(&track) - width);
        /* A narrow fill stays inside the pill's rounded ends without a mask. */
        fill.y1 += shrink / 2;
        fill.y2 -= (shrink + 1) / 2;
        if (lv_obj_get_style_base_dir(slider, 0) == LV_BASE_DIR_RTL)
            fill.x1 = fill.x2 - width + 1;
        else
            fill.x2 = fill.x1 + width - 1;
        rect.bg_color = lv_color_mix(accent, rect.bg_color,
            lv_obj_has_state(slider, LV_STATE_PRESSED) ? LV_OPA_40 : LV_OPA_30);
        lv_draw_rect(layer, &rect, &fill);
    }
    const bool focused = lv_obj_has_state(slider, LV_STATE_FOCUS_KEY) ||
        lv_obj_has_state(slider, LV_STATE_EDITED);
    if (focused) {
        rect.bg_opa = LV_OPA_TRANSP;
        rect.border_opa = LV_OPA_COVER;
        rect.border_color = accent;
        rect.border_width = 2;
        lv_draw_rect(layer, &rect, &track);
    }
}

static void shade_sun_draw(lv_event_t* event) {
    static const int8_t directions[][2] = {
        {0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1},
    };
    lv_obj_t* icon = lv_event_get_current_target(event);
    lv_layer_t* layer = lv_event_get_layer(event);
    const lv_color_t color = lv_obj_get_style_text_color(icon, 0);
    lv_area_t box;
    lv_obj_get_coords(icon, &box);
    const int32_t size = LV_MIN(lv_area_get_width(&box), lv_area_get_height(&box));
    const int32_t x = (box.x1 + box.x2) / 2;
    const int32_t y = (box.y1 + box.y2) / 2;
    const int32_t radius = LV_MAX(1, size / 5);
    const int32_t stroke = LV_MAX(1, (size + 6) / 14);
    lv_draw_rect_dsc_t ring;
    lv_draw_rect_dsc_init(&ring);
    ring.radius = LV_RADIUS_CIRCLE;
    ring.bg_opa = LV_OPA_TRANSP;
    ring.border_color = color;
    ring.border_opa = LV_OPA_COVER;
    ring.border_width = stroke;
    const lv_area_t circle = {x - radius, y - radius, x + radius, y + radius};
    lv_draw_rect(layer, &ring, &circle);

    const int32_t outer = (size - stroke - 1) / 2;
    if (outer <= radius + stroke + 1) return;
    const int32_t inner = outer - LV_MAX(2, size / 9);
    /* Project both radii onto the diagonal with rounded, sign-symmetric coordinates. */
    const int32_t inner_diagonal = (inner * 181 + 128) / 256;
    const int32_t outer_diagonal = (outer * 181 + 128) / 256;
    lv_draw_line_dsc_t ray;
    lv_draw_line_dsc_init(&ray);
    ray.color = color;
    ray.width = stroke;
    ray.round_start = ray.round_end = true;
    for (size_t i = 0; i < sizeof(directions) / sizeof(directions[0]); ++i) {
        const int32_t dx = directions[i][0];
        const int32_t dy = directions[i][1];
        const bool diagonal = dx != 0 && dy != 0;
        const int32_t from = diagonal ? inner_diagonal : inner;
        const int32_t to = diagonal ? outer_diagonal : outer;
        ray.p1 = (lv_point_precise_t){x + dx * from, y + dy * from};
        ray.p2 = (lv_point_precise_t){x + dx * to, y + dy * to};
        lv_draw_line(layer, &ray);
    }
}

static uint8_t shade_level_applied(const shade_level_control_t* control) {
    const pxsys_reference_lvgl_t* ui = control->level.ui;
    return control->level.control == PXSYS_LEVEL_CONTROL_VOLUME
        ? ui->system_status.volume_percent : ui->system_status.brightness_percent;
}

static void shade_level_commit(lv_obj_t* slider, shade_level_control_t* control) {
    const uint8_t value = (uint8_t)lv_slider_get_value(slider);
    if (pxsys_system_status_service_set_level(
            pxsys_standard_system_status(control->level.ui->system), control->level.control,
            value) != PXSYS_STATUS_OK)
        lv_slider_set_value(slider, shade_level_applied(control), LV_ANIM_OFF);
}

static bool shade_level_seek(lv_obj_t* slider, lv_point_t point, bool require_hit) {
    lv_area_t track;
    lv_obj_get_coords(slider, &track);
    lv_obj_transform_point(slider, &point, LV_OBJ_POINT_TRANSFORM_FLAG_INVERSE_RECURSIVE);
    if (require_hit && !lv_area_is_point_on(&track, &point, 0)) return false;
    const int32_t minimum = lv_slider_get_min_value(slider);
    const int32_t range = lv_slider_get_max_value(slider) - minimum;
    const int32_t length = LV_MAX(1, track.x2 - track.x1);
    const int32_t offset = lv_obj_get_style_base_dir(slider, 0) == LV_BASE_DIR_RTL
        ? track.x2 - point.x : point.x - track.x1;
    lv_slider_set_value(slider, minimum +
        (LV_CLAMP(0, offset, length) * range + length / 2) / length, LV_ANIM_OFF);
    return true;
}

static bool shade_level_pointer_event(lv_event_code_t code) {
    return code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING ||
           code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST;
}

static void shade_level_widget_event(const lv_obj_class_t* class_p, lv_event_t* event) {
    const lv_indev_t* indev = shade_level_pointer_event(lv_event_get_code(event))
        ? lv_event_get_indev(event) : NULL;
    /* Keep LVGL's key and rotary handling, with a single owner for pointer values. */
    (void)lv_obj_event_base(indev != NULL && lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER
                            ? &lv_slider_class : class_p, event);
}

static const lv_obj_class_t shade_level_widget_class = {
    .base_class = &lv_slider_class,
    .event_cb = shade_level_widget_event,
    .name = "shade_level",
};

static void shade_level_pointer_input(lv_obj_t* slider, shade_level_control_t* control,
                                      lv_indev_t* indev, lv_event_code_t code) {
    lv_point_t point;
    if (code == LV_EVENT_PRESSED) {
        if (control->pointer == NULL) {
            control->pointer = indev;
            lv_indev_get_point(indev, &control->press);
            control->gesture = SHADE_LEVEL_PENDING;
            shade_level_refresh(slider, control, true);
        }
        return;
    }
    if (control->pointer != indev) return;

    lv_indev_get_point(indev, &point);
    const int32_t dx = LV_ABS(point.x - control->press.x);
    const int32_t dy = LV_ABS(point.y - control->press.y);
    const int32_t slop = ui_px(control->level.ui, SHADE_TOUCH_SLOP);
    const bool scrolling = lv_indev_get_scroll_obj(indev) != NULL;

    if (code == LV_EVENT_PRESSING) {
        if (control->gesture == SHADE_LEVEL_PENDING) {
            if (scrolling || (dy >= slop && dy >= dx)) {
                control->gesture = SHADE_LEVEL_REJECTED;
            } else if (dx >= slop && dx > dy + dy / 4) {
                control->gesture = SHADE_LEVEL_DRAGGING;
                lv_obj_set_scroll_chain_ver(slider, false);
            }
        }
        if (control->gesture == SHADE_LEVEL_DRAGGING && !scrolling) {
            (void)shade_level_seek(slider, point, false);
            shade_level_refresh(slider, control, false);
        }
        return;
    }

    const bool dragging = control->gesture == SHADE_LEVEL_DRAGGING;
    const bool tap = control->gesture == SHADE_LEVEL_PENDING && dx < slop && dy < slop;
    control->pointer = NULL;
    if (dragging) lv_obj_set_scroll_chain_ver(slider, true);
    if (code == LV_EVENT_RELEASED && !scrolling && (dragging || tap) &&
        shade_level_seek(slider, point, tap)) {
        shade_level_commit(slider, control);
    } else if (dragging) {
        lv_slider_set_value(slider, shade_level_applied(control), LV_ANIM_OFF);
    }
    shade_level_refresh(slider, control, true);
}

static void shade_level_input(lv_event_t* event) {
    shade_level_control_t* control = lv_event_get_user_data(event);
    lv_obj_t* slider = lv_event_get_current_target(event);
    const lv_event_code_t code = lv_event_get_code(event);
    if (shade_level_pointer_event(code) || code == LV_EVENT_INDEV_RESET) {
        lv_indev_t* indev = lv_event_get_param(event);
        if (indev != NULL && lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER)
            shade_level_pointer_input(slider, control, indev, code);
        return;
    }
    if (code == LV_EVENT_KEY) {
        const uint32_t key = lv_event_get_key(event);
        if (key != LV_KEY_LEFT && key != LV_KEY_RIGHT && key != LV_KEY_UP && key != LV_KEY_DOWN)
            return;
    }
    if (code == LV_EVENT_KEY || code == LV_EVENT_ROTARY)
        shade_level_commit(slider, control);
    shade_level_refresh(slider, control, false);
}

typedef struct {
    int32_t inset;
    int32_t icon_size;
    int32_t percent_width;
    int32_t title_x;
    int32_t title_width;
} shade_level_layout_t;

static shade_level_layout_t shade_level_layout(
    const pxsys_reference_lvgl_t* ui, int32_t width, int32_t percent_width,
    int32_t required_title_width) {
    int32_t inset = ui_px(ui, 14);
    int32_t icon_size = ui_px(ui, 20);
    int32_t gap = ui_px(ui, 8);
    if (width < ui_px(ui, 148) ||
        width < required_title_width + percent_width + icon_size + 2 * (inset + gap)) {
        inset = ui_px(ui, 10);
        icon_size = ui_px(ui, 18);
        gap = ui_px(ui, 6);
    }
    const int32_t title_x = inset + icon_size + gap;
    return (shade_level_layout_t){
        inset, icon_size, percent_width, title_x,
        width - title_x - percent_width - inset - gap,
    };
}

static lv_obj_t* make_control_slider(pxsys_reference_lvgl_t* ui, lv_obj_t* parent,
                                    int32_t x, int32_t y, int32_t width, int32_t height,
                                    const shade_level_layout_t* metrics,
                                    const lv_font_t* font, const char* title, uint8_t value,
                                    pxsys_level_control_t level, shade_level_control_t* control) {
    const bool volume = level == PXSYS_LEVEL_CONTROL_VOLUME;
    const lv_color_t foreground = color_token(ui, PXSYS_COLOR_TEXT_PRIMARY);

    lv_obj_t* slider = lv_obj_class_create_obj(&shade_level_widget_class, parent);
    lv_obj_class_init_obj(slider);
    lv_obj_remove_theme(slider, LV_PART_ANY | LV_STATE_ANY);
    /* The custom track draws its own rounded focus ring. */
    lv_obj_set_style_outline_opa(slider, LV_OPA_TRANSP, LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY);
    lv_obj_set_pos(slider, x, y);
    lv_obj_set_size(slider, width, height);
    lv_obj_set_ext_click_area(slider, 0);
    lv_obj_set_press_lock(slider, true);
    shade_bind_focus(slider);
    lv_obj_set_style_anim_duration(slider, 0, LV_PART_MAIN);
    lv_slider_set_orientation(slider, LV_SLIDER_ORIENTATION_HORIZONTAL);
    lv_slider_set_range(slider, volume ? 0 : 2, 100);
    lv_slider_set_value(slider, value, LV_ANIM_OFF);
    lv_obj_add_event_cb(slider, shade_level_draw, LV_EVENT_DRAW_MAIN, ui);

    control->level = (level_control_t){ui, level};
    control->pointer = NULL;
    control->displayed_value = -1;
    control->speaker = NULL;
    if (volume) {
        lv_obj_t* icon_box = lv_obj_create(slider);
        style_plain(icon_box);
        lv_obj_set_size(icon_box, metrics->icon_size, metrics->icon_size);
        lv_obj_align(icon_box, LV_ALIGN_LEFT_MID, metrics->inset, 0);
        control->speaker = make_label(icon_box, LV_SYMBOL_VOLUME_MAX,
            typography_font(ui, PXSYS_TYPOGRAPHY_BODY), foreground);
    } else {
        lv_obj_t* sun = lv_obj_create(slider);
        style_plain(sun);
        lv_obj_set_size(sun, metrics->icon_size, metrics->icon_size);
        lv_obj_align(sun, LV_ALIGN_LEFT_MID, metrics->inset, 0);
        lv_obj_set_style_text_color(sun, foreground, 0);
        lv_obj_add_event_cb(sun, shade_sun_draw, LV_EVENT_DRAW_MAIN, NULL);
    }
    if (title != NULL) {
        lv_obj_t* label = make_label(slider, title, font, foreground);
        lv_obj_set_width(label, metrics->title_width);
        lv_obj_align(label, LV_ALIGN_LEFT_MID, metrics->title_x, 0);
    }
    control->readout = make_label(slider, "", font, foreground);
    lv_obj_set_width(control->readout, metrics->percent_width);
    lv_obj_set_style_text_align(control->readout, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(control->readout, LV_ALIGN_RIGHT_MID, -metrics->inset, 0);
    shade_level_readout(slider, control);
    static const lv_event_code_t events[] = {LV_EVENT_PRESSED, LV_EVENT_PRESSING,
        LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST, LV_EVENT_INDEV_RESET,
        LV_EVENT_VALUE_CHANGED, LV_EVENT_KEY, LV_EVENT_ROTARY};
    for (size_t i = 0; i < sizeof(events) / sizeof(events[0]); ++i)
        lv_obj_add_event_cb(slider, shade_level_input, events[i], control);
    return slider;
}

static void shade_screenshot_draw(lv_event_t* event) {
    lv_obj_t* icon = lv_event_get_target(event);
    lv_layer_t* layer = lv_event_get_layer(event);
    lv_area_t box;
    lv_obj_get_coords(icon, &box);
    const int32_t inset = lv_area_get_width(&box) / 6;
    const int32_t left = box.x1 + inset, right = box.x2 - inset;
    const int32_t top = box.y1 + inset, bottom = box.y2 - inset;
    const int32_t arm = LV_MAX(3, (right - left + 1) / 3);
    const int32_t stroke = LV_MAX(1, (right - left + 1) / 7);
    const lv_area_t corners[] = {
        {left, top, left + arm - 1, top + stroke - 1},
        {left, top + stroke, left + stroke - 1, top + arm - 1},
        {right - arm + 1, top, right, top + stroke - 1},
        {right - stroke + 1, top + stroke, right, top + arm - 1},
        {left, bottom - stroke + 1, left + arm - 1, bottom},
        {left, bottom - arm + 1, left + stroke - 1, bottom - stroke},
        {right - arm + 1, bottom - stroke + 1, right, bottom},
        {right - stroke + 1, bottom - arm + 1, right, bottom - stroke},
    };
    lv_draw_rect_dsc_t ink;
    lv_draw_rect_dsc_init(&ink);
    ink.bg_opa = LV_OPA_COVER;
    ink.bg_color = lv_obj_get_style_text_color(icon, 0);
    for (size_t i = 0; i < sizeof(corners) / sizeof(corners[0]); ++i)
        lv_draw_rect(layer, &ink, &corners[i]);
}

static shade_tile_t make_quick_control(pxsys_reference_lvgl_t* ui, lv_obj_t* parent,
                               int32_t x, int32_t y, int32_t width,
                               int32_t height, const char* symbol, lv_event_cb_t draw_icon,
                               const char* title, int active,
                               lv_event_cb_t clicked, void* user_data) {
    lv_obj_t* button = pxa_lvgl_button_create(parent);
    lv_obj_set_pos(button, x, y);
    lv_obj_set_size(button, width, height);
    shade_tile_style(ui, button);
    const bool stacked = width < ui_px(ui, 116);
    lv_obj_t* icon = shade_tile_icon(ui, button, symbol, draw_icon,
                                    ui_px(ui, stacked ? 18 : 28), ui_px(ui, 8));
    shade_bind_button(ui, button, clicked, user_data);
    lv_obj_t* label = make_label(button, title, typography_font(ui,
        stacked ? PXSYS_TYPOGRAPHY_CAPTION : PXSYS_TYPOGRAPHY_LABEL),
        color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    if (stacked) {
        lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, ui_px(ui, 4));
        lv_obj_set_width(label, LV_MAX(1, width - ui_px(ui, 8)));
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(label, LV_ALIGN_BOTTOM_MID, 0, -ui_px(ui, 4));
    } else {
        lv_obj_set_width(label, LV_MAX(1, width - ui_px(ui, 50)));
        lv_obj_align(label, LV_ALIGN_LEFT_MID, ui_px(ui, 42), 0);
    }
    const shade_tile_t tile = {button, icon, label, NULL};
    (void)shade_tile_update(ui, &tile, active, NULL, NULL);
    return tile;
}

static bool notification_refresh_controls(pxsys_reference_lvgl_t* ui) {
    bool changed = false;
    for (size_t i = 0; i < 2; ++i) {
        const shade_tile_t* tile = &ui->shade_radios[i];
        if (tile->button == NULL) continue;
        const pxsys_network_type_t network = ui->network_controls[i].network;
        const bool active = radio_enabled(ui, network);
        const char* title = translated(ui, "control.mobile", "Mobile");
#if PXSYS_REFERENCE_UI_WIFI
        char ssid[PXSYS_REFERENCE_WIFI_SSID_MAX] = {0};
        if (network == PXSYS_NETWORK_WIFI) {
            title = wifi_connected_ssid(ui, ssid);
            if (title == NULL) title = translated(ui, "settings.wifi", "Wi-Fi");
        }
#endif
        const char* detail = radio_connected(ui, network)
            ? translated(ui, "state.connected", "Connected")
            : active ? translated(ui, "state.on", "On") : translated(ui, "state.off", "Off");
        changed |= shade_tile_update(ui, tile, active, title, detail);
    }
    for (size_t i = 0; i < 3; ++i)
        changed |= shade_tile_update(ui, &ui->shade_toggles[i],
            toggle_enabled(ui, ui->toggle_controls[i].control), NULL, NULL);
    ui->notification_controls_pending = 0;
    return changed;
}

static void notification_refresh_values(pxsys_reference_lvgl_t* ui);

static void show_notification_shade(pxsys_reference_lvgl_t* ui,
                                    int32_t progress) {
    /* The input catcher is transparent and the drawer starts offscreen. */
    lv_display_t* display = lv_obj_get_display(ui->notification_shade);
    lv_display_enable_invalidation(display, false);
    lv_obj_set_hidden(ui->notification_shade, false);
    lv_obj_move_foreground(ui->notification_shade);
    navigation_back_restack(ui);
    if (ui->navigation_mode == PXSYS_NAVIGATION_BUTTONS &&
        ui->navigation_bar != NULL)
        lv_obj_move_foreground(ui->navigation_bar);
    lv_display_enable_invalidation(display, true);
    ui->notification_shade_open = 1;
    notification_shade_progress_set(ui, progress);
    if (progress == 0) update_system_overlay(ui);
    if (ui->toast_visible && ui->toast != NULL) toast_restack(ui);
}

static bool prepare_notification_shade(pxsys_reference_lvgl_t* ui) {
    pxsys_reference_layout_t layout;
    lv_obj_t* viewport;
    lv_obj_t* body;
    lv_obj_t* time;
    lv_obj_t* label;
    char time_text[16];
    char date_text[40];
    int32_t panel_height;
    int32_t panel_limit;
    int32_t panel_width;
    int32_t panel_x;
    int32_t content_x;
    int32_t content_width;
    int32_t header_y;
    int32_t time_height;
    int32_t time_width;
    int32_t date_height;
    int32_t body_y;
    int32_t gap;
    int32_t tile_width;
    int32_t tile_height;
    int32_t slider_y;
    int32_t slider_width;
    int32_t slider_height;
    int32_t level_index = 0;
    int32_t level_count;
    int slider_columns;
    int32_t quick_y;
    int32_t quick_size;
    int32_t quick_count = 0;
    int32_t quick_columns;
    int32_t quick_index = 0;
    int32_t quick_slot_width;
    int32_t network_count = 0;
    int32_t network_index = 0;
    int wifi_visible = 0;
    int cellular_visible = 0;
    int32_t body_height;
    int32_t grip_height;
    int inline_date;
    const lv_font_t* time_font;
    const lv_font_t* date_font;
    if (!ui_valid(ui) ||
        pxsys_reference_layout_compute(&ui->display, &layout) != PXSYS_STATUS_OK)
        return false;
    if (ui->notification_shade_open && ui->notification_content != NULL)
        ui->notification_scroll_y =
            lv_obj_get_scroll_y(ui->notification_content);
    ui->notification_button_press.button = NULL;
    if (ui->notification_shade != NULL)
        lv_obj_delete(ui->notification_shade);
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    ui->notification_gesture_surface = NULL;
#endif
    memset(ui->shade_radios, 0, sizeof(ui->shade_radios));
    memset(ui->shade_toggles, 0, sizeof(ui->shade_toggles));
    ui->notification_content = NULL;
    ui->notification_time = NULL;
    ui->notification_date = NULL;
    ui->notification_volume = NULL;
    ui->notification_brightness = NULL;
    ui->notification_grip = NULL;
    ui->notification_shade = lv_obj_create(ui->root);
    pxsys_lvgl_add_flags(ui->notification_shade, LV_OBJ_FLAG_HIDDEN);
    style_plain(ui->notification_shade);
    lv_obj_set_pos(ui->notification_shade, 0, 0);
    lv_obj_set_size(ui->notification_shade, (lv_coord_t)ui->display.width,
                    (lv_coord_t)ui->display.height);
    /* The input catcher covers the part of the app still visible while pulling. */
    pxsys_lvgl_add_flags(ui->notification_shade, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui->notification_shade, shade_close_clicked,
                        LV_EVENT_CLICKED, ui);

    ui->notification_shade_height = (int32_t)ui->display.height;
    if (ui->navigation_mode == PXSYS_NAVIGATION_BUTTONS &&
        ui->navigation_bar != NULL && navigation_bar_is_visible(ui))
        ui->notification_shade_height = layout.navigation_bar.y;
    panel_limit = (int32_t)layout.safe_area.height + layout.safe_area.y;
    if (panel_limit > ui->notification_shade_height)
        panel_limit = ui->notification_shade_height;
    viewport = lv_obj_create(ui->notification_shade);
    ui->notification_viewport = viewport;
    style_plain(viewport);
    /* Native pages draw their chrome directly. Surface apps still need a
     * viewport cropped to the visible area for the alpha-plane compositor. */
    ui->notification_native_page = ui->content_active;
    lv_obj_set_size(viewport, (int32_t)ui->display.width, 0);
    lv_obj_set_style_bg_color(
        viewport, color_token(ui, PXSYS_COLOR_BACKGROUND), 0);
    lv_obj_set_style_bg_opa(viewport, LV_OPA_COVER, 0);
    pxsys_lvgl_add_flags(viewport, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_event_cb(viewport, shade_panel_event, LV_EVENT_PRESSED, ui);
    lv_obj_add_event_cb(viewport, shade_panel_event, LV_EVENT_PRESSING, ui);
    lv_obj_add_event_cb(viewport, shade_panel_event, LV_EVENT_RELEASED, ui);
    lv_obj_add_event_cb(viewport, shade_panel_event, LV_EVENT_PRESS_LOST, ui);
    panel_width = (int32_t)ui->display.width;
    panel_x = 0;
    if ((int32_t)layout.safe_area.width >= ui_px(ui, 568)) {
        panel_width = ui_px(ui, 520);
        panel_x = layout.safe_area.x +
                  ((int32_t)layout.safe_area.width - panel_width) / 2;
    }
    ui->notification_panel = lv_obj_create(viewport);
    style_plain(ui->notification_panel);
    lv_obj_set_x(ui->notification_panel, panel_x);
    lv_obj_set_width(ui->notification_panel, panel_width);
    pxsys_lvgl_add_flags(ui->notification_panel,
                         LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK |
                             LV_OBJ_FLAG_EVENT_BUBBLE);

    content_x = (int32_t)layout.outer_padding;
    content_width = panel_width - content_x * 2;
    if (panel_x == 0) {
        content_x += layout.safe_area.x;
        content_width = (int32_t)layout.safe_area.width -
                        (int32_t)layout.outer_padding * 2;
    }
    if (content_width < 80) {
        content_x = (int32_t)layout.outer_padding;
        content_width = panel_width - content_x * 2;
    }
    const bool compact_panel = panel_limit - layout.safe_area.y <= ui_px(ui, 248);
    header_y = layout.safe_area.y + ui_px(ui, compact_panel ? 12 : 16);
    if (layout.round_bands) {
        header_y = ui->display.height / 9;
        pxsys_rect_t band = pxsys_reference_circle_band(ui->display.width, header_y,
            ui_px(ui, 42), layout.outer_padding / 2);
        content_x = band.x;
        content_width = band.width;
        panel_limit = LV_MIN(ui->notification_shade_height, (int32_t)(ui->display.height * 5 / 6));
    }
    snprintf(time_text, sizeof(time_text),
             ui->system_status.time_valid ? "%02u:%02u" : "--:--",
             (unsigned)ui->system_status.hour,
             (unsigned)ui->system_status.minute);
    time_font = typography_font(ui, PXSYS_TYPOGRAPHY_DISPLAY);
    date_font = typography_font(ui, PXSYS_TYPOGRAPHY_LABEL);
    if (date_font == NULL) date_font = LV_FONT_DEFAULT;
    const int32_t inline_time_width = text_width("00:00", time_font) + ui_px(ui, 12);
    const int32_t date_width = text_width("0000-00-00", date_font) + ui_px(ui, 20);
    const int32_t action_space = ui_px(ui, 48);
    inline_date = content_width >= inline_time_width + date_width + action_space;
    time_height = time_font != NULL ? time_font->line_height + 2 : 32;
    date_height = date_font->line_height + ui_px(ui, 6);
    time = make_label(ui->notification_panel, time_text, time_font,
                      color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
    ui->notification_time = time;
    lv_obj_set_pos(time, content_x, header_y);
    time_width = inline_date
        ? inline_time_width
        : LV_MAX(1, content_width - action_space);
    lv_obj_set_size(time, time_width, time_height);
    if (ui->system_status.date_valid)
        snprintf(date_text, sizeof(date_text), "%04u-%02u-%02u",
                 (unsigned)ui->system_status.year,
                 (unsigned)ui->system_status.month,
                 (unsigned)ui->system_status.day);
    else date_text[0] = '\0';
    label = make_label(ui->notification_panel, date_text, date_font,
                       color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
    ui->notification_date = label;
    lv_obj_set_pos(label, content_x + (inline_date ? time_width : 0),
                   header_y + (inline_date ? (time_height - date_height) / 2
                                            : time_height + ui_px(ui, 2)));
    const int32_t date_room = inline_date ? content_width - action_space - time_width : content_width;
    lv_obj_set_size(label, LV_MAX(1, LV_MIN(date_room, date_width)), date_height);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_top(label, ui_px(ui, 3), 0);
    lv_obj_set_style_bg_color(label, color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_HIGH), 0);
    lv_obj_set_style_bg_opa(label, date_text[0] != '\0' ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(label, LV_RADIUS_CIRCLE, 0);

    make_shade_settings_button(ui, content_x + content_width - ui_px(ui, 42), header_y);

    body_y = header_y + LV_MAX(ui_px(ui, 42),
                              time_height + (inline_date ? 0 : date_height + ui_px(ui, 2))) +
             ui_px(ui, compact_panel ? 8 : 12);
    if (layout.round_bands && panel_limit > body_y) {
        pxsys_rect_t band = pxsys_reference_circle_band(ui->display.width, body_y,
            panel_limit - body_y, layout.outer_padding / 2);
        content_x = band.x;
        content_width = band.width;
    }
    body = lv_obj_create(ui->notification_panel);
    ui->notification_content = body;
    style_plain(body);
    lv_obj_set_pos(body, 0, body_y);
    lv_obj_set_width(body, panel_width);
    pxsys_lvgl_add_flags(body, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(body, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_AUTO);
    style_scrollbar(ui, body);
    lv_obj_add_event_cb(body, shade_body_event, LV_EVENT_PRESSED, ui);
    lv_obj_add_event_cb(body, shade_body_event, LV_EVENT_PRESSING, ui);
    lv_obj_add_event_cb(body, shade_body_event, LV_EVENT_RELEASED, ui);
    lv_obj_add_event_cb(body, shade_body_event, LV_EVENT_PRESS_LOST, ui);
    lv_obj_add_event_cb(body, shade_body_event, LV_EVENT_SCROLL, ui);

    gap = ui_px(ui, 10);
    const lv_font_t* tile_title_font = typography_font(ui, PXSYS_TYPOGRAPHY_BODY);
    const lv_font_t* tile_state_font = typography_font(ui, PXSYS_TYPOGRAPHY_CAPTION);
    tile_height = (tile_title_font ? tile_title_font->line_height : 18) +
                  (tile_state_font ? tile_state_font->line_height : 16) +
                  ui_px(ui, 12);
    if (tile_height < ui_px(ui, 50)) tile_height = ui_px(ui, 50);
#if PXSYS_REFERENCE_UI_WIFI
    wifi_visible = radio_supported(ui, PXSYS_NETWORK_WIFI);
#endif
#if PXSYS_REFERENCE_UI_CELLULAR
    cellular_visible = radio_supported(ui, PXSYS_NETWORK_CELLULAR);
#endif
    network_count = wifi_visible + cellular_visible;
    level_count = ui->system_status.volume_supported +
                  ui->system_status.brightness_supported;
    /* Give network controls and levels their own rows. A lone Wi-Fi
     * tile should span the same width as the two levels beneath it. */
    tile_width = network_count > 1 ? (content_width - gap) / 2 : content_width;
#if PXSYS_REFERENCE_UI_WIFI
    if (wifi_visible) {
        ui->network_controls[0].ui = ui;
        ui->network_controls[0].network = PXSYS_NETWORK_WIFI;
        ui->shade_radios[0] = make_control_tile(
            ui, body,
            content_x, 0,
            tile_width, tile_height, LV_SYMBOL_WIFI,
            control_network_clicked, &ui->network_controls[0]);
        network_index++;
    }
#endif
    if (cellular_visible) {
        ui->network_controls[1].ui = ui;
        ui->network_controls[1].network = PXSYS_NETWORK_CELLULAR;
        ui->shade_radios[1] = make_control_tile(
            ui, body,
            content_x + network_index * (tile_width + gap), 0,
            tile_width, tile_height, NULL,
            control_network_clicked, &ui->network_controls[1]);
    }

    slider_y = network_count ? tile_height + gap : 0;
    const bool compact_landscape = layout.size_class == PXSYS_UI_SIZE_COMPACT &&
        layout.safe_area.width > layout.safe_area.height;
    const int32_t half_width = (content_width - gap) / 2;
    const lv_font_t* level_font = typography_font(ui, PXSYS_TYPOGRAPHY_LABEL);
    const char* volume_title = ui->system_status.volume_supported
        ? translated(ui, "control.volume", "Volume") : "";
    const char* brightness_title = ui->system_status.brightness_supported
        ? translated(ui, "control.brightness", "Brightness") : "";
    const int32_t minimum_title = ui_px(ui, 24);
    const int32_t volume_title_width = LV_MAX(minimum_title, text_width(volume_title, level_font));
    const int32_t brightness_title_width = LV_MAX(minimum_title, text_width(brightness_title, level_font));
    const int32_t title_width = LV_MAX(volume_title_width, brightness_title_width);
    const int32_t percent_width = text_width("100%", level_font) + 2;
    const shade_level_layout_t pair = shade_level_layout(ui, half_width, percent_width, title_width);
    slider_columns = level_count == 2 &&
        ((half_width >= ui_px(ui, compact_landscape ? 132 : 148) && pair.title_width >= title_width) ||
         (layout.round_bands && half_width >= ui_px(ui, 92))) ? 2 : 1;
    slider_width = slider_columns > 1 ? half_width : content_width;
    slider_height = ui_px(ui, 48);
    const shade_level_layout_t level_layout = slider_width == half_width ? pair :
        shade_level_layout(ui, slider_width, percent_width, title_width);
    if (ui->system_status.volume_supported) {
        ui->notification_volume = make_control_slider(ui, body, content_x,
                            slider_y, slider_width, slider_height,
                            &level_layout, level_font,
                            level_layout.title_width >= volume_title_width ? volume_title : NULL,
                            ui->system_status.volume_percent,
                            PXSYS_LEVEL_CONTROL_VOLUME,
                            &ui->shade_levels[0]);
        level_index++;
    }
    if (ui->system_status.brightness_supported) {
        ui->notification_brightness = make_control_slider(ui, body,
                            content_x + (level_index % slider_columns) * (slider_width + gap),
                            slider_y + (level_index / slider_columns) * (slider_height + gap),
                            slider_width, slider_height,
                            &level_layout, level_font,
                            level_layout.title_width >= brightness_title_width ? brightness_title : NULL,
                            ui->system_status.brightness_percent,
                            PXSYS_LEVEL_CONTROL_BRIGHTNESS,
                            &ui->shade_levels[1]);
    }

    quick_y = slider_y + ((level_count + slider_columns - 1) / slider_columns) *
                         (slider_height + gap);
    quick_size = ui_px(ui, 44);
    const bool has_screenshot = ui->screenshot_start != NULL && ui->screenshot_result != NULL;
    quick_count = 1 + has_screenshot + ui->system_status.bluetooth_supported +
                  ui->system_status.do_not_disturb_supported +
                  ui->system_status.flashlight_supported;
    quick_columns = LV_CLAMP(1, content_width / ui_px(ui, 128), LV_MIN(4, quick_count));
    if (has_screenshot && quick_count == 3 && content_width >= 3 * ui_px(ui, 92) + 2 * gap)
        quick_columns = 3;
    quick_slot_width = (content_width + gap) / quick_columns;
    if (ui->system_status.bluetooth_supported) {
        ui->toggle_controls[0].ui = ui;
        ui->toggle_controls[0].control = PXSYS_TOGGLE_BLUETOOTH;
        ui->shade_toggles[0] = make_quick_control(ui, body, content_x, quick_y, quick_slot_width - gap,
                           quick_size, LV_SYMBOL_BLUETOOTH, NULL,
                           translated(ui, "control.bluetooth", "Bluetooth"),
                           ui->system_status.bluetooth_enabled,
                           control_toggle_clicked, &ui->toggle_controls[0]);
        quick_index++;
    }
    if (has_screenshot) {
        (void)make_quick_control(ui, body,
            content_x + (quick_index % quick_columns) * quick_slot_width,
            quick_y + (quick_index / quick_columns) * (quick_size + gap),
            quick_slot_width - gap, quick_size, NULL, shade_screenshot_draw,
            translated(ui, "control.screenshot", "Screenshot"), false, shade_screenshot_clicked, ui);
        quick_index++;
    }
    if (ui->system_status.do_not_disturb_supported) {
        ui->toggle_controls[1].ui = ui;
        ui->toggle_controls[1].control = PXSYS_TOGGLE_DO_NOT_DISTURB;
        ui->shade_toggles[1] = make_quick_control(
            ui, body,
            content_x + (quick_index % quick_columns) * quick_slot_width,
            quick_y + (quick_index / quick_columns) * (quick_size + gap),
            quick_slot_width - gap, quick_size, LV_SYMBOL_BELL, NULL,
            translated(ui, "control.focus", "Focus"),
            ui->system_status.do_not_disturb_enabled,
            control_toggle_clicked, &ui->toggle_controls[1]);
        quick_index++;
    }
    if (ui->system_status.flashlight_supported) {
        ui->toggle_controls[2].ui = ui;
        ui->toggle_controls[2].control = PXSYS_TOGGLE_FLASHLIGHT;
        ui->shade_toggles[2] = make_quick_control(
            ui, body,
            content_x + (quick_index % quick_columns) * quick_slot_width,
            quick_y + (quick_index / quick_columns) * (quick_size + gap),
            quick_slot_width - gap, quick_size, LV_SYMBOL_CHARGE, NULL,
            translated(ui, "control.light", "Flashlight"),
            ui->system_status.flashlight_enabled, control_toggle_clicked,
            &ui->toggle_controls[2]);
        quick_index++;
    }
    const int32_t theme_width = quick_index % quick_columns == 0 ? content_width : quick_slot_width - gap;
    const bool dark = ui->theme.effective_scheme == PXSYS_COLOR_SCHEME_DARK;
    (void)make_quick_control(
        ui, body,
        content_x + (quick_index % quick_columns) * quick_slot_width,
        quick_y + (quick_index / quick_columns) * (quick_size + gap),
        theme_width, quick_size, NULL, dark ? appearance_dark_draw : appearance_light_draw,
        dark ? translated(ui, "control.theme", "Dark mode")
             : translated(ui, "control.theme.light", "Light mode"),
        dark, quick_theme_clicked, ui);
    body_height = quick_y + ((quick_count - 1) / quick_columns) *
                           (quick_size + gap) + quick_size;
    grip_height = ui_px(ui, PXSYS_REFERENCE_UI_GESTURE_HANDLE ? 28 : 12);
    panel_height = body_y + body_height;
    if (panel_height > panel_limit - grip_height)
        panel_height = panel_limit - grip_height;
    if (panel_height < body_y) panel_height = body_y;
    ui->notification_panel_height = panel_height;
    lv_obj_set_height(ui->notification_panel, panel_height);
    lv_obj_set_y(ui->notification_panel, ui->notification_native_page ? -ui_px(ui, 12) : -panel_height);
    lv_obj_set_height(body, panel_height - body_y);
    shade_enable_pointer_bubble(body);
    lv_obj_update_layout(body);
    lv_obj_scroll_to_y(body, ui->notification_scroll_y, LV_ANIM_OFF);
    (void)notification_refresh_controls(ui);
#if PXSYS_REFERENCE_UI_GESTURE_HANDLE
    /* The backdrop receives the swipe, independent of the visible handle. */
    lv_obj_t* grip = lv_obj_create(viewport);
    ui->notification_grip = grip;
    style_plain(grip);
    const int32_t grip_width = ui_px(ui, 40);
    const int32_t grip_line_height = ui_px(ui, 4);
    lv_obj_set_size(grip, grip_width, grip_line_height);
    lv_obj_align(grip, LV_ALIGN_BOTTOM_MID, 0,
                 panel_limit - ui->notification_shade_height - ui_px(ui, 12));
    lv_obj_set_style_bg_color(grip, color_token(ui, PXSYS_COLOR_BORDER), 0);
    lv_obj_set_style_bg_opa(grip, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(grip, LV_RADIUS_CIRCLE, 0);
#endif

    ui->notification_motion_pending = 0;
    ui->notification_progress = 0;
    ui->notification_applied_progress = 0;
    ui->status_rebuild_pending = 0;
    return true;
}

static void build_notification_shade(pxsys_reference_lvgl_t* ui,
                                     int32_t initial_progress) {
    if (prepare_notification_shade(ui))
        show_notification_shade(ui, initial_progress);
}

static void open_notification_shade(pxsys_reference_lvgl_t* ui) {
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    pxa_lvgl_motion_cancel(&ui->notification_settle_motion);
#endif
    if (ui->notification_shade == NULL || ui->status_rebuild_pending) {
        build_notification_shade(ui, 0);
        return;
    }
    /* Layout and theme rebuilds discard the shade. Changes to the available
     * controls are picked up before the next pull. */
    if (lv_obj_is_hidden(ui->notification_shade)) {
        lv_obj_scroll_to_y(ui->notification_content, 0, LV_ANIM_OFF);
        show_notification_shade(ui, 0);
    } else {
        ui->notification_shade_open = 1;
    }
    notification_refresh_values(ui);
}

static void status_bar_event(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    lv_indev_t* indev = lv_event_get_indev(event);
    lv_point_t point;
    if (!ui_valid(ui)) return;
    if (lv_event_get_code(event) == LV_EVENT_KEY) {
        if (!ui->locked && lv_event_get_key(event) == LV_KEY_ENTER) {
            open_notification_shade(ui);
            settle_notification_shade(ui, 256);
        }
        return;
    }
    if (indev != NULL && lv_indev_get_type(indev) == LV_INDEV_TYPE_KEYPAD) return;
    if (!ui_valid(ui) || indev == NULL) return;
    lv_indev_get_point(indev, &point);
    if (lv_event_get_code(event) == LV_EVENT_PRESSED) {
        ui->status_press_y = point.y;
        ui->notification_dragging = 1;
        ui->notification_drag_moved = 0;
    } else if (lv_event_get_code(event) == LV_EVENT_PRESSING) {
        int32_t distance = point.y - ui->status_press_y;
        int32_t progress;
        /* The transparent edge target owns the whole first gesture. Reveal
         * chrome only after release, so rebuilding cannot turn this same drag
         * into a notification-shade gesture or leak it to the game. */
        if (!status_bar_is_visible(ui) ||
            (distance < 4 && !ui->notification_shade_open)) return;
        if (distance >= 6) ui->notification_drag_moved = 1;
        if (ui->notification_shade == NULL ||
            !ui->notification_shade_open) {
            open_notification_shade(ui);
            ui->notification_dragging = 1;
            ui->notification_drag_moved = distance >= 6;
        }
        progress = (int32_t)((int64_t)point.y * 256 /
                             ui->notification_shade_height);
        notification_drag_progress(ui, progress);
    } else if (lv_event_get_code(event) == LV_EVENT_RELEASED) {
        int32_t distance = point.y - ui->status_press_y;
        if (!status_bar_is_visible(ui) && distance >= 8) {
            reveal_chrome(ui, status_bar_mode(ui) == PXSYS_WINDOW_BAR_HIDDEN
                                  ? CHROME_REVEALED_HIDDEN_STATUS
                                  : CHROME_REVEALED_TRANSIENT);
        } else if (ui->notification_shade_open) {
            int32_t open = !ui->notification_drag_moved ||
                           ui->notification_progress >= 64;
            ui->notification_dragging = 0;
            settle_notification_shade(ui, open ? 256 : 0);
        } else if (point.y >= ui->status_press_y &&
                   status_bar_is_visible(ui)) {
            open_notification_shade(ui);
            settle_notification_shade(ui, 256);
        }
        ui->notification_dragging = 0;
    } else if (lv_event_get_code(event) == LV_EVENT_PRESS_LOST) {
        int32_t target = ui->notification_drag_moved ||
                                 ui->notification_progress >= 64
                             ? 256 : 0;
        ui->notification_dragging = 0;
        if (ui->notification_shade_open)
            settle_notification_shade(ui, target);
    }
}

static void navigation_handle_reset(pxsys_reference_lvgl_t* ui) {
    if (ui->navigation_handle == NULL) return;
    lv_obj_set_width(ui->navigation_handle,
                     (lv_coord_t)ui->navigation_handle_width);
    lv_obj_align(ui->navigation_handle, LV_ALIGN_BOTTOM_MID, 0, -5);
}

static void navigation_gesture_event(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    lv_indev_t* indev = lv_event_get_indev(event);
    lv_point_t point;
    if (!ui_valid(ui) || indev == NULL) return;
    lv_indev_get_point(indev, &point);
    lv_event_code_t code = lv_event_get_code(event);
    int32_t distance;
    if (code == LV_EVENT_PRESSED) {
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
        pxa_lvgl_motion_cancel(&ui->application_restore_motion);
#endif
        ui->navigation_press_x = point.x;
        ui->navigation_press_y = point.y;
        ui->navigation_last_x = point.x;
        ui->navigation_last_y = point.y;
        ui->navigation_last_motion_tick = lv_tick_get();
        ui->navigation_dragging = 1;
        ui->navigation_from_home =
            ui->content_active && ui->active_page == REFERENCE_PAGE_HOME;
        return;
    }
    if (code == LV_EVENT_PRESS_LOST) {
        /* The drag was interrupted (for example by a rebuild); undo whatever
         * motion it applied so the application does not stay transformed. */
        ui->navigation_dragging = 0;
        ui->navigation_from_home = 0;
        navigation_handle_reset(ui);
        application_scale_reset(ui);
        return;
    }
    distance = ui->navigation_press_y - point.y;
    if (code == LV_EVENT_PRESSING || code == LV_EVENT_GESTURE) {
        int32_t delta_x = point.x - ui->navigation_last_x;
        int32_t delta_y = point.y - ui->navigation_last_y;
        if (delta_x < 0) delta_x = -delta_x;
        if (delta_y < 0) delta_y = -delta_y;
        if (delta_x >= NAVIGATION_GESTURE_MOTION_SLOP ||
            delta_y >= NAVIGATION_GESTURE_MOTION_SLOP) {
            ui->navigation_last_x = point.x;
            ui->navigation_last_y = point.y;
            ui->navigation_last_motion_tick = lv_tick_get();
        }
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
        if (ui->animations_enabled) {
            const int32_t max_progress = (int32_t)ui->display.height / 3;
            const int32_t progress = LV_CLAMP(0, distance, max_progress);
            /* An integer slide keeps the app attached to the finger without
             * rasterizing the full subtree into a transformed, masked layer
             * on each sample. A direct Surface can supply one reusable image. */
            if (!ui->navigation_from_home) {
                lv_obj_t* app = application_root(ui);
                const int32_t y = -progress / 3;
                if (app != NULL && y != application_y_get(app)) {
                    if (y != 0) application_motion_capture(ui, app);
                    application_y_set(app, y);
                }
            }
            if (ui->navigation_handle != NULL) {
                lv_obj_set_width(ui->navigation_handle,
                                 ui->navigation_handle_width + progress / 3);
            }
        }
#endif
        return;
    }
    if (code != LV_EVENT_RELEASED) return;
    ui->navigation_dragging = 0;
    navigation_handle_reset(ui);
    if (distance > NAVIGATION_GESTURE_COMMIT_DISTANCE) {
        if (ui->navigation_from_home) {
            if (ui->interrupt_launch_animation != NULL) ui->interrupt_launch_animation();
            application_scale_reset(ui);
            ui->task_switcher_handoff = 1;
            build_task_switcher(ui);
        } else if (lv_tick_elaps(ui->navigation_last_motion_tick) >=
                   NAVIGATION_GESTURE_HOLD_MS) {
            ui->task_switcher_handoff = 1;
            capture_current_task(ui, 1);
            build_task_switcher(ui);
            application_scale_reset(ui);
        } else {
            return_to_home(ui);
        }
    } else {
        animate_application(ui, 256, 0, 0);
    }
    ui->navigation_from_home = 0;
}

static void transient_navigation_reveal_event(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    lv_indev_t* indev = lv_event_get_indev(event);
    lv_point_t point;
    lv_event_code_t code = lv_event_get_code(event);
    if (!ui_valid(ui) || indev == NULL) return;
    lv_indev_get_point(indev, &point);
    if (code == LV_EVENT_PRESSED) {
        ui->navigation_press_y = point.y;
        ui->navigation_dragging = 1;
        return;
    }
    if (code == LV_EVENT_RELEASED) {
        int32_t distance = ui->navigation_press_y - point.y;
        ui->navigation_dragging = 0;
        if (distance >= 8) {
            /* App chrome policy cannot remove the system's Home escape. */
            if (navigation_bar_mode(ui) == PXSYS_WINDOW_BAR_HIDDEN)
                reveal_chrome(ui, CHROME_REVEALED_HIDDEN_NAVIGATION);
            else reveal_transient_chrome(ui);
        }
    } else if (code == LV_EVENT_PRESS_LOST) {
        ui->navigation_dragging = 0;
    }
}

#if PXSYS_REFERENCE_UI_CELLULAR
static void make_signal_icon(pxsys_reference_lvgl_t* ui, lv_obj_t* parent,
                             int32_t x, int32_t center_y) {
    uint8_t index;
    uint8_t level = radio_signal_level(ui, PXSYS_NETWORK_CELLULAR);
    for (index = 0; index < 4; ++index) {
        lv_obj_t* bar = lv_obj_create(parent);
        int32_t height = 3 + (int32_t)index * 3;
        style_plain(bar);
        lv_obj_set_size(bar, 2, height);
        lv_obj_set_pos(bar, x + (int32_t)index * 4,
                       center_y + 6 - height);
        lv_obj_set_style_radius(bar, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(
            bar,
            bar_icon_color(ui, 0,
                        radio_connected(ui, PXSYS_NETWORK_CELLULAR) &&
                                index < level
                            ? PXSYS_COLOR_TEXT_PRIMARY : PXSYS_COLOR_BORDER),
            0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    }
}
#endif

#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS || PXSYS_REFERENCE_UI_WIFI
static void draw_wifi_strength(lv_layer_t* layer, int32_t x, int32_t y, uint8_t level,
                               lv_color_t active, lv_color_t inactive) {
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.center.x = x + 8;
    arc.center.y = y + 13;
    arc.start_angle = 225;
    arc.end_angle = 315;
    arc.width = 2;
    arc.rounded = 1;
    /* A dot and three arcs give four distinct connected signal levels.
     * Unlit arcs retain the icon outline instead of fading the whole symbol. */
    for (uint8_t index = 0; index < 3; ++index) {
        arc.radius = (uint16_t)(4 + index * 3);
        arc.color = level >= index + 2 ? active : inactive;
        lv_draw_arc(layer, &arc);
    }
    lv_draw_rect_dsc_t dot;
    lv_draw_rect_dsc_init(&dot);
    dot.bg_color = level ? active : inactive;
    dot.bg_opa = LV_OPA_COVER;
    dot.radius = LV_RADIUS_CIRCLE;
    /* Arc rasterization is centered between pixels on this even-sized canvas.
     * A 2x2 dot shares that center; an odd 3x3 dot drifts half a pixel right. */
    const lv_area_t dot_area = {x + 7, y + 12, x + 8, y + 13};
    lv_draw_rect(layer, &dot, &dot_area);
}
#endif

#if PXSYS_REFERENCE_UI_WIFI
static void wifi_status_icon_deleted(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    if (ui->wifi_status_icon == lv_event_get_current_target(event)) ui->wifi_status_icon = NULL;
}

static void wifi_icon_draw(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    lv_obj_t* icon = lv_event_get_target(event);
    lv_layer_t* layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(icon, &area);
    const int connected = radio_connected(ui, PXSYS_NETWORK_WIFI);
    const bool joining = ui->wifi_join_ssid[0] != 0;
    const uint8_t level = joining ? 1 + (ui->wifi_join_tick / 300) % 4 : connected ? radio_signal_level(ui, PXSYS_NETWORK_WIFI) : 0;
    const lv_color_t active = bar_icon_color(ui, 0, PXSYS_COLOR_TEXT_PRIMARY);
    const lv_color_t inactive = bar_icon_color(ui, 0, PXSYS_COLOR_BORDER);
    draw_wifi_strength(layer, area.x1, area.y1, level, active, inactive);
    if (!joining && !connected) {
        lv_draw_line_dsc_t slash;
        lv_draw_line_dsc_init(&slash);
        slash.p1.x = area.x1 + 2; slash.p1.y = area.y1 + 2;
        slash.p2.x = area.x1 + 14; slash.p2.y = area.y1 + 14;
        slash.width = 2;
        slash.round_start = slash.round_end = 1;
        slash.color = bar_icon_color(ui, 0, PXSYS_COLOR_TEXT_SECONDARY);
        lv_draw_line(layer, &slash);
    }
}

static void make_wifi_icon(pxsys_reference_lvgl_t* ui, lv_obj_t* parent,
                           int32_t x, int32_t center_y) {
    lv_obj_t* icon = lv_obj_create(parent);
    style_plain(icon);
    lv_obj_set_size(icon, 16, 16);
    lv_obj_set_pos(icon, x, center_y - 8);
    ui->wifi_status_icon = icon;
    lv_obj_add_event_cb(icon, wifi_status_icon_deleted, LV_EVENT_DELETE, ui);
    lv_obj_add_event_cb(icon, wifi_icon_draw, LV_EVENT_DRAW_MAIN, ui);
}
#endif

static void make_battery_icon(pxsys_reference_lvgl_t* ui, lv_obj_t* parent,
                              int32_t x, int32_t center_y) {
    if (ui->system_status.external_power_supported &&
        ui->system_status.external_power_connected) {
        const lv_font_t* font = LV_FONT_DEFAULT;
        lv_obj_t* icon = make_label(parent,
                                    ui->system_status.charging ? LV_SYMBOL_CHARGE : LV_SYMBOL_USB, font,
                                    bar_icon_color(ui, 0, PXSYS_COLOR_TEXT_PRIMARY));
        lv_obj_set_pos(icon, x + 7, center_y - font->line_height / 2);
        return;
    }
    lv_obj_t* body = lv_obj_create(parent);
    lv_obj_t* fill;
    lv_obj_t* cap;
    uint32_t percent = ui->system_status.battery_valid
                           ? ui->system_status.battery_percent : 0;
    int32_t fill_width = (int32_t)(16u * percent / 100u);
    style_plain(body);
    lv_obj_set_pos(body, x, center_y - 6);
    lv_obj_set_size(body, 22, 12);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(body, 1, 0);
    lv_obj_set_style_border_color(body,
                                  bar_icon_color(ui, 0, PXSYS_COLOR_TEXT_PRIMARY), 0);
    lv_obj_set_style_radius(body, 3, 0);
    fill = lv_obj_create(body);
    style_plain(fill);
    if (fill_width < 2 && percent != 0) fill_width = 2;
    lv_obj_set_size(fill, fill_width, 6);
    lv_obj_align(fill, LV_ALIGN_LEFT_MID, 2, 0);
    lv_obj_set_style_radius(fill, 1, 0);
    lv_obj_set_style_bg_color(
        fill, ui->system_status.charging
            ? color_token(ui, PXSYS_COLOR_SUCCESS)
            : percent <= 15 && ui->system_status.battery_valid
                ? color_token(ui, PXSYS_COLOR_ERROR)
                : bar_icon_color(ui, 0, PXSYS_COLOR_TEXT_PRIMARY), 0);
    lv_obj_set_style_bg_opa(fill, LV_OPA_COVER, 0);
    cap = lv_obj_create(parent);
    style_plain(cap);
    lv_obj_set_pos(cap, x + 23, center_y - 3);
    lv_obj_set_size(cap, 2, 6);
    lv_obj_set_style_radius(cap, 1, 0);
    lv_obj_set_style_bg_color(cap,
                              bar_icon_color(ui, 0, PXSYS_COLOR_TEXT_PRIMARY), 0);
    lv_obj_set_style_bg_opa(cap, LV_OPA_COVER, 0);
}

static int status_clock_refresh(pxsys_reference_lvgl_t* ui) {
    char time[8];
    if (ui->status_clock == NULL) return 0;
    snprintf(time, sizeof(time),
             ui->system_status.time_valid ? "%02u:%02u" : "--:--",
             (unsigned)ui->system_status.hour, (unsigned)ui->system_status.minute);
    if (strcmp(time, lv_label_get_text(ui->status_clock)) == 0) return 0;
    lv_label_set_text(ui->status_clock, time);
    return 1;
}

static void build_status_bar(pxsys_reference_lvgl_t* ui,
                             const pxsys_reference_layout_t* layout) {
    lv_obj_t* status = ui->status_bar;
    int reuse = status != NULL;
    if (reuse) lv_obj_clean(status);
    else status = lv_obj_create(ui->root);
    pxsys_rect_t content_area = layout->safe_area;
    const lv_font_t* clock_font = typography_font(ui, PXSYS_TYPOGRAPHY_LABEL);
    const int show_battery = ui->system_status.battery_valid ||
        (ui->system_status.external_power_supported && ui->system_status.external_power_connected);
    uint32_t content_height =
        clock_font != NULL && clock_font->line_height > 0
            ? (uint32_t)clock_font->line_height : 16u;
#if PXSYS_REFERENCE_UI_BATTERY_PERCENT
    lv_obj_t* percent_label;
    const lv_font_t* percent_font;
#if PXSYS_REFERENCE_UI_WIFI || PXSYS_REFERENCE_UI_CELLULAR
    int32_t percent_width;
#endif
#endif
#if PXSYS_REFERENCE_UI_BATTERY_PERCENT
    char percent_text[8];
#endif
    int32_t safe_right;
    int32_t safe_top = layout->safe_area.y;
    int32_t battery_x;
#if PXSYS_REFERENCE_UI_WIFI || PXSYS_REFERENCE_UI_CELLULAR
    int32_t indicator_x;
#endif
    int32_t center_y = safe_top +
        ((int32_t)layout->status_bar.height - safe_top) / 2;
    if (content_height < 16u) content_height = 16u;
    if (content_height <= layout->status_bar.height)
        (void)pxsys_reference_layout_status_content_rect(
            &ui->display, layout, content_height, &content_area);
    if (layout->round_bands)
        center_y = content_area.y + (int32_t)content_height / 2;
    const int32_t align_y = center_y - (int32_t)layout->status_bar.height / 2;
    safe_right = content_area.x + (int32_t)content_area.width;
    battery_x = safe_right - (int32_t)layout->outer_padding - 25;
    ui->status_bar = status;
    style_plain(status);
    lv_obj_set_pos(status, layout->status_bar.x, layout->status_bar.y);
    lv_obj_set_size(status, (lv_coord_t)layout->status_bar.width,
                    (lv_coord_t)layout->status_bar.height);
    style_bar_background(ui, status, 0);
    if (ui->features & PXSYS_REFERENCE_UI_NOTIFICATION_SHADE) {
        pxsys_lvgl_add_flags(status, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
        if (!reuse) {
            lv_obj_add_event_cb(status, status_bar_event, LV_EVENT_PRESSED, ui);
            lv_obj_add_event_cb(status, status_bar_event, LV_EVENT_PRESSING, ui);
            lv_obj_add_event_cb(status, status_bar_event, LV_EVENT_RELEASED, ui);
            lv_obj_add_event_cb(status, status_bar_event, LV_EVENT_PRESS_LOST, ui);
            lv_obj_add_event_cb(status, status_bar_event, LV_EVENT_KEY, ui);
        }
    }
    ui->status_clock = make_label(
        status, "", clock_font, bar_icon_color(ui, 0, PXSYS_COLOR_TEXT_PRIMARY));
    status_clock_refresh(ui);
    lv_obj_align(ui->status_clock, LV_ALIGN_LEFT_MID,
                 content_area.x + (int32_t)layout->outer_padding,
                 align_y);
#if PXSYS_REFERENCE_UI_BATTERY_PERCENT
#if PXSYS_REFERENCE_UI_WIFI || PXSYS_REFERENCE_UI_CELLULAR
    percent_width = 0;
#endif
    if (ui->system_status.battery_valid &&
        !(ui->system_status.external_power_supported &&
          ui->system_status.external_power_connected && ui->system_status.charging)) {
        snprintf(percent_text, sizeof(percent_text), "%u%%",
                 (unsigned)ui->system_status.battery_percent);
        percent_font = typography_font(ui, PXSYS_TYPOGRAPHY_CAPTION);
        percent_label = make_label(status, percent_text, percent_font,
                                   bar_icon_color(ui, 0, PXSYS_COLOR_TEXT_SECONDARY));
        lv_label_set_long_mode(percent_label, LV_LABEL_LONG_MODE_CLIP);
        lv_obj_set_width(percent_label, LV_SIZE_CONTENT);
        lv_obj_set_height(percent_label,
                          percent_font != NULL ? percent_font->line_height
                                               : LV_SIZE_CONTENT);
        lv_obj_set_style_text_align(percent_label, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(percent_label, LV_ALIGN_RIGHT_MID,
                     -((int32_t)layout->viewport.width - safe_right) -
                         (int32_t)layout->outer_padding - 29,
                     align_y);
#if PXSYS_REFERENCE_UI_WIFI || PXSYS_REFERENCE_UI_CELLULAR
        percent_width = text_width(percent_text, percent_font);
#endif
    }
#endif
#if PXSYS_REFERENCE_UI_WIFI || PXSYS_REFERENCE_UI_CELLULAR
#if PXSYS_REFERENCE_UI_BATTERY_PERCENT
    indicator_x = show_battery
                      ? battery_x - 4 - percent_width - 8 - 16
                      : safe_right - (int32_t)layout->outer_padding - 16;
#else
    indicator_x = show_battery
                      ? safe_right - (int32_t)layout->outer_padding - 45
                      : safe_right - (int32_t)layout->outer_padding - 16;
#endif
#endif
#if PXSYS_REFERENCE_UI_CELLULAR
    if (radio_supported(ui, PXSYS_NETWORK_CELLULAR) &&
        radio_enabled(ui, PXSYS_NETWORK_CELLULAR)) {
        make_signal_icon(ui, status, indicator_x, center_y);
        indicator_x -= 22;
    }
#endif
#if PXSYS_REFERENCE_UI_WIFI
    if (radio_supported(ui, PXSYS_NETWORK_WIFI) &&
        radio_enabled(ui, PXSYS_NETWORK_WIFI))
        make_wifi_icon(ui, status, indicator_x, center_y);
#endif
    if (show_battery)
        make_battery_icon(ui, status, battery_x, center_y);
    ui->status_bar_rebuild_pending = 0;
}

static pxa_lvgl_dialog_style_t dialog_style(const pxsys_reference_lvgl_t* ui) {
    return (pxa_lvgl_dialog_style_t){
        .surface = color_token(ui, PXSYS_COLOR_SURFACE),
        .container = color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_HIGH),
        .panel = color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_LOW),
        .text = color_token(ui, PXSYS_COLOR_TEXT_PRIMARY),
        .muted = color_token(ui, PXSYS_COLOR_TEXT_SECONDARY),
        .outline = color_token(ui, PXSYS_COLOR_OUTLINE_VARIANT),
        .primary = color_token(ui, PXSYS_COLOR_ACCENT),
        .on_primary = color_token(ui, PXSYS_COLOR_ON_ACCENT),
        .primary_container = color_token(ui, PXSYS_COLOR_PRIMARY_CONTAINER),
        .on_primary_container = color_token(ui, PXSYS_COLOR_ON_PRIMARY_CONTAINER),
        .error_container = color_token(ui, PXSYS_COLOR_ERROR_CONTAINER),
        .on_error_container = color_token(ui, PXSYS_COLOR_ON_ERROR_CONTAINER),
        .spacing = ui->theme.base_spacing_px,
        .radius = ui->theme.base_radius_px,
        .label_font = typography_font(ui, PXSYS_TYPOGRAPHY_LABEL),
    };
}

static void toast_apply_theme(pxsys_reference_lvgl_t* ui,
                              pxsys_toast_tone_t tone) {
    if (ui->toast == NULL) return;
    pxa_lvgl_dialog_style_t style = dialog_style(ui);
    pxsys_color_token_t accent;
    switch (tone) {
        case PXSYS_TOAST_SUCCESS: accent = PXSYS_COLOR_SUCCESS; break;
        case PXSYS_TOAST_WARNING: accent = PXSYS_COLOR_WARNING; break;
        case PXSYS_TOAST_ERROR: accent = PXSYS_COLOR_ERROR; break;
        default: accent = PXSYS_COLOR_SURFACE_CONTAINER_HIGH; break;
    }
    style.container = lv_color_mix(color_token(ui, accent), style.container, LV_OPA_10);
    pxa_lvgl_toast_style(ui->toast, &style);
}

static void toast_reposition(pxsys_reference_lvgl_t* ui) {
    pxsys_reference_layout_t layout;
    int32_t bottom_offset;
    int32_t max_width;
    if (ui->toast == NULL ||
        pxsys_reference_layout_compute(&ui->display, &layout) != PXSYS_STATUS_OK)
        return;
    max_width = LV_MIN(ui_px(ui, 388), (int32_t)layout.safe_area.width -
                      2 * (int32_t)layout.outer_padding);
    max_width = LV_MAX(max_width, 1);
    lv_obj_set_style_min_width(ui->toast, LV_MIN(ui_px(ui, 96), max_width), 0);
    lv_obj_set_style_max_width(ui->toast, max_width, 0);
    bottom_offset = (int32_t)ui->display.height -
                    layout.safe_area.y - (int32_t)layout.safe_area.height;
    if ((ui->active_chrome & PXSYS_REFERENCE_UI_NAVIGATION_BAR) &&
        navigation_bar_is_visible(ui)) {
        if (ui->navigation_mode == PXSYS_NAVIGATION_BUTTONS) {
            bottom_offset = LV_MAX(bottom_offset, (int32_t)layout.navigation_bar.height);
        } else if (ui->navigation_handle != NULL) {
            bottom_offset = LV_MAX(bottom_offset, (int32_t)gesture_strip_height(&layout));
        }
    }
    const int32_t x = layout.safe_area.x +
        ((int32_t)layout.safe_area.width - (int32_t)ui->display.width) / 2;
    if (ui->app_ime != NULL && !lv_obj_is_hidden(ui->app_ime)) {
        lv_area_t keyboard;
        lv_obj_get_coords(ui->app_ime, &keyboard);
        /* On short, wide screens the field and its action occupy the gap
         * just above the keyboard. The center of the header is free. */
        if (layout.safe_area.width >= (uint32_t)ui_px(ui, 450) &&
            keyboard.y1 < (int32_t)ui->display.height * 3 / 5) {
            const int32_t top = status_bar_is_visible(ui)
                ? layout.status_bar.y + (int32_t)layout.status_bar.height
                : layout.safe_area.y;
            lv_obj_align(ui->toast, LV_ALIGN_TOP_MID, x, top + ui_px(ui, 8));
            return;
        }
        bottom_offset = LV_MAX(bottom_offset, (int32_t)ui->display.height - keyboard.y1);
    }
    lv_obj_align(ui->toast, LV_ALIGN_BOTTOM_MID, x, -(bottom_offset + ui_px(ui, 12)));
}

static void toast_restack(pxsys_reference_lvgl_t* ui) {
    lv_obj_t* top_layer;
    int32_t root_index;
    if (ui->toast == NULL || ui->root == NULL) return;
    top_layer = lv_display_get_layer_top(lv_obj_get_display(ui->root));
    if (ui->parent != top_layer) {
        lv_obj_move_foreground(ui->toast);
        return;
    }
    root_index = lv_obj_get_index(ui->root);
    if (root_index >= 0)
        lv_obj_move_to_index(ui->toast, root_index + 1);
}

static void volume_osd_restack(pxsys_reference_lvgl_t* ui) {
    if (ui->volume_osd == NULL || ui->root == NULL) return;
    if (ui->parent == lv_display_get_layer_top(lv_obj_get_display(ui->root))) {
        int32_t root_index = lv_obj_get_index(ui->root);
        if (root_index >= 0)
            lv_obj_move_to_index(ui->volume_osd, root_index + 1);
    } else {
        lv_obj_move_foreground(ui->volume_osd);
    }
}

static void volume_osd_apply_theme(pxsys_reference_lvgl_t* ui) {
    if (ui->volume_osd == NULL) return;
    lv_obj_set_style_bg_color(ui->volume_osd,
                              color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_HIGH), 0);
    lv_obj_set_style_text_color(ui->volume_osd_icon,
                                color_token(ui, PXSYS_COLOR_TEXT_PRIMARY), 0);
    lv_obj_set_style_text_color(ui->volume_osd_value,
                                color_token(ui, PXSYS_COLOR_TEXT_PRIMARY), 0);
    lv_obj_set_style_bg_color(ui->volume_osd_bar,
                              color_token(ui, PXSYS_COLOR_BORDER), LV_PART_MAIN);
    lv_obj_set_style_bg_color(ui->volume_osd_bar,
                              color_token(ui, PXSYS_COLOR_ACCENT),
                              LV_PART_INDICATOR);
}

static void feedback_set_visible(pxsys_reference_lvgl_t* ui, lv_obj_t* object,
                                 uint8_t* visible, bool shown) {
    if (*visible == shown) return;
    *visible = shown;
    lv_obj_set_hidden(object, !shown);
    update_system_overlay(ui);
}

#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
static void feedback_frame(void* context, const int32_t* values, size_t count) {
    feedback_motion_t* motion = context;
    lv_obj_t* object = motion->timeline.owner;
    (void)count;
    if (lv_obj_get_style_opa(object, 0) != values[0])
        lv_obj_set_style_opa(object, (lv_opa_t)values[0], 0);
    if (lv_obj_get_style_translate_y(object, 0) != values[1])
        lv_obj_set_style_translate_y(object, values[1], 0);
    feedback_set_visible(motion->ui, object, motion->visible, values[0] > LV_OPA_TRANSP);
}
#endif

static void feedback_set(pxsys_reference_lvgl_t* ui, lv_obj_t* object,
                         uint8_t* visible, bool shown) {
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    feedback_motion_t* motion = object == ui->toast ? &ui->toast_motion : &ui->volume_osd_motion;
    pxa_lvgl_motion_t* timeline = &motion->timeline;
    /* Native pages draw the widget directly. A direct application Surface
     * needs a new composited overlay snapshot for property changes. */
    if (ui->animations_enabled && ui->content_active) {
        const int32_t offset = lv_obj_get_style_align(object, 0) == LV_ALIGN_TOP_MID
            ? -ui_px(ui, 8) : ui_px(ui, 8);
        const int32_t targets[] = {shown ? LV_OPA_COVER : LV_OPA_TRANSP,
                                   shown ? 0 : offset};
        const uint16_t duration = shown ? 150 : 120;
        const lv_anim_path_cb_t easing = shown ? lv_anim_path_ease_out : lv_anim_path_linear;
        if (pxa_lvgl_motion_is_running(timeline)) {
            if (timeline->tracks[0].to == targets[0]) return;
            /* A barely visible notice can disappear on the next refresh.
             * Reverse from its last delivered opacity and offset. */
            const uint16_t remaining = (uint16_t)LV_ABS(targets[0] - timeline->values[0]);
            const uint32_t reverse_ms = pxa_tween_remaining_ms(duration, remaining, LV_OPA_COVER);
            if (pxa_lvgl_motion_retarget(timeline, targets, 2, reverse_ms, easing)) return;
        }
        if (*visible == shown) return;
        motion->ui = ui;
        motion->visible = visible;
        const pxa_lvgl_motion_track_t tracks[] = {
            {shown ? LV_OPA_30 : LV_OPA_COVER, targets[0]},
            {shown ? offset : 0, targets[1]},
        };
        const pxa_lvgl_motion_spec_t spec = {
            .tracks = tracks, .count = 2, .duration_ms = duration, .easing = easing,
            .frame = feedback_frame, .context = motion,
        };
        if (pxa_lvgl_motion_start(timeline, object, &spec)) return;
    }
    if (timeline->owner != NULL) {
        pxa_lvgl_motion_cancel(timeline);
        lv_obj_set_style_opa(object, LV_OPA_COVER, 0);
        lv_obj_set_style_translate_y(object, 0, 0);
    }
#endif
    feedback_set_visible(ui, object, visible, shown);
}

static void volume_osd_hide(lv_timer_t* timer) {
    pxsys_reference_lvgl_t* ui = lv_timer_get_user_data(timer);
    lv_timer_pause(timer);
    if (!ui_valid(ui) || ui->volume_osd == NULL || !ui->volume_osd_visible) return;
    feedback_set(ui, ui->volume_osd, &ui->volume_osd_visible, false);
}

static void volume_osd_show(pxsys_reference_lvgl_t* ui, uint8_t percent) {
    pxsys_reference_layout_t layout;
    int32_t width;
    int32_t top;
    if (!ui_valid(ui) || ui->parent == NULL ||
        pxsys_reference_layout_compute(&ui->display, &layout) != PXSYS_STATUS_OK)
        return;
    const int32_t icon_width = ui_px(ui, 16);
    const int32_t inset = ui_px(ui, 10);
    const int32_t value_width = ui_px(ui, 40);
    width = LV_MIN(ui_px(ui, 216), (int32_t)layout.safe_area.width - inset * 2);
    if (width <= 0) return;
    top = layout.safe_area.y;
    if (status_bar_is_visible(ui))
        top = LV_MAX(top, (int32_t)layout.status_bar.height);
    top += ui_px(ui, 6);
    if (ui->volume_osd == NULL) {
        ui->volume_osd = lv_obj_create(ui->parent);
        style_plain(ui->volume_osd);
        lv_obj_set_style_bg_opa(ui->volume_osd, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(ui->volume_osd, LV_RADIUS_CIRCLE, 0);
        ui->volume_osd_icon = make_label(ui->volume_osd, LV_SYMBOL_VOLUME_MAX,
            typography_font(ui, PXSYS_TYPOGRAPHY_LABEL),
            color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
        lv_obj_align(ui->volume_osd_icon, LV_ALIGN_LEFT_MID, inset, 0);
        ui->volume_osd_bar = lv_bar_create(ui->volume_osd);
        lv_obj_align(ui->volume_osd_bar, LV_ALIGN_LEFT_MID, inset * 2 + icon_width, 0);
        lv_obj_set_height(ui->volume_osd_bar, ui_px(ui, 6));
        lv_bar_set_range(ui->volume_osd_bar, 0, 100);
        lv_obj_set_style_radius(ui->volume_osd_bar, LV_RADIUS_CIRCLE,
                                 LV_PART_MAIN);
        lv_obj_set_style_radius(ui->volume_osd_bar, LV_RADIUS_CIRCLE,
                                 LV_PART_INDICATOR);
        ui->volume_osd_value = make_label(
            ui->volume_osd, "", typography_font(ui, PXSYS_TYPOGRAPHY_LABEL),
            color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
        lv_obj_set_width(ui->volume_osd_value, value_width);
        lv_obj_align(ui->volume_osd_value, LV_ALIGN_RIGHT_MID, -inset, 0);
        lv_obj_set_style_text_align(ui->volume_osd_value, LV_TEXT_ALIGN_RIGHT, 0);
        volume_osd_apply_theme(ui);
    }
    lv_obj_set_size(ui->volume_osd, width, ui_px(ui, 36));
    lv_obj_align(ui->volume_osd, LV_ALIGN_TOP_MID,
        layout.safe_area.x + ((int32_t)layout.safe_area.width - (int32_t)ui->display.width) / 2,
        top);
    lv_obj_set_width(ui->volume_osd_bar,
        LV_MAX(1, width - inset * 4 - icon_width - value_width));
    lv_label_set_text_static(ui->volume_osd_icon,
                             percent == 0 ? LV_SYMBOL_MUTE : LV_SYMBOL_VOLUME_MAX);
    lv_bar_set_value(ui->volume_osd_bar, percent, LV_ANIM_OFF);
    lv_label_set_text_fmt(ui->volume_osd_value, "%u%%", (unsigned)percent);
    volume_osd_restack(ui);
    const bool was_visible = ui->volume_osd_visible;
    feedback_set(ui, ui->volume_osd, &ui->volume_osd_visible, true);
    if (was_visible) update_system_overlay(ui);
    if (ui->volume_osd_timer == NULL)
        ui->volume_osd_timer = lv_timer_create(volume_osd_hide, 1800, ui);
    else {
        lv_timer_set_period(ui->volume_osd_timer, 1800);
        lv_timer_reset(ui->volume_osd_timer);
        lv_timer_resume(ui->volume_osd_timer);
    }
}

static void toast_hide(lv_timer_t* timer) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_timer_get_user_data(timer);
    lv_timer_pause(timer);
    if (!ui_valid(ui) || ui->toast == NULL || !ui->toast_visible) return;
    feedback_set(ui, ui->toast, &ui->toast_visible, false);
}

static void toast_posted(void* context, const pxsys_toast_message_t* toast) {
    pxsys_reference_lvgl_t* ui = (pxsys_reference_lvgl_t*)context;
    uint32_t duration;
    if (!ui_valid(ui) || toast == NULL) return;
    duration = toast->duration_ms == 0 ? 2500 : toast->duration_ms;
    if (ui->toast_timer == NULL)
        ui->toast_timer = lv_timer_create(toast_hide, duration, ui);
    if (ui->toast_timer == NULL) return;
    const bool create = ui->toast == NULL;
    if (ui->toast == NULL) {
        ui->toast = lv_label_create(ui->parent);
        lv_obj_set_size(ui->toast, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    }
    const char* prefix = "";
    switch (toast->tone) {
        case PXSYS_TOAST_SUCCESS: prefix = LV_SYMBOL_OK "  "; break;
        case PXSYS_TOAST_WARNING: prefix = LV_SYMBOL_WARNING "  "; break;
        case PXSYS_TOAST_ERROR: prefix = LV_SYMBOL_CLOSE "  "; break;
        default: break;
    }
    const size_t prefix_size = strlen(prefix);
    const char* shown = lv_label_get_text(ui->toast);
    const bool text_changed = strlen(shown) != prefix_size + toast->message.size ||
        memcmp(shown, prefix, prefix_size) != 0 ||
        memcmp(shown + prefix_size, toast->message.data, toast->message.size) != 0;
    if (text_changed)
        lv_label_set_text_fmt(ui->toast, "%s%.*s", prefix, (int)toast->message.size,
                              toast->message.data);
    const bool tone_changed = create || ui->toast_tone != toast->tone;
    if (tone_changed) toast_apply_theme(ui, toast->tone);
    ui->toast_tone = toast->tone;
    const bool was_visible = ui->toast_visible;
    if (!was_visible) {
        toast_reposition(ui);
        toast_restack(ui);
    }
    feedback_set(ui, ui->toast, &ui->toast_visible, true);
    if (was_visible && (text_changed || tone_changed))
        update_system_overlay(ui);
    lv_timer_set_period(ui->toast_timer, duration);
    lv_timer_reset(ui->toast_timer);
    lv_timer_resume(ui->toast_timer);
}

static lv_obj_t* make_page_button(pxsys_reference_lvgl_t* ui, lv_obj_t* parent,
                                  const char* text, pxa_lvgl_action_t action,
                                  lv_event_cb_t clicked, void* user_data) {
    const pxa_lvgl_dialog_style_t style = dialog_style(ui);
    lv_obj_t* button = pxa_lvgl_button_create(parent);
    if (button == NULL) return NULL;
    navigation_tag_focus(button, text);
    lv_obj_set_width(button, LV_PCT(100));
    lv_obj_set_height(button, ui_px(ui, 42));
    pxa_lvgl_dialog_action_style(button, &style, action);
    lv_obj_t* label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    pxa_lvgl_dialog_center_action_label(label);
    if (clicked != NULL)
        lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, user_data);
    return button;
}

#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS

static void style_settings_text_field(pxsys_reference_lvgl_t* ui, lv_obj_t* field) {
    lv_obj_set_width(field, LV_PCT(100));
    lv_obj_set_style_pad_hor(field, ui_px(ui, 12), 0);
    lv_obj_set_style_pad_ver(field, ui_px(ui, 9), 0);
    lv_obj_set_style_radius(field, ui_px(ui, 9), 0);
    lv_obj_set_style_bg_color(field, color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_HIGH), 0);
    lv_obj_set_style_border_width(field, 1, 0);
    lv_obj_set_style_border_color(field, color_token(ui, PXSYS_COLOR_OUTLINE_VARIANT), 0);
    lv_obj_set_style_border_color(field, color_token(ui, PXSYS_COLOR_ACCENT), LV_STATE_FOCUSED);
    lv_obj_set_style_text_font(field, typography_font(ui, PXSYS_TYPOGRAPHY_BODY), 0);
    lv_obj_set_style_text_color(field, color_token(ui, PXSYS_COLOR_TEXT_PRIMARY), 0);
    lv_obj_set_style_text_color(field, color_token(ui, PXSYS_COLOR_TEXT_SECONDARY),
                                LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_border_color(field, color_token(ui, PXSYS_COLOR_ACCENT),
                                  LV_PART_CURSOR | LV_STATE_FOCUSED);
}

/* ---------------------------------------------------------------- Sound */

static lv_obj_t* make_level_control_block(pxsys_reference_lvgl_t* ui,
                                     lv_obj_t* section, const char* title,
                                     pxsys_level_control_t control,
                                     uint8_t value,
                                     bool share_width,
                                     level_control_t* context) {
    lv_obj_t* block = lv_obj_create(section);
    lv_obj_t* label;
    lv_obj_t* slider;
    int32_t minimum = control == PXSYS_LEVEL_CONTROL_BRIGHTNESS ? 2 : 0;
    style_plain(block);
    lv_obj_set_width(block, share_width ? 0 : LV_PCT(100));
    if (share_width) lv_obj_set_flex_grow(block, 1);
    lv_obj_set_height(block, LV_SIZE_CONTENT);
    lv_obj_set_layout(block, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(block, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_hor(block, ui_px(ui, 12), 0);
    lv_obj_set_style_pad_ver(block, ui_px(ui, 8), 0);
    lv_obj_set_style_pad_row(block, ui_px(ui, 6), 0);
    pxsys_lvgl_add_flags(block, LV_OBJ_FLAG_CLICKABLE);
    label = make_label(block, title,
                       typography_font(ui, PXSYS_TYPOGRAPHY_LABEL),
                       color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
    lv_obj_set_width(label, LV_PCT(100));
    slider = lv_slider_create(block);
    lv_obj_set_width(slider, LV_PCT(100));
    lv_obj_set_height(slider, ui_px(ui, 12));
    lv_obj_set_ext_click_area(slider, ui_px(ui, 7));
    lv_slider_set_range(slider, minimum, 100);
    lv_slider_set_value(slider, value < minimum ? minimum : value,
                        LV_ANIM_OFF);
    lv_obj_set_style_bg_color(slider, color_token(ui, PXSYS_COLOR_BORDER),
                              LV_PART_MAIN);
    lv_obj_set_style_bg_color(slider, color_token(ui, PXSYS_COLOR_ACCENT),
                              LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider, color_token(ui, PXSYS_COLOR_ACCENT),
                              LV_PART_KNOB);
    lv_obj_set_style_shadow_width(slider, 0, LV_PART_KNOB);
    context->ui = ui;
    context->control = control;
    lv_obj_add_event_cb(slider, control_level_released, LV_EVENT_RELEASED,
                        context);
    return slider;
}

static const uint16_t kDimTimeouts[] = {15, 30, 60, 120, 300, 600};
static const uint16_t kLockTimeouts[] = {30, 60, 120, 300, 600, 900};

static void show_idle_timeout_choices(pxsys_reference_lvgl_t* ui,
                                      int lock_timeout);

static int save_idle_policy(pxsys_reference_lvgl_t* ui,
                            const pxsys_reference_idle_policy_t* policy) {
    if (!idle_policy_valid(policy) || ui->idle_save == NULL ||
        !ui->idle_save(ui->idle_context, policy)) return 0;
    ui->idle_policy = *policy;
    return 1;
}

static void idle_timeout_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    lv_obj_t* row = lv_event_get_current_target(event);
    if (!ui_valid(ui) || row == NULL) return;
    show_idle_timeout_choices(ui,
        (uintptr_t)lv_obj_get_user_data(row) != 0);
}

static void idle_brightness_released(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    lv_obj_t* slider = lv_event_get_current_target(event);
    if (!ui_valid(ui) || slider == NULL) return;
    pxsys_reference_idle_policy_t next = ui->idle_policy;
    next.dim_percent = (uint8_t)lv_slider_get_value(slider);
    if (!save_idle_policy(ui, &next))
        lv_slider_set_value(slider, ui->idle_policy.dim_percent, LV_ANIM_OFF);
    else {
        if (ui->idle_brightness_value != NULL)
            lv_label_set_text_fmt(
                ui->idle_brightness_value, "%s: %u%%",
                translated(ui, "settings.sound.dim_brightness", "Dim brightness"),
                (unsigned)next.dim_percent);
        if (ui->idle_dimmed && ui->idle_dim != NULL)
            ui->idle_dim(ui->idle_context, true, next.dim_percent);
    }
}

static void idle_timeout_text(pxsys_reference_lvgl_t* ui, uint16_t seconds,
                              char* text, size_t capacity) {
    if (seconds >= 60 && seconds % 60 == 0)
        snprintf(text, capacity, "%u %s", (unsigned)(seconds / 60),
                 translated(ui,
                            seconds == 60 ? "settings.sound.minute"
                                          : "settings.sound.minutes",
                            seconds == 60 ? "minute" : "minutes"));
    else
        snprintf(text, capacity, "%u %s", (unsigned)seconds,
                 translated(ui, "settings.sound.seconds", "seconds"));
}

static void build_sound_settings(pxsys_reference_lvgl_t* ui,
                                 const pxsys_reference_layout_t* layout) {
    page_content_init(ui, layout);
    if (ui->system_status.volume_supported ||
        ui->system_status.brightness_supported) {
        lv_obj_t* section = make_settings_section(ui, ui->content, NULL);
        const bool side_by_side = layout->content.width >= (uint32_t)ui_px(ui, 500) &&
            ui->system_status.volume_supported && ui->system_status.brightness_supported;
        if (side_by_side) {
            lv_obj_set_flex_flow(section, LV_FLEX_FLOW_ROW);
            lv_obj_set_style_pad_column(section, ui_px(ui, 6), 0);
        }
        if (ui->system_status.volume_supported) {
            ui->settings_volume = make_level_control_block(
                ui, section, translated(ui, "settings.sound.volume", "Volume"),
                PXSYS_LEVEL_CONTROL_VOLUME, ui->system_status.volume_percent,
                side_by_side, &ui->level_controls[0]);
        }
        if (ui->system_status.brightness_supported) {
            ui->settings_brightness = make_level_control_block(
                ui, section,
                translated(ui, "settings.sound.brightness", "Brightness"),
                PXSYS_LEVEL_CONTROL_BRIGHTNESS,
                ui->system_status.brightness_percent, side_by_side,
                &ui->level_controls[1]);
        }
    } else {
        lv_obj_t* label = make_label(
            ui->content,
            translated(ui, "settings.sound.unsupported",
                       "No adjustable levels"),
            typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
            color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
        lv_obj_set_width(label, LV_PCT(100));
    }
    if (idle_policy_valid(&ui->idle_policy) && ui->idle_save != NULL) {
        lv_obj_t* section = make_settings_section(
            ui, ui->content, translated(ui, "settings.sound.idle", "Display timeout"));
        char subtitle[48];
        lv_obj_t* row;
        if (ui->idle_dim != NULL && ui->system_status.brightness_supported) {
            idle_timeout_text(ui, ui->idle_policy.dim_after_seconds,
                              subtitle, sizeof(subtitle));
            row = make_settings_row(
                ui, layout, section, LV_SYMBOL_EYE_CLOSE, PXSYS_COLOR_ACCENT,
                translated(ui, "settings.sound.dim_after", "Dim after"),
                subtitle, idle_timeout_clicked, ui);
            lv_obj_set_user_data(row, (void*)(uintptr_t)0);
            add_settings_chevron(ui, row);
            lv_obj_t* block = lv_obj_create(section);
            style_plain(block);
            lv_obj_set_width(block, LV_PCT(100));
            lv_obj_set_height(block, LV_SIZE_CONTENT);
            lv_obj_set_layout(block, LV_LAYOUT_FLEX);
            lv_obj_set_flex_flow(block, LV_FLEX_FLOW_COLUMN);
            lv_obj_set_style_pad_all(block, 10, 0);
            lv_obj_set_style_pad_row(block, 8, 0);
            char dim_label[96];
            snprintf(dim_label, sizeof(dim_label), "%s: %u%%",
                     translated(ui, "settings.sound.dim_brightness",
                                "Dim brightness"),
                     (unsigned)ui->idle_policy.dim_percent);
            lv_obj_t* label = make_label(
                block, dim_label,
                typography_font(ui, PXSYS_TYPOGRAPHY_LABEL),
                color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
            ui->idle_brightness_value = label;
            lv_obj_set_width(label, LV_PCT(100));
            lv_obj_t* slider = lv_slider_create(block);
            lv_obj_set_width(slider, LV_PCT(100));
            lv_slider_set_range(slider, 2, 100);
            lv_slider_set_value(slider, ui->idle_policy.dim_percent, LV_ANIM_OFF);
            lv_obj_set_style_bg_color(slider,
                color_token(ui, PXSYS_COLOR_BORDER), LV_PART_MAIN);
            lv_obj_set_style_bg_color(slider,
                color_token(ui, PXSYS_COLOR_ACCENT), LV_PART_INDICATOR);
            lv_obj_set_style_bg_color(slider,
                color_token(ui, PXSYS_COLOR_ACCENT), LV_PART_KNOB);
            lv_obj_add_event_cb(slider, idle_brightness_released,
                                LV_EVENT_RELEASED, ui);
        }
        idle_timeout_text(ui, ui->idle_policy.lock_after_seconds,
                          subtitle, sizeof(subtitle));
        row = make_settings_row(
            ui, layout, section, LV_SYMBOL_POWER, PXSYS_COLOR_ACCENT,
            translated(ui, "settings.sound.lock_after", "Lock after"),
            subtitle, idle_timeout_clicked, ui);
        lv_obj_set_user_data(row, (void*)(uintptr_t)1);
        add_settings_chevron(ui, row);
    }
}

/* ---------------------------------------------------------------- About */

#include "reference_about_logo.h"

typedef enum {
    ABOUT_HARDWARE,
    ABOUT_MEMORY,
    ABOUT_FIRMWARE,
    ABOUT_SECTION_COUNT,
} about_section_t;

typedef struct {
    about_section_t section;
    const char* label_key;
    const char* label_default;
    pxsys_reference_device_field_t field;
} device_info_row_t;

static const device_info_row_t kDeviceInfoRows[] = {
    {ABOUT_HARDWARE, "settings.about.model", "Device model", PXSYS_REFERENCE_DEVICE_MODEL},
    {ABOUT_HARDWARE, "settings.about.processor", "Processor", PXSYS_REFERENCE_DEVICE_PROCESSOR},
    {ABOUT_HARDWARE, "settings.about.display", "Display", PXSYS_REFERENCE_DEVICE_DISPLAY},
    {ABOUT_MEMORY, "settings.about.memory", "Memory", PXSYS_REFERENCE_DEVICE_MEMORY},
    {ABOUT_MEMORY, "settings.about.storage", "Internal storage", PXSYS_REFERENCE_DEVICE_STORAGE},
    {ABOUT_MEMORY, "settings.about.storage.removable", "Removable storage",
     PXSYS_REFERENCE_DEVICE_REMOVABLE_STORAGE},
    {ABOUT_FIRMWARE, "settings.about.firmware.name", "Firmware name",
     PXSYS_REFERENCE_DEVICE_FIRMWARE_NAME},
    {ABOUT_FIRMWARE, "settings.about.firmware.version", "Firmware version",
     PXSYS_REFERENCE_DEVICE_FIRMWARE_VERSION},
};

static void system_version_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    const uint32_t now = lv_tick_get();
    if (!ui_valid(ui) || ui->developer_unlocked) return;
    if (ui->system_version_last_tap == 0 ||
        now - ui->system_version_last_tap > 800)
        ui->system_version_taps = 0;
    ui->system_version_last_tap = now;
    if (++ui->system_version_taps < 7) return;
    ui->developer_unlocked = 1;
    rebuild(ui);
}

static void make_about_header(pxsys_reference_lvgl_t* ui,
                              const pxsys_reference_layout_t* layout,
                              const char* version) {
    const bool short_view = layout->content.height < (uint32_t)ui_px(ui, 240);
    const bool horizontal = version[0] != '\0' &&
        layout->content.width >= (uint32_t)ui_px(ui, 232);
    const lv_color_t ink = color_token(ui, PXSYS_COLOR_ON_PRIMARY_CONTAINER);
    lv_obj_t* card = lv_obj_create(ui->content);
    style_plain(card);
    lv_obj_set_size(card, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(card, color_token(ui, PXSYS_COLOR_PRIMARY_CONTAINER), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(card, ui_px(ui, 16), 0);
    lv_obj_set_style_pad_all(card, ui_px(ui, 14), 0);
    if (short_view) lv_obj_set_style_pad_ver(card, ui_px(ui, 8), 0);
    lv_obj_set_style_pad_column(card, ui_px(ui, 20), 0);
    lv_obj_set_style_pad_row(card, ui_px(ui, 6), 0);
    lv_obj_set_flex_flow(card, horizontal ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t* logo = lv_image_create(card);
    lv_image_set_src(logo, &about_logo_image);
    lv_image_set_inner_align(logo, LV_IMAGE_ALIGN_CONTAIN);
    const int32_t logo_width = LV_MIN(ui_px(ui, short_view ? 112 : 136),
        (int32_t)layout->content.width * (horizontal ? 45 : 60) / 100);
    lv_obj_set_size(logo, logo_width, logo_width / 3);
    lv_obj_set_style_image_recolor(logo, ink, 0);
    lv_obj_set_style_image_recolor_opa(logo, LV_OPA_COVER, 0);
    if (version[0] == '\0') return;

    lv_obj_t* version_column = lv_obj_create(card);
    style_plain(version_column);
    lv_obj_set_size(version_column, horizontal ? 0 : LV_PCT(100), LV_SIZE_CONTENT);
    if (horizontal) lv_obj_set_flex_grow(version_column, 1);
    lv_obj_set_flex_flow(version_column, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(version_column, ui_px(ui, 2), 0);
    const lv_text_align_t align = horizontal ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_CENTER;
    lv_obj_t* caption = make_label(version_column,
        translated(ui, "settings.about.system.version", "System version"),
        typography_font(ui, PXSYS_TYPOGRAPHY_CAPTION), ink);
    lv_obj_t* value = make_label(version_column, version,
        typography_font(ui, short_view ? PXSYS_TYPOGRAPHY_TITLE : PXSYS_TYPOGRAPHY_HEADLINE), ink);
    lv_obj_set_width(caption, LV_PCT(100));
    lv_obj_set_width(value, LV_PCT(100));
    lv_obj_set_style_text_align(caption, align, 0);
    lv_obj_set_style_text_align(value, align, 0);

    if (!ui->developer_unlocked && ui->performance_get != NULL && ui->performance_set != NULL) {
        navigation_tag_focus(card, "settings.about.system.version");
        pxsys_lvgl_add_flags(card, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_outline_width(card, ui_px(ui, 2), LV_STATE_FOCUS_KEY);
        lv_obj_set_style_outline_color(card, color_token(ui, PXSYS_COLOR_ACCENT), LV_STATE_FOCUS_KEY);
        lv_obj_set_style_bg_color(card, color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_HIGH), LV_STATE_PRESSED);
        lv_obj_add_event_cb(card, system_version_clicked, LV_EVENT_CLICKED, ui);
    }
}

static void build_device_info_page(pxsys_reference_lvgl_t* ui,
                                   const pxsys_reference_layout_t* layout) {
    static const char* const section_keys[] = {
        "settings.about.section.hardware", "settings.about.section.memory", "settings.about.section.firmware"};
    static const char* const section_names[] = {"Hardware", "Memory & storage", "Firmware"};
    char values[PXSYS_REFERENCE_DEVICE_FIELD_COUNT]
               [PXSYS_REFERENCE_DEVICE_VALUE_MAX] = {{0}};
    bool populated[ABOUT_SECTION_COUNT] = {false};
    lv_obj_t* sections[ABOUT_SECTION_COUNT] = {NULL};
    page_content_init(ui, layout);
    if (ui->device_info != NULL) ui->device_info(ui->device_info_context, values);
    make_about_header(ui, layout, values[PXSYS_REFERENCE_DEVICE_SYSTEM_VERSION]);
    for (size_t i = 0; i < sizeof(kDeviceInfoRows) / sizeof(kDeviceInfoRows[0]); ++i) {
        const device_info_row_t* row = &kDeviceInfoRows[i];
        populated[row->section] |= values[row->field][0] != '\0';
    }
    lv_obj_t* columns[2];
    make_settings_columns(ui, layout, populated[ABOUT_HARDWARE] &&
        (populated[ABOUT_MEMORY] || populated[ABOUT_FIRMWARE]), columns);
    for (size_t i = 0; i < sizeof(kDeviceInfoRows) / sizeof(kDeviceInfoRows[0]); ++i) {
        const device_info_row_t* row = &kDeviceInfoRows[i];
        if (values[row->field][0] == '\0') continue;
        const about_section_t group = row->section;
        if (sections[group] == NULL)
            sections[group] = make_settings_section(ui, columns[group != ABOUT_HARDWARE],
                translated(ui, section_keys[group], section_names[group]));
        (void)make_settings_row(
            ui, layout, sections[group], NULL, PXSYS_COLOR_ACCENT,
            translated(ui, row->label_key, row->label_default),
            values[row->field], NULL, NULL);
    }
    if (!ui->developer_unlocked || ui->performance_get == NULL ||
        ui->performance_set == NULL)
        return;
    lv_obj_t* section = make_settings_section(
        ui, columns[1], translated(ui, "settings.section.developer", "Developer"));
    make_performance_setting(
        ui, layout, section, PXSYS_REFERENCE_PERFORMANCE_OVERLAY,
        translated(ui, "settings.performance.overlay", "Performance overlay"),
        translated(ui, "settings.performance.overlay.detail",
                   "Show frame and render timing on screen"),
        &ui->performance_controls[0]);
    make_performance_setting(
        ui, layout, section, PXSYS_REFERENCE_PERFORMANCE_LOG,
        translated(ui, "settings.performance.log", "Performance log"),
        translated(ui, "settings.performance.log.detail",
                   "Write frame and render timing to the log"),
        &ui->performance_controls[1]);
    make_performance_setting(
        ui, layout, section, PXSYS_REFERENCE_PXADB,
        translated(ui, "settings.pxadb", "PXADB"),
        translated(ui, "settings.pxadb.detail",
                   "Allow USB debugging and diagnostics"),
        &ui->performance_controls[2]);
    if (ui->pxadb_lan_endpoint != NULL &&
        ui->performance_get(ui->performance_context, PXSYS_REFERENCE_PXADB)) {
        make_performance_setting(
            ui, layout, section, PXSYS_REFERENCE_PXADB_LAN,
            translated(ui, "settings.pxadb.lan", "Wi-Fi PXADB"),
            translated(ui, "settings.pxadb.lan.detail",
                       "Allow a paired computer on this Wi-Fi network"),
            &ui->performance_controls[3]);
        char address[22], pairing[33];
        if (ui->pxadb_lan_endpoint(address, sizeof(address), pairing, sizeof(pairing))) {
            (void)make_settings_row(ui, layout, section, NULL, PXSYS_COLOR_ACCENT,
                                    translated(ui, "settings.pxadb.lan.address", "Connection address"),
                                    address, NULL, NULL);
            (void)make_settings_row(ui, layout, section, NULL, PXSYS_COLOR_ACCENT,
                                    translated(ui, "settings.pxadb.lan.pairing", "Pairing code"),
                                    pairing, NULL, NULL);
        }
    }
}

/* ---------------------------------------------------------- Page dialogs */

static void page_close_dialogs(pxsys_reference_lvgl_t* ui) {
    if (!ui_valid(ui)) return;
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    ui->dismissing_dialog = NULL;
#endif
    if (ui->file_size_timer != NULL) lv_timer_pause(ui->file_size_timer);
    if (ui->file_size != NULL)
        (void)ui->file_size(ui->file_manager_context, NULL, NULL, NULL);
    ui->file_size_label = NULL;
    if (ui->confirm_dialog != NULL) {
        lv_obj_delete(ui->confirm_dialog);
        ui->confirm_dialog = NULL;
    }
    if (ui->chooser_epoch) {
        ui->chooser_epoch=0;
        update_system_overlay(ui);
    }
    if (ui->app_dialog != NULL) {
        lv_obj_delete(ui->app_dialog);
        ui->app_dialog = NULL;
    }
}

static void page_dismiss_dialog_now(pxsys_reference_lvgl_t* ui) {
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    ui->dismissing_dialog = NULL;
#endif
    if (ui->confirm_dialog != NULL) {
        lv_obj_delete(ui->confirm_dialog);
        ui->confirm_dialog = NULL;
        if (ui->app_dialog != NULL) lv_obj_set_hidden(ui->app_dialog, false);
    } else {
        page_close_dialogs(ui);
    }
}

#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
static void page_dialog_slide(void* object, int32_t offset) {
    lv_obj_set_style_translate_y(object, offset, LV_PART_MAIN);
}

static void page_dialog_slide_completed(lv_anim_t* animation) {
    pxsys_reference_lvgl_t* ui = lv_anim_get_user_data(animation);
    page_dismiss_dialog_now(ui);
}

static bool page_dialog_animate(pxsys_reference_lvgl_t* ui, lv_obj_t* panel,
                                bool dismissing) {
    if (!ui->animations_enabled) return false;
    const int32_t start = dismissing ? lv_obj_get_style_translate_y(panel, LV_PART_MAIN)
                                    : ui_px(ui, 12);
    const int32_t end = dismissing ? ui_px(ui, 10) : 0;
    if (start == end || (dismissing && start > end)) return false;

    /* Move the panel inside a steady scrim to keep the redrawn area local. */
    lv_anim_t animation;
    lv_anim_init(&animation);
    lv_anim_set_var(&animation, panel);
    lv_anim_set_exec_cb(&animation, page_dialog_slide);
    lv_anim_set_values(&animation, start, end);
    lv_anim_set_duration(&animation, dismissing ? 110 : 160);
    lv_anim_set_path_cb(&animation, dismissing ? lv_anim_path_ease_in : lv_anim_path_ease_out);
    if (dismissing) {
        lv_anim_set_user_data(&animation, ui);
        lv_anim_set_completed_cb(&animation, page_dialog_slide_completed);
    }
    return lv_anim_start(&animation) != NULL;
}

static void page_dialog_stop_controls(lv_obj_t* object) {
    lv_obj_set_clickable(object, false);
    if (lv_obj_get_group(object) != NULL) lv_group_remove_obj(object);
    for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i)
        page_dialog_stop_controls(lv_obj_get_child(object, (int32_t)i));
}

static void page_dialog_finish_motion(pxsys_reference_lvgl_t* ui) {
    if (ui->dismissing_dialog != NULL) page_dismiss_dialog_now(ui);
    lv_obj_t* dialogs[] = {ui->app_dialog, ui->confirm_dialog};
    for (size_t i = 0; i < sizeof(dialogs) / sizeof(dialogs[0]); ++i) {
        if (dialogs[i] == NULL) continue;
        lv_obj_t* panel = lv_obj_get_child(dialogs[i], 0);
        if (lv_anim_delete(panel, page_dialog_slide)) page_dialog_slide(panel, 0);
    }
}
#endif

static void page_dismiss_dialog(pxsys_reference_lvgl_t* ui) {
    if (!ui_valid(ui)) return;
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    if (ui->dismissing_dialog != NULL) return;
    lv_obj_t* dialog = ui->confirm_dialog != NULL ? ui->confirm_dialog : ui->app_dialog;
    if (dialog != NULL) {
        lv_obj_t* panel = lv_obj_get_child(dialog, 0);
        if (page_dialog_animate(ui, panel, true)) {
            ui->dismissing_dialog = dialog;
            /* The scrim still receives pointer input while the panel leaves. */
            page_dialog_stop_controls(panel);
            lv_display_t* display = lv_obj_get_display(dialog);
            for (lv_indev_t* input = lv_indev_get_next(NULL); input != NULL;
                 input = lv_indev_get_next(input)) {
                if (lv_indev_get_display(input) == display &&
                    lv_indev_get_state(input) == LV_INDEV_STATE_PRESSED)
                    lv_indev_wait_release(input);
            }
            return;
        }
    }
#endif
    page_dismiss_dialog_now(ui);
}

static lv_obj_t* make_page_dialog(pxsys_reference_lvgl_t* ui,
                                  const pxsys_reference_layout_t* layout,
                                  lv_obj_t** out_panel) {
    lv_obj_t* dialog = lv_obj_create(ui->root);
    lv_obj_t* panel;
    style_plain(dialog);
    lv_obj_set_size(dialog, LV_PCT(100), LV_PCT(100));
    pxa_lvgl_dialog_scrim_style(dialog, color_token(ui, PXSYS_COLOR_SCRIM));
    panel = lv_obj_create(dialog);
    style_plain(panel);
    lv_obj_set_width(panel, LV_MIN((int32_t)layout->content.width, ui_px(ui, 424)));
    lv_obj_set_height(panel, LV_SIZE_CONTENT);
    lv_obj_set_style_max_height(panel, (lv_coord_t)layout->content.height, 0);
    lv_obj_align(panel, LV_ALIGN_CENTER,
                 layout->content.x + ((int32_t)layout->content.width - (int32_t)ui->display.width) / 2,
                 layout->content.y + ((int32_t)layout->content.height - (int32_t)ui->display.height) / 2);
    const pxa_lvgl_dialog_style_t style = dialog_style(ui);
    pxa_lvgl_dialog_panel_style(panel, &style);
    lv_obj_set_layout(panel, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    pxsys_lvgl_add_flags(panel, LV_OBJ_FLAG_CLICKABLE);
    pxsys_lvgl_add_flags(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(panel, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(panel, LV_SCROLLBAR_MODE_AUTO);
    style_scrollbar(ui, panel);
    *out_panel = panel;
    lv_obj_move_foreground(dialog);
    if (ui->status_bar != NULL) lv_obj_move_foreground(ui->status_bar);
    if (ui->navigation_bar != NULL) lv_obj_move_foreground(ui->navigation_bar);
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    (void)page_dialog_animate(ui, panel, false);
#endif
    return dialog;
}

static lv_obj_t* make_dialog_actions(pxsys_reference_lvgl_t* ui, lv_obj_t* panel,
                                     const pxsys_reference_layout_t* layout) {
    if (layout->content.width < (uint32_t)ui_px(ui, 400)) return panel;
    lv_obj_t* actions = lv_obj_create(panel);
    style_plain(actions);
    lv_obj_set_size(actions, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(actions, LV_FLEX_ALIGN_SPACE_BETWEEN,
                         LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(actions, ui_px(ui, 6), 0);
    lv_obj_set_style_pad_column(actions, ui_px(ui, 6), 0);
    return actions;
}

static void page_dialog_scrim_clicked(lv_event_t* event);
#if PXSYS_REFERENCE_UI_WIFI || PXSYS_REFERENCE_UI_CELLULAR
static void show_wifi_networks(pxsys_reference_lvgl_t* ui);
#endif
static void wifi_render_networks(pxsys_reference_lvgl_t* ui, size_t count);
static void settings_message(pxsys_reference_lvgl_t* ui, const char* message,
                             pxsys_toast_tone_t tone);
static void app_input_method_close(pxsys_reference_lvgl_t* ui);

static void idle_timeout_selected(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    lv_obj_t* row = lv_event_get_current_target(event);
    if (!ui_valid(ui) || row == NULL) return;
    const uintptr_t selection = (uintptr_t)lv_obj_get_user_data(row);
    const uint16_t seconds = (uint16_t)selection;
    pxsys_reference_idle_policy_t next = ui->idle_policy;
    if ((selection & (uintptr_t)0x10000u) == 0) {
        next.dim_after_seconds = seconds;
        if (next.lock_after_seconds <= seconds) {
            for (size_t index = 0;
                 index < sizeof(kLockTimeouts) / sizeof(kLockTimeouts[0]);
                 ++index) {
                if (kLockTimeouts[index] > seconds) {
                    next.lock_after_seconds = kLockTimeouts[index];
                    break;
                }
            }
        }
    } else {
        next.lock_after_seconds = seconds;
        if (next.dim_after_seconds >= seconds) {
            for (size_t index = 0;
                 index < sizeof(kDimTimeouts) / sizeof(kDimTimeouts[0]);
                 ++index) {
                if (kDimTimeouts[index] >= seconds) break;
                next.dim_after_seconds = kDimTimeouts[index];
            }
        }
    }
    if (save_idle_policy(ui, &next)) {
        page_close_dialogs(ui);
        rebuild(ui);
    }
}

static void show_idle_timeout_choices(pxsys_reference_lvgl_t* ui,
                                      int lock_timeout) {
    pxsys_reference_layout_t layout;
    lv_obj_t* panel;
    if (!ui_valid(ui) || ui->app_dialog != NULL ||
        pxsys_reference_layout_compute(&ui->display, &layout) !=
            PXSYS_STATUS_OK) return;
    expand_content_into_hidden_gesture_area(ui, &layout);
    ui->app_dialog = make_page_dialog(ui, &layout, &panel);
    lv_obj_add_event_cb(ui->app_dialog, page_dialog_scrim_clicked,
                        LV_EVENT_CLICKED, ui);
    lv_obj_t* title = make_label(
        panel,
        translated(ui, lock_timeout ? "settings.sound.lock_after"
                                    : "settings.sound.dim_after",
                   lock_timeout ? "Lock after" : "Dim after"),
        typography_font(ui, PXSYS_TYPOGRAPHY_TITLE),
        color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
    lv_obj_set_width(title, LV_PCT(100));
    const uint16_t* options = lock_timeout ? kLockTimeouts : kDimTimeouts;
    const size_t count = lock_timeout
        ? sizeof(kLockTimeouts) / sizeof(kLockTimeouts[0])
        : sizeof(kDimTimeouts) / sizeof(kDimTimeouts[0]);
    const uint16_t current = lock_timeout
        ? ui->idle_policy.lock_after_seconds
        : ui->idle_policy.dim_after_seconds;
    for (size_t index = 0; index < count; ++index) {
        lv_obj_t* row = lv_obj_create(panel);
        style_plain(row);
        lv_obj_set_width(row, LV_PCT(100));
        lv_obj_set_height(row, 44);
        lv_obj_set_style_bg_color(
            row, color_token(ui, options[index] == current
                                     ? PXSYS_COLOR_SURFACE_CONTAINER_HIGH
                                     : PXSYS_COLOR_SURFACE), 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(row, ui->theme.base_radius_px, 0);
        pxsys_lvgl_add_flags(row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_user_data(row, (void*)(uintptr_t)(
            options[index] | (lock_timeout ? 0x10000u : 0u)));
        lv_obj_add_event_cb(row, idle_timeout_selected, LV_EVENT_CLICKED, ui);
        char option_text[48];
        idle_timeout_text(ui, options[index], option_text,
                          sizeof(option_text));
        lv_obj_t* label = make_label(
            row, option_text, typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
            color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
        lv_obj_align(label, LV_ALIGN_LEFT_MID, 12, 0);
        if (options[index] == current) {
            lv_obj_t* check = make_settings_indicator(ui, row, true);
            lv_obj_align(check, LV_ALIGN_RIGHT_MID, -ui_px(ui, 12), 0);
        }
    }
}

static void wifi_scan_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    if (!ui_valid(ui) || ui->wifi_network_list == NULL ||
        ui->wifi_scan_state == PXSYS_REFERENCE_WIFI_SCANNING) return;
    if (ui->wifi_scan_start != NULL) {
        ui->wifi_scan_state = PXSYS_REFERENCE_WIFI_SCANNING;
        ui->wifi_scan_start(ui->wifi_context);
        wifi_render_networks(ui, ui->wifi_scan_state);
        if (ui->wifi_scan_timer != NULL) lv_timer_resume(ui->wifi_scan_timer);
    } else {
        ui->wifi_scan_state = ui->wifi_scan(ui->wifi_context, ui->wifi_networks,
                                            PXSYS_REFERENCE_WIFI_NETWORK_MAX);
        wifi_render_networks(ui, ui->wifi_scan_state);
        if (ui->wifi_scan_state == PXSYS_REFERENCE_WIFI_SCANNING &&
            ui->wifi_scan_timer != NULL) lv_timer_resume(ui->wifi_scan_timer);
    }
}

static void wifi_failure_section(pxsys_reference_lvgl_t* ui) {
    const pxsys_reference_wifi_failure_t* failure = &ui->wifi_failure;
    const char* reason;
    switch (failure->reason) {
        case PXSYS_WIFI_FAILURE_AUTH:
            reason = translated(ui, "settings.wifi.failure.auth", "Authentication failed. Check the password."); break;
        case PXSYS_WIFI_FAILURE_HANDSHAKE:
            reason = translated(ui, "settings.wifi.failure.handshake", "Key exchange timed out. Check the password and signal."); break;
        case PXSYS_WIFI_FAILURE_NOT_FOUND:
            reason = translated(ui, "settings.wifi.failure.not_found", "Network not found. Check the name and range."); break;
        case PXSYS_WIFI_FAILURE_WEAK_SIGNAL:
            reason = translated(ui, "settings.wifi.failure.weak_signal", "The Wi-Fi signal is too weak."); break;
        case PXSYS_WIFI_FAILURE_SECURITY:
            reason = translated(ui, "settings.wifi.failure.security", "Security settings are incompatible."); break;
        case PXSYS_WIFI_FAILURE_AP_FULL:
            reason = translated(ui, "settings.wifi.failure.ap_full", "The access point has reached its device limit."); break;
        case PXSYS_WIFI_FAILURE_ASSOCIATION:
            reason = translated(ui, "settings.wifi.failure.association", "Could not establish a link with the access point."); break;
        case PXSYS_WIFI_FAILURE_TIMEOUT:
            reason = translated(ui, "settings.wifi.failure.timeout", "The access point did not respond in time."); break;
        case PXSYS_WIFI_FAILURE_DHCP:
            reason = translated(ui, "settings.wifi.failure.dhcp", "Timed out obtaining an IP address (DHCP)."); break;
        case PXSYS_WIFI_FAILURE_SWITCH:
            reason = translated(ui, "settings.wifi.failure.switch", "Could not leave the previous network."); break;
        case PXSYS_WIFI_FAILURE_CREDENTIALS:
            reason = translated(ui, "settings.wifi.failure.credentials", "Saved network details are unavailable."); break;
        case PXSYS_WIFI_FAILURE_CONFIGURE:
            reason = translated(ui, "settings.wifi.failure.configure", "Could not apply the Wi-Fi settings."); break;
        case PXSYS_WIFI_FAILURE_START:
            reason = translated(ui, "settings.wifi.failure.start", "Could not start the Wi-Fi connection."); break;
        case PXSYS_WIFI_FAILURE_NONE:
            return;
        default:
            reason = translated(ui, "settings.wifi.failure.other", "No further details from the Wi-Fi driver."); break;
    }
    lv_obj_t* card = make_settings_section(ui, ui->content,
        translated(ui, "settings.wifi.failure", "Last connection failure"));
    lv_obj_set_style_pad_all(card, ui_px(ui, SETTINGS_ROW_INSET), 0);
    lv_obj_set_style_pad_row(card, ui_px(ui, 4), 0);
    lv_obj_t* name = make_label(card, failure->ssid, typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
        color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
    lv_obj_set_width(name, LV_PCT(100));
    lv_obj_t* detail = make_label(card, reason, typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
        color_token(ui, PXSYS_COLOR_ERROR));
    lv_obj_set_width(detail, LV_PCT(100));
    lv_label_set_long_mode(detail, LV_LABEL_LONG_MODE_WRAP);
    if (failure->driver_code)
        lv_label_set_text_fmt(detail, "%s (%d)", reason, (int)failure->driver_code);
}

static void wifi_connect_selected(pxsys_reference_lvgl_t* ui,
                                  const char* password) {
    if (!ui_valid(ui) || ui->wifi_connect == NULL ||
        (password == NULL && ui->wifi_connect_saved == NULL) ||
        ui->pending_wifi_ssid[0] == '\0')
        return;
    const bool accepted = password != NULL
        ? ui->wifi_connect(ui->wifi_context, ui->pending_wifi_ssid, password)
        : ui->wifi_connect_saved(ui->wifi_context, ui->pending_wifi_ssid);
    if (!accepted) {
        const char* error = translated(ui, "settings.wifi.connect_failed",
                                       "Could not start connection");
        if (ui->wifi_input_error != NULL) {
            lv_label_set_text(ui->wifi_input_error, error);
            pxsys_lvgl_remove_flags(ui->wifi_input_error, LV_OBJ_FLAG_HIDDEN);
        } else {
            settings_message(ui, error, PXSYS_TOAST_WARNING);
        }
        return;
    }
    const bool was_input = ui->wifi_input_stage != 0;
    ui->wifi_input_stage = 0;
    ui->wifi_input_draft[0] = '\0';
    if (was_input || ui->wifi_scan_start == NULL) rebuild(ui);
    if (!ui->wifi_join_status && !ui->wifi_join_target && ui->wifi_scan_start != NULL)
        settings_message(ui, translated(ui, "settings.wifi.connecting", "Connecting…"),
                         PXSYS_TOAST_DEFAULT);
}

static void wifi_submit_input(void* context) {
    pxsys_reference_lvgl_t* ui = (pxsys_reference_lvgl_t*)context;
    const char* text;
    size_t length;
    if (!ui_valid(ui) || ui->wifi_password_input == NULL) return;
    text = lv_textarea_get_text(ui->wifi_password_input);
    if (ui->wifi_input_stage == 2) {
        wifi_connect_selected(ui, text);
        return;
    }
    if (ui->wifi_input_stage != 1) return;
    length = strlen(text);
    if (length == 0 || length > PXSYS_REFERENCE_WIFI_SSID_MAX - 1u) {
        if (ui->wifi_input_error != NULL)
            pxsys_lvgl_remove_flags(ui->wifi_input_error, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    snprintf(ui->pending_wifi_ssid, sizeof(ui->pending_wifi_ssid), "%s", text);
    ui->wifi_input_stage = 2;
    ui->wifi_input_draft[0] = '\0';
    rebuild(ui);
}

static void wifi_keyboard_event(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    if (!ui_valid(ui)) return;
    if (lv_event_get_code(event) == LV_EVENT_READY && ui->wifi_password_input != NULL)
        (void)lv_async_call(wifi_submit_input, ui);
}

static void wifi_confirm_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    if (ui_valid(ui)) (void)lv_async_call(wifi_submit_input, ui);
}

static int object_is_within(const lv_obj_t* object, const lv_obj_t* ancestor);


static void wifi_add_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    if (!ui_valid(ui)) return;
    ui->wifi_input_stage = 1;
    ui->wifi_input_draft[0] = '\0';
    rebuild(ui);
}

/* --- system input method for application text inputs ------------------- */

/* The keyboard the Guest draws for itself is not shown here; a Host input
 * method lets the same text input be edited with the system keyboard, and the
 * edits reach the Guest as text events. */

static int object_is_within(const lv_obj_t* object, const lv_obj_t* ancestor) {
    while (object != NULL) {
        if (object == ancestor) return 1;
        object = lv_obj_get_parent(object);
    }
    return 0;
}

#if PXSYS_REFERENCE_UI_DEBUG_INPUT_METHOD
static lv_obj_t* find_any_textarea(lv_obj_t* object) {
    uint32_t count;
    uint32_t index;
    if (object == NULL) return NULL;
    if (lv_obj_check_type(object, &lv_textarea_class) &&
        !lv_obj_has_state(object, LV_STATE_DISABLED))
        return object;
    count = lv_obj_get_child_count(object);
    for (index = 0; index < count; ++index) {
        lv_obj_t* found = find_any_textarea(lv_obj_get_child(object, index));
        if (found != NULL) return found;
    }
    return NULL;
}
#endif

static lv_obj_t* find_focused_textarea(lv_obj_t* object) {
    uint32_t count;
    uint32_t index;
    if (object == NULL || !lv_obj_is_visible(object) ||
        lv_obj_has_state(object, LV_STATE_DISABLED)) return NULL;
    if (lv_obj_check_type(object, &lv_textarea_class) &&
        lv_obj_has_state(object, LV_STATE_FOCUSED))
        return object;
    count = lv_obj_get_child_count(object);
    for (index = 0; index < count; ++index) {
        lv_obj_t* found = find_focused_textarea(lv_obj_get_child(object, index));
        if (found != NULL) return found;
    }
    return NULL;
}

static void app_input_method_target_deleted(lv_event_t* event);

static void wifi_input_fit_above_keyboard(pxsys_reference_lvgl_t* ui,
                                          lv_coord_t keyboard_top) {
    lv_area_t area;
    lv_area_t input_area;
    int32_t visible_height;
    if (ui->active_page != REFERENCE_PAGE_WIFI || ui->content == NULL ||
        ui->wifi_password_input == NULL || keyboard_top < 0)
        return;
    lv_obj_update_layout(ui->content);
    lv_obj_get_coords(ui->content, &area);
    visible_height = (int32_t)keyboard_top - area.y1 - 4;
    if (visible_height <= 0 || visible_height >= lv_obj_get_height(ui->content))
        return;
    lv_obj_get_coords(ui->wifi_password_input, &input_area);
    if (input_area.y2 > keyboard_top - 4) {
        if (ui->wifi_input_prompt != NULL)
            pxsys_lvgl_add_flags(ui->wifi_input_prompt, LV_OBJ_FLAG_HIDDEN);
        if (ui->wifi_input_ssid != NULL) {
            pxsys_lvgl_add_flags(ui->wifi_input_ssid, LV_OBJ_FLAG_HIDDEN);
            if (ui->title != NULL)
                lv_label_set_text(ui->title, ui->pending_wifi_ssid);
        }
    }
    lv_obj_set_height(ui->content, visible_height);
    lv_obj_update_layout(ui->content);
    lv_obj_scroll_to_view(ui->wifi_password_input, LV_ANIM_OFF);
}

static void wifi_input_restore_viewport(pxsys_reference_lvgl_t* ui) {
    pxsys_reference_layout_t layout;
    if (ui->active_page != REFERENCE_PAGE_WIFI || ui->content == NULL ||
        ui->wifi_password_input == NULL)
        return;
    if (ui->wifi_input_prompt != NULL)
        pxsys_lvgl_remove_flags(ui->wifi_input_prompt, LV_OBJ_FLAG_HIDDEN);
    if (ui->wifi_input_ssid != NULL) {
        pxsys_lvgl_remove_flags(ui->wifi_input_ssid, LV_OBJ_FLAG_HIDDEN);
        if (ui->title != NULL)
            lv_label_set_text(ui->title,
                              translated(ui, "settings.wifi", "Wi-Fi"));
    }
    if (pxsys_reference_layout_compute(&ui->display, &layout) != PXSYS_STATUS_OK)
        return;
    expand_content_into_hidden_gesture_area(ui, &layout);
    lv_obj_set_height(ui->content, (lv_coord_t)layout.content.height);
    lv_obj_update_layout(ui->content);
    lv_obj_scroll_to_y(ui->content, 0, LV_ANIM_OFF);
}

static void app_input_method_close(pxsys_reference_lvgl_t* ui) {
    const int wifi_input_active = ui->app_ime_target == ui->wifi_password_input &&
                                  ui->wifi_password_input != NULL;
    if (ui->app_ime_keypad != NULL) {
        if (ui->app_ime_target != NULL) {
            lv_obj_remove_event_cb_with_user_data(
                ui->app_ime_target, app_input_method_target_deleted, ui);
            lv_obj_remove_state(ui->app_ime_target, LV_STATE_FOCUSED);
        }
        pxsys_reference_ime_destroy(ui->app_ime_keypad);
        ui->app_ime_keypad = NULL;
        ui->app_ime = NULL;
        ui->app_ime_target = NULL;
        if (wifi_input_active) wifi_input_restore_viewport(ui);
        if (ui->toast_visible) toast_reposition(ui);
        update_system_overlay(ui);
        return;
    }
    /* No second wide/native widget tree remains. */
    if (ui->app_ime) lv_obj_delete(ui->app_ime);
    ui->app_ime=NULL;
    ui->app_ime_target = NULL;
    if (wifi_input_active) wifi_input_restore_viewport(ui);
    if (ui->toast_visible) toast_reposition(ui);
    update_system_overlay(ui);
}

static void app_input_method_closed(void *context) {
    pxsys_reference_lvgl_t *ui=context;
    if (!ui_valid(ui)) return;
    ui->app_ime_close_requested=1;
    if (ui->app_ime_timer != NULL) lv_timer_ready(ui->app_ime_timer);
}

/* The Guest deletes its input when it replaces the surface; the delete
 * notification keeps the pointer from going stale. */
static void app_input_method_target_deleted(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    if (!ui_valid(ui)) return;
    ui->app_ime_target = NULL;
    ui->app_ime_close_requested = 1;
}

static pxsys_reference_ime_config_t app_input_method_config(pxsys_reference_lvgl_t *ui) {
    pxsys_reference_input_method_preferences_t preferences={0};
    if (ui->input_method_preferences)
        (void)ui->input_method_preferences(ui->input_method_context,&preferences,false);
    if (!pxsys_reference_input_method_preferences_valid(preferences))
        preferences=(pxsys_reference_input_method_preferences_t){0};
    return (pxsys_reference_ime_config_t){.display=&ui->display,.theme=&ui->theme,
        .caption_font=typography_font(ui,PXSYS_TYPOGRAPHY_CAPTION),
        .body_font=typography_font(ui,PXSYS_TYPOGRAPHY_BODY),
        .icon_font=typography_font(ui,PXSYS_TYPOGRAPHY_TITLE),
        .layout=preferences.layout,.language=preferences.language,
        .closed=app_input_method_closed,.context=ui};
}
static void app_input_method_theme(pxsys_reference_lvgl_t *ui) {
    if (ui->app_ime_keypad) {
        pxsys_reference_ime_config_t config=app_input_method_config(ui);
        pxsys_reference_ime_update(ui->app_ime_keypad,&config);
    }
}
static void app_input_method_open(pxsys_reference_lvgl_t *ui,lv_obj_t *target) {
    if (!ui_valid(ui) || !ui->parent || !target) return;
    app_input_method_close(ui);
    pxsys_reference_ime_config_t config=app_input_method_config(ui);
    ui->app_ime_keypad=pxsys_reference_ime_create(ui->parent,target,&config);
    if (!ui->app_ime_keypad) return;
    lv_obj_add_event_cb(target,app_input_method_target_deleted,LV_EVENT_DELETE,ui);
    ui->app_ime=pxsys_reference_ime_get_root(ui->app_ime_keypad);
    ui->app_ime_target=target;
    if (ui->toast_visible) toast_reposition(ui);
    update_system_overlay(ui);
    if (target==ui->wifi_password_input)
        wifi_input_fit_above_keyboard(ui,pxsys_reference_ime_keyboard_top(ui->app_ime_keypad));
}


static void app_input_method_poll(lv_timer_t* timer) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_timer_get_user_data(timer);
    lv_obj_t* target;
    if (!ui_valid(ui) || ui->parent == NULL) return;
    if (ui->app_ime_close_requested) {
        ui->app_ime_close_requested = 0;
        app_input_method_close(ui);
        return;
    }
    if (ui->app_dialog != NULL || ui->confirm_dialog != NULL) {
        if (ui->app_ime != NULL) app_input_method_close(ui);
        return;
    }
    target = ui->active_page == REFERENCE_PAGE_FILE_MANAGER &&
                     ui->file_edit_input != NULL &&
                     lv_obj_has_state(ui->file_edit_input, LV_STATE_FOCUSED)
                 ? ui->file_edit_input
                 : ui->active_page == REFERENCE_PAGE_WIFI &&
                     ui->wifi_password_input != NULL &&
                     lv_obj_has_state(ui->wifi_password_input, LV_STATE_FOCUSED)
                 ? ui->wifi_password_input
                 : NULL;
#if REFERENCE_BT_SETTINGS
    if (!target && ui->active_page == REFERENCE_PAGE_BLUETOOTH)
        target = bluetooth_editor(ui);
#endif
    if (!target) target = find_focused_textarea(lv_screen_active());
    /* Keypad focus moves from the editor into the on-screen keyboard. Keep
     * that editing session alive while its keys own focus, just as pointer
     * interaction leaves the editor active. */
    if (target == NULL && ui->app_ime != NULL) {
        for (lv_indev_t* device = lv_indev_get_next(NULL); device != NULL;
             device = lv_indev_get_next(device)) {
            lv_group_t* group = lv_indev_get_group(device);
            if (lv_indev_get_type(device) == LV_INDEV_TYPE_KEYPAD && group != NULL &&
                object_is_within(lv_group_get_focused(group), ui->app_ime)) {
                target = ui->app_ime_target;
                break;
            }
        }
    }
#if PXSYS_REFERENCE_UI_DEBUG_INPUT_METHOD
    if (target == NULL) target = find_any_textarea(lv_screen_active());
#endif
    const bool key_activated = target != NULL && target == ui->key_text_activation;
    ui->key_text_activation = NULL;
    if (target != NULL && ui->app_ime == NULL && !key_activated) {
        for (lv_indev_t* device = lv_indev_get_next(NULL); device != NULL;
             device = lv_indev_get_next(device)) {
            lv_group_t* group = lv_indev_get_group(device);
            if (lv_indev_get_type(device) == LV_INDEV_TYPE_KEYPAD && group != NULL &&
                lv_group_get_focused(group) == target) return;
        }
    }
    /* The native keyboard now uses the shared frontend too. Its ownership
     * marker must not make the next poll mistake it for an external owner. */
    if (target == ui->app_ime_target && ui->app_ime != NULL) {
        update_system_overlay(ui);
        return;
    }
    if (target != NULL && ui->input_method_managed != NULL &&
        ui->input_method_managed(ui->input_method_context, target)) {
        if (ui->app_ime != NULL) app_input_method_close(ui);
        return;
    }
    if (target == NULL) {
        if (ui->app_ime != NULL) app_input_method_close(ui);
        return;
    }
    if (ui->app_ime != NULL && object_is_within(target, ui->app_ime)) return;
    if (ui->app_ime_target != NULL &&
        object_is_within(target, ui->app_ime_target)) return;
    if (ui->input_method_focus != NULL && ui->input_method_focus(ui->input_method_context,target)) {
        if (ui->app_ime != NULL) app_input_method_close(ui);
        return;
    }
    app_input_method_open(ui, target);
}

static bool wifi_network_saved(const pxsys_reference_lvgl_t* ui, const char* ssid) {
    for (size_t index = 0; index < ui->wifi_saved_count; ++index)
        if (strcmp(ssid, ui->wifi_saved[index].ssid) == 0) return true;
    return false;
}

static void wifi_network_clicked(lv_event_t* event) {
    wifi_network_control_t* control =
        (wifi_network_control_t*)lv_event_get_user_data(event);
    pxsys_reference_lvgl_t* ui;
    const pxsys_reference_wifi_network_t* network;
    if (control == NULL || !ui_valid(control->ui) ||
        control->index >= control->ui->wifi_network_count)
        return;
    ui = control->ui;
    network = &ui->wifi_networks[control->index];
    snprintf(ui->pending_wifi_ssid, sizeof(ui->pending_wifi_ssid), "%s",
             network->ssid);
    if (ui->wifi_connect_saved != NULL && wifi_network_saved(ui, network->ssid)) {
        wifi_connect_selected(ui, NULL);
    } else if (network->secured) {
        ui->wifi_input_stage = 2;
        ui->wifi_input_draft[0] = '\0';
        rebuild(ui);
    } else {
        wifi_connect_selected(ui, "");
    }
}

static void wifi_saved_connect_clicked(lv_event_t* event) {
    wifi_network_control_t* control = lv_event_get_user_data(event);
    if (!control || !ui_valid(control->ui) || control->index >= control->ui->wifi_saved_count) return;
    pxsys_reference_lvgl_t* ui = control->ui;
    snprintf(ui->pending_wifi_ssid, sizeof(ui->pending_wifi_ssid), "%s",
             ui->wifi_saved[control->index].ssid);
    wifi_connect_selected(ui, NULL);
}

static void wifi_saved_clicked(lv_event_t* event) {
    wifi_network_control_t* control =
        (wifi_network_control_t*)lv_event_get_user_data(event);
    pxsys_reference_lvgl_t* ui;
    char message[128];
    if (control == NULL || !ui_valid(control->ui) ||
        control->index >= control->ui->wifi_saved_count) return;
    ui = control->ui;
    snprintf(ui->pending_wifi_ssid, sizeof(ui->pending_wifi_ssid), "%s",
             ui->wifi_saved[control->index].ssid);
    ui->pending_kind = 2;
    snprintf(message, sizeof(message), "%s\n%s",
             translated(ui, "settings.wifi.forget.confirm", "Forget this network?"),
             ui->pending_wifi_ssid);
    show_page_confirm(ui, message);
}

static void draw_wifi_row(lv_event_t* event, uint8_t level) {
    lv_obj_t* icon = lv_event_get_current_target(event);
    lv_area_t box;
    lv_obj_get_coords(icon, &box);
    const lv_color_t ink = lv_obj_get_style_text_color(icon, 0);
    draw_wifi_strength(lv_event_get_layer(event), box.x1 + (lv_area_get_width(&box) - 16) / 2,
                       box.y1 + (lv_area_get_height(&box) - 16) / 2,
                       level, ink,
                       lv_color_mix(ink, lv_obj_get_style_bg_color(icon, 0), LV_OPA_30));
}

static void wifi_row_icon_draw(lv_event_t* event) {
    draw_wifi_row(event, (uint8_t)(uintptr_t)lv_event_get_user_data(event));
}

static void live_wifi_icon_event(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    if (lv_event_get_code(event) == LV_EVENT_DRAW_MAIN_END) {
        const uint8_t level = ui->wifi_join_ssid[0] ? 1 + (ui->wifi_join_tick / 300) % 4
                            : radio_connected(ui, PXSYS_NETWORK_WIFI)
                            ? radio_signal_level(ui, PXSYS_NETWORK_WIFI) : 0;
        draw_wifi_row(event, level);
    } else if (lv_event_get_code(event) == LV_EVENT_DELETE &&
               ui->wifi_live_icon == lv_event_get_current_target(event)) {
        ui->wifi_live_icon = NULL;
    }
}

static void set_live_wifi_icon(pxsys_reference_lvgl_t* ui, lv_obj_t* row) {
    ui->wifi_live_icon = lv_obj_get_child(row, 0);
    lv_obj_add_event_cb(ui->wifi_live_icon, live_wifi_icon_event, LV_EVENT_DRAW_MAIN_END, ui);
    lv_obj_add_event_cb(ui->wifi_live_icon, live_wifi_icon_event, LV_EVENT_DELETE, ui);
}

static void set_wifi_row_level(lv_obj_t* row, uint8_t level) {
    lv_obj_add_event_cb(lv_obj_get_child(row, 0), wifi_row_icon_draw, LV_EVENT_DRAW_MAIN_END,
                        (void*)(uintptr_t)level);
}

static void wifi_info_draw(lv_event_t* event) {
    lv_obj_t* button = lv_event_get_current_target(event);
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    lv_area_t box;
    lv_obj_get_coords(button, &box);
    const int32_t x = (box.x1 + box.x2) / 2;
    const int32_t y = (box.y1 + box.y2) / 2;
    const int32_t r = LV_MAX(7, ui_px(ui, 8));
    const int32_t stroke = LV_MAX(1, ui_px(ui, 2));
    const lv_color_t ink = color_token(ui, PXSYS_COLOR_ACCENT);
    lv_draw_rect_dsc_t shape;
    lv_draw_rect_dsc_init(&shape);
    shape.radius = LV_RADIUS_CIRCLE;
    shape.bg_opa = LV_OPA_TRANSP;
    shape.border_width = stroke;
    shape.border_color = ink;
    lv_layer_t* layer = lv_event_get_layer(event);
    lv_area_t ring = {x - r, y - r, x + r, y + r};
    lv_draw_rect(layer, &shape, &ring);
    shape.border_width = 0;
    shape.bg_opa = LV_OPA_COVER;
    shape.bg_color = ink;
    const int32_t left = x - stroke / 2;
    lv_area_t dot = {left, y - r / 2, left + stroke - 1, y - r / 2 + stroke - 1};
    lv_area_t stem = {left, y - 1, left + stroke - 1, y + r / 2};
    lv_draw_rect(layer, &shape, &dot);
    lv_draw_rect(layer, &shape, &stem);
}

static void wifi_property(pxsys_reference_lvgl_t* ui, lv_obj_t* panel, const char* name,
                          const char* value, bool compact) {
    lv_obj_t* row = lv_obj_create(panel);
    style_plain(row);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, compact ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_gap(row, ui_px(ui, compact ? 2 : 8), 0);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    lv_obj_t* key = make_label(row, name, typography_font(ui, PXSYS_TYPOGRAPHY_CAPTION),
                               color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
    lv_obj_set_width(key, compact ? LV_PCT(100) : LV_PCT(37));
    lv_obj_t* field = make_label(row, value, typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
                                 color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
    if (compact) lv_obj_set_width(field, LV_PCT(100));
    else {
        lv_obj_set_width(field, 0);
        lv_obj_set_flex_grow(field, 1);
        lv_obj_set_style_text_align(field, LV_TEXT_ALIGN_RIGHT, 0);
    }
    lv_label_set_long_mode(field, LV_LABEL_LONG_MODE_WRAP);
}

static void wifi_details_clicked(lv_event_t* event) {
    wifi_network_control_t* control = lv_event_get_user_data(event);
    pxsys_reference_lvgl_t* ui = control->ui;
    pxsys_reference_layout_t layout;
    if (!ui_valid(ui) || !ui->wifi_details || ui->app_dialog ||
        pxsys_reference_layout_compute(&ui->display, &layout) != PXSYS_STATUS_OK) return;
    const bool current = control == &ui->wifi_current_control;
    if (!current && control->index >= ui->wifi_network_count) return;
    const char* ssid = current ? NULL : ui->wifi_networks[control->index].ssid;
    pxsys_reference_wifi_details_t ap = {0};
    if (!ui->wifi_details(ui->wifi_context, ssid, &ap)) {
        settings_message(ui, translated(ui, "settings.wifi.unavailable", "No longer available"), PXSYS_TOAST_WARNING);
        return;
    }
    lv_obj_t* panel;
    ui->app_dialog = make_page_dialog(ui, &layout, &panel);
    lv_obj_add_event_cb(ui->app_dialog, page_dialog_scrim_clicked, LV_EVENT_CLICKED, ui);
    lv_obj_t* title = make_label(panel, ap.ssid, typography_font(ui, PXSYS_TYPOGRAPHY_TITLE),
                                 color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
    lv_obj_set_width(title, LV_PCT(100));
    char bssid[18], channel[8], signal[16];
    const char* unknown = translated(ui, "settings.wifi.unknown", "Unknown");
    snprintf(bssid, sizeof(bssid), "%02X:%02X:%02X:%02X:%02X:%02X",
             ap.bssid[0], ap.bssid[1], ap.bssid[2], ap.bssid[3], ap.bssid[4], ap.bssid[5]);
    snprintf(channel, sizeof(channel), "%u", ap.channel);
    snprintf(signal, sizeof(signal), "%d dBm", ap.rssi);
    const char* band = ap.channel >= 1 && ap.channel <= 14 ? "2.4 GHz" :
                       ap.channel >= 32 && ap.channel <= 177 ? "5 GHz" : unknown;
    const char* security = strcmp(ap.security, "Open") == 0
        ? translated(ui, "settings.wifi.open", "Open network") : ap.security;
    if (strcmp(security, "Secured") == 0)
        security = translated(ui, "settings.wifi.protected_unknown", "Secured (type unknown)");
    const bool compact = layout.content.width < (uint32_t)ui_px(ui, 300);
    wifi_property(ui, panel, translated(ui, "settings.wifi.signal", "Signal"), ap.rssi ? signal : unknown, compact);
    wifi_property(ui, panel, translated(ui, "settings.wifi.band", "Band"), band, compact);
    wifi_property(ui, panel, translated(ui, "settings.wifi.channel", "Channel"), ap.channel ? channel : unknown, compact);
    wifi_property(ui, panel, translated(ui, "settings.wifi.security", "Security"), *security ? security : unknown, compact);
    wifi_property(ui, panel, ap.bssid_from_scan ? translated(ui, "settings.wifi.scan_bssid", "BSSID (scan match)") : "BSSID",
                  memcmp(ap.bssid, (const uint8_t[6]){0}, 6) ? bssid : unknown, compact);
    if (ap.ipv4[0]) wifi_property(ui, panel, "IPv4", ap.ipv4, compact);
    make_page_button(ui, panel, translated(ui, "settings.wifi.done", "Done"),
                     PXA_LVGL_ACTION_SECONDARY, page_dialog_scrim_clicked, ui);
}

static void wifi_render_networks(pxsys_reference_lvgl_t* ui, size_t count) {
    lv_obj_t* label;
    pxsys_reference_layout_t layout;
    char connected_ssid[PXSYS_REFERENCE_WIFI_SSID_MAX] = {0};
    int scan_failed = count == PXSYS_REFERENCE_WIFI_SCAN_FAILED;
    int scanning = count == PXSYS_REFERENCE_WIFI_SCANNING;
    if (ui->wifi_network_list == NULL ||
        pxsys_reference_layout_compute(&ui->display, &layout) != PXSYS_STATUS_OK) return;
    if (ui->wifi_current != NULL)
        (void)ui->wifi_current(ui->wifi_context, connected_ssid,
                               sizeof(connected_ssid));
    lv_obj_clean(ui->wifi_network_list);
    if (scan_failed || scanning) count = ui->wifi_network_count;
    if (count > PXSYS_REFERENCE_WIFI_NETWORK_MAX) count = PXSYS_REFERENCE_WIFI_NETWORK_MAX;
    ui->wifi_network_count = count;
    if (count == 0 || scanning || scan_failed ||
        (count == 1 && connected_ssid[0] && !strcmp(connected_ssid, ui->wifi_networks[0].ssid))) {
        const char* key = scanning ? "settings.wifi.searching" :
                          scan_failed ? "settings.wifi.failed" : "settings.wifi.none";
        const char* fallback = scanning ? "Searching…" :
                               scan_failed ? "Scan failed. Try again" : "No networks found";
        label = make_label(ui->wifi_network_list, translated(ui, key, fallback),
                           typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
                           color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
        lv_obj_set_width(label, LV_PCT(100));
        lv_obj_set_style_pad_all(label, ui_px(ui, 10), 0);
    }
    for (size_t index = 0; index < count; ++index) {
        char detail[48];
        const pxsys_reference_wifi_network_t* network = &ui->wifi_networks[index];
        if ((connected_ssid[0] && strcmp(network->ssid, connected_ssid) == 0) ||
            (ui->wifi_join_ssid[0] && strcmp(network->ssid, ui->wifi_join_ssid) == 0)) continue;
        const char* state = NULL;
        if (wifi_network_saved(ui, network->ssid))
            state = translated(ui, "settings.wifi.saved_network", "Saved");
        else if (network->secured != 2)
            state = network->secured ? translated(ui, "settings.wifi.secured", "Secured")
                                     : translated(ui, "settings.wifi.open", "Open network");
        if (network->rssi)
            snprintf(detail, sizeof(detail), "%d dBm%s%s", network->rssi, state ? "  ·  " : "", state ? state : "");
        else
            snprintf(detail, sizeof(detail), "%s", state ? state : "");
        ui->wifi_network_controls[index].ui = ui;
        ui->wifi_network_controls[index].index = index;
        lv_obj_t* row = make_settings_row(ui, &layout, ui->wifi_network_list, "",
            PXSYS_COLOR_TEXT_SECONDARY, network->ssid, detail[0] ? detail : NULL, wifi_network_clicked,
            &ui->wifi_network_controls[index]);
        lv_obj_set_style_bg_opa(lv_obj_get_child(row, 0), LV_OPA_TRANSP, 0);
        const int rssi = network->rssi;
        set_wifi_row_level(row, rssi == 0 ? 0 : rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -75 ? 2 : 1);
        if (ui->wifi_details) {
            lv_obj_t* info = pxa_lvgl_button_create(row);
            pxsys_lvgl_remove_flags(info, LV_OBJ_FLAG_EVENT_BUBBLE);
            const pxa_lvgl_dialog_style_t style = dialog_style(ui);
            pxa_lvgl_dialog_action_style(info, &style, PXA_LVGL_ACTION_SECONDARY);
            lv_obj_set_size(info, ui_px(ui, 44), ui_px(ui, 44));
            lv_obj_set_style_bg_opa(info, LV_OPA_TRANSP, 0);
            lv_obj_set_style_bg_opa(info, LV_OPA_20, LV_STATE_PRESSED);
            lv_obj_set_style_border_width(info, 0, 0);
            lv_obj_set_style_shadow_width(info, 0, 0);
            lv_obj_add_event_cb(info, wifi_info_draw, LV_EVENT_DRAW_MAIN_END, ui);
            navigation_tag_focus(info, translated(ui, "settings.wifi.properties", "Network properties"));
            lv_obj_add_event_cb(info, wifi_details_clicked, LV_EVENT_CLICKED, &ui->wifi_network_controls[index]);
        }
    }
}

static void wifi_scan_poll(lv_timer_t* timer) {
    pxsys_reference_lvgl_t* ui = (pxsys_reference_lvgl_t*)lv_timer_get_user_data(timer);
    size_t count;
    if (!ui_valid(ui) || ui->active_page != REFERENCE_PAGE_WIFI ||
        ui->wifi_input_stage != 0 || ui->wifi_network_list == NULL ||
        ui->wifi_scan == NULL) {
        lv_timer_pause(timer);
        return;
    }
    if (status_interaction_active(ui)) return;
    count = ui->wifi_scan(ui->wifi_context, ui->wifi_networks, PXSYS_REFERENCE_WIFI_NETWORK_MAX);
    ui->wifi_scan_state = count;
    if (count != PXSYS_REFERENCE_WIFI_SCANNING) {
        wifi_render_networks(ui, count);
        lv_timer_pause(timer);
    }
}

#if PXSYS_REFERENCE_UI_WIFI || PXSYS_REFERENCE_UI_CELLULAR
static void show_wifi_networks(pxsys_reference_lvgl_t* ui) {
    if (!ui_valid(ui) || ui->wifi_scan == NULL || ui->wifi_connect == NULL) return;
    ui->active_page = REFERENCE_PAGE_WIFI;
    ui->wifi_input_stage = 0;
    ui->wifi_forget_failed = 0;
    ui->wifi_scan_state = PXSYS_REFERENCE_WIFI_SCANNING;
    if (ui->wifi_scan_on_open != NULL) ui->wifi_scan_on_open(ui->wifi_context);
    else if (ui->wifi_scan_start != NULL) ui->wifi_scan_start(ui->wifi_context);
    else ui->wifi_scan_state = ui->wifi_scan(ui->wifi_context, ui->wifi_networks,
                                             PXSYS_REFERENCE_WIFI_NETWORK_MAX);
    rebuild_page(ui);
}

#endif

static void build_wifi_page(pxsys_reference_lvgl_t* ui,
                            const pxsys_reference_layout_t* layout) {
    lv_obj_t* label;
    lv_obj_t* button;
    char connected_ssid[PXSYS_REFERENCE_WIFI_SSID_MAX] = {0};
    page_content_init(ui, layout);
    if (ui->wifi_input_stage != 0) {
        const int entering_ssid = ui->wifi_input_stage == 1;
        label = make_label(ui->content,
                           translated(ui, entering_ssid ? "settings.wifi.ssid" :
                                              "settings.wifi.password",
                                      entering_ssid ? "Network name (SSID)" :
                                                      "Enter Wi-Fi password"),
                           typography_font(ui, PXSYS_TYPOGRAPHY_TITLE),
                           color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
        ui->wifi_input_prompt = label;
        lv_obj_set_width(label, LV_PCT(100));
        if (!entering_ssid) {
            label = make_label(ui->content, ui->pending_wifi_ssid,
                               typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
                               color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
            ui->wifi_input_ssid = label;
            lv_obj_set_width(label, LV_PCT(100));
        }
        ui->wifi_password_input = lv_textarea_create(ui->content);
        style_settings_text_field(ui, ui->wifi_password_input);
        lv_textarea_set_one_line(ui->wifi_password_input, true);
        lv_textarea_set_password_mode(ui->wifi_password_input, !entering_ssid);
        lv_textarea_set_max_length(ui->wifi_password_input, entering_ssid ? 32 : 64);
        lv_textarea_set_placeholder_text(
            ui->wifi_password_input,
            translated(ui, entering_ssid ? "settings.wifi.ssid" :
                                          "settings.wifi.password",
                       entering_ssid ? "Network name (SSID)" : "Enter Wi-Fi password"));
        lv_textarea_set_text(ui->wifi_password_input, ui->wifi_input_draft);
        lv_obj_add_event_cb(ui->wifi_password_input, wifi_keyboard_event,
                            LV_EVENT_READY, ui);
        ui->wifi_input_error = make_label(
            ui->content, translated(ui, "settings.wifi.invalid_ssid",
                                    "Enter an SSID of 1–32 bytes"),
            typography_font(ui, PXSYS_TYPOGRAPHY_CAPTION),
            color_token(ui, PXSYS_COLOR_ERROR));
        pxsys_lvgl_add_flags(ui->wifi_input_error, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_width(ui->wifi_input_error, LV_PCT(100));
        button = make_page_button(
            ui, ui->content,
            translated(ui, entering_ssid ? "settings.wifi.next" :
                                           "settings.wifi.connect",
                       entering_ssid ? "Next" : "Connect"),
            PXA_LVGL_ACTION_PRIMARY, wifi_confirm_clicked, ui);
        lv_obj_set_width(button, LV_PCT(100));
        lv_obj_add_state(ui->wifi_password_input, LV_STATE_FOCUSED);
        if (ui->app_ime_timer != NULL) lv_timer_ready(ui->app_ime_timer);
        return;
    }
    if (ui->wifi_join_ssid[0]) {
        lv_obj_t* section = make_settings_section(ui, ui->content, NULL);
        lv_obj_t* row = make_settings_row(ui, layout, section, "", PXSYS_COLOR_ACCENT, ui->wifi_join_ssid,
            translated(ui, "settings.wifi.connecting", "Connecting…"), NULL, NULL);
        set_live_wifi_icon(ui, row);
    } else if (ui->wifi_current != NULL &&
        ui->wifi_current(ui->wifi_context, connected_ssid,
                         sizeof(connected_ssid)) && connected_ssid[0] != '\0') {
        lv_obj_t* connected = make_settings_section(
            ui, ui->content, translated(ui, "settings.wifi.connected", "Connected network"));
        ui->wifi_current_control.ui = ui;
        lv_obj_t* row = make_settings_row(ui, layout, connected, "", PXSYS_COLOR_SUCCESS, connected_ssid,
            translated(ui, "state.connected", "Connected"), ui->wifi_details ? wifi_details_clicked : NULL,
            &ui->wifi_current_control);
        set_live_wifi_icon(ui, row);
        if (ui->wifi_details) add_settings_chevron(ui, row);
    }
    wifi_failure_section(ui);
    if (ui->wifi_saved_list != NULL) {
        ui->wifi_saved_count = ui->wifi_saved_list(
            ui->wifi_context, ui->wifi_saved, PXSYS_REFERENCE_WIFI_NETWORK_MAX);
        if (ui->wifi_saved_count > PXSYS_REFERENCE_WIFI_NETWORK_MAX)
            ui->wifi_saved_count = PXSYS_REFERENCE_WIFI_NETWORK_MAX;
    }
    if (ui->wifi_saved_list != NULL && ui->wifi_forget != NULL) {
        lv_obj_t* saved = make_settings_section(
            ui, ui->content, translated(ui, "settings.wifi.saved", "Saved networks"));
        if (ui->wifi_forget_failed) {
            label = make_label(saved,
                               translated(ui, "settings.wifi.forget.failed",
                                          "Could not forget network"),
                               typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
                               color_token(ui, PXSYS_COLOR_ERROR));
            lv_obj_set_width(label, LV_PCT(100));
            lv_obj_set_style_pad_all(label, ui_px(ui, 10), 0);
        }
        if (ui->wifi_saved_count == 0) {
            label = make_label(saved,
                               translated(ui, "settings.wifi.saved.none",
                                          "No saved networks"),
                               typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
                               color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
            lv_obj_set_width(label, LV_PCT(100));
            lv_obj_set_style_pad_all(label, ui_px(ui, 10), 0);
        }
        for (size_t index = 0; index < ui->wifi_saved_count; ++index) {
            ui->wifi_saved_controls[index].ui = ui;
            ui->wifi_saved_controls[index].index = index;
            const bool connected = connected_ssid[0] != '\0' &&
                strcmp(ui->wifi_saved[index].ssid, connected_ssid) == 0;
            const bool can_join = !connected && ui->wifi_connect_saved && ui->wifi_connect;
            lv_obj_t* row = make_settings_row(
                ui, layout, saved, LV_SYMBOL_SAVE, connected ? PXSYS_COLOR_SUCCESS : PXSYS_COLOR_TEXT_SECONDARY,
                ui->wifi_saved[index].ssid,
                connected ? translated(ui, "settings.wifi.saved.connected_detail",
                                 "Connected · tap to forget")
                    : can_join ? translated(ui, "settings.wifi.saved.connect", "Tap to connect")
                    : translated(ui, "settings.wifi.saved.detail", "Tap to forget"),
                can_join ? wifi_saved_connect_clicked : wifi_saved_clicked, &ui->wifi_saved_controls[index]);
            if (can_join) {
                lv_obj_t* forget = make_settings_header_action(ui, row, LV_SYMBOL_TRASH, 0xF1F8, NULL);
                pxsys_lvgl_remove_flags(forget, LV_OBJ_FLAG_EVENT_BUBBLE);
                navigation_tag_focus(forget, translated(ui, "settings.wifi.saved.detail", "Tap to forget"));
                lv_obj_add_event_cb(forget, wifi_saved_clicked, LV_EVENT_CLICKED, &ui->wifi_saved_controls[index]);
            }
        }
    }
    lv_obj_t* group = lv_obj_create(ui->content);
    style_plain(group);
    lv_obj_set_size(group, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(group, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(group, ui_px(ui, 5), 0);
    lv_obj_t* heading = lv_obj_create(group);
    style_plain(heading);
    lv_obj_set_size(heading, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(heading, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(heading, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(heading, ui_px(ui, 9), 0);
    label = make_label(heading, translated(ui, "settings.wifi.networks", "Available networks"),
                       typography_font(ui, PXSYS_TYPOGRAPHY_LABEL), color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
    lv_obj_set_flex_grow(label, 1);
    lv_obj_t* refresh = make_settings_header_action(ui, heading, LV_SYMBOL_REFRESH, 0xF021, wifi_scan_clicked);
    navigation_tag_focus(refresh, "settings.wifi.scan");
    ui->wifi_network_list = make_settings_section(ui, group, NULL);
    wifi_render_networks(ui, ui->wifi_scan_state);
    if (ui->wifi_scan_state == PXSYS_REFERENCE_WIFI_SCANNING &&
        ui->wifi_scan_timer != NULL)
        lv_timer_resume(ui->wifi_scan_timer);
}

#if PXSYS_REFERENCE_UI_WIFI || PXSYS_REFERENCE_UI_CELLULAR
static void wifi_settings_clicked(lv_event_t* event) {
    show_wifi_networks((pxsys_reference_lvgl_t*)lv_event_get_user_data(event));
}

#endif

static void page_dialog_scrim_clicked(lv_event_t* event) {
    page_dismiss_dialog(
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event));
}

static void settings_message(pxsys_reference_lvgl_t* ui, const char* message,
                         pxsys_toast_tone_t tone) {
    pxsys_toast_message_t toast;
    pxsys_toast_message_init(&toast, pxsys_string_from_cstr(message));
    toast.tone = tone;
    (void)pxsys_toast_service_post(pxsys_standard_system_toasts(ui->system),
                                   &toast);
}

#if REFERENCE_BT_SETTINGS
typedef struct bluetooth_page {
    pxsys_bt_snapshot_t snapshot;
    pxsys_bt_identity_t identity;
    pxsys_bt_device_t devices[PXSYS_BT_DEVICE_MAX];
    uint32_t owned_session;
    uint8_t scan_transport;
    lv_timer_t* timer;
    lv_obj_t* power;
    lv_obj_t* le;
    lv_obj_t* classic;
    lv_obj_t* message;
    lv_obj_t* results;
    lv_obj_t* adapter;
    lv_obj_t* name;
    lv_obj_t* visibility;
    lv_obj_t* link;
    lv_obj_t* editor;
    uint32_t identity_tick;
    uint16_t displayed_seconds;
    uint8_t editing;
    char draft[4 * (PXSYS_BT_NAME_MAX - 1) + 1]; /* LVGL limits code points, the adapter limits bytes. */
} bluetooth_page_t;

static lv_obj_t* bluetooth_editor(pxsys_reference_lvgl_t* ui) {
    lv_obj_t* editor = ui->bt_page ? ui->bt_page->editor : NULL;
    return editor && lv_obj_has_state(editor, LV_STATE_FOCUSED) ? editor : NULL;
}

static bool bluetooth_cancel_edit(pxsys_reference_lvgl_t* ui) {
    if (!ui->bt_page || !ui->bt_page->editing) return false;
    ui->bt_page->editing = 0;
    return true;
}

static void bluetooth_page_close(pxsys_reference_lvgl_t* ui) {
    bluetooth_page_t* page = ui->bt_page;
    if (!page) return;
    ui->bt_page = NULL;
    if (page->timer) lv_timer_delete(page->timer);
    if (page->owned_session)
        ui->bluetooth->scan_stop(ui->bluetooth->context, page->owned_session);
    ui->allocator.release(ui->allocator.context, page);
}

static void bluetooth_set_label(lv_obj_t* label, const char* text) {
    if (strcmp(lv_label_get_text(label), text))
        lv_label_set_text(label, text);
}

static const char* bluetooth_error(pxsys_reference_lvgl_t* ui, pxsys_status_t error) {
    if (error == PXSYS_STATUS_TIMEOUT) return translated(ui, "bt.timeout", "Bluetooth operation timed out");
    if (error == PXSYS_STATUS_NOT_FOUND || error == PXSYS_STATUS_UNAVAILABLE)
        return translated(ui, "bt.gone", "Device is no longer available");
    if (error == PXSYS_STATUS_NO_MEMORY)
        return translated(ui, "bt.nomem", "Could not allocate memory");
    if (error == PXSYS_STATUS_BUSY)
        return translated(ui, "bt.busy", "Bluetooth is busy");
    return translated(ui, "bt.failed", "Bluetooth operation failed");
}

static void bluetooth_scan_button(pxsys_reference_lvgl_t* ui, lv_obj_t* button,
                                  uint8_t transport, const char* text) {
    const bluetooth_page_t* page = ui->bt_page;
    const pxsys_bt_snapshot_t* state = &page->snapshot;
    const bool own = page->owned_session && page->scan_transport == transport;
    char summary[96];
    if (own && state->scanning)
        text = translated(ui, "bt.stop", "Scanning… Tap to stop");
    else if (own && state->last_error == PXSYS_STATUS_OK) {
        snprintf(summary, sizeof(summary), "%s · %s %u", text,
                 translated(ui, "bt.results", "Found"), (unsigned)state->count);
        text = summary;
    }
    bluetooth_set_label(lv_obj_get_child(button, 0), text);
    lv_obj_set_state(button, LV_STATE_DISABLED, state->scanning ? !own :
        (page->identity.pending || page->identity.discoverable_transports || page->identity.link_state != PXSYS_BT_LINK_IDLE));
    lv_obj_set_hidden(button, state->power != PXSYS_BT_ON || !(state->capabilities & transport));
}

static lv_obj_t* bluetooth_row_label(lv_obj_t* row, int index) {
    return lv_obj_get_child(lv_obj_get_child(row, 1), index);
}

static void bluetooth_address(char text[18], const uint8_t* address) {
    snprintf(text, 18, "%02X:%02X:%02X:%02X:%02X:%02X", address[0], address[1],
             address[2], address[3], address[4], address[5]);
}

static void bluetooth_visibility(pxsys_reference_lvgl_t* ui, bool changed) {
    bluetooth_page_t* page = ui->bt_page;
    const pxsys_bt_identity_t* id = &page->identity;
    if (!page->visibility || !id->discoverable_capabilities) return;
    uint32_t elapsed = lv_tick_elaps(page->identity_tick) / 1000u;
    unsigned seconds = elapsed < id->remaining_seconds ? id->remaining_seconds - elapsed : 0;
    if (!changed && seconds == page->displayed_seconds) return;
    page->displayed_seconds = seconds;
    uint8_t transports = id->discoverable_transports ? id->discoverable_transports : id->discoverable_capabilities;
    const bool le = (transports & PXSYS_BT_LE) != 0;
    const bool classic = (transports & PXSYS_BT_CLASSIC) != 0;
    const char* le_mode = (id->link_capabilities & PXSYS_BT_LE) ?
        translated(ui, "bt.le_link", "BLE links") : translated(ui, "bt.le_visible", "BLE visible");
    char duration[16], text[96];
    snprintf(duration, sizeof(duration), "%u:%02u", seconds / 60u, seconds % 60u);
    snprintf(text, sizeof(text), "%s · %s%s%s", id->discoverable_transports ? duration : translated(ui, "bt.window", "2 min"),
             le ? le_mode : "", le && classic ? " / " : "", classic ? translated(ui, "bt.classic_visible", "Classic visible") : "");
    bluetooth_set_label(bluetooth_row_label(page->visibility, 0), id->discoverable_transports ?
        translated(ui, "bt.visible_on", "Discoverable · Tap to stop") : translated(ui, "bt.visible", "Allow nearby discovery"));
    bluetooth_set_label(bluetooth_row_label(page->visibility, 1), id->pending ? translated(ui,"bt.pending","Applying…") : text);
}

static const char* bluetooth_link_label(pxsys_reference_lvgl_t* ui, const pxsys_bt_identity_t* id) {
    if (id->link_state == PXSYS_BT_LINK_CONNECTING) return translated(ui, "bt.connecting", "Connecting…");
    if (id->link_state == PXSYS_BT_LINK_DISCONNECTING) return translated(ui, "bt.disconnecting", "Disconnecting…");
    switch (id->input_state) {
    case PXSYS_BT_INPUT_CONFIGURING: return translated(ui, "bt.input_configuring", "Setting up gamepad…");
    case PXSYS_BT_INPUT_READY: return translated(ui, "bt.input_ready", "Gamepad ready");
    case PXSYS_BT_INPUT_UNSUPPORTED: return translated(ui, "bt.input_unsupported", "Connected · No gamepad input");
    case PXSYS_BT_INPUT_FAILED: return translated(ui, "bt.input_failed", "Connected · Gamepad setup failed");
    default: return translated(ui, "bt.connected", "Connected");
    }
}

static void bluetooth_adapter_controls(pxsys_reference_lvgl_t* ui) {
    bluetooth_page_t* page = ui->bt_page;
    const pxsys_bt_identity_t* id = &page->identity;
    const bool on = page->snapshot.power == PXSYS_BT_ON;
    lv_obj_set_hidden(lv_obj_get_parent(page->adapter), !id->generation);
    bluetooth_set_label(bluetooth_row_label(page->name, 1), id->name);
    lv_obj_set_state(page->name, LV_STATE_DISABLED, id->pending || !ui->bluetooth->set_name);
    if (page->visibility) {
        lv_obj_set_hidden(page->visibility, !on || !id->discoverable_capabilities);
        lv_obj_set_state(page->visibility, LV_STATE_DISABLED, id->pending || (!id->discoverable_transports &&
            (page->snapshot.scanning || id->link_state != PXSYS_BT_LINK_IDLE)));
        bluetooth_visibility(ui, true);
    }
    lv_obj_set_hidden(page->link, !on || id->link_state == PXSYS_BT_LINK_IDLE);
    if (on && id->link_state != PXSYS_BT_LINK_IDLE) {
        char address[18], text[120];
        bluetooth_address(address, id->peer);
        const bool connected = id->link_state == PXSYS_BT_LINK_CONNECTED;
        const char* state = bluetooth_link_label(ui, id);
        const bool can_disconnect = (connected || id->link_state == PXSYS_BT_LINK_CONNECTING) &&
                                    ui->bluetooth->disconnect && !id->pending;
        const char* action = connected ? translated(ui, "bt.disconnect", "Disconnect") : translated(ui,"settings.cancel","Cancel");
        snprintf(text, sizeof(text), "%s · %s%s%s", state, address, can_disconnect ? " · " : "",
                 can_disconnect ? action : "");
        bluetooth_set_label(lv_obj_get_child(page->link, 0), text);
        lv_obj_set_state(page->link, LV_STATE_DISABLED, !can_disconnect);
    }
}

static bool bluetooth_can_connect(const bluetooth_page_t* page, const pxsys_bt_device_t* device) {
    return device->transport == PXSYS_BT_LE && device->connectable &&
           (page->identity.link_capabilities & PXSYS_BT_LE) && page->snapshot.power == PXSYS_BT_ON &&
           (!page->snapshot.scanning || (page->owned_session &&
             page->snapshot.session == page->owned_session && page->scan_transport == PXSYS_BT_LE)) &&
           !page->identity.pending && !page->identity.discoverable_transports &&
           page->identity.link_state == PXSYS_BT_LINK_IDLE;
}

static bool bluetooth_is_peer(const pxsys_bt_identity_t* id, const pxsys_bt_device_t* device) {
    return id->link_state != PXSYS_BT_LINK_IDLE && device->transport == PXSYS_BT_LE &&
           device->address_type == id->peer_type && !memcmp(device->address, id->peer, sizeof(id->peer));
}

static void bluetooth_action(lv_event_t* event);

static void bluetooth_result_rows(pxsys_reference_lvgl_t* ui, unsigned count) {
    bluetooth_page_t* page = ui->bt_page;
    pxsys_reference_layout_t layout;
    if (lv_obj_get_child_count(page->results) < count &&
        pxsys_reference_layout_compute(&ui->display, &layout) != PXSYS_STATUS_OK) return;
    while (lv_obj_get_child_count(page->results) > count)
        lv_obj_delete(lv_obj_get_child(page->results, -1));
    for (unsigned i = 0; i < count; ++i) {
        const pxsys_bt_device_t* device = &page->devices[i];
        lv_obj_t* row = lv_obj_get_child(page->results, (int32_t)i);
        if (!row) {
            row = make_settings_row(ui, &layout, page->results, LV_SYMBOL_BLUETOOTH, PXSYS_COLOR_ACCENT,
                                    "", "", bluetooth_action, ui);
            make_label(row, translated(ui, "bt.connect", "Connect"), typography_font(ui, PXSYS_TYPOGRAPHY_LABEL),
                       color_token(ui, PXSYS_COLOR_ACCENT));
            lv_label_set_long_mode(bluetooth_row_label(row, 0), LV_LABEL_LONG_MODE_DOTS);
        }
        char address[18], detail[48];
        bluetooth_address(address, device->address);
        if (device->rssi != INT8_MIN && device->rssi != INT8_MAX)
            snprintf(detail, sizeof(detail), "%s · %d dBm", address, (int)device->rssi);
        else snprintf(detail, sizeof(detail), "%s", address);
        bluetooth_set_label(bluetooth_row_label(row, 0), device->name[0] ? device->name : translated(ui,"bt.unnamed","Unnamed device"));
        bluetooth_set_label(bluetooth_row_label(row, 1), detail);
        const bool connectable = ui->bluetooth->connect && bluetooth_can_connect(page, device);
        const bool peer = bluetooth_is_peer(&page->identity, device);
        const char* action = translated(ui, "bt.connect", "Connect");
        if (peer) action = bluetooth_link_label(ui, &page->identity);
        bluetooth_set_label(lv_obj_get_child(row, 2), action);
        lv_obj_set_hidden(lv_obj_get_child(row, 2), !connectable && !peer);
        if (connectable) pxsys_lvgl_add_flags(row, LV_OBJ_FLAG_CLICKABLE);
        else pxsys_lvgl_remove_flags(row, LV_OBJ_FLAG_CLICKABLE);
    }
    lv_obj_set_hidden(lv_obj_get_parent(page->results), !count);
}

static void bluetooth_refresh(pxsys_reference_lvgl_t* ui) {
    bluetooth_page_t* page = ui->bt_page;
    if (page->editing || page->editor) return;
    const uint32_t previous = page->snapshot.generation;
    const uint8_t old_power = page->snapshot.power;
    const bool was_scanning = page->snapshot.scanning;
    const pxsys_bt_provider_t* provider = ui->bluetooth;
    if (page->owned_session && provider->read_session &&
        provider->read_session(provider->context, page->owned_session, previous, &page->snapshot,
                               0, page->devices, PXSYS_BT_DEVICE_MAX) != PXSYS_STATUS_OK)
        page->owned_session = 0;
    if (!page->owned_session || !provider->read_session)
        provider->read(provider->context, previous, &page->snapshot, page->devices, PXSYS_BT_DEVICE_MAX);
    const pxsys_bt_snapshot_t* state = &page->snapshot;
    const bool scan_changed = !previous || state->generation != previous;
    const bool identity_changed = state->identity_generation != page->identity.generation;
    const uint8_t previous_link = page->identity.link_state;
    const uint8_t previous_pending = page->identity.pending;
    const uint8_t previous_visibility = page->identity.discoverable_transports;
    const pxsys_status_t previous_error = page->identity.last_error;
    const uint8_t previous_capabilities = page->identity.link_capabilities;
    if (page->adapter && identity_changed) {
        if (!state->identity_generation || provider->read_identity(provider->context, &page->identity) != PXSYS_STATUS_OK)
            page->identity = (pxsys_bt_identity_t){0};
        page->identity_tick = lv_tick_get();
        if (previous && page->identity.last_error != PXSYS_STATUS_OK && page->identity.last_error != previous_error)
            settings_message(ui, bluetooth_error(ui, page->identity.last_error), PXSYS_TOAST_ERROR);
    }
    if (page->adapter && (!previous || identity_changed || old_power != state->power || was_scanning != state->scanning))
        bluetooth_adapter_controls(ui);
    else if (page->identity.discoverable_transports)
        bluetooth_visibility(ui, false);
    if (!scan_changed && !identity_changed) return;
    if (state->session && page->owned_session != state->session) page->owned_session = 0;
    const bool on = state->power == PXSYS_BT_ON;
    const bool off = state->power == PXSYS_BT_OFF;
    if (off) page->owned_session = 0;
    const char* power_text;
    switch (state->power) {
    case PXSYS_BT_ON: power_text = translated(ui, "bt.disable", "Turn off Bluetooth"); break;
    case PXSYS_BT_STARTING: power_text = translated(ui, "bt.starting", "Turning on…"); break;
    case PXSYS_BT_STOPPING: power_text = translated(ui, "bt.stopping", "Turning off…"); break;
    default: power_text = translated(ui, "bt.enable", "Turn on Bluetooth"); break;
    }
    bluetooth_set_label(lv_obj_get_child(page->power, 0), power_text);
    lv_obj_set_state(page->power, LV_STATE_DISABLED, !on && !off);
    bluetooth_scan_button(ui, page->le, PXSYS_BT_LE, translated(ui, "bt.le", "Scan for BLE devices"));
    bluetooth_scan_button(ui, page->classic, PXSYS_BT_CLASSIC, translated(ui, "bt.classic", "Scan for Classic devices"));
    const char* status = "";
    if (state->last_error != PXSYS_STATUS_OK)
        status = bluetooth_error(ui, state->last_error);
    else if (page->identity.last_error != PXSYS_STATUS_OK)
        status = bluetooth_error(ui, page->identity.last_error);
    else if (state->scanning && !page->owned_session)
        status = translated(ui, "bt.scanning", "Scanning…");
    bluetooth_set_label(page->message, status);
    lv_obj_set_hidden(page->message, !*status);
    const unsigned count = on ? LV_MIN(state->count, PXSYS_BT_DEVICE_MAX) : 0;
    if (scan_changed || previous_link != page->identity.link_state || previous_pending != page->identity.pending ||
        previous_visibility != page->identity.discoverable_transports || previous_capabilities != page->identity.link_capabilities ||
        (identity_changed && page->identity.link_state != PXSYS_BT_LINK_IDLE))
        bluetooth_result_rows(ui, count);
}

static void bluetooth_poll(lv_timer_t* timer) {
    pxsys_reference_lvgl_t* ui = lv_timer_get_user_data(timer);
    if (ui->content_active && ui->active_page == REFERENCE_PAGE_BLUETOOTH &&
        !ui->locked && !ui->notification_shade_open && !status_interaction_active(ui))
        bluetooth_refresh(ui);
}

static void bluetooth_action(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    bluetooth_page_t* page = ui->bt_page;
    if (!page) return;
    lv_obj_t* button = lv_event_get_current_target(event);
    pxsys_status_t status = PXSYS_STATUS_OK;
    if (button == page->power) {
        status = pxsys_system_status_service_set_toggle(pxsys_standard_system_status(ui->system),
            PXSYS_TOGGLE_BLUETOOTH, page->snapshot.power == PXSYS_BT_OFF);
    } else if (button == page->name && ui->bluetooth->set_name) {
        if (page->identity.pending) return;
        snprintf(page->draft, sizeof(page->draft), "%s", page->identity.name);
        page->editing = 1;
        rebuild(ui);
        return;
    } else if (button == page->visibility && ui->bluetooth->set_discoverable) {
        const uint8_t transports = page->identity.discoverable_transports ? 0 : page->identity.discoverable_capabilities;
        status = ui->bluetooth->set_discoverable(ui->bluetooth->context, transports, transports ? PXSYS_BT_DISCOVERABLE_SECONDS : 0);
    } else if (button == page->link && ui->bluetooth->disconnect) {
        status = ui->bluetooth->disconnect(ui->bluetooth->context);
    } else if (lv_obj_get_parent(button) == page->results) {
        const uint32_t i = lv_obj_get_index(button);
        if (i >= page->snapshot.count || i >= PXSYS_BT_DEVICE_MAX || !ui->bluetooth->connect ||
            !bluetooth_can_connect(page, &page->devices[i])) return;
        const pxsys_bt_device_t* peer = &page->devices[i];
        status = ui->bluetooth->connect(ui->bluetooth->context, peer->address, peer->address_type);
    } else if (page->snapshot.scanning) {
        if (!page->owned_session ||
            button != (page->scan_transport == PXSYS_BT_LE ? page->le : page->classic))
            return;
        ui->bluetooth->scan_stop(ui->bluetooth->context, page->owned_session);
        page->owned_session = 0;
    } else {
        uint32_t session = 0;
        const uint8_t transport = button == page->classic ? PXSYS_BT_CLASSIC : PXSYS_BT_LE;
        status = ui->bluetooth->scan_start(ui->bluetooth->context, transport, &session);
        if (status == PXSYS_STATUS_OK) {
            page->owned_session = session;
            page->scan_transport = transport;
        }
    }
    if (status != PXSYS_STATUS_OK && status != PXSYS_STATUS_PENDING)
        settings_message(ui, bluetooth_error(ui, status), PXSYS_TOAST_ERROR);
    if (ui->bt_page) bluetooth_refresh(ui);
}

static void bluetooth_save_name(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    bluetooth_page_t* page = ui->bt_page;
    if (!page || !page->editing || !page->editor || !ui->bluetooth->set_name) return;
    const char* name = lv_textarea_get_text(page->editor);
    const pxsys_string_t value = pxsys_string_from_cstr(name);
    if (!pxsys_display_text_validate(value, PXSYS_BT_NAME_MAX - 1) || strspn(name, " ") == value.size) {
        settings_message(ui, translated(ui,"bt.name.invalid","Enter a name of 1–29 UTF-8 bytes"), PXSYS_TOAST_ERROR);
        return;
    }
    pxsys_status_t result = ui->bluetooth->set_name(ui->bluetooth->context, name);
    if (result != PXSYS_STATUS_OK && result != PXSYS_STATUS_PENDING) {
        settings_message(ui, bluetooth_error(ui, result), PXSYS_TOAST_ERROR);
        return;
    }
    page->editing = 0;
    /* Finish the IME key event before destroying its target. */
    (void)lv_async_call(rebuild_async, ui);
}

static void build_bluetooth_page(pxsys_reference_lvgl_t* ui,
                                 const pxsys_reference_layout_t* layout) {
    page_content_init(ui, layout);
    bluetooth_page_t* page = ui->bt_page;
    if (!page) {
        page = ui->allocator.allocate(ui->allocator.context, sizeof(*page));
        if (page) {
            memset(page, 0, sizeof(*page));
            ui->bt_page = page;
            page->timer = lv_timer_create(bluetooth_poll, 400, ui);
        }
        if (!page || !page->timer) {
            bluetooth_page_close(ui);
            make_label(ui->content, bluetooth_error(ui, PXSYS_STATUS_NO_MEMORY),
                typography_font(ui, PXSYS_TYPOGRAPHY_BODY), color_token(ui, PXSYS_COLOR_ERROR));
            return;
        }
    }
    if (page->editing) {
        page->editor = lv_textarea_create(ui->content);
        style_settings_text_field(ui, page->editor);
        lv_textarea_set_one_line(page->editor, true);
        lv_textarea_set_max_length(page->editor, PXSYS_BT_NAME_MAX - 1);
        lv_textarea_set_text(page->editor, page->draft);
        lv_obj_add_event_cb(page->editor, bluetooth_save_name, LV_EVENT_READY, ui);
        lv_obj_add_state(page->editor, LV_STATE_FOCUSED);
        ui->key_text_activation = page->editor; /* Entering the rename screen explicitly activates text input. */
        if (ui->app_ime_timer) lv_timer_ready(ui->app_ime_timer);
        make_page_button(ui, ui->content, translated(ui,"settings.confirm","Confirm"),
                         PXA_LVGL_ACTION_PRIMARY, bluetooth_save_name, ui);
        return;
    }
    page->snapshot.generation = 0; /* New widgets need the current devices. */
    page->power = make_page_button(ui, ui->content, "", PXA_LVGL_ACTION_PRIMARY, bluetooth_action, ui);
    navigation_tag_focus(page->power, "bt.power");
    if (ui->bluetooth->read_identity) {
        page->link = make_page_button(ui, ui->content, "", PXA_LVGL_ACTION_SECONDARY, bluetooth_action, ui);
        navigation_tag_focus(page->link, "bt.link");
    }
    page->le = make_page_button(ui, ui->content, "",
        PXA_LVGL_ACTION_SECONDARY, bluetooth_action, ui);
    page->classic = make_page_button(ui, ui->content, "",
        PXA_LVGL_ACTION_SECONDARY, bluetooth_action, ui);
    page->message = make_label(ui->content, "", typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
                               color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
    page->results = make_settings_section(ui, ui->content, translated(ui, "bt.nearby", "Nearby devices"));
    if (ui->bluetooth->read_identity) {
        page->adapter = make_settings_section(ui, ui->content, translated(ui, "bt.adapter", "This device"));
        page->name = make_settings_row(ui, layout, page->adapter, LV_SYMBOL_EDIT, PXSYS_COLOR_ACCENT,
            translated(ui, "bt.name", "Device name"), "", ui->bluetooth->set_name ? bluetooth_action : NULL, ui);
        if (ui->bluetooth->set_name) add_settings_chevron(ui, page->name);
        if (ui->bluetooth->set_discoverable)
            page->visibility = make_settings_row(ui, layout, page->adapter, LV_SYMBOL_EYE_OPEN, PXSYS_COLOR_ACCENT,
                translated(ui, "bt.visible", "Allow nearby discovery"), "", bluetooth_action, ui);
    }
    bluetooth_refresh(ui);
}
#endif

static void page_confirm_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    lv_obj_t* button = lv_event_get_current_target(event);
    int uninstalled = 0;
    if (!ui_valid(ui) || button == NULL) return;
    if (lv_obj_get_user_data(button) == NULL) {
        page_dismiss_dialog(ui);
        return;
    }
    if (ui->pending_kind == 0 && ui->app_action != NULL) {
        int success = ui->app_action(
            ui->app_manager_context, ui->pending_identity,
            (pxsys_reference_app_action_t)ui->pending_action);
        uninstalled = success &&
                      ui->pending_action == PXSYS_REFERENCE_APP_ACTION_UNINSTALL;
        if (!success)
            settings_message(ui, translated(ui, "settings.apps.failed", "App operation failed"), PXSYS_TOAST_ERROR);
        ui->managed_apps_loaded = 0;
    } else if (ui->pending_kind == 1 && ui->file_action != NULL) {
        if (!ui->file_action(
                ui->file_manager_context, ui->pending_path, NULL,
                (pxsys_reference_file_action_t)ui->pending_action))
            settings_message(ui, translated(ui, "files.failed", "File operation failed"),
                         PXSYS_TOAST_ERROR);
        ui->file_entries_loaded = 0;
    } else if (ui->pending_kind == 2 && ui->wifi_forget != NULL) {
        ui->wifi_forget_failed = !ui->wifi_forget(
            ui->wifi_context, ui->pending_wifi_ssid);
    }
    if (ui->active_page == REFERENCE_PAGE_APP_DETAIL) ui->active_page = app_detail_parent(ui);
    page_close_dialogs(ui);
    rebuild(ui);
    if (uninstalled && ui->active_page == REFERENCE_PAGE_HOME)
        launcher_save_order(ui);
}

static void show_page_confirm(pxsys_reference_lvgl_t* ui,
                              const char* message) {
    pxsys_reference_layout_t layout;
    lv_obj_t* panel;
    lv_obj_t* label;
    lv_obj_t* row;
    lv_obj_t* confirm;
    lv_obj_t* cancel;
    if (!ui_valid(ui) || ui->confirm_dialog != NULL ||
        pxsys_reference_layout_compute(&ui->display, &layout) !=
            PXSYS_STATUS_OK)
        return;
    expand_content_into_hidden_gesture_area(ui, &layout);
    if (ui->app_dialog != NULL) lv_obj_set_hidden(ui->app_dialog, true);
    ui->confirm_dialog = make_page_dialog(ui, &layout, &panel);
    lv_obj_add_event_cb(ui->confirm_dialog, page_dialog_scrim_clicked,
                        LV_EVENT_CLICKED, ui);
    label = make_label(panel, message,
                       typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
                       color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
    lv_obj_set_width(label, LV_PCT(100));
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    row = lv_obj_create(panel);
    style_plain(row);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, ui_px(ui, 42));
    lv_obj_set_layout(row, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, ui->theme.base_spacing_px * 2u, 0);
    cancel = make_page_button(
        ui, row, translated(ui, "settings.cancel", "Cancel"),
        PXA_LVGL_ACTION_SECONDARY, page_confirm_clicked, ui);
    lv_obj_set_width(cancel, 0);
    lv_obj_set_flex_grow(cancel, 1);
    lv_obj_set_user_data(cancel, (void*)0);
    confirm = make_page_button(
        ui, row, translated(ui, "settings.confirm", "Confirm"),
        ui->pending_kind == 1 && ui->pending_action == PXSYS_REFERENCE_FILE_ACTION_INSTALL
            ? PXA_LVGL_ACTION_PRIMARY : PXA_LVGL_ACTION_DANGER,
        page_confirm_clicked, ui);
    lv_obj_set_width(confirm, 0);
    lv_obj_set_flex_grow(confirm, 1);
    lv_obj_set_user_data(confirm, (void*)(uintptr_t)1);
}

/* ----------------------------------------------------------- App manager */

static void app_row_clicked(lv_event_t* event);

static void app_action_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    lv_obj_t* button = lv_event_get_current_target(event);
    uintptr_t action = button == NULL
                           ? 0
                           : (uintptr_t)lv_obj_get_user_data(button);
    if (!ui_valid(ui) || ui->app_action == NULL) return;
    if (action == PXSYS_REFERENCE_APP_ACTION_MOVE || action == PXSYS_REFERENCE_APP_ACTION_MOVE_RESOURCES) {
        if (!ui->app_action(ui->app_manager_context,ui->pending_identity,(pxsys_reference_app_action_t)action))
            settings_message(ui,translated(ui,"settings.apps.failed","App operation failed"),PXSYS_TOAST_ERROR);
        /* Native storage planning owns its own asynchronous dialog. Do not
         * synchronously reload signed metadata while that owner is preparing. */
        (void)content_back(ui);
        return;
    }
    if (action == PXSYS_REFERENCE_APP_ACTION_CLEAR_DATA) {
        ui->pending_kind = 0;
        ui->pending_action = PXSYS_REFERENCE_APP_ACTION_CLEAR_DATA;
        show_page_confirm(
            ui, translated(ui, "settings.apps.confirm.clear",
                           "Clear all app data?"));
        return;
    }
    if (action == PXSYS_REFERENCE_APP_ACTION_UNINSTALL) {
        ui->pending_kind = 0;
        ui->pending_action = PXSYS_REFERENCE_APP_ACTION_UNINSTALL;
        show_page_confirm(
            ui, translated(ui, "settings.apps.confirm.uninstall",
                           "Uninstall this app?"));
        return;
    }
    if (!ui->app_action(ui->app_manager_context, ui->pending_identity,
                         (pxsys_reference_app_action_t)action))
        settings_message(ui, translated(ui, "settings.apps.failed", "App operation failed"), PXSYS_TOAST_ERROR);
    ui->managed_apps_loaded = 0;
    if (ui->active_page == REFERENCE_PAGE_APP_DETAIL) ui->active_page = app_detail_parent(ui);
    rebuild_page(ui);
}

#if PXA_ENABLE_PERMISSIONS
static void app_permission_changed(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    lv_obj_t* toggle = lv_event_get_current_target(event);
    const size_t index = (uintptr_t)lv_obj_get_user_data(toggle);
    const bool granted = lv_obj_has_state(toggle, LV_STATE_CHECKED);
    if (!ui->app_permission_set || !ui->app_permission_set(ui->app_permission_context,
            ui->pending_identity, index, granted)) {
        if (granted) lv_obj_remove_state(toggle, LV_STATE_CHECKED);
        else lv_obj_add_state(toggle, LV_STATE_CHECKED);
    }
}

static void app_permissions_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    lv_obj_t* header = lv_event_get_current_target(event);
    lv_obj_t* panel = lv_obj_get_parent(header);
    lv_obj_t* arrow = lv_obj_get_child(header, -1);
    if (lv_obj_get_child_count(panel) > 1) {
        while (lv_obj_get_child_count(panel) > 1) lv_obj_delete(lv_obj_get_child(panel, -1));
        lv_label_set_text_static(arrow, LV_SYMBOL_DOWN);
        return;
    }
    pxsys_reference_layout_t layout;
    if (pxsys_reference_layout_compute(&ui->display, &layout) != PXSYS_STATUS_OK) return;
    const size_t capacity = PXSYS_REFERENCE_APP_PERMISSION_MAX;
    pxsys_reference_app_permission_t* permissions = ui->allocator.allocate(
        ui->allocator.context, capacity * sizeof(*permissions));
    if (!permissions) {
        settings_message(ui, translated(ui, "settings.apps.unavailable", "Unavailable"), PXSYS_TOAST_WARNING);
        return;
    }
    size_t count = ui->app_permission_list(ui->app_permission_context,
                                           ui->pending_identity, permissions, capacity);
    count = LV_MIN(count, capacity);
    lv_label_set_text_static(arrow, LV_SYMBOL_UP);
    if (count == 0) {
        lv_obj_t* label = make_label(panel, translated(ui, "settings.apps.permissions.empty",
            "No declared permissions"), typography_font(ui, PXSYS_TYPOGRAPHY_CAPTION),
            color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
        lv_obj_set_style_pad_all(label, ui_px(ui, 8), 0);
    }
    for (size_t index = 0; index < count; ++index) {
        pxsys_reference_app_permission_t* permission =
            &permissions[index];
        char subtitle[PXSYS_REFERENCE_APP_PERMISSION_TEXT_MAX * 2u + 8u];
        lv_obj_t* row;
        lv_obj_t* toggle;
        snprintf(subtitle, sizeof(subtitle), "%s  %s", permission->scope,
                 translated(ui,
                            permission->required
                                ? "settings.apps.permissions.required"
                                : "settings.apps.permissions.optional",
                            permission->required ? "Required" : "Optional"));
        row = make_settings_row(ui, &layout, panel, LV_SYMBOL_EYE_OPEN,
                                PXSYS_COLOR_ACCENT, permission->name, subtitle,
                                NULL, NULL);
        toggle = lv_switch_create(row);
        lv_obj_set_size(toggle, ui_px(ui, 42), ui_px(ui, 24));
        lv_obj_set_style_bg_color(toggle, color_token(ui, PXSYS_COLOR_BORDER),
                                  LV_PART_MAIN);
        lv_obj_set_style_bg_color(toggle, color_token(ui, PXSYS_COLOR_ACCENT),
                                  LV_PART_INDICATOR | LV_STATE_CHECKED);
        lv_obj_set_style_bg_color(toggle,
                                  color_token(ui, PXSYS_COLOR_ON_ACCENT),
                                  LV_PART_KNOB);
        if (permission->granted) lv_obj_add_state(toggle, LV_STATE_CHECKED);
        lv_obj_set_user_data(toggle, (void*)(uintptr_t)index);
        lv_obj_add_event_cb(toggle, app_permission_changed, LV_EVENT_VALUE_CHANGED, ui);
    }
    ui->allocator.release(ui->allocator.context, permissions);
}

static void add_app_permissions(pxsys_reference_lvgl_t* ui, const pxsys_reference_layout_t* layout) {
    if (!ui->app_permission_list) return;
    lv_obj_t* section = make_settings_section(ui, ui->content, NULL);
    lv_obj_t* header = make_settings_row(ui, layout, section, LV_SYMBOL_EYE_OPEN, PXSYS_COLOR_ACCENT,
        translated(ui, "settings.apps.permissions", "Permissions"), NULL, app_permissions_clicked, ui);
    make_label(header, LV_SYMBOL_DOWN, LV_FONT_DEFAULT, color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
}

#endif

static const char *managed_app_state(pxsys_reference_lvgl_t *ui,
                                      const pxsys_reference_managed_app_t *app) {
    if (app->archived) return translated(ui,"settings.apps.archived","Archived");
    return app->enabled?"":translated(ui,"settings.apps.disabled","Disabled");
}
static void format_file_size(uint64_t size, char* buffer, size_t capacity) {
    if (size < 1024) {
        snprintf(buffer, capacity, "%u B", (unsigned)size);
        return;
    }
    const unsigned shift = size >= (1u << 20) ? 20 : 10;
    const unsigned unit = 1u << shift;
    const unsigned fraction = (unsigned)(size & (unit - 1u));
    const unsigned tenth = (fraction * 10u + unit / 2u) >> shift;
    snprintf(buffer, capacity, "%llu.%u %s",
             (unsigned long long)((size >> shift) + (tenth == 10u)),
             tenth % 10u, shift == 20 ? "MB" : "KB");
}

static void stop_app_data_size(pxsys_reference_lvgl_t* ui) {
    if (ui->app_data_timer == NULL) return;
    lv_timer_delete(ui->app_data_timer);
    ui->app_data_timer = NULL;
    if (ui->app_data_started) ui->app_data_size(ui->app_manager_context, NULL, NULL, NULL);
    ui->app_data_started = false;
}

static void app_data_label_deleted(lv_event_t* event) {
    stop_app_data_size(lv_event_get_user_data(event));
}

static void poll_app_data_size(lv_timer_t* timer) {
    lv_obj_t* label = lv_timer_get_user_data(timer);
    pxsys_reference_lvgl_t* ui = lv_obj_get_user_data(label);
    const char* identity = ui->app_data_started ? NULL : ui->pending_identity;
    ui->app_data_started = true;
    uint64_t bytes = 0;
    bool done = false;
    const bool ok = ui->app_data_size(ui->app_manager_context, identity, &bytes, &done);
    if (ok && !done) return;
    char value[32];
    format_file_size(bytes, value, sizeof(value));
    lv_label_set_text_fmt(label, "%s  %s", translated(ui, "settings.apps.data_size", "Private storage"),
        ok ? value : translated(ui, "settings.apps.unavailable", "Unavailable"));
    stop_app_data_size(ui);
}

static void add_app_storage(pxsys_reference_lvgl_t* ui, const pxsys_reference_managed_app_t* app) {
    lv_obj_t* section = make_settings_section(ui, ui->content, translated(ui, "settings.apps.storage", "Storage"));
    lv_obj_set_style_pad_all(section, ui_px(ui, 12), 0);
    lv_obj_set_style_pad_row(section, ui_px(ui, 6), 0);
    const lv_font_t* font = typography_font(ui, PXSYS_TYPOGRAPHY_BODY);
    const lv_color_t ink = color_token(ui, PXSYS_COLOR_TEXT_PRIMARY);
    char size[32];
    format_file_size(app->package_bytes, size, sizeof(size));
    const char* unavailable = translated(ui, "settings.apps.unavailable", "Unavailable");
    lv_obj_t* package = make_label(section, "", font, ink);
    lv_obj_set_width(package, LV_PCT(100));
    lv_label_set_text_fmt(package, "%s  %s", translated(ui, "settings.apps.package_size", "App files"),
        app->package_bytes || app->archived ? size : app->built_in
            ? translated(ui, "settings.apps.integrated", "Included in firmware") : unavailable);
    if (app->built_in && !app->installed && !app->has_private_data) return;
    lv_obj_t* data = make_label(section, "", font, ink);
    lv_obj_set_width(data, LV_PCT(100));
    if (ui->app_data_size != NULL) {
        lv_obj_set_user_data(data, ui);
        lv_obj_add_event_cb(data, app_data_label_deleted, LV_EVENT_DELETE, ui);
        ui->app_data_timer = lv_timer_create(poll_app_data_size, 32, data);
    }
    lv_label_set_text_fmt(data, "%s  %s", translated(ui, "settings.apps.data_size", "Private storage"),
        ui->app_data_timer ? translated(ui, "files.calculating", "Calculating…") : unavailable);
}

static void build_app_detail(pxsys_reference_lvgl_t* ui, const pxsys_reference_layout_t* layout) {
    page_content_init(ui, layout);
    if (ui->detail_index >= ui->managed_app_count) return;
    const pxsys_reference_managed_app_t* app = &ui->managed_apps[ui->detail_index];
    lv_obj_t* panel = ui->content;
    lv_obj_t* info;
    lv_obj_t* label;
    lv_obj_t* button;
    char buffer[160];
    info = make_settings_section(ui, panel, NULL);
    lv_obj_set_style_pad_all(info, ui_px(ui, 12), 0);
    lv_obj_set_style_pad_row(info, ui_px(ui, 4), 0);
    label = make_label(info, app->name,
                       typography_font(ui, PXSYS_TYPOGRAPHY_TITLE),
                       color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
    lv_obj_set_width(label, LV_PCT(100));

    const char* state = managed_app_state(ui, app);
    const char* origin = translated(ui,
        app->built_in ? "settings.apps.system" : "settings.apps.user",
        app->built_in ? "System app" : "User app");
    if (app->version[0] != '\0')
        snprintf(buffer, sizeof(buffer), "%s %s · %s%s%s",
                 translated(ui, "settings.apps.version", "Version"), app->version,
                 origin, *state ? " · " : "", state);
    else
        snprintf(buffer, sizeof(buffer), "%s%s%s", origin, *state ? " · " : "", state);
    label = make_label(info, buffer, typography_font(ui, PXSYS_TYPOGRAPHY_CAPTION),
                       color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
    lv_obj_set_width(label, LV_PCT(100));
    pxsys_app_identity_t parsed;
    const bool signed_identity = pxsys_app_identity_parse(
        pxsys_string_from_cstr(app->identity), &parsed);
    snprintf(buffer, sizeof(buffer), "%s: %s",
             translated(ui, "settings.apps.app_id", "App ID"),
             signed_identity ? parsed.app_id.data : app->identity);
    label = make_label(info, buffer,
                       typography_font(ui, PXSYS_TYPOGRAPHY_CAPTION),
                       color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
    lv_obj_set_width(label, LV_PCT(100));
    if (signed_identity) {
        snprintf(buffer, sizeof(buffer), "%s: %.8s…%.8s",
                 translated(ui, "settings.apps.signer", "Signing key"),
                 app->identity, app->identity + 56);
        label = make_label(info, buffer,
                           typography_font(ui, PXSYS_TYPOGRAPHY_CAPTION),
                           color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
        lv_obj_set_width(label, LV_PCT(100));
    }
    add_app_storage(ui, app);
#if PXA_ENABLE_PERMISSIONS
    add_app_permissions(ui, layout);
#endif
    const struct {
        bool available;
        const char* key;
        const char* label;
        pxsys_reference_app_action_t action;
    } options[] = {
        {app->movable && !app->active,
         app->archived ? "settings.apps.move_archive" :
         app->legacy_storage ? "settings.apps.upgrade_storage" : "settings.apps.move",
         app->archived ? "Move saved data" :
         app->legacy_storage ? "Upgrade storage layout" : "Move app and data",
         PXSYS_REFERENCE_APP_ACTION_MOVE},
        {app->resources_movable && !app->active,
         "settings.apps.move_resources", "Move game resources",
         PXSYS_REFERENCE_APP_ACTION_MOVE_RESOURCES},
        {!app->archived, app->enabled ? "settings.apps.disable" : "settings.apps.enable",
         app->enabled ? "Disable" : "Enable",
         app->enabled ? PXSYS_REFERENCE_APP_ACTION_DISABLE : PXSYS_REFERENCE_APP_ACTION_ENABLE},
        {app->has_private_data, "settings.apps.clear", "Clear data",
         PXSYS_REFERENCE_APP_ACTION_CLEAR_DATA},
        {(app->installed || app->archived) && !app->built_in,
         "settings.apps.uninstall", "Uninstall", PXSYS_REFERENCE_APP_ACTION_UNINSTALL},
    };
    lv_obj_t* actions = make_dialog_actions(ui, panel, layout);
    for (size_t i = 0; i < sizeof(options) / sizeof(options[0]); ++i) {
        if (!options[i].available) continue;
        button = make_page_button(ui, actions,
            translated(ui, options[i].key, options[i].label), PXA_LVGL_ACTION_SECONDARY,
            app_action_clicked, ui);
        if (actions != panel) lv_obj_set_width(button, LV_PCT(48));
        lv_obj_set_user_data(button, (void*)(uintptr_t)options[i].action);
    }

}

static void app_row_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    lv_obj_t* row = lv_event_get_current_target(event);
    size_t index =
        row == NULL ? 0 : (size_t)(uintptr_t)lv_obj_get_user_data(row);
    if (!ui_valid(ui) || ui->app_dialog != NULL || index >= ui->managed_app_count) return;
    pxsys_reference_managed_app_t* app = &ui->managed_apps[index];
    if (ui->app_detail != NULL)
        ui->app_detail(ui->app_manager_context, app);
    ui->detail_index = index;
    snprintf(ui->pending_identity, sizeof(ui->pending_identity), "%s", app->identity);
    ui->active_page = REFERENCE_PAGE_APP_DETAIL;
    rebuild_page(ui);
}

static lv_area_t settings_list_icon_area(const pxsys_reference_lvgl_t* ui,
                                        const lv_area_t* row) {
    const int32_t left = row->x1 + ui->list_row_pad;
    const int32_t size = ui->list_metrics.icon_size;
    const int32_t top = row->y1 + (ui->list_metrics.height - size) / 2;
    return (lv_area_t){left, top, left + size - 1, top + size - 1};
}

static void managed_app_subtitle(pxsys_reference_lvgl_t* ui,
                                 const pxsys_reference_managed_app_t* app,
                                 char* text, size_t capacity) {
    const char* state = managed_app_state(ui, app);
    const char* origin = app->built_in
        ? translated(ui, "settings.apps.system", "System app")
        : translated(ui, "settings.apps.user", "User app");
    char size[32] = "";
    if (app->package_bytes) format_file_size(app->package_bytes, size, sizeof(size));
    snprintf(text, capacity, "%s%s%s%s%s%s%s", size, *size ? " · " : "", app->version,
         app->version[0] ? " · " : "", origin, *state ? " · " : "", state);
}

/* Rows own their input target. Their contents are painted only for damaged
 * pixels, so scrolling a directory never allocates or reparents widgets. */
static void settings_list_row_event(const lv_obj_class_t* cls, lv_event_t* event) {
    if (lv_obj_event_base(cls, event) != LV_RESULT_OK) return;
    const lv_event_code_t code = lv_event_get_code(event);
    if (code != LV_EVENT_DRAW_MAIN && code != LV_EVENT_FOCUSED) return;
    lv_obj_t* row = lv_event_get_current_target(event);
    pxsys_reference_lvgl_t* ui = lv_obj_get_user_data(lv_obj_get_parent(row));
    const size_t index = (size_t)(uintptr_t)lv_obj_get_user_data(row);
    if (code == LV_EVENT_FOCUSED) {
        /* A controller attached after this touch-only page opened needs the
         * full ordered set of targets on its next navigation step. */
        if (ui->list_windowed && navigation_keypad_group(ui)) {
            (void)lv_async_call_cancel(rebuild_async, ui);
            (void)lv_async_call(rebuild_async, ui);
        }
        return;
    }
    const bool files = lv_obj_get_parent(row) == ui->file_rows;
    const pxsys_reference_file_entry_t* entry = files ? &ui->file_entries[index] : NULL;
    const pxsys_reference_managed_app_t* app = files ? NULL : &ui->managed_apps[index];
    const settings_row_metrics_t* metrics = &ui->list_metrics;
    lv_area_t area;
    lv_obj_get_coords(row, &area);
    lv_layer_t* layer = lv_event_get_layer(event);
    const lv_area_t clip = layer->_clip_area;
    const int32_t pad = ui->list_row_pad;
    const int32_t center = area.y1 + metrics->height / 2;
    const int32_t arrow_width = ui_px(ui, 16);
    const bool arrow = !files || entry->is_directory;
    const int32_t left = area.x1 + pad * 2 + metrics->icon_size;
    const int32_t right = area.x2 - pad - (arrow ? pad + arrow_width : 0);
    /* Index follows the item as touch rows are recycled. Only adjacent items
     * share a rule, so the first and last card edges always stay clear. */
    const lv_area_t divider = {left, area.y1, area.x2 - pad, area.y1};
    if (index > 0 && lv_area_is_on(&divider, &clip)) {
        lv_draw_fill_dsc_t fill;
        lv_draw_fill_dsc_init(&fill);
        fill.color = settings_divider_color(ui);
        lv_draw_fill(layer, &fill, &divider);
    }
    const lv_color_t secondary = color_token(ui, PXSYS_COLOR_TEXT_SECONDARY);
    lv_draw_label_dsc_t label;
    lv_draw_label_dsc_init(&label);
    label.flag = LV_TEXT_FLAG_FIT;
    const lv_area_t icon = settings_list_icon_area(ui, &area);
    if (lv_area_is_on(&icon, &clip)) {
        if (files) {
            pxa_lvgl_draw_file_icon(layer, &icon, entry->is_directory,
                          color_token(ui, entry->is_directory ? PXSYS_COLOR_WARNING : PXSYS_COLOR_ACCENT));
        } else if (lv_obj_get_child_count(row) == 0) {
            pxa_lvgl_draw_default_app_icon(layer, &icon, color_token(ui, PXSYS_COLOR_PRIMARY_CONTAINER),
                                           color_token(ui, PXSYS_COLOR_PRIMARY));
        }
    }
    if (arrow) {
        const int32_t top = center - arrow_width / 2;
        const lv_area_t box = {area.x2 - pad - arrow_width + 1, top,
                               area.x2 - pad, top + arrow_width - 1};
        if (lv_area_is_on(&box, &clip))
            pxa_lvgl_draw_symbol(layer, &box, (arrow_width*3+2)/4, PXA_LVGL_SYMBOL_RIGHT, secondary);
    }
    const bool folder = files && entry->is_directory && !entry->is_mount;
    const bool inline_size = files && !entry->is_directory && right - left >= ui_px(ui, 210);
    const int32_t top = center - (folder || inline_size ? metrics->title_height : metrics->text_height) / 2;
    const int32_t size_left = inline_size ? right - ui_px(ui, 76) : left;
    const lv_area_t title = {left, top, inline_size ? size_left - pad : right, top + metrics->title_height - 1};
    label.align = LV_TEXT_ALIGN_LEFT;
    if (lv_area_intersect(&layer->_clip_area, &clip, &title)) {
        label.font = metrics->title_font;
        label.text = files ? entry->name : app->name;
        label.color = color_token(ui, PXSYS_COLOR_TEXT_PRIMARY);
        lv_draw_label(layer, &label, &title);
    }
    const int32_t subtitle_y = inline_size ? center - metrics->subtitle_height / 2 : top + metrics->subtitle_top;
    const lv_area_t subtitle = {size_left, subtitle_y, right, subtitle_y + metrics->subtitle_height - 1};
    if (!folder && lv_area_intersect(&layer->_clip_area, &clip, &subtitle)) {
        char text[128];
        label.font = metrics->subtitle_font;
        label.color = secondary;
        label.text = text;
        if (!files) managed_app_subtitle(ui, app, text, sizeof(text));
        else if (entry->is_mount) label.text = translated(ui, "settings.files.volume", "Storage volume");
        else format_file_size(entry->size, text, sizeof(text));
        label.align = inline_size ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_LEFT;
        label.text_local = 1;
        lv_draw_label(layer, &label, &subtitle);
    }
    layer->_clip_area = clip;
}

static const lv_obj_class_t settings_list_row_class = {
    .base_class = &lv_obj_class,
    .event_cb = settings_list_row_event,
    .instance_size = sizeof(settings_list_row_t),
    .name = "settings_list_row",
};

static void release_managed_icon(managed_app_icon_t* slot, bool delete_image) {
    if (delete_image && slot->image != NULL) lv_obj_delete(slot->image);
    if (slot->icon.release != NULL) slot->icon.release(slot->icon.release_context);
    else if (slot->icon.source != NULL) lv_image_cache_drop(slot->icon.source);
    *slot = (managed_app_icon_t){0};
}

static void release_settings_list_view(pxsys_reference_lvgl_t* ui) {
    if (ui->managed_icon_timer != NULL) {
        lv_timer_delete(ui->managed_icon_timer);
        ui->managed_icon_timer = NULL;
    }
    for (size_t i = 0; i < ui->managed_icon_capacity; ++i)
        release_managed_icon(&ui->managed_icons[i], false);
    if (ui->managed_icons != NULL)
        ui->allocator.release(ui->allocator.context, ui->managed_icons);
    ui->managed_icons = NULL;
    ui->managed_icon_capacity = 0;
    if (ui->managed_app_rows != NULL || ui->file_rows != NULL) {
        lv_style_reset(&ui->list_focus_style);
        lv_style_reset(&ui->list_row_style);
        lv_style_reset(&ui->list_pressed_style);
        ui->managed_app_rows = NULL;
        ui->file_rows = NULL;
    }
}

static lv_obj_t* list_row_at(lv_obj_t* section, size_t index) {
    const uint32_t slots = lv_obj_get_child_count(section);
    if (!slots) return NULL;
    lv_obj_t* row = lv_obj_get_child(section, (int32_t)(index % slots));
    return (size_t)(uintptr_t)lv_obj_get_user_data(row) == index ? row : NULL;
}

static void update_list_window(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    const bool files = ui->file_rows != NULL;
    lv_obj_t* section = files ? ui->file_rows : ui->managed_app_rows;
    if (!section) return;
    const size_t count = files ? ui->file_entry_count : ui->managed_app_count;
    const size_t slots = lv_obj_get_child_count(section);
    if (!slots || slots >= count) return;
    lv_area_t bounds;
    lv_obj_get_content_coords(section, &bounds);
    lv_area_t viewport;
    lv_obj_get_coords(ui->content, &viewport);
    const size_t first_visible = (size_t)LV_MAX(0, viewport.y1 - bounds.y1) / ui->list_metrics.height;
    const size_t first = LV_MIN(first_visible ? first_visible - 1u : 0, count - slots);
    for (size_t index = first; index < first + slots; ++index) {
        lv_obj_t* row = lv_obj_get_child(section, (int32_t)(index % slots));
        if ((size_t)(uintptr_t)lv_obj_get_user_data(row) == index) continue;
        if (lv_obj_has_state(row, LV_STATE_PRESSED)) lv_indev_reset(NULL, row);
        if (!files && ui->managed_icons)
            release_managed_icon(&ui->managed_icons[index % slots], true);
        lv_obj_set_user_data(row, (void*)(uintptr_t)index);
        ((settings_list_row_t*)row)->focus_key = navigation_text_key(
            files ? ui->file_entries[index].path : ui->managed_apps[index].identity);
        lv_obj_set_y(row, (int32_t)index * ui->list_metrics.height);
    }
}

static bool load_managed_app_icon(pxsys_reference_lvgl_t* ui, size_t index) {
    managed_app_icon_t* slot = &ui->managed_icons[index % ui->managed_icon_capacity];
    if (slot->row_index == index + 1u) return false;
    lv_obj_t* row = list_row_at(ui->managed_app_rows, index);
    if (!row) return false;
    slot->row_index = index + 1u;
    pxsys_app_registry_t* registry = pxsys_standard_system_apps(ui->system);
    const pxsys_string_t identity = pxsys_string_from_cstr(ui->managed_apps[index].identity);
    const pxsys_app_descriptor_t* app = NULL;
    pxsys_app_identity_t parsed;
    if (pxsys_app_identity_parse(identity, &parsed)) {
        app = pxsys_app_registry_find(registry, &parsed);
    } else {
        size_t cursor = 0;
        while ((app = pxsys_app_registry_next(registry, &cursor)) != NULL) {
            const pxsys_string_t id = app->identity.app_id;
            if (id.size == identity.size && memcmp(id.data, identity.data, id.size) == 0)
                break;
        }
    }
    if (app == NULL) return false;
    if (ui->resolve_app_icon(ui->app_icon_context, app, &slot->icon) &&
        slot->icon.source != NULL) {
        slot->image = lv_image_create(row);
        if (slot->image != NULL) {
            pxsys_lvgl_remove_flags(slot->image, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_set_size(slot->image, ui->list_metrics.icon_size, ui->list_metrics.icon_size);
            lv_image_set_src(slot->image, slot->icon.source);
            lv_image_set_inner_align(slot->image, LV_IMAGE_ALIGN_CONTAIN);
            lv_obj_align(slot->image, LV_ALIGN_LEFT_MID, ui->list_row_pad, 0);
#if LV_USE_SNAPSHOT
            rasterize_icon(slot->image, &slot->icon, NULL);
#endif
        }
    }
    if (slot->image == NULL) {
        release_managed_icon(slot, false);
        slot->row_index = index + 1u;
    }
    return true;
}

static void load_managed_app_icons(lv_timer_t* timer) {
    pxsys_reference_lvgl_t* ui = lv_timer_get_user_data(timer);
    if (lv_obj_is_scrolling(ui->content)) return;
    lv_area_t viewport, first_row;
    lv_obj_update_layout(ui->content);
    lv_obj_get_coords(ui->content, &viewport);
    lv_obj_get_content_coords(ui->managed_app_rows, &first_row);
    const size_t first = LV_MIN(ui->managed_app_count,
        (size_t)LV_MAX(0, viewport.y1 - first_row.y1) / ui->list_metrics.height);
    const size_t end = LV_MIN(ui->managed_app_count,
        (size_t)LV_MAX(0, viewport.y2 - first_row.y1 + ui->list_metrics.height) / ui->list_metrics.height);
    const size_t keep_first = first > 0 ? first - 1u : first;
    const size_t keep_end = LV_MIN(ui->managed_app_count, end + 1u);
    for (size_t i = 0; i < ui->managed_icon_capacity; ++i) {
        managed_app_icon_t* slot = &ui->managed_icons[i];
        if (slot->row_index != 0 && (slot->row_index <= keep_first || slot->row_index > keep_end))
            release_managed_icon(slot, true);
    }
    /* One icon per idle tick. Keep one extra row on either side for reversals. */
    for (size_t index = first; index < end; ++index)
        if (load_managed_app_icon(ui, index)) return;
    if (keep_first < first && load_managed_app_icon(ui, keep_first)) return;
    if (end < keep_end && load_managed_app_icon(ui, end)) return;
    lv_timer_pause(timer);
}

static void managed_app_view_scrolled(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    lv_timer_reset(ui->managed_icon_timer);
    lv_timer_resume(ui->managed_icon_timer);
}

static void managed_app_view_drawn(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    lv_obj_t* content = lv_event_get_current_target(event);
    lv_obj_remove_event_cb_with_user_data(content, managed_app_view_drawn, ui);
    lv_obj_add_event_cb(content, managed_app_view_scrolled, LV_EVENT_SCROLL, ui);
    lv_timer_reset(ui->managed_icon_timer);
    lv_timer_resume(ui->managed_icon_timer);
}

static size_t list_visible_capacity(const pxsys_reference_lvgl_t* ui) {
    return ui->display.height / (uint32_t)ui->list_metrics.height + 4u;
}

static lv_obj_t* make_list_section(pxsys_reference_lvgl_t* ui, const pxsys_reference_layout_t* layout,
                                   size_t count) {
    lv_obj_t* section = make_settings_section(ui, ui->content, NULL);
    lv_obj_set_user_data(section, ui);
    ui->list_metrics = settings_row_metrics(ui, layout, true);
    if (!ui->list_metrics.title_font) ui->list_metrics.title_font = LV_FONT_DEFAULT;
    if (!ui->list_metrics.subtitle_font) ui->list_metrics.subtitle_font = LV_FONT_DEFAULT;
    ui->list_row_pad = ui_px(ui, 10);
    const int32_t inset = ui_px(ui, SETTINGS_CARD_INSET);
    ui->list_windowed = count > list_visible_capacity(ui) && !navigation_keypad_group(ui) &&
        count <= (size_t)(INT32_MAX - 2 * inset) / ui->list_metrics.height;
    if (ui->list_windowed) {
        lv_obj_set_layout(section, LV_LAYOUT_NONE);
        lv_obj_set_height(section, (int32_t)count * ui->list_metrics.height + 2 * inset);
    }
    lv_style_init(&ui->list_row_style);
    lv_style_set_width(&ui->list_row_style, LV_PCT(100));
    lv_style_set_height(&ui->list_row_style, ui->list_metrics.height);
    lv_style_set_pad_all(&ui->list_row_style, 0);
    lv_style_set_border_width(&ui->list_row_style, 0);
    lv_style_set_bg_opa(&ui->list_row_style, LV_OPA_TRANSP);
    lv_style_init(&ui->list_pressed_style);
    lv_style_set_radius(&ui->list_pressed_style, ui_px(ui, 8));
    lv_style_set_bg_color(&ui->list_pressed_style, color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_HIGH));
    lv_style_set_bg_opa(&ui->list_pressed_style, LV_OPA_COVER);

    lv_style_init(&ui->list_focus_style);
    lv_style_set_outline_width(&ui->list_focus_style, ui_px(ui, 2));
    lv_style_set_outline_color(&ui->list_focus_style, color_token(ui, PXSYS_COLOR_ACCENT));
    return section;
}

static lv_obj_t* make_list_row(pxsys_reference_lvgl_t* ui, lv_obj_t* section,
                               size_t index, const char* identity) {
    lv_obj_t* row = lv_obj_class_create_obj(&settings_list_row_class, section);
    lv_obj_class_init_obj(row);
    ((settings_list_row_t*)row)->focus_key = navigation_text_key(identity);
    lv_obj_set_user_data(row, (void*)(uintptr_t)index);
    lv_obj_add_style(row, &ui->list_row_style, LV_PART_MAIN);
    lv_obj_add_style(row, &ui->list_pressed_style, LV_STATE_PRESSED);
    lv_obj_add_style(row, &ui->list_focus_style, LV_STATE_FOCUS_KEY);
    pxsys_lvgl_remove_flags(row, LV_OBJ_FLAG_SCROLLABLE);
    if (ui->list_windowed) lv_obj_set_y(row, (int32_t)index * ui->list_metrics.height);
    return row;
}

static void build_app_manager(pxsys_reference_lvgl_t* ui,
                              const pxsys_reference_layout_t* layout) {
    lv_obj_t* section;
    size_t index;
    const bool input_methods=ui->active_page==REFERENCE_PAGE_INPUT_METHOD_APPS;
    const pxsys_reference_app_filter_t filter=input_methods?
        PXSYS_REFERENCE_APPS_INPUT_METHODS:PXSYS_REFERENCE_APPS_ALL;
    page_content_init(ui, layout);
    if (!ui->managed_apps_loaded) {
        release_managed_apps(ui);
        ui->managed_apps = read_managed_apps(ui, filter, &ui->managed_app_count);
        ui->managed_apps_loaded = 1;
    }
    if (ui->managed_app_count == 0) {
        lv_obj_t* label = make_label(
            ui->content, translated(ui, input_methods?"input-method.apps.empty":"settings.apps.empty",
                                    input_methods?"No installed input method apps":"No installed apps"),
            typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
            color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
        lv_obj_set_width(label, LV_PCT(100));
        return;
    }
    section = make_list_section(ui, layout, ui->managed_app_count);
    ui->managed_app_rows = section;
    const size_t slots = ui->list_windowed ? list_visible_capacity(ui) : ui->managed_app_count;
    for (index = 0; index < slots; ++index) {
        lv_obj_t* row = make_list_row(ui, section, index, ui->managed_apps[index].identity);
        lv_obj_add_event_cb(row, app_row_clicked, LV_EVENT_CLICKED, ui);
    }
    if (ui->list_windowed) lv_obj_add_event_cb(ui->content, update_list_window, LV_EVENT_SCROLL, ui);

    if (ui->resolve_app_icon != NULL) {
        const size_t capacity = LV_MIN(ui->managed_app_count,
            list_visible_capacity(ui));
        ui->managed_icons = ui->allocator.allocate(ui->allocator.context,
                                                  capacity * sizeof(*ui->managed_icons));
        if (ui->managed_icons != NULL) {
            memset(ui->managed_icons, 0, capacity * sizeof(*ui->managed_icons));
            ui->managed_icon_capacity = capacity;
            ui->managed_icon_timer = lv_timer_create(load_managed_app_icons, 16, ui);
            if (ui->managed_icon_timer != NULL) {
                /* Show the list before resolving icons, which may read storage
                 * and decode an image on the UI thread. */
                if (lv_obj_add_event_cb(ui->content, managed_app_view_drawn, LV_EVENT_DRAW_POST, ui))
                    lv_timer_pause(ui->managed_icon_timer);
                else
                    lv_obj_add_event_cb(ui->content, managed_app_view_scrolled, LV_EVENT_SCROLL, ui);
            }
        }
    }
}

/* ---------------------------------------------------------- File manager */

static int file_entry_compare(const void* left, const void* right) {
    const pxsys_reference_file_entry_t* a =
        (const pxsys_reference_file_entry_t*)left;
    const pxsys_reference_file_entry_t* b =
        (const pxsys_reference_file_entry_t*)right;
    if (a->is_mount != b->is_mount) return a->is_mount ? -1 : 1;
    if (a->is_directory != b->is_directory)
        return a->is_directory ? -1 : 1;
    return strcmp(a->name, b->name);
}


static void release_file_entries(pxsys_reference_lvgl_t* ui) {
    if (ui->file_entries != NULL)
        ui->allocator.release(ui->allocator.context, ui->file_entries);
    ui->file_entries = NULL;
    ui->file_entry_count = 0;
    ui->file_entries_loaded = 0;
}

static bool file_manager_reload(pxsys_reference_lvgl_t* ui) {
    ui->file_entry_count = 0;
    if (ui->file_list == NULL) return true;
    if (ui->file_entries == NULL) {
        const size_t bytes = PXSYS_REFERENCE_FILE_ENTRY_MAX * sizeof(*ui->file_entries);
        ui->file_entries = ui->allocator.allocate(ui->allocator.context, bytes);
        if (ui->file_entries == NULL) return false;
        memset(ui->file_entries, 0, bytes);
    }
    const size_t count = ui->file_list(
        ui->file_manager_context, ui->file_path, ui->file_entries,
        PXSYS_REFERENCE_FILE_ENTRY_MAX);
    if (count == PXSYS_REFERENCE_FILE_LIST_ERROR) return false;
    ui->file_entry_count = LV_MIN(count, PXSYS_REFERENCE_FILE_ENTRY_MAX);
    if (ui->file_entry_count > 1) {
        qsort(ui->file_entries, ui->file_entry_count,
              sizeof(ui->file_entries[0]), file_entry_compare);
    }
    return true;
}

static void file_size_poll(lv_timer_t* timer) {
    pxsys_reference_lvgl_t* ui = lv_timer_get_user_data(timer);
    uint64_t size = 0;
    bool done = false;
    char text[96];
    char formatted[32];
    if (!ui_valid(ui) || ui->file_size_label == NULL || ui->file_size == NULL) {
        lv_timer_pause(timer);
        return;
    }
    if (!ui->file_size(ui->file_manager_context, NULL, &size, &done)) {
        lv_label_set_text(ui->file_size_label,
                          translated(ui, "files.size_failed",
                                     "Could not calculate size"));
        lv_timer_pause(timer);
        return;
    }
    if (!done) return;
    format_file_size(size, formatted, sizeof(formatted));
    snprintf(text, sizeof(text), "%s: %s",
             translated(ui, "files.size", "Size"), formatted);
    lv_label_set_text(ui->file_size_label, text);
    lv_timer_pause(timer);
}

typedef struct {
    const char* mime;
    uint32_t mask;
} file_view_type_t;

static const file_view_type_t* get_file_view_type(const char* name) {
    static const struct {
        const char* extension;
        file_view_type_t type;
    } types[] = {
        {"mp4", {"video/mp4", PXSYS_FILE_VIEW_MP4}},
        {"avi", {"video/x-msvideo", PXSYS_FILE_VIEW_AVI}},
        {"mp3", {"audio/mpeg", PXSYS_FILE_VIEW_MP3}},
        {"wav", {"audio/wav", PXSYS_FILE_VIEW_WAV}},
        {"jpg", {"image/jpeg", PXSYS_FILE_VIEW_JPEG}},
        {"jpeg", {"image/jpeg", PXSYS_FILE_VIEW_JPEG}},
        {"png", {"image/png", PXSYS_FILE_VIEW_PNG}},
        {"txt", {"text/plain", PXSYS_FILE_VIEW_TEXT}},
        {"pdf", {"application/pdf", PXSYS_FILE_VIEW_PDF}},
    };
    const char* suffix = strrchr(name, '.');
    if (!suffix || !suffix[1]) return NULL;
    ++suffix;
    for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); ++i) {
        const char* a = suffix;
        const char* b = types[i].extension;
        while (*a && *b) {
            const char value = *a >= 'A' && *a <= 'Z' ? (char)(*a + ('a' - 'A')) : *a;
            if (value != *b) break;
            ++a;
            ++b;
        }
        if (!*a && !*b) return &types[i].type;
    }
    return NULL;
}

static bool file_view_candidate(const pxsys_app_descriptor_t* app, uint32_t type) {
    return app && (app->file_view_types & type) && (app->flags & PXSYS_APP_FLAG_ENABLED) &&
        app->identity.app_id.size < sizeof(((pxsys_reference_file_handler_key_t*)0)->app_id);
}

static const pxsys_app_descriptor_t* file_view_find(pxsys_reference_lvgl_t* ui,
    uint32_t type, const pxsys_reference_file_handler_key_t* key) {
    const size_t bytes = strnlen(key->app_id, sizeof(key->app_id));
    if (bytes == 0 || bytes == sizeof(key->app_id)) return NULL;
    pxsys_app_identity_t identity = {.app_id = pxsys_string(key->app_id, bytes)};
    memcpy(identity.publisher_root, key->publisher_root, sizeof(identity.publisher_root));
    const pxsys_app_descriptor_t* app = pxsys_app_registry_find(
        pxsys_standard_system_apps(ui->system), &identity);
    return file_view_candidate(app, type) ? app : NULL;
}

static pxsys_status_t file_view_launch(pxsys_reference_lvgl_t* ui, const pxsys_app_descriptor_t* app,
    const file_view_type_t* type, const char* path, uint64_t epoch) {
    uint8_t scoped[PXSYS_REFERENCE_FILE_PATH_MAX+9];
    const size_t bytes=strlen(path);
    if (epoch) {
        scoped[0]=0;
        for(unsigned i=0;i<8;++i) scoped[1+i]=(uint8_t)(epoch>>(i*8));
        memcpy(scoped+9,path,bytes);
    }
    const pxsys_intent_t intent = {
        .struct_size = sizeof(intent),
        .target = &app->identity,
        .action = pxsys_string_from_cstr(PXSYS_INTENT_ACTION_VIEW),
        .mime_type = pxsys_string_from_cstr(type->mime),
        .flags = PXSYS_INTENT_FLAG_OPEN_FILE,
        .arguments = {epoch ? scoped : (const uint8_t*)path, bytes+(epoch ? 9u : 0u)},
    };
    pxsys_instance_ref_t instance;
    ++ui->rebuild_suspended;
    const pxsys_status_t status = pxsys_task_manager_start(
        pxsys_standard_system_tasks(ui->system), &intent, &instance);
    rebuild_resume(ui);
    if (status == PXSYS_STATUS_OK || status == PXSYS_STATUS_PENDING) return PXSYS_STATUS_OK;
    settings_message(ui, translated(ui, "files.open_failed", "Could not open this file"),
                 PXSYS_TOAST_WARNING);
    return status;
}

typedef struct {
    pxsys_reference_lvgl_t* ui;
    lv_obj_t* always;
    pxsys_reference_file_handler_key_t key;
} file_open_choice_t;

static void file_open_choice_deleted(lv_event_t* event) {
    lv_free(lv_event_get_user_data(event));
}

static void file_open_choice_clicked(lv_event_t* event) {
    const file_open_choice_t* choice = lv_event_get_user_data(event);
    pxsys_reference_lvgl_t* ui = choice->ui;
    const file_view_type_t* type = get_file_view_type(ui->file_selected.name);
    if (!type) return;
    const pxsys_reference_file_handler_key_t key = choice->key;
    const bool save = choice->always && lv_obj_has_state(choice->always, LV_STATE_CHECKED);
    const uint64_t epoch=ui->chooser_epoch;
    if (epoch) {
        pxsys_instance_ref_t current;
        pxsys_instance_snapshot_t snapshot={.struct_size=sizeof(snapshot)};
        if (ui->locked || pxsys_task_manager_task(pxsys_standard_system_tasks(ui->system),
            0,&current,&snapshot)!=PXSYS_STATUS_OK || !instance_same(current,ui->chooser_source)) {
            page_close_dialogs(ui);
            return;
        }
    }
    const pxsys_app_descriptor_t* app = file_view_find(ui, type->mask, &key);
    page_close_dialogs(ui);
    if (!app) {
        settings_message(ui, translated(ui, "files.unsupported", "No app can open this file"),
                     PXSYS_TOAST_WARNING);
        return;
    }
    if (file_view_launch(ui, app, type, ui->file_selected.path,epoch) == PXSYS_STATUS_OK && save &&
        !ui->file_default_save(ui->file_manager_context, type->mask, &key))
        settings_message(ui, translated(ui, "files.default_failed", "Could not save the default"),
                     PXSYS_TOAST_WARNING);
}

static void file_clear_default_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    const file_view_type_t* type = get_file_view_type(ui->file_selected.name);
    page_close_dialogs(ui);
    if (type && !ui->file_default_save(ui->file_manager_context, type->mask, NULL))
        settings_message(ui, translated(ui, "files.default_failed", "Could not save the default"),
                     PXSYS_TOAST_WARNING);
}

static pxsys_status_t open_file(pxsys_reference_lvgl_t* ui, const pxsys_reference_file_entry_t* entry,
                                bool choose, uint64_t epoch) {
    const file_view_type_t* type = get_file_view_type(entry->name);
    if (!type) goto unsupported;
    pxsys_reference_file_handler_key_t key = {0};
    const bool has_default = ui->file_default_load &&
        ui->file_default_load(ui->file_manager_context, type->mask, &key);
    const pxsys_app_descriptor_t* preferred = has_default ? file_view_find(ui, type->mask, &key) : NULL;
    if (!choose && preferred) {
        return file_view_launch(ui, preferred, type, entry->path, epoch);
    }

    pxsys_app_registry_t* registry = pxsys_standard_system_apps(ui->system);
    size_t cursor = 0;
    const pxsys_app_descriptor_t* app;
    const pxsys_app_descriptor_t* first = NULL;
    while ((app = pxsys_app_registry_next(registry, &cursor)) != NULL) {
        if (!file_view_candidate(app, type->mask)) continue;
        if (first || choose) break;
        first = app;
    }
    if (!app) {
        if (first) {
            return file_view_launch(ui, first, type, entry->path, epoch);
        }
        goto unsupported;
    }
    pxsys_reference_layout_t layout;
    if (pxsys_reference_layout_compute(&ui->display, &layout) != PXSYS_STATUS_OK)
        return PXSYS_STATUS_BAD_STATE;
    if (entry != &ui->file_selected) ui->file_selected = *entry;
    page_close_dialogs(ui);
    lv_obj_t* panel;
    ui->app_dialog = make_page_dialog(ui, &layout, &panel);
    lv_obj_add_event_cb(ui->app_dialog, page_dialog_scrim_clicked, LV_EVENT_CLICKED, ui);
    make_label(panel, translated(ui, "files.open_with", "Open with"),
        typography_font(ui, PXSYS_TYPOGRAPHY_TITLE), color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
    lv_obj_t* always = NULL;
    if (ui->file_default_save) {
        always = lv_checkbox_create(panel);
        lv_checkbox_set_text(always, translated(ui, "files.always", "Always use the selected app"));
        lv_obj_set_width(always, LV_PCT(100));
        lv_obj_set_style_text_font(always, typography_font(ui, PXSYS_TYPOGRAPHY_BODY), 0);
        lv_obj_set_style_text_color(always, color_token(ui, PXSYS_COLOR_TEXT_PRIMARY), 0);
    }
    cursor = 0;
    while ((app = pxsys_app_registry_next(registry, &cursor)) != NULL) {
        if (!file_view_candidate(app, type->mask)) continue;
        file_open_choice_t* choice = lv_malloc(sizeof(*choice));
        if (!choice) {
            page_close_dialogs(ui);
            return PXSYS_STATUS_NO_MEMORY;
        }
        *choice = (file_open_choice_t){.ui = ui, .always = always};
        memcpy(choice->key.publisher_root, app->identity.publisher_root,
               sizeof(choice->key.publisher_root));
        memcpy(choice->key.app_id, app->identity.app_id.data, app->identity.app_id.size);
        const pxsys_string_t name = localized_app_name(ui, app);
        const char* title = borrowed_text(ui, name);
        char caption[2 * REFERENCE_TRANSLATION_SCRATCH_BYTES + 8];
        if (app->version.size) {
            snprintf(caption, sizeof(caption), "%s · %s", title, borrowed_text(ui, app->version));
            title = caption;
        }
        lv_obj_t* row = make_page_button(ui, panel, title,
            app == preferred ? PXA_LVGL_ACTION_PRIMARY : PXA_LVGL_ACTION_SECONDARY,
            file_open_choice_clicked, choice);
        if (!row) {
            lv_free(choice);
            page_close_dialogs(ui);
            return PXSYS_STATUS_NO_MEMORY;
        }
        lv_obj_add_event_cb(row, file_open_choice_deleted, LV_EVENT_DELETE, choice);
    }
    if (has_default && ui->file_default_save) {
        lv_obj_t* clear = make_page_button(ui, panel,
            translated(ui, "files.clear_default", "Clear default"),
            PXA_LVGL_ACTION_SECONDARY, file_clear_default_clicked, ui);
        lv_obj_set_width(clear, LV_PCT(100));
    }
    return PXSYS_STATUS_PENDING; /* The caller can attach the source to this chooser. */

unsupported:
    if (!epoch)
        settings_message(ui, translated(ui, "files.unsupported", "No app can open this file"),
                         PXSYS_TOAST_WARNING);
    return type || !choose ? PXSYS_STATUS_NOT_FOUND : PXSYS_STATUS_UNSUPPORTED;
}

static void file_open_with_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    (void)open_file(ui, &ui->file_selected, true, 0);
}

static void file_property_action(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    lv_obj_t* button = lv_event_get_current_target(event);
    uintptr_t action = (uintptr_t)lv_obj_get_user_data(button);
    if (!ui_valid(ui)) return;
    if (action == PXSYS_REFERENCE_FILE_ACTION_DELETE) {
        snprintf(ui->pending_path, sizeof(ui->pending_path), "%s",
                 ui->file_selected.path);
        ui->pending_kind = 1;
        ui->pending_action = PXSYS_REFERENCE_FILE_ACTION_DELETE;
        page_close_dialogs(ui);
        show_page_confirm(ui, translated(ui, "settings.files.confirm.delete",
                                         "Delete this item?"));
    } else if (action == PXSYS_REFERENCE_FILE_ACTION_RENAME) {
        ui->file_edit_mode = PXSYS_REFERENCE_FILE_ACTION_RENAME;
        snprintf(ui->file_edit_draft, sizeof(ui->file_edit_draft), "%s",
                 ui->file_selected.name);
        page_close_dialogs(ui);
        rebuild(ui);
    } else if (action == PXSYS_REFERENCE_FILE_ACTION_MOVE ||
               action == PXSYS_REFERENCE_FILE_ACTION_COPY) {
        snprintf(ui->file_clipboard, sizeof(ui->file_clipboard), "%s",
                 ui->file_selected.path);
        ui->file_clipboard_action = (uint8_t)action;
        page_close_dialogs(ui);
        rebuild(ui);
    }
}

static void show_file_properties(pxsys_reference_lvgl_t* ui,
                                 const pxsys_reference_file_entry_t* entry) {
    pxsys_reference_layout_t layout;
    lv_obj_t* panel;
    lv_obj_t* label;
    char text[PXSYS_REFERENCE_FILE_PATH_MAX + 40];
    char size[32];
    if (ui->app_dialog != NULL ||
        pxsys_reference_layout_compute(&ui->display, &layout) != PXSYS_STATUS_OK)
        return;
    ui->file_selected = *entry;
    entry = &ui->file_selected;
    if (ui->file_modified && entry->is_directory && !entry->is_mount && !entry->modified_unix_seconds)
        ui->file_selected.modified_unix_seconds = ui->file_modified(ui->file_manager_context, entry->path);
    ui->app_dialog = make_page_dialog(ui, &layout, &panel);
    lv_obj_add_event_cb(ui->app_dialog, page_dialog_scrim_clicked,
                        LV_EVENT_CLICKED, ui);
    label = make_label(panel, entry->name,
                       typography_font(ui, PXSYS_TYPOGRAPHY_TITLE),
                       color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
    lv_obj_set_width(label, LV_PCT(100));
    snprintf(text, sizeof(text), "%s", entry->is_mount
        ? translated(ui, "settings.files.volume", "Storage volume")
        : translated(ui, entry->is_directory ? "files.folder" : "files.file",
                     entry->is_directory ? "Folder" : "File"));
    label = make_label(panel, text,
                       typography_font(ui, PXSYS_TYPOGRAPHY_CAPTION),
                       color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
    lv_obj_set_width(label, LV_PCT(100));
    snprintf(text, sizeof(text), "%s: %s",
             translated(ui, "files.path", "Path"), entry->path);
    label = make_label(panel, text,
                       typography_font(ui, PXSYS_TYPOGRAPHY_CAPTION),
                       color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
    lv_obj_set_width(label, LV_PCT(100));
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    if (!entry->is_mount && entry->is_directory && ui->file_size != NULL) {
        bool done = false;
        uint64_t bytes = 0;
        const bool started = ui->file_size(ui->file_manager_context,
                                           entry->path, &bytes, &done);
        snprintf(text, sizeof(text), "%s: %s",
                 translated(ui, "files.size", "Size"),
                 translated(ui,
                            started ? "files.calculating" : "files.size_failed",
                            started ? "Calculating…" : "Could not calculate size"));
        ui->file_size_label = make_label(
            panel, text, typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
            color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
        if (started) {
            if (ui->file_size_timer == NULL)
                ui->file_size_timer = lv_timer_create(file_size_poll, 30, ui);
            else {
                lv_timer_reset(ui->file_size_timer);
                lv_timer_resume(ui->file_size_timer);
            }
        }
    } else if (!entry->is_mount) {
        format_file_size(entry->size, size, sizeof(size));
        snprintf(text, sizeof(text), "%s: %s",
                 translated(ui, "files.size", "Size"), size);
        label = make_label(panel, text,
                           typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
                           color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
        lv_obj_set_width(label, LV_PCT(100));
    }
    if (entry->modified_unix_seconds != 0) {
        time_t timestamp = (time_t)entry->modified_unix_seconds;
        struct tm* calendar = localtime(&timestamp);
        if (calendar != NULL) {
            char date[32];
            strftime(date, sizeof(date), "%Y-%m-%d %H:%M", calendar);
            snprintf(text, sizeof(text), "%s: %s",
                     translated(ui, "files.modified", "Modified"), date);
            label = make_label(panel, text,
                               typography_font(ui, PXSYS_TYPOGRAPHY_CAPTION),
                               color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
            lv_obj_set_width(label, LV_PCT(100));
        }
    }
    if (!entry->is_directory && get_file_view_type(entry->name)) {
        lv_obj_t* open = make_page_button(ui, panel, translated(ui, "files.open_with", "Open with"),
            PXA_LVGL_ACTION_SECONDARY, file_open_with_clicked, ui);
        lv_obj_set_width(open, LV_PCT(100));
    }
    if (ui->file_action != NULL && !entry->is_mount) {
        static const struct { pxsys_reference_file_action_t action; const char* key;
                              const char* fallback; } actions[] = {
            {PXSYS_REFERENCE_FILE_ACTION_RENAME, "files.rename", "Rename"},
            {PXSYS_REFERENCE_FILE_ACTION_COPY, "files.copy", "Copy"},
            {PXSYS_REFERENCE_FILE_ACTION_MOVE, "files.move", "Move"},
            {PXSYS_REFERENCE_FILE_ACTION_DELETE, "files.delete", "Delete"},
        };
        lv_obj_t* group = make_dialog_actions(ui, panel, &layout);
        for (size_t index = 0; index < sizeof(actions) / sizeof(actions[0]); ++index) {
            lv_obj_t* button = make_page_button(
                ui, group, translated(ui, actions[index].key, actions[index].fallback),
                PXA_LVGL_ACTION_SECONDARY,
                file_property_action, ui);
            if (group != panel) lv_obj_set_width(button, LV_PCT(48));
            lv_obj_set_user_data(button, (void*)(uintptr_t)actions[index].action);
        }
    }
}

static void file_entry_long_pressed(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    lv_obj_t* row = lv_event_get_current_target(event);
    size_t index = row == NULL ? 0 : (size_t)(uintptr_t)lv_obj_get_user_data(row);
    if (!ui_valid(ui) || index >= ui->file_entry_count) return;
    show_file_properties(ui, &ui->file_entries[index]);
}

static void file_entry_key(lv_event_t* event) {
    /* The shared keypad sends LV_KEY_DEL for X. Open the same properties
     * dialog as a long press, where deletion still requires confirmation. */
    if (lv_event_get_key(event) == LV_KEY_DEL) file_entry_long_pressed(event);
}

static void file_entry_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    lv_obj_t* row = lv_event_get_current_target(event);
    size_t index =
        row == NULL ? 0 : (size_t)(uintptr_t)lv_obj_get_user_data(row);
    pxsys_reference_file_entry_t* entry;
    if (!ui_valid(ui) || index >= ui->file_entry_count) return;
    entry = &ui->file_entries[index];
    if (entry->is_directory) {
        snprintf(ui->file_path, sizeof(ui->file_path), "%s", entry->path);
        ui->file_entries_loaded = 0;
        rebuild_page(ui);
        return;
    }
    const char* extension = strrchr(entry->name, '.');
    if (extension != NULL && strcmp(extension, ".pxa") == 0 &&
        (ui->file_install != NULL || ui->file_action != NULL)) {
        if(ui->file_install != NULL) {
            ui->pending_kind = 0;
            if(!ui->file_install(ui->file_manager_context, entry->path))
                settings_message(ui,translated(ui,"files.install.failed","Could not start installation"),PXSYS_TOAST_WARNING);
            return;
        }
        char prompt[PXSYS_REFERENCE_FILE_NAME_MAX + 80];
        snprintf(ui->pending_path, sizeof(ui->pending_path), "%s", entry->path);
        ui->pending_kind = 1;
        ui->pending_action = PXSYS_REFERENCE_FILE_ACTION_INSTALL;
        snprintf(prompt, sizeof(prompt), "%s\n%s",
                 translated(ui, "files.install.confirm", "Install this app?"),
                 entry->name);
        show_page_confirm(ui, prompt);
    } else {
        (void)open_file(ui, entry, false, 0);
    }
}

static void file_edit_cancel(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    if (!ui_valid(ui)) return;
    ui->file_edit_mode = 0;
    ui->file_edit_draft[0] = '\0';
    rebuild(ui);
}

static void file_edit_save(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    const char* name;
    char destination[PXSYS_REFERENCE_FILE_PATH_MAX];
    int written;
    if (!ui_valid(ui) || ui->file_edit_input == NULL || ui->file_action == NULL)
        return;
    name = lv_textarea_get_text(ui->file_edit_input);
    if (name[0] == '\0' || strcmp(name, ".") == 0 ||
        strcmp(name, "..") == 0 || strchr(name, '/') != NULL) {
        lv_label_set_text(ui->file_edit_error,
                          translated(ui, "files.invalid_name",
                                     "Enter a valid name without /"));
        pxsys_lvgl_remove_flags(ui->file_edit_error, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    written = snprintf(destination, sizeof(destination), "%s/%s",
                       ui->file_path, name);
    if (written < 0 || (size_t)written >= sizeof(destination) ||
        !ui->file_action(ui->file_manager_context,
                         ui->file_edit_mode == PXSYS_REFERENCE_FILE_ACTION_MKDIR
                             ? NULL : ui->file_selected.path,
                         destination,
                         (pxsys_reference_file_action_t)ui->file_edit_mode)) {
        lv_label_set_text(ui->file_edit_error,
                          translated(ui, "files.failed", "File operation failed"));
        pxsys_lvgl_remove_flags(ui->file_edit_error, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    ui->file_edit_mode = 0;
    ui->file_edit_draft[0] = '\0';
    ui->file_entries_loaded = 0;
    rebuild(ui);
}

static void file_new_folder_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    if (!ui_valid(ui)) return;
    ui->file_edit_mode = PXSYS_REFERENCE_FILE_ACTION_MKDIR;
    ui->file_edit_draft[0] = '\0';
    rebuild(ui);
}

static void file_paste_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    const char* name;
    char destination[PXSYS_REFERENCE_FILE_PATH_MAX];
    int written;
    if (!ui_valid(ui) || ui->file_action == NULL || ui->file_clipboard[0] == '\0')
        return;
    name = strrchr(ui->file_clipboard, '/');
    if (name == NULL) return;
    written = snprintf(destination, sizeof(destination), "%s/%s",
                       ui->file_path, name + 1);
    if (written < 0 || (size_t)written >= sizeof(destination) ||
        !ui->file_action(ui->file_manager_context, ui->file_clipboard,
                         destination,
                         (pxsys_reference_file_action_t)ui->file_clipboard_action)) {
        settings_message(ui, translated(ui, "files.failed", "File operation failed"),
                     PXSYS_TOAST_ERROR);
        return;
    }
    if (ui->file_clipboard_action == PXSYS_REFERENCE_FILE_ACTION_MOVE)
        ui->file_clipboard[0] = '\0';
    ui->file_entries_loaded = 0;
    rebuild(ui);
}

static void file_manager_up_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    char* slash;
    if (!ui_valid(ui)) return;
    ui->file_edit_mode = 0;
    ui->file_edit_draft[0] = '\0';
    slash = strrchr(ui->file_path, '/');
    if (slash != NULL) *slash = '\0';
    ui->file_entries_loaded = 0;
    rebuild_page(ui);
}

static void build_file_manager(pxsys_reference_lvgl_t* ui,
                               const pxsys_reference_layout_t* layout) {
    lv_obj_t* label;
    page_content_init(ui, layout);
    if (!ui->file_entries_loaded) ui->file_entries_loaded = file_manager_reload(ui);
    lv_obj_t* path = lv_obj_create(ui->content);
    style_plain(path);
    lv_obj_set_size(path, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(path, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(path, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                           LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(path, ui_px(ui, 3), 0);
    lv_obj_set_style_radius(path, ui_px(ui, 12), 0);
    lv_obj_set_style_bg_color(path, color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_LOW), 0);
    lv_obj_set_style_bg_opa(path, LV_OPA_COVER, 0);
    if (ui->file_path[0] != '\0')
        make_settings_header_action(ui, path, LV_SYMBOL_UP, 0xF077,
                                    file_manager_up_clicked);
    label = make_label(path, ui->file_path[0] == '\0' ? "/" : ui->file_path,
                       typography_font(ui, PXSYS_TYPOGRAPHY_CAPTION),
                       color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
    lv_obj_set_flex_grow(label, 1);
    lv_obj_set_style_pad_all(label, ui_px(ui, 9), 0);
    if (ui->file_action != NULL) {
        lv_obj_t* button;
        if (ui->file_clipboard[0] != '\0') {
            button = make_page_button(
                ui, ui->content, translated(ui, "files.paste", "Paste here"),
                PXA_LVGL_ACTION_SECONDARY,
                file_paste_clicked, ui);
            lv_obj_set_width(button, LV_PCT(100));
        }
    }
    if (ui->file_edit_mode != 0) {
        lv_obj_t* button;
        label = make_label(ui->content,
                           translated(ui, "files.name", "Name"),
                           typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
                           color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
        lv_obj_set_width(label, LV_PCT(100));
        ui->file_edit_input = lv_textarea_create(ui->content);
        style_settings_text_field(ui, ui->file_edit_input);
        lv_textarea_set_one_line(ui->file_edit_input, true);
        lv_textarea_set_max_length(ui->file_edit_input,
                                   PXSYS_REFERENCE_FILE_NAME_MAX - 1);
        lv_textarea_set_text(ui->file_edit_input, ui->file_edit_draft);
        lv_obj_add_event_cb(ui->file_edit_input, file_edit_save,
                            LV_EVENT_READY, ui);
        lv_obj_add_state(ui->file_edit_input, LV_STATE_FOCUSED);
        if (ui->app_ime_timer != NULL) lv_timer_ready(ui->app_ime_timer);
        ui->file_edit_error = make_label(ui->content, "",
                                         typography_font(ui, PXSYS_TYPOGRAPHY_CAPTION),
                                         color_token(ui, PXSYS_COLOR_ERROR));
        pxsys_lvgl_add_flags(ui->file_edit_error, LV_OBJ_FLAG_HIDDEN);
        button = make_page_button(
            ui, ui->content, translated(ui, "settings.confirm", "Confirm"),
            PXA_LVGL_ACTION_PRIMARY, file_edit_save, ui);
        lv_obj_set_width(button, LV_PCT(100));
        button = make_page_button(
            ui, ui->content, translated(ui, "settings.cancel", "Cancel"),
            PXA_LVGL_ACTION_SECONDARY,
            file_edit_cancel, ui);
        lv_obj_set_width(button, LV_PCT(100));
        return;
    }
    if (ui->file_entry_count == 0) {
        const char* message = ui->file_entries_loaded
            ? translated(ui, "settings.files.empty", "Empty folder")
            : translated(ui, "files.failed", "File operation failed");
        label = make_label(ui->content, message,
                           typography_font(ui, PXSYS_TYPOGRAPHY_BODY),
                           color_token(ui, PXSYS_COLOR_TEXT_SECONDARY));
        lv_obj_set_width(label, LV_PCT(100));
        return;
    }
    ui->file_rows = make_list_section(ui, layout, ui->file_entry_count);
    const size_t slots = ui->list_windowed ? list_visible_capacity(ui) : ui->file_entry_count;
    for (size_t index = 0; index < slots; ++index) {
        lv_obj_t* row = make_list_row(ui, ui->file_rows, index, ui->file_entries[index].path);
        lv_obj_add_event_cb(row, file_entry_clicked,
                            LV_EVENT_SHORT_CLICKED, ui);
        lv_obj_add_event_cb(row, file_entry_long_pressed,
                            LV_EVENT_LONG_PRESSED, ui);
        lv_obj_add_event_cb(row, file_entry_key, LV_EVENT_KEY, ui);
    }
    if (ui->list_windowed) lv_obj_add_event_cb(ui->content, update_list_window, LV_EVENT_SCROLL, ui);
}

#endif /* PXSYS_REFERENCE_UI_BUILTIN_SETTINGS */

static void build_navigation_chrome(pxsys_reference_lvgl_t* ui,
                                    const pxsys_reference_layout_t* layout) {
    lv_obj_t* back_gesture = NULL;
    lv_obj_t* navigation;
    lv_obj_t* action;
    /* Keep a trusted edge target even when an App requests hidden chrome. */
    if (ui->active_chrome & PXSYS_REFERENCE_UI_NAVIGATION_BAR) {
        int visible = navigation_bar_is_visible(ui);
        int gesture_height = (int)gesture_strip_height(layout);
        navigation = lv_obj_create(ui->root);
        ui->navigation_bar = navigation;
        style_plain(navigation);
        if (ui->navigation_mode == PXSYS_NAVIGATION_GESTURES) {
            lv_obj_set_pos(navigation, 0,
                           (int32_t)ui->display.height - gesture_height);
            lv_obj_set_size(navigation, (lv_coord_t)ui->display.width,
                            gesture_height);
            lv_obj_set_style_bg_opa(navigation, LV_OPA_TRANSP, 0);
            if (visible) style_bar_background(ui, navigation, 1);
#if PXSYS_REFERENCE_UI_GESTURE_HANDLE
            if (visible) {
                action = lv_obj_create(navigation);
                style_plain(action);
                lv_obj_set_size(
                    action,
                    layout->size_class == PXSYS_UI_SIZE_COMPACT ? 56 : 84, 4);
                lv_obj_set_style_radius(action, LV_RADIUS_CIRCLE, 0);
                lv_obj_set_style_bg_color(
                    action, bar_icon_color(ui, 1, PXSYS_COLOR_TEXT_PRIMARY), 0);
                lv_obj_set_style_bg_opa(action, LV_OPA_COVER, 0);
                lv_obj_align(action, LV_ALIGN_BOTTOM_MID, 0, -5);
                ui->navigation_handle = action;
                ui->navigation_handle_width =
                    layout->size_class == PXSYS_UI_SIZE_COMPACT ? 56 : 84;
            }
#endif
            pxsys_lvgl_add_flags(navigation,
                            LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
            lv_obj_add_event_cb(navigation, navigation_gesture_event,
                                LV_EVENT_PRESSED, ui);
            lv_obj_add_event_cb(navigation, navigation_gesture_event,
                                LV_EVENT_PRESSING, ui);
            lv_obj_add_event_cb(navigation, navigation_gesture_event,
                                LV_EVENT_RELEASED, ui);
            lv_obj_add_event_cb(navigation, navigation_gesture_event,
                                LV_EVENT_GESTURE, ui);
        } else if (!visible) {
            lv_obj_set_pos(navigation, 0,
                           (int32_t)ui->display.height - gesture_height);
            lv_obj_set_size(navigation, (lv_coord_t)ui->display.width,
                            gesture_height);
            lv_obj_set_style_bg_opa(navigation, LV_OPA_TRANSP, 0);
            pxsys_lvgl_add_flags(navigation,
                            LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
            lv_obj_add_event_cb(navigation, transient_navigation_reveal_event,
                                LV_EVENT_PRESSED, ui);
            lv_obj_add_event_cb(navigation, transient_navigation_reveal_event,
                                LV_EVENT_RELEASED, ui);
            lv_obj_add_event_cb(navigation, transient_navigation_reveal_event,
                                LV_EVENT_PRESS_LOST, ui);
        } else {
            int32_t action_width;
            int32_t action_height;
            lv_obj_set_pos(navigation, layout->navigation_bar.x,
                           layout->navigation_bar.y);
            lv_obj_set_size(navigation, (lv_coord_t)layout->navigation_bar.width,
                            (lv_coord_t)layout->navigation_bar.height);
            style_bar_background(ui, navigation, 1);
            int32_t inset = 0, y_offset = 0;
            action_width = (int32_t)layout->navigation_bar.width / 3;
            action_height = layout->navigation_bar.height > 8
                                ? (int32_t)layout->navigation_bar.height - 8 : 1;
            if (layout->round_bands) {
                action_height = layout->navigation_bar.height - (int32_t)ui->display.height / 18;
                pxsys_rect_t band = pxsys_reference_circle_band(ui->display.width,
                    layout->navigation_bar.y, action_height, layout->outer_padding / 2);
                action_width = band.width / 3;
                inset = band.x;
                y_offset = (action_height - (int32_t)layout->navigation_bar.height) / 2;
            }
            action = make_navigation_action(ui, navigation,
                                            NAVIGATION_ICON_BACK, back_clicked);
            lv_obj_set_size(action, action_width, action_height);
            lv_obj_align(action, LV_ALIGN_LEFT_MID, inset, y_offset);
            action = make_navigation_action(ui, navigation,
                                            NAVIGATION_ICON_HOME, home_clicked);
            lv_obj_set_size(action, action_width, action_height);
            lv_obj_align(action, LV_ALIGN_CENTER, 0, y_offset);
            action = make_navigation_action(
                ui, navigation, NAVIGATION_ICON_RECENTS, recents_clicked);
            lv_obj_set_size(action, action_width, action_height);
            lv_obj_align(action, LV_ALIGN_RIGHT_MID, -inset, y_offset);
        }
    }
    if (ui->navigation_mode == PXSYS_NAVIGATION_GESTURES &&
        ui->back_gesture_enabled &&
        (PXSYS_REFERENCE_UI_BACK_GESTURE || ui->back_gesture != NULL)) {
        int32_t top = (int32_t)layout->safe_area.y;
        int32_t bottom = (int32_t)ui->display.height -
                         (int32_t)gesture_strip_height(layout);
        /* Cover the physical edge and the safe margin beside the content. */
        uint32_t edge_width = ui->back_gesture_edge_width != 0
                                  ? ui->back_gesture_edge_width
                                  : pxsys_reference_layout_back_gesture_width();
        if ((ui->active_chrome & PXSYS_REFERENCE_UI_STATUS_BAR) &&
            status_bar_is_visible(ui))
            top = layout->round_bands ? (int32_t)layout->status_bar.height : top + (int32_t)layout->status_bar.height;
        if (bottom > top) {
            ui->back_gesture_override = 0;
            ui->navigation_back_tap_armed = 0;
            ui->navigation_back_tap_target = NULL;
            back_gesture = lv_obj_create(ui->root);
            style_plain(back_gesture);
            lv_obj_set_pos(back_gesture, 0, top);
            lv_obj_set_size(back_gesture,
                            pxsys_reference_layout_back_gesture_inset(layout, edge_width), bottom - top);
            lv_obj_set_style_bg_opa(back_gesture, LV_OPA_TRANSP, 0);
            pxsys_lvgl_add_flags(back_gesture,
                            LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
            lv_obj_add_event_cb(back_gesture, navigation_back_gesture_event,
                                LV_EVENT_PRESSED, ui);
            lv_obj_add_event_cb(back_gesture, navigation_back_gesture_event,
                                LV_EVENT_PRESSING, ui);
            lv_obj_add_event_cb(back_gesture, navigation_back_gesture_event,
                                LV_EVENT_RELEASED, ui);
            lv_obj_add_event_cb(back_gesture, navigation_back_gesture_event,
                                LV_EVENT_PRESS_LOST, ui);
        }
    }
    /* Content is constructed after the status bar, so creation order alone
     * would put Home/Settings above system chrome. Reassert the invariant at
     * the end of every rebuild; this also protects against scroll overflow and
     * page transition transforms. */
    if (ui->status_bar != NULL) lv_obj_move_foreground(ui->status_bar);
    if (back_gesture != NULL) lv_obj_move_foreground(back_gesture);
    if (ui->navigation_bar != NULL) lv_obj_move_foreground(ui->navigation_bar);
}

static bool can_reuse_page_chrome(pxsys_reference_lvgl_t* ui) {
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS && PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    if (ui->dismissing_dialog != NULL) return false;
#endif
    return ui->page_host != NULL && ui->content != NULL && ui->content_active &&
           ui->active_page != REFERENCE_PAGE_HOME && !ui->locked &&
           !ui->status_bar_rebuild_pending && ui->notification_shade == NULL &&
           ui->power_menu == NULL && !task_switcher_is_open(ui) &&
           ui->app_dialog == NULL && ui->confirm_dialog == NULL &&
           ui->navigation_back_indicator == NULL && !ui->back_gesture_override &&
           !status_interaction_active(ui);
}

static bool page_has_header_back(pxsys_reference_lvgl_t* ui) {
    if (ui->active_page != REFERENCE_PAGE_FILE_MANAGER) return true;
    pxsys_instance_ref_t previous;
    pxsys_instance_snapshot_t snapshot = {.struct_size = sizeof(snapshot)};
    return pxsys_task_manager_task(pxsys_standard_system_tasks(ui->system),
                                  1, &previous, &snapshot) == PXSYS_STATUS_OK &&
        snapshot.app != NULL &&
        pxsys_app_identity_equal(&snapshot.app->identity,
                                 &ui->identities[REFERENCE_PAGE_SETTINGS]);
}

static void rebuild_view(pxsys_reference_lvgl_t* ui, bool page_change) {
    pxsys_reference_layout_t layout;
    if (!ui_valid(ui) || ui->root == NULL) return;
    if (ui->rebuild_suspended) {
        ui->rebuild_requested = 1;
        return;
    }
    ui->rebuild_requested = 0;
    const uint32_t rebuild_started = lv_tick_get();
    (void)rebuild_started; /* LV_LOG_USER may be compiled out. */
    if (pxsys_reference_layout_compute(&ui->display, &layout) != PXSYS_STATUS_OK)
        return;
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    const reference_page_t previous_title_page =
        ui->title != NULL ? ui->rendered_page : REFERENCE_PAGE_HOME;
#endif
    const bool keep_chrome = page_change && can_reuse_page_chrome(ui);
    navigation_back_tap_clear(ui);
    /* The touch target overlays content. Only a visible gesture handle needs
     * an exclusive strip; otherwise return the reservation to the page. */
    expand_content_into_hidden_gesture_area(ui, &layout);
    if (ui->content_insets_changed != NULL) {
        uint16_t top = 0;
        uint16_t bottom = 0;
        if ((ui->active_chrome & PXSYS_REFERENCE_UI_STATUS_BAR) &&
            status_bar_mode(ui) != PXSYS_WINDOW_BAR_HIDDEN &&
            bar_is_visible(ui, status_bar_mode(ui)))
            top = (uint16_t)layout.status_bar.height;
        if ((ui->active_chrome & PXSYS_REFERENCE_UI_NAVIGATION_BAR) &&
            ui->navigation_mode == PXSYS_NAVIGATION_BUTTONS &&
            navigation_bar_mode(ui) != PXSYS_WINDOW_BAR_HIDDEN &&
            navigation_bar_is_visible(ui))
            bottom = (uint16_t)layout.navigation_bar.height;
        if (top != ui->content_inset_top ||
            bottom != ui->content_inset_bottom) {
            ui->content_inset_top = top;
            ui->content_inset_bottom = bottom;
            ui->content_insets_changed(ui->content_insets_context, top, bottom);
        }
    }
    application_scale_reset(ui);
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    prune_task_previews(ui);
#endif
    if (!keep_chrome) application_backdrop_apply(ui);
    /* content_active/active_page may already describe the incoming task. The
     * old tree still belongs to rendered_view_key until it is deleted. */
    navigation_state_capture(ui);
    /* Deleting focused widgets can focus a remaining sibling. Those transient
     * events must not replace the bookmark captured from the outgoing page. */
    ui->rendered_view_key = 0;
    if (ui->file_edit_input != NULL) {
        if (ui->file_edit_mode != 0)
            snprintf(ui->file_edit_draft, sizeof(ui->file_edit_draft), "%s",
                     lv_textarea_get_text(ui->file_edit_input));
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
        if (ui->app_ime_target == ui->file_edit_input)
            app_input_method_close(ui);
#endif
    }
    ui->file_edit_input = NULL;
    ui->file_edit_error = NULL;
#if PXSYS_REFERENCE_UI_WIFI || PXSYS_REFERENCE_UI_CELLULAR
    memset(ui->settings_network_rows, 0, sizeof(ui->settings_network_rows));
#endif
#if REFERENCE_BT_SETTINGS
    ui->settings_bluetooth_switch = NULL;
    ui->settings_bluetooth_watch = false;
#endif
    ui->settings_volume = NULL;
    ui->settings_brightness = NULL;
    if (ui->wifi_password_input != NULL) {
        if (ui->wifi_input_stage != 0)
            snprintf(ui->wifi_input_draft, sizeof(ui->wifi_input_draft), "%s",
                     lv_textarea_get_text(ui->wifi_password_input));
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
        if (ui->app_ime_target == ui->wifi_password_input)
            app_input_method_close(ui);
#endif
    }
#if REFERENCE_BT_SETTINGS
    if (ui->bt_page && ui->bt_page->editor) {
        if (ui->bt_page->editing)
            snprintf(ui->bt_page->draft, sizeof(ui->bt_page->draft), "%s", lv_textarea_get_text(ui->bt_page->editor));
        if (ui->app_ime_target == ui->bt_page->editor) app_input_method_close(ui);
        ui->bt_page->editor = NULL;
    }
    if (ui->bt_page && (ui->active_page != REFERENCE_PAGE_BLUETOOTH || !ui->content_active))
        bluetooth_page_close(ui);
#endif
    if (ui->wifi_scan_timer != NULL) lv_timer_pause(ui->wifi_scan_timer);
    ui->wifi_password_input = NULL;
    ui->wifi_input_prompt = NULL;
    ui->wifi_input_ssid = NULL;
    ui->wifi_input_error = NULL;
    ui->wifi_network_list = NULL;
    /* The shade shares the chrome root so the real navigation bar can remain
     * above it. lv_obj_clean deletes it; clear cached child pointers first. */
    if (ui->notification_shade != NULL &&
        lv_obj_get_parent(ui->notification_shade) == ui->root) {
        if (ui->notification_shade_open && ui->notification_content != NULL)
            ui->notification_scroll_y =
                lv_obj_get_scroll_y(ui->notification_content);
        ui->notification_shade = NULL;
        ui->notification_motion_pending = 0;
        ui->notification_viewport = NULL;
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
        ui->notification_gesture_surface = NULL;
#endif
        ui->notification_panel = NULL;
        ui->notification_grip = NULL;
        ui->notification_content = NULL;
        ui->notification_time = NULL;
        ui->notification_date = NULL;
        ui->notification_volume = NULL;
        ui->notification_brightness = NULL;
    }
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    if (ui->chooser_epoch) page_close_dialogs(ui);
#endif
    /* Native page dialogs are children of root and are deleted by lv_obj_clean(). */
    ui->app_dialog = NULL;
    ui->confirm_dialog = NULL;
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS && PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    ui->dismissing_dialog = NULL;
#endif
    ui->file_size_label = NULL;
    ui->idle_brightness_value = NULL;
    if (ui->file_size_timer != NULL) lv_timer_pause(ui->file_size_timer);
    if (ui->file_size != NULL)
        (void)ui->file_size(ui->file_manager_context, NULL, NULL, NULL);
    ui->page_opaque_section = NULL;
    launcher_drag_finish(ui, NULL);
    ui->launcher_long_pressed = 0;
#if LV_USE_SNAPSHOT
    /* Retain only the visible rasters. Pooled pixels move to a small stash
     * so an application never pins Home's entire thumbnail allocation. */
    launcher_keep_visible_thumbnails(ui);
#endif
    if (keep_chrome) {
        lv_obj_delete(navigation_page_root(ui));
        ui->navigation_back_ready = 0;
        ui->navigation_back_cancelled = 0;
    } else {
        lv_obj_clean(ui->root);
        ui->page_host = NULL;
    }
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    release_settings_list_view(ui);
    if (!ui->content_active || ui->active_page != REFERENCE_PAGE_FILE_MANAGER)
        release_file_entries(ui);
#endif
    release_settings_row_styles(ui);
    if (!ui->content_active || (ui->active_page != REFERENCE_PAGE_APP_MANAGER &&
                                ui->active_page != REFERENCE_PAGE_INPUT_METHOD_APPS &&
                                ui->active_page != REFERENCE_PAGE_APP_DETAIL))
        release_managed_apps(ui);
    /* Widgets have gone away. Drop any original sources and off-page rasters. */
    release_launcher_icons(ui);
    if (!keep_chrome) {
        ui->status_bar = NULL;
        ui->status_clock = NULL;
        ui->navigation_bar = NULL;
        ui->navigation_handle = NULL;
        ui->navigation_back_indicator = NULL;
        lv_obj_set_pos(ui->root, 0, 0);
        lv_obj_set_size(ui->root, (lv_coord_t)ui->display.width,
                        (lv_coord_t)ui->display.height);
        lv_obj_set_style_bg_color(ui->root,
                                  color_token(ui, PXSYS_COLOR_BACKGROUND), 0);
        lv_obj_set_style_bg_opa(ui->root,
                                ui->content_active ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        if (ui->content_active && ui->active_page != REFERENCE_PAGE_HOME) {
            /* The body is replaced below the existing chrome on local routes. */
            ui->page_host = lv_obj_create(ui->root);
            if (ui->page_host != NULL) {
                style_plain(ui->page_host);
                lv_obj_set_size(ui->page_host, LV_PCT(100), LV_PCT(100));
            }
        }
#if PXSYS_REFERENCE_UI_ENABLE_WALLPAPER
        if (ui->content_active && ui->active_page == REFERENCE_PAGE_HOME &&
            (ui->features & PXSYS_REFERENCE_UI_WALLPAPER))
            build_home_wallpaper(ui);
#endif

        if ((ui->active_chrome & PXSYS_REFERENCE_UI_STATUS_BAR) &&
            (status_bar_mode(ui) != PXSYS_WINDOW_BAR_HIDDEN ||
             (ui->features & PXSYS_REFERENCE_UI_NOTIFICATION_SHADE))) {
            if (status_bar_is_visible(ui)) {
                build_status_bar(ui, &layout);
            } else {
                lv_obj_t* catcher = lv_obj_create(ui->root);
                int32_t height = layout.round_bands ? (int32_t)gesture_strip_height(&layout) : layout.safe_area.y + 10;
                if (height < 14) height = 14;
                style_plain(catcher);
                ui->status_bar = catcher;
                lv_obj_set_pos(catcher, 0, 0);
                lv_obj_set_size(catcher, (lv_coord_t)ui->display.width, height);
                lv_obj_set_style_bg_opa(catcher, LV_OPA_TRANSP, 0);
                pxsys_lvgl_add_flags(catcher,
                                LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
                lv_obj_add_event_cb(catcher, status_bar_event, LV_EVENT_PRESSED, ui);
                lv_obj_add_event_cb(catcher, status_bar_event, LV_EVENT_PRESSING, ui);
                lv_obj_add_event_cb(catcher, status_bar_event, LV_EVENT_RELEASED, ui);
                lv_obj_add_event_cb(catcher, status_bar_event, LV_EVENT_PRESS_LOST, ui);
            }
        }
    } else if (ui->status_clock != NULL) {
        (void)status_clock_refresh(ui);
    }

    ui->page_frame = NULL;
    ui->content = NULL;
    ui->rendered_view_key = 0;
    ui->title = NULL;
    if (ui->content_active) {
        const bool home = ui->active_page == REFERENCE_PAGE_HOME;
        const lv_font_t* title_font = home ? NULL :
            typography_font(ui, PXSYS_TYPOGRAPHY_HEADLINE);
        const int32_t title_height = LV_MAX(
            layout.size_class == PXSYS_UI_SIZE_COMPACT ? 34 : 38,
            title_font != NULL ? (int32_t)title_font->line_height + 6 : 34);
        const int32_t header_height = LV_MAX(title_height, ui_px(ui, 42));
        const bool settings = ui->active_page == REFERENCE_PAGE_SETTINGS;
        const int32_t list_top = (settings ? title_height : header_height) + page_row_gap(ui, &layout);
        const bool fixed_header = (int32_t)layout.content.height >= list_top + ui_px(ui, 88) &&
            (settings || ui->active_page == REFERENCE_PAGE_BLUETOOTH || ui->active_page == REFERENCE_PAGE_APP_MANAGER ||
             ui->active_page == REFERENCE_PAGE_INPUT_METHOD_APPS || ui->active_page == REFERENCE_PAGE_LANGUAGE ||
             ui->active_page == REFERENCE_PAGE_APP_DETAIL || (ui->active_page == REFERENCE_PAGE_FILE_MANAGER && ui->file_edit_mode == 0) ||
             (ui->active_page == REFERENCE_PAGE_WIFI && ui->wifi_input_stage == 0));
        int32_t viewport_height = (int32_t)layout.content.height;
        int32_t bottom_padding = 0;
        if (!home && !layout.round_bands && (!has_navigation_bar(ui) ||
                      ui->navigation_mode == PXSYS_NAVIGATION_GESTURES)) {
            /* Keep the last row clear of the bottom gesture target. */
            const int32_t safe_bottom = layout.safe_area.y + (int32_t)layout.safe_area.height;
            bottom_padding = LV_MAX(0, safe_bottom - layout.content.y - viewport_height);
            viewport_height += bottom_padding;
        }
        pxsys_rect_t list_bounds = layout.safe_area;
        pxsys_rect_t header_bounds = layout.content;
        if (layout.round_bands) {
            const uint32_t header = fixed_header ? (uint32_t)list_top : 0;
            list_bounds = pxsys_reference_circle_band(ui->display.width, layout.content.y + header,
                                                      viewport_height - header, 0);
            if (fixed_header)
                header_bounds = pxsys_reference_circle_band(ui->display.width, layout.content.y,
                                                            header, layout.outer_padding);
        }
        const int32_t frame_x = fixed_header && !layout.round_bands ? layout.safe_area.x : 0;
        const int32_t frame_y = fixed_header ? layout.content.y : 0;
        lv_obj_t* parent = ui->page_host != NULL ? ui->page_host : ui->root;
        if (fixed_header) {
            /* Scrolling invalidates the viewport. Keep the header outside it
             * so the title and its actions stay put without being redrawn. */
            ui->page_frame = lv_obj_create(parent);
            style_plain(ui->page_frame);
            lv_obj_set_pos(ui->page_frame, frame_x, frame_y);
            lv_obj_set_size(ui->page_frame, layout.round_bands ? (int32_t)ui->display.width : (int32_t)layout.safe_area.width, viewport_height);
            parent = ui->page_frame;
        }
        ui->content = lv_obj_create(parent);
        style_plain(ui->content);
        lv_obj_set_pos(ui->content, layout.content.x - frame_x,
                       fixed_header ? list_top : layout.content.y);
        lv_obj_set_size(ui->content, (int32_t)layout.content.width,
                        viewport_height - (fixed_header ? list_top : 0));
        lv_obj_set_style_bg_opa(ui->content, LV_OPA_TRANSP, 0);
        lv_obj_set_style_pad_column(ui->content, layout.item_gap, 0);
        lv_obj_set_style_pad_row(ui->content, layout.item_gap, 0);
        if (!home) {
            /* The cards use the regular screen margins. Keep a separate
             * scrollbar gutter so the indicator does not overlap them. */
            const int32_t content_right = layout.content.x + (int32_t)layout.content.width;
            const int32_t safe_right = list_bounds.x + (int32_t)list_bounds.width;
            const int32_t left_padding = layout.round_bands ? layout.outer_padding / 2 : layout.content.x - list_bounds.x;
            const int32_t right_padding = layout.round_bands ? left_padding : safe_right - content_right;
            lv_obj_set_x(ui->content, list_bounds.x - frame_x);
            lv_obj_set_width(ui->content, (lv_coord_t)list_bounds.width);
            lv_obj_set_style_pad_left(ui->content, left_padding, 0);
            lv_obj_set_style_pad_right(ui->content, right_padding, 0);
            if (bottom_padding > 0)
                lv_obj_set_style_pad_bottom(ui->content, bottom_padding, 0);
            style_scrollbar(ui, ui->content);
        }
        if (!home) {
            const char* title_key = "settings.title";
            const char* title_default = "Settings";
            if (ui->active_page == REFERENCE_PAGE_SOUND_SETTINGS) {
                title_key = "settings.sound";
                title_default = "Sound & display";
            } else if (ui->active_page == REFERENCE_PAGE_DEVICE_INFO) {
                title_key = "settings.about";
                title_default = "About device";
            } else if (ui->active_page == REFERENCE_PAGE_APP_MANAGER) {
                title_key = "settings.apps";
                title_default = "Apps";
            } else if (ui->active_page == REFERENCE_PAGE_FILE_MANAGER) {
                title_key = "app.system-file-manager.name";
                title_default = "File Manager";
            } else if (ui->active_page == REFERENCE_PAGE_BLUETOOTH) {
                title_key = "control.bluetooth";
                title_default = "Bluetooth";
#if REFERENCE_BT_SETTINGS
                if (ui->bt_page && ui->bt_page->editing) {
                    title_key = "bt.name";
                    title_default = "Device name";
                }
#endif
            } else if (ui->active_page == REFERENCE_PAGE_WIFI) {
                title_key = "settings.wifi";
                title_default = "Wi-Fi";
            } else if (ui->active_page == REFERENCE_PAGE_LANGUAGE) {
                title_key = "language.title";
                title_default = "Language";
            } else if (ui->active_page == REFERENCE_PAGE_APP_DETAIL) {
                title_key = "settings.apps.detail_title";
                title_default = "App details";
            } else if (ui->active_page == REFERENCE_PAGE_APPEARANCE) {
                title_key = "settings.appearance";
                title_default = "Appearance";
            } else if (ui->active_page == REFERENCE_PAGE_INPUT_METHOD) {
                title_key = "input-method.title";
                title_default = "Input method";
            } else if (ui->active_page == REFERENCE_PAGE_INPUT_METHOD_APPS) {
                title_key = "input-method.apps.title";
                title_default = "Input method apps";
            }
            lv_obj_t* title_parent = fixed_header ? ui->page_frame : ui->content;
            const char* title_text = translated(ui, title_key, title_default);
            if (settings) {
                ui->title = make_label(title_parent, title_text, title_font,
                                       color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
                if (fixed_header) lv_obj_set_pos(ui->title, header_bounds.x - frame_x, 0);
                lv_obj_set_size(ui->title, fixed_header ? (int32_t)header_bounds.width : LV_PCT(100),
                                title_height);
            } else {
                const pxa_lvgl_page_header_style_t style = reference_page_header_style(ui, title_font);
                lv_obj_t* header = pxa_lvgl_page_header_create(title_parent,
                    fixed_header ? (int32_t)header_bounds.width : LV_PCT(100), header_height, &style);
                if (fixed_header) {
                    lv_obj_set_pos(header, header_bounds.x - frame_x, 0);
                    lv_obj_move_to_index(header, 0);
                }
                if (page_has_header_back(ui)) {
                    lv_obj_t* back = pxa_lvgl_page_header_back_create(header, &style, back_clicked, ui);
                    navigation_tag_focus(back, "navigation.back");
                }
                ui->title = pxa_lvgl_page_header_title_create(header, title_text, &style);
            }
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
            if (ui->active_page == REFERENCE_PAGE_FILE_MANAGER &&
                ui->file_action != NULL && ui->file_edit_mode == 0) {
                lv_obj_t* add = make_settings_header_action(ui, lv_obj_get_parent(ui->title),
                    LV_SYMBOL_PLUS, 0xF067, file_new_folder_clicked);
                navigation_tag_focus(add, "settings.files.new_folder");
            }
            if (ui->active_page == REFERENCE_PAGE_WIFI && ui->wifi_input_stage == 0) {
                lv_obj_t* add = make_settings_header_action(
                    ui, lv_obj_get_parent(ui->title), LV_SYMBOL_PLUS, 0xF067, wifi_add_clicked);
                navigation_tag_focus(add, "settings.wifi.add");
            }
#endif
        }
        if (ui->active_page == REFERENCE_PAGE_HOME)
            build_home(ui, &layout);
        else if (ui->active_page == REFERENCE_PAGE_SETTINGS)
            build_settings(ui, &layout);
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
#if REFERENCE_BT_SETTINGS
        else if (ui->active_page == REFERENCE_PAGE_BLUETOOTH)
            build_bluetooth_page(ui, &layout);
#endif
        else if (ui->active_page == REFERENCE_PAGE_WIFI)
            build_wifi_page(ui, &layout);
#endif
        else if (ui->active_page == REFERENCE_PAGE_LANGUAGE)
            build_language_page(ui, &layout);
        else if (ui->active_page == REFERENCE_PAGE_APPEARANCE)
            build_appearance_page(ui, &layout);
        else if (ui->active_page == REFERENCE_PAGE_INPUT_METHOD)
            build_input_method_page(ui,&layout);
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
        else if (ui->active_page == REFERENCE_PAGE_SOUND_SETTINGS)
            build_sound_settings(ui, &layout);
        else if (ui->active_page == REFERENCE_PAGE_DEVICE_INFO)
            build_device_info_page(ui, &layout);
        else if (ui->active_page == REFERENCE_PAGE_APP_DETAIL)
            build_app_detail(ui, &layout);
        else if (ui->active_page == REFERENCE_PAGE_APP_MANAGER || ui->active_page == REFERENCE_PAGE_INPUT_METHOD_APPS)
            build_app_manager(ui, &layout);
        else if (ui->active_page == REFERENCE_PAGE_FILE_MANAGER)
            build_file_manager(ui, &layout);
#endif
        ui->rendered_page = ui->active_page;
        ui->rendered_view_key = navigation_view_key(ui);
        if (ui->rendered_view_key != 0) navigation_state_restore(ui);
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
        settings_title_enter(ui, previous_title_page);
#endif
    }

    if (!keep_chrome) build_navigation_chrome(ui, &layout);
    /* A root hosted directly on layer_top is already above application
     * surfaces. Reordering that root on every status/locale refresh would
     * jump it over newer global overlays such as the lock screen. Custom
     * parents still need the old foreground behavior. */
    if (lv_obj_get_parent(ui->root) !=
        lv_display_get_layer_top(lv_obj_get_display(ui->root)))
        lv_obj_move_foreground(ui->root);
    /* Rebuilds can be triggered while an application is being dismissed. The
     * switcher is a sibling of root, so keep an open switcher above the rebuilt
     * system chrome until the dismiss interaction explicitly closes it. */
    if (task_switcher_is_open(ui)) lv_obj_move_foreground(ui->task_switcher);
    toast_reposition(ui);
    if (ui->toast_visible) toast_restack(ui);
    if (ui->volume_osd_visible) volume_osd_restack(ui);
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    if (!ui->content_active) {
        pxa_lvgl_motion_finish(&ui->toast_motion.timeline);
        pxa_lvgl_motion_finish(&ui->volume_osd_motion.timeline);
    }
#endif
    if (ui->notification_shade_open)
        build_notification_shade(ui, ui->notification_dragging
                                         ? ui->notification_progress : 256);
    launcher_load_visible_icons(ui);
    lock_screen_layout(ui);
    lock_screen_refresh(ui);
    update_system_overlay(ui);
    if (ui->performance_get && ui->performance_get(ui->performance_context,
                                                  PXSYS_REFERENCE_PERFORMANCE_LOG))
        LV_LOG_USER("PXA_PAGE page=%u content=%u start_ms=%lu elapsed_ms=%lu",
                    (unsigned)ui->active_page, (unsigned)ui->content_active,
                    (unsigned long)rebuild_started,
                    (unsigned long)lv_tick_elaps(rebuild_started));
}

static void rebuild(pxsys_reference_lvgl_t* ui) {
    rebuild_view(ui, false);
}

static void rebuild_page(pxsys_reference_lvgl_t* ui) {
    rebuild_view(ui, true);
}

static void lock_badge_draw(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui = lv_event_get_user_data(event);
    lv_obj_t* badge = lv_event_get_target(event);
    lv_layer_t* layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(badge, &area);
    const int32_t x = (area.x1 + area.x2) / 2;
    const int32_t y = (area.y1 + area.y2) / 2;
    const int32_t shackle_width = ui_px(ui, 5);
    const int32_t body_width = ui_px(ui, 8);
    lv_draw_rect_dsc_t draw;
    lv_draw_rect_dsc_init(&draw);
    draw.bg_opa = LV_OPA_TRANSP;
    draw.border_width = ui_px(ui, 2);
    draw.border_color = color_token(ui, PXSYS_COLOR_ON_PRIMARY_CONTAINER);
    draw.radius = ui_px(ui, 4);
    const lv_area_t shackle = {x - shackle_width, y - ui_px(ui, 9),
                               x + shackle_width, y + ui_px(ui, 2)};
    lv_draw_rect(layer, &draw, &shackle);
    draw.bg_opa = LV_OPA_COVER;
    draw.bg_color = draw.border_color;
    draw.border_width = 0;
    draw.radius = ui_px(ui, 3);
    const lv_area_t body = {x - body_width, y - 1,
                            x + body_width, y + ui_px(ui, 9)};
    lv_draw_rect(layer, &draw, &body);
}

static void lock_hint_text(pxsys_reference_lvgl_t* ui) {
    const bool ready = lv_obj_has_state(ui->lock_hint, LV_STATE_CHECKED);
    lv_label_set_text_fmt(ui->lock_hint, "%s  %s", ready ? LV_SYMBOL_OK : LV_SYMBOL_UP,
        ready ? translated(ui, "lock.release", "Release to unlock")
              : translated(ui, "lock.swipe", "Swipe up to unlock"));
}

static void lock_screen_layout(pxsys_reference_lvgl_t* ui) {
    pxsys_reference_layout_t layout;
    if (ui->lock_screen == NULL ||
        pxsys_reference_layout_compute(&ui->display, &layout) != PXSYS_STATUS_OK)
        return;
    const pxsys_rect_t safe = layout.safe_area;
    const int32_t pad = ui_px(ui, 14);
    const int32_t gap = ui_px(ui, 8);
    const int32_t safe_width = LV_MAX(1, (int32_t)safe.width - 2 * gap);
    const lv_font_t* hint_font = typography_font(ui, PXSYS_TYPOGRAPHY_LABEL);
    const lv_font_t* date_font = typography_font(ui, PXSYS_TYPOGRAPHY_BODY);
    if (hint_font == NULL) hint_font = LV_FONT_DEFAULT;
    if (date_font == NULL) date_font = LV_FONT_DEFAULT;
    const int32_t hint_inset = ui_px(ui, 5);
    const int32_t hint_height = hint_font->line_height + 2 * hint_inset;
    const int32_t hint_y = safe.y + (int32_t)safe.height - hint_height - pad - ui_px(ui, 4);
    const int32_t available = hint_y - safe.y - gap;
    const int32_t date_inset = ui_px(ui, 4);
    const int32_t date_height = date_font->line_height + date_inset * 2;
    const int32_t date_width = LV_MAX(text_width("0000-00-00", date_font),
        text_width(translated(ui, "lock.time_unavailable", "Time unavailable"), date_font))
        + ui_px(ui, 24);
    const bool show_badge = available >= ui_px(ui, 116);
    const int32_t badge_size = show_badge ? ui_px(ui, 34) : 0;
    const int32_t badge_row = show_badge ? badge_size + ui_px(ui, 10) : 0;
    const lv_font_t* time_font = &pxsys_reference_lock_digits_72;
    if (text_width("88:88", time_font) + 2 > safe_width ||
        time_font->line_height + date_height + badge_row + gap > available)
        time_font = typography_font(ui, PXSYS_TYPOGRAPHY_DISPLAY);
    if (time_font == NULL) time_font = LV_FONT_DEFAULT;
    const int32_t time_height = time_font->line_height;
    const int32_t width = LV_MIN(safe_width,
        LV_MAX(text_width("88:88", time_font) + 2, date_width));
    const int32_t card_height = badge_row + time_height + gap + date_height;
    const int32_t centered_x = safe.x + ((int32_t)safe.width - width) / 2;
    const int32_t card_y = safe.y + LV_MAX(0, (available - card_height) * 2 / 5);
    const int32_t center_offset = safe.x + ((int32_t)safe.width - (int32_t)ui->display.width) / 2;

    lv_obj_set_size(ui->lock_screen, (int32_t)ui->display.width,
                    (int32_t)ui->display.height);
    lv_obj_set_style_bg_color(ui->lock_screen, lv_color_mix(
        color_token(ui, PXSYS_COLOR_PRIMARY_CONTAINER),
        color_token(ui, PXSYS_COLOR_BACKGROUND), LV_OPA_20), 0);
    lv_obj_set_pos(ui->lock_clock_card, centered_x, card_y);
    lv_obj_set_size(ui->lock_clock_card, width, card_height);
    if (show_badge) {
        lv_obj_set_size(ui->lock_badge, badge_size, badge_size);
        lv_obj_align(ui->lock_badge, LV_ALIGN_TOP_MID, 0, 0);
        lv_obj_set_style_bg_color(ui->lock_badge,
                                 color_token(ui, PXSYS_COLOR_PRIMARY_CONTAINER), 0);
        pxsys_lvgl_remove_flags(ui->lock_badge, LV_OBJ_FLAG_HIDDEN);
    } else {
        pxsys_lvgl_add_flags(ui->lock_badge, LV_OBJ_FLAG_HIDDEN);
    }

    lv_obj_set_style_text_font(ui->lock_time, time_font, 0);
    lv_obj_set_style_text_color(ui->lock_time,
                               color_token(ui, PXSYS_COLOR_TEXT_PRIMARY), 0);
    lv_obj_set_size(ui->lock_time, width, time_height);
    lv_obj_align(ui->lock_time, LV_ALIGN_TOP_MID, 0, badge_row);

    lv_obj_set_style_text_font(ui->lock_date, date_font, 0);
    lv_obj_set_style_text_color(ui->lock_date,
                               color_token(ui, PXSYS_COLOR_TEXT_SECONDARY), 0);
    lv_obj_set_size(ui->lock_date, LV_MIN(width, date_width), date_height);
    lv_obj_align(ui->lock_date, LV_ALIGN_TOP_MID, 0, badge_row + time_height + gap);
    lv_obj_set_style_bg_color(ui->lock_date, color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_HIGH), 0);
    lv_obj_set_style_pad_top(ui->lock_date, date_inset, 0);
    lv_obj_set_style_radius(ui->lock_date, LV_RADIUS_CIRCLE, 0);

    lv_obj_set_style_text_font(ui->lock_hint, hint_font, 0);
    lv_obj_set_style_text_color(ui->lock_hint,
                               color_token(ui, PXSYS_COLOR_TEXT_PRIMARY), 0);
    lv_obj_set_style_text_color(ui->lock_hint, color_token(ui, PXSYS_COLOR_ON_ACCENT), LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(ui->lock_hint, color_token(ui, PXSYS_COLOR_SURFACE_CONTAINER_HIGH), 0);
    lv_obj_set_style_bg_color(ui->lock_hint, color_token(ui, PXSYS_COLOR_ACCENT), LV_STATE_CHECKED);
    lv_obj_set_style_bg_opa(ui->lock_hint, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(ui->lock_hint, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_ver(ui->lock_hint, hint_inset, 0);
    lv_obj_set_style_pad_hor(ui->lock_hint, ui_px(ui, 12), 0);
    lock_hint_text(ui);
    lv_obj_set_style_max_width(ui->lock_hint, safe_width, 0);
    lv_obj_align(ui->lock_hint, LV_ALIGN_TOP_MID, center_offset, hint_y);
    if (ui->lock_gesture_indicator != NULL) {
        lv_obj_t* indicator = ui->lock_gesture_indicator;
        const int32_t indicator_width = LV_MIN(width, ui_px(ui, 56));
        lv_obj_set_size(indicator, indicator_width, ui_px(ui, 3));
        if (lv_bar_get_max_value(indicator) != indicator_width)
            lv_bar_set_range(indicator, 0, indicator_width);
        lv_obj_align(indicator, LV_ALIGN_TOP_MID, center_offset,
            safe.y + (int32_t)safe.height - ui_px(ui, 8));
        lv_obj_set_style_bg_color(indicator, color_token(ui, PXSYS_COLOR_BORDER), LV_PART_MAIN);
        lv_obj_set_style_bg_color(indicator, color_token(ui, PXSYS_COLOR_ACCENT), LV_PART_INDICATOR);
    }
    lv_obj_move_foreground(ui->lock_screen);
}

static void lock_screen_refresh(pxsys_reference_lvgl_t* ui) {
    char time_text[8];
    char date_text[40];
    if (!ui_valid(ui) || ui->lock_screen == NULL) return;

    if (ui->system_status.time_valid) {
        snprintf(time_text, sizeof(time_text), "%02u:%02u",
                 (unsigned)ui->system_status.hour,
                 (unsigned)ui->system_status.minute);
    } else {
        snprintf(time_text, sizeof(time_text), "--:--");
    }
    if (ui->system_status.date_valid) {
        snprintf(date_text, sizeof(date_text), "%04u-%02u-%02u",
                 (unsigned)ui->system_status.year,
                 (unsigned)ui->system_status.month,
                 (unsigned)ui->system_status.day);
    } else if (!ui->system_status.time_valid) {
        snprintf(date_text, sizeof(date_text), "%s",
                 translated(ui, "lock.time_unavailable", "Time unavailable"));
    } else {
        date_text[0] = '\0';
    }
    if (strcmp(lv_label_get_text(ui->lock_time), time_text) != 0)
        lv_label_set_text(ui->lock_time, time_text);
    if (strcmp(lv_label_get_text(ui->lock_date), date_text) != 0) {
        lv_label_set_text(ui->lock_date, date_text);
        lv_obj_set_style_bg_opa(ui->lock_date, date_text[0] != '\0' ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    }
}

#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
static void lock_gesture_set(pxsys_reference_lvgl_t* ui, int32_t progress) {
    const bool ready = progress == 256;
    if ((ui->lock_gesture_progress == 256) != ready) {
        if (ready) lv_obj_add_state(ui->lock_hint, LV_STATE_CHECKED);
        else lv_obj_remove_state(ui->lock_hint, LV_STATE_CHECKED);
        lock_hint_text(ui);
    }
    ui->lock_gesture_progress = progress;
    const int32_t card_offset = -(ui_px(ui, 18) * progress + 128) / 256;
    const int32_t hint_offset = -(ui_px(ui, 10) * progress + 128) / 256;
    if (lv_obj_get_style_translate_y(ui->lock_clock_card, 0) != card_offset)
        lv_obj_set_style_translate_y(ui->lock_clock_card, card_offset, 0);
    if (lv_obj_get_style_translate_y(ui->lock_hint, 0) != hint_offset)
        lv_obj_set_style_translate_y(ui->lock_hint, hint_offset, 0);
    if (ui->lock_gesture_indicator != NULL)
        lv_bar_set_value(ui->lock_gesture_indicator,
            progress * lv_bar_get_max_value(ui->lock_gesture_indicator) / 256, LV_ANIM_OFF);
}

static void lock_return_frame(void* context, const int32_t* values, size_t count) {
    (void)count;
    lock_gesture_set(context, values[0]);
}

static void lock_return(pxsys_reference_lvgl_t* ui) {
    if (ui->lock_gesture_progress == 0) return;
    const pxa_lvgl_motion_track_t track = {ui->lock_gesture_progress, 0};
    const pxa_lvgl_motion_spec_t spec = {
        .tracks = &track, .count = 1,
        .duration_ms = gesture_settle_ms(165, (uint16_t)ui->lock_gesture_progress),
        .easing = pxa_lvgl_motion_path_critical_damped, .frame = lock_return_frame,
        .context = ui,
    };
    if (!pxa_lvgl_motion_start(&ui->lock_return_motion, ui->lock_screen, &spec))
        lock_gesture_set(ui, 0);
}
#endif

static void lock_screen_event(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    lv_indev_t* indev;
    lv_point_t point;
    lv_event_code_t code;
    int32_t offset;
    int32_t threshold;
    if (!ui_valid(ui) || ui->lock_screen == NULL) return;
    if (lv_event_get_code(event) == LV_EVENT_KEY) {
        const uint32_t key = lv_event_get_key(event);
        if (key == LV_KEY_ENTER || key == LV_KEY_UP)
            (void)pxsys_reference_lvgl_set_locked(ui, false);
        return;
    }
    indev = lv_event_get_indev(event);
    if (indev == NULL) indev = lv_indev_active();
    if (indev == NULL) return;
    lv_event_stop_bubbling(event);
    lv_indev_get_point(indev, &point);
    code = lv_event_get_code(event);
    if (code == LV_EVENT_PRESSED) {
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
        pxa_lvgl_motion_cancel(&ui->lock_return_motion);
        ui->lock_drag_origin = LV_MIN(255, ui->lock_gesture_progress);
#endif
        ui->lock_dragging = 1;
        ui->lock_press_y = point.y;
        return;
    }
    if (!ui->lock_dragging) return;
    offset = point.y - ui->lock_press_y;
    threshold = LV_MAX(48, (int32_t)ui->display.height / 5);
    if (code == LV_EVENT_PRESSING) {
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
        if (ui->animations_enabled) {
            const int32_t remaining = offset < 0 ? 256 - ui->lock_drag_origin : 256;
            const int32_t progress = LV_CLAMP(0, ui->lock_drag_origin - offset * remaining / threshold, 256);
            if (ui->lock_gesture_progress != progress) lock_gesture_set(ui, progress);
        }
#endif
        return;
    }
    if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        ui->lock_dragging = 0;
        if (code == LV_EVENT_RELEASED && offset <= -threshold) {
            (void)pxsys_reference_lvgl_set_locked(ui, false);
        }
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
        else if (ui->animations_enabled) {
            lock_return(ui);
        }
#endif
    }
}

static int lock_screen_create(pxsys_reference_lvgl_t* ui) {
    if (ui->lock_screen != NULL) {
        lock_screen_refresh(ui);
        return 1;
    }
    ui->lock_screen = lv_obj_create(ui->parent);
    if (ui->lock_screen == NULL) return 0;
    style_plain(ui->lock_screen);
    /* Lock screens never display a keypad focus ring, including products that
     * temporarily retain a group during a lock transition. */
    lv_obj_set_style_outline_width(ui->lock_screen, 0,
                                  LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY);
    lv_obj_set_pos(ui->lock_screen, 0, 0);
    lv_obj_set_style_bg_opa(ui->lock_screen, LV_OPA_COVER, 0);
    pxsys_lvgl_add_flags(ui->lock_screen,
                    LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_add_event_cb(ui->lock_screen, lock_screen_event, LV_EVENT_PRESSED, ui);
    lv_obj_add_event_cb(ui->lock_screen, lock_screen_event, LV_EVENT_PRESSING, ui);
    lv_obj_add_event_cb(ui->lock_screen, lock_screen_event, LV_EVENT_RELEASED, ui);
    lv_obj_add_event_cb(ui->lock_screen, lock_screen_event, LV_EVENT_PRESS_LOST, ui);
    lv_obj_add_event_cb(ui->lock_screen, lock_screen_event, LV_EVENT_KEY, ui);
    ui->lock_clock_card = lv_obj_create(ui->lock_screen);
    if (ui->lock_clock_card == NULL) {
        lock_screen_destroy(ui);
        return 0;
    }
    ui->lock_badge = lv_obj_create(ui->lock_clock_card);
    ui->lock_time = lv_label_create(ui->lock_clock_card);
    ui->lock_date = lv_label_create(ui->lock_clock_card);
    ui->lock_hint = lv_label_create(ui->lock_screen);
    if (ui->lock_time == NULL || ui->lock_date == NULL ||
        ui->lock_hint == NULL || ui->lock_badge == NULL) {
        lock_screen_destroy(ui);
        return 0;
    }
    style_plain(ui->lock_clock_card);
    style_plain(ui->lock_badge);
    lv_obj_set_style_bg_opa(ui->lock_badge, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(ui->lock_badge, LV_RADIUS_CIRCLE, 0);
    lv_obj_add_event_cb(ui->lock_badge, lock_badge_draw, LV_EVENT_DRAW_MAIN, ui);
    lv_obj_set_style_text_align(ui->lock_time, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_align(ui->lock_date, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_align(ui->lock_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(ui->lock_time, LV_LABEL_LONG_MODE_CLIP);
    lv_label_set_long_mode(ui->lock_date, LV_LABEL_LONG_MODE_CLIP);
    lv_label_set_long_mode(ui->lock_hint, LV_LABEL_LONG_MODE_DOTS);
    ui->lock_gesture_indicator = lv_bar_create(ui->lock_screen);
    if (ui->lock_gesture_indicator != NULL) {
        lv_obj_t* indicator = ui->lock_gesture_indicator;
        style_plain(indicator);
        lv_obj_set_style_bg_opa(indicator, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(indicator, LV_OPA_COVER, LV_PART_INDICATOR);
        lv_obj_set_style_radius(indicator, LV_RADIUS_CIRCLE, LV_PART_MAIN);
        lv_obj_set_style_radius(indicator, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    }
    lock_screen_layout(ui);
    lock_screen_refresh(ui);
    return 1;
}

static void lock_screen_destroy(pxsys_reference_lvgl_t* ui) {
    if (ui->lock_screen != NULL) lv_obj_delete(ui->lock_screen);
    ui->lock_screen = NULL;
    ui->lock_clock_card = NULL;
    ui->lock_badge = NULL;
    ui->lock_time = NULL;
    ui->lock_date = NULL;
    ui->lock_hint = NULL;
    ui->lock_gesture_indicator = NULL;
    ui->lock_dragging = 0;
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    ui->lock_gesture_progress = 0;
    ui->lock_drag_origin = 0;
#endif
}

static void power_menu_cancel_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    pxsys_reference_lvgl_hide_power_menu(ui);
}

static void power_menu_action_clicked(lv_event_t* event) {
    pxsys_reference_lvgl_t* ui =
        (pxsys_reference_lvgl_t*)lv_event_get_user_data(event);
    lv_obj_t* target = lv_event_get_current_target(event);
    pxsys_reference_lvgl_power_action_fn callback;
    void* callback_context;
    uintptr_t encoded_action;
    if (!ui_valid(ui) || target == NULL) return;
    encoded_action = (uintptr_t)lv_obj_get_user_data(target);
    if (encoded_action == 0) return;
    callback = ui->power_action;
    callback_context = ui->power_action_context;
    pxsys_reference_lvgl_hide_power_menu(ui);
    if (callback != NULL) {
        callback(callback_context,
                 (pxsys_reference_power_action_t)(encoded_action - 1u));
    }
}

static int power_menu_create(pxsys_reference_lvgl_t* ui) {
    lv_obj_t* panel;
    lv_obj_t* title;
    lv_obj_t* button;
    int32_t panel_width;
    if (!ui_valid(ui)) return 0;
    if (ui->power_menu != NULL) {
        lv_obj_move_foreground(ui->power_menu);
        return 1;
    }
    ui->power_menu = lv_obj_create(ui->parent);
    if (ui->power_menu == NULL) return 0;
    style_plain(ui->power_menu);
    lv_obj_set_pos(ui->power_menu, 0, 0);
    lv_obj_set_size(ui->power_menu, (lv_coord_t)ui->display.width,
                    (lv_coord_t)ui->display.height);
    pxa_lvgl_dialog_scrim_style(ui->power_menu, color_token(ui, PXSYS_COLOR_SCRIM));
    lv_obj_add_event_cb(ui->power_menu, power_menu_cancel_clicked, LV_EVENT_CLICKED, ui);

    panel_width = (int32_t)ui->display.width -
                  (int32_t)ui->display.safe_insets.left -
                  (int32_t)ui->display.safe_insets.right - 32;
    panel_width = LV_CLAMP(1, panel_width, ui_px(ui, 276));
    panel = lv_obj_create(ui->power_menu);
    if (panel == NULL) goto failed;
    style_plain(panel);
    pxsys_lvgl_add_flags(panel, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(panel, panel_width, LV_SIZE_CONTENT);
    const pxa_lvgl_dialog_style_t style = dialog_style(ui);
    pxa_lvgl_dialog_panel_style(panel, &style);
    lv_obj_set_layout(panel, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    pxsys_lvgl_remove_flags(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_center(panel);

    title = make_label(panel, translated(ui, "power.title", "Power menu"),
                       typography_font(ui, PXSYS_TYPOGRAPHY_TITLE),
                       color_token(ui, PXSYS_COLOR_TEXT_PRIMARY));
    if (title == NULL) goto failed;
    lv_obj_set_width(title, LV_PCT(100));
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);

    button = make_page_button(
        ui, panel, translated(ui, "power.restart", "Restart"),
        PXA_LVGL_ACTION_PRIMARY, power_menu_action_clicked, ui);
    if (button == NULL) goto failed;
    lv_obj_set_user_data(
        button, (void*)(uintptr_t)(PXSYS_REFERENCE_POWER_ACTION_RESTART + 1u));

    button = make_page_button(
        ui, panel, translated(ui, "power.shutdown", "Power off"),
        PXA_LVGL_ACTION_DANGER, power_menu_action_clicked, ui);
    if (button == NULL) goto failed;
    lv_obj_set_user_data(
        button, (void*)(uintptr_t)(PXSYS_REFERENCE_POWER_ACTION_SHUTDOWN + 1u));

    button = make_page_button(
        ui, panel, translated(ui, "power.cancel", "Cancel"),
        PXA_LVGL_ACTION_SECONDARY, power_menu_cancel_clicked, ui);
    if (button == NULL) goto failed;
    lv_obj_move_foreground(ui->power_menu);
    if (ui->power_menu_changed != NULL)
        ui->power_menu_changed(ui->power_menu_changed_context, true);
    return 1;

failed:
    lv_obj_delete(ui->power_menu);
    ui->power_menu = NULL;
    return 0;
}

static void display_changed(void* context,
                            const pxsys_display_profile_t* profile) {
    pxsys_reference_lvgl_t* ui = (pxsys_reference_lvgl_t*)context;
    if (!ui_valid(ui)) return;
    ui->display = *profile;
    rebuild(ui);
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    app_input_method_theme(ui);
#endif
}

static void task_switcher_apply_theme(pxsys_reference_lvgl_t* ui) {
    if (ui->task_switcher == NULL) return;
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    /* Cards can survive a theme switch. Keep their scroll position and guest images. */
    lv_obj_set_style_bg_color(ui->task_switcher, color_token(ui, PXSYS_COLOR_BACKGROUND), 0);
    const lv_color_t muted = color_token(ui, PXSYS_COLOR_TEXT_SECONDARY);
    if (ui->task_switcher_memory != NULL)
        lv_obj_set_style_text_color(ui->task_switcher_memory, muted, 0);
    if (ui->task_switcher_empty != NULL)
        lv_obj_set_style_text_color(ui->task_switcher_empty, muted, 0);
    lv_obj_t* panel = lv_obj_get_child(ui->task_switcher, 0);
    lv_obj_t* strip = lv_obj_get_child(panel, 0);
    for (uint32_t i = 0; i < lv_obj_get_child_count(strip); ++i) {
        lv_obj_t* card = lv_obj_get_child(strip, i);
        lv_obj_t* preview = lv_obj_get_child(card, 0);
        lv_obj_set_style_bg_color(preview, color_token(ui, PXSYS_COLOR_SURFACE), 0);
        lv_obj_set_style_text_color(lv_obj_get_child(preview, 1), muted, 0);
        lv_obj_set_style_text_color(lv_obj_get_child(card, 1), color_token(ui, PXSYS_COLOR_TEXT_PRIMARY), 0);
    }
#else
    schedule_task_switcher_refresh(ui);
#endif
}

static void theme_changed(void* context,
                          const pxsys_theme_snapshot_t* theme) {
    pxsys_reference_lvgl_t* ui = (pxsys_reference_lvgl_t*)context;
    if (!ui_valid(ui)) return;
#if LV_USE_SNAPSHOT
    launcher_discard_thumbnails(ui);
#endif
    ui->theme = *theme;
    rebuild(ui);
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    app_input_method_theme(ui);
#endif
    toast_apply_theme(ui, ui->toast_tone);
    volume_osd_apply_theme(ui);
    task_switcher_apply_theme(ui);
}

static void locale_changed(void* context,
                           const pxsys_locale_snapshot_t* locale) {
    pxsys_reference_lvgl_t* ui = (pxsys_reference_lvgl_t*)context;
    if (!ui_valid(ui) || locale == NULL) return;
#if LV_USE_SNAPSHOT
    launcher_discard_thumbnails(ui);
#endif
    ui->locale = *locale;
    ui->managed_apps_loaded = 0;
    rebuild(ui);
}

static int status_interaction_active(pxsys_reference_lvgl_t* ui) {
    lv_indev_t* input = NULL;
    if (ui->notification_dragging || ui->navigation_dragging || ui->lock_dragging ||
        (ui->notification_progress > 0 && ui->notification_progress < 256) ||
        (ui->content != NULL && lv_obj_is_scrolling(ui->content))) return 1;
    while ((input = lv_indev_get_next(input)) != NULL) {
        if (lv_indev_get_type(input) == LV_INDEV_TYPE_POINTER &&
            lv_indev_get_display(input) == lv_obj_get_display(ui->root) &&
            lv_indev_get_state(input) == LV_INDEV_STATE_PRESSED) return 1;
    }
    return 0;
}

static void level_slider_refresh(lv_obj_t* slider, int32_t percent) {
    if (slider == NULL) return;
    percent = LV_CLAMP(lv_slider_get_min_value(slider), percent,
                       lv_slider_get_max_value(slider));
    if (lv_slider_get_value(slider) != percent)
        lv_slider_set_value(slider, percent, LV_ANIM_OFF);
}

static void notification_refresh_values(pxsys_reference_lvgl_t* ui) {
    char text[40];
    if (!ui->notification_shade_open || ui->notification_shade == NULL) return;
    bool changed = ui->notification_controls_pending && notification_refresh_controls(ui);
    snprintf(text, sizeof(text),
             ui->system_status.time_valid ? "%02u:%02u" : "--:--",
             (unsigned)ui->system_status.hour, (unsigned)ui->system_status.minute);
    if (ui->notification_time != NULL &&
        strcmp(lv_label_get_text(ui->notification_time), text) != 0) {
        lv_label_set_text(ui->notification_time, text);
        changed = true;
    }
    if (ui->system_status.date_valid)
        snprintf(text, sizeof(text), "%04u-%02u-%02u",
                 (unsigned)ui->system_status.year, (unsigned)ui->system_status.month,
                 (unsigned)ui->system_status.day);
    else text[0] = '\0';
    if (ui->notification_date != NULL &&
        strcmp(lv_label_get_text(ui->notification_date), text) != 0) {
        lv_label_set_text(ui->notification_date, text);
        lv_obj_set_style_bg_opa(ui->notification_date, text[0] != '\0' ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        changed = true;
    }
    level_slider_refresh(ui->notification_volume, ui->system_status.volume_percent);
    level_slider_refresh(ui->notification_brightness, ui->system_status.brightness_percent);
    if (ui->notification_volume != NULL)
        shade_level_refresh(ui->notification_volume, &ui->shade_levels[0], false);
    if (ui->notification_brightness != NULL)
        shade_level_refresh(ui->notification_brightness, &ui->shade_levels[1], false);
    if (changed) notification_content_changed(ui);
}

static void status_refresh_poll(lv_timer_t* timer) {
    pxsys_reference_lvgl_t* ui = lv_timer_get_user_data(timer);
    if (!ui_valid(ui)) return;
    if ((ui->wifi_join_status || ui->wifi_join_target) && lv_tick_elaps(ui->wifi_join_tick) >= 300) {
        ui->wifi_join_tick = lv_tick_get();
        char target[PXSYS_REFERENCE_WIFI_SSID_MAX] = {0};
        pxsys_reference_wifi_failure_t failure = {0};
        const bool ready = ui->wifi_join_status
            ? ui->wifi_join_status(ui->wifi_context, target, sizeof(target), &failure)
            : ui->wifi_join_target(ui->wifi_context, target, sizeof(target));
        if (ready) {
            if (failure.reason != ui->wifi_failure.reason || failure.driver_code != ui->wifi_failure.driver_code ||
                strcmp(failure.ssid, ui->wifi_failure.ssid) != 0) {
                ui->wifi_failure = failure;
                ui->status_settings_pending |= REFERENCE_SETTINGS_STATUS_NETWORK_VALUES;
                ui->status_refresh_pending = 1;
            }
            const bool changed = strcmp(ui->wifi_join_ssid, target) != 0;
            if (changed) {
                snprintf(ui->wifi_join_ssid, sizeof(ui->wifi_join_ssid), "%s", target);
                ui->status_settings_pending |= REFERENCE_SETTINGS_STATUS_NETWORK_VALUES;
                ui->status_refresh_pending = 1;
            }
            if (changed || *target) {
                if (ui->wifi_status_icon) lv_obj_invalidate(ui->wifi_status_icon);
                if (ui->wifi_live_icon) lv_obj_invalidate(ui->wifi_live_icon);
            }
        }
    }
#if REFERENCE_BT_SETTINGS
    if (ui->settings_bluetooth_watch && ui->settings_bluetooth_switch &&
        !status_interaction_active(ui))
        settings_bluetooth_refresh(ui);
#endif
    if (!ui->status_refresh_pending) {
        /* Prepare the current tree on idle Home, including after a chrome rebuild. */
        if (ui->notification_shade == NULL && ui->content_active &&
            ui->active_page == REFERENCE_PAGE_HOME && ui->status_bar != NULL &&
            (ui->features & PXSYS_REFERENCE_UI_NOTIFICATION_SHADE) &&
            !ui->locked && !ui->launcher_editing && ui->power_menu == NULL &&
            !task_switcher_is_open(ui) &&
            lv_display_get_inactive_time(lv_obj_get_display(ui->root)) >= 1000 &&
            !status_interaction_active(ui))
            (void)prepare_notification_shade(ui);
        return;
    }
    if (status_interaction_active(ui)) return;
    ui->status_refresh_pending = 0;
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    if (ui->wifi_live_icon && ui->status_bar_rebuild_pending) lv_obj_invalidate(ui->wifi_live_icon);
#endif
    const unsigned pending = ui->status_settings_pending;
    ui->status_settings_pending = 0;
    const bool refresh_settings = ui->content_active &&
        (((pending & REFERENCE_SETTINGS_STATUS_NETWORK_LAYOUT) &&
          ui->active_page == REFERENCE_PAGE_SETTINGS) ||
         ((pending & REFERENCE_SETTINGS_STATUS_NETWORK_VALUES) &&
          ui->active_page == REFERENCE_PAGE_WIFI &&
          ui->wifi_input_stage == 0 && ui->app_dialog == NULL) ||
         ((pending & REFERENCE_SETTINGS_STATUS_LEVEL_SUPPORT) &&
          ui->active_page == REFERENCE_PAGE_SOUND_SETTINGS));
    if (refresh_settings && !ui->notification_shade_open) {
        rebuild(ui);
    } else {
        pxsys_reference_layout_t layout;
        int refresh_overlay = 0;
        if (refresh_settings) ui->status_settings_pending = pending;
#if PXSYS_REFERENCE_UI_WIFI || PXSYS_REFERENCE_UI_CELLULAR
        if (!refresh_settings && (pending & REFERENCE_SETTINGS_STATUS_NETWORK_VALUES) &&
            ui->content_active && ui->active_page == REFERENCE_PAGE_SETTINGS) {
            settings_network_row_refresh(ui, 0);
            settings_network_row_refresh(ui, 1);
        }
#endif
        level_slider_refresh(ui->settings_volume, ui->system_status.volume_percent);
        level_slider_refresh(ui->settings_brightness, ui->system_status.brightness_percent);
        /* Only controls that changed shape require rebuilding the shade.
         * Text and slider updates already invalidate their own bounds. */
        if (ui->status_rebuild_pending && ui->notification_shade_open)
            build_notification_shade(ui, ui->notification_progress);
        notification_refresh_values(ui);
        if (ui->status_bar != NULL && status_bar_is_visible(ui)) {
            if (ui->status_bar_rebuild_pending || ui->status_clock == NULL) {
                if (pxsys_reference_layout_compute(&ui->display, &layout) == PXSYS_STATUS_OK) {
                    build_status_bar(ui, &layout);
                    refresh_overlay = 1;
                }
            } else {
                refresh_overlay |= status_clock_refresh(ui);
            }
        }
        lock_screen_refresh(ui);
        if (refresh_overlay) update_system_overlay(ui);
    }
}

static void system_status_changed(
    void* context, const pxsys_system_status_snapshot_t* status) {
    pxsys_reference_lvgl_t* ui = (pxsys_reference_lvgl_t*)context;
    if (!ui_valid(ui) || status == NULL) return;
    const int volume_changed =
        ui->system_status.volume_supported && status->volume_supported &&
        ui->system_status.volume_percent != status->volume_percent;
    const pxsys_system_status_snapshot_t* old = &ui->system_status;
#define CONTROL_CHANGED(field) (old->field != status->field)
    const int network_support_changed = CONTROL_CHANGED(wifi_supported) ||
        CONTROL_CHANGED(cellular_supported) ||
        (!radio_has_explicit_capabilities(old) && !radio_has_explicit_capabilities(status) &&
         CONTROL_CHANGED(network_type));
    const int network_changed =
        CONTROL_CHANGED(network_type) || CONTROL_CHANGED(network_connected) ||
        CONTROL_CHANGED(wifi_supported) || CONTROL_CHANGED(wifi_enabled) ||
        CONTROL_CHANGED(wifi_connected) || CONTROL_CHANGED(cellular_supported) ||
        CONTROL_CHANGED(cellular_enabled) || CONTROL_CHANGED(cellular_connected);
    const int level_support_changed =
        CONTROL_CHANGED(volume_supported) || CONTROL_CHANGED(brightness_supported);
    const int control_layout_changed = network_support_changed || level_support_changed ||
        CONTROL_CHANGED(bluetooth_supported) || CONTROL_CHANGED(do_not_disturb_supported) ||
        CONTROL_CHANGED(flashlight_supported);
    const int control_state_changed = network_changed || CONTROL_CHANGED(bluetooth_enabled) ||
        CONTROL_CHANGED(do_not_disturb_enabled) || CONTROL_CHANGED(flashlight_enabled);
    if (CONTROL_CHANGED(battery_valid) || CONTROL_CHANGED(battery_percent) ||
        CONTROL_CHANGED(charging) || CONTROL_CHANGED(external_power_supported) ||
        CONTROL_CHANGED(external_power_connected) ||
        CONTROL_CHANGED(network_type) || CONTROL_CHANGED(network_connected) ||
        CONTROL_CHANGED(network_signal_level) ||
        CONTROL_CHANGED(wifi_supported) || CONTROL_CHANGED(wifi_enabled) ||
        CONTROL_CHANGED(wifi_connected) || CONTROL_CHANGED(wifi_signal_level) ||
        CONTROL_CHANGED(cellular_supported) || CONTROL_CHANGED(cellular_enabled) ||
        CONTROL_CHANGED(cellular_connected) || CONTROL_CHANGED(cellular_signal_level))
        ui->status_bar_rebuild_pending = 1;
    if (network_support_changed || CONTROL_CHANGED(bluetooth_supported))
        ui->status_settings_pending |= REFERENCE_SETTINGS_STATUS_NETWORK_LAYOUT;
#if REFERENCE_BT_SETTINGS
    if (CONTROL_CHANGED(bluetooth_enabled) && ui->settings_bluetooth_switch)
        ui->settings_bluetooth_watch = true;
#endif
#undef CONTROL_CHANGED
    ui->system_status = *status;
    ui->status_refresh_pending = 1;
    if (control_layout_changed) ui->status_rebuild_pending = 1;
    if (control_state_changed) ui->notification_controls_pending = 1;
    if (network_changed)
        ui->status_settings_pending |= REFERENCE_SETTINGS_STATUS_NETWORK_VALUES;
    if (level_support_changed)
        ui->status_settings_pending |= REFERENCE_SETTINGS_STATUS_LEVEL_SUPPORT;
    /* Keep pressed and scrolling objects alive until their interaction ends.
     * Samples such as RSSI or a newly synchronized clock must not cancel the
     * notification drag, a slider or a settings-list scroll. */
    if (ui->status_refresh_timer != NULL)
        status_refresh_poll(ui->status_refresh_timer);
    if (volume_changed && !ui->notification_shade_open && ui->settings_volume == NULL)
        volume_osd_show(ui, status->volume_percent);
}

static int idle_policy_valid(const pxsys_reference_idle_policy_t* policy) {
    return policy->dim_after_seconds != 0 &&
           policy->lock_after_seconds > policy->dim_after_seconds &&
           policy->dim_percent >= 2 && policy->dim_percent <= 100;
}

static void idle_policy_poll(lv_timer_t* timer) {
    pxsys_reference_lvgl_t* ui = lv_timer_get_user_data(timer);
    if (!ui_valid(ui) || ui->root == NULL ||
        !idle_policy_valid(&ui->idle_policy)) return;
    const uint32_t inactive = lv_display_get_inactive_time(
        lv_obj_get_display(ui->root));
    const uint32_t dim_at = (uint32_t)ui->idle_policy.dim_after_seconds * 1000u;
    const uint32_t lock_at = (uint32_t)ui->idle_policy.lock_after_seconds * 1000u;
    /* Only automatic idle is inhibited. Explicit Lock/Power remains effective. */
    if (inactive < dim_at || (ui->window.keep_screen_on && !ui->locked)) {
        ui->idle_lock_triggered = 0;
        if (ui->idle_dimmed) {
            ui->idle_dimmed = 0;
            if (ui->idle_dim != NULL)
                ui->idle_dim(ui->idle_context, false,
                             ui->idle_policy.dim_percent);
        }
        return;
    }
    if (!ui->idle_dimmed) {
        ui->idle_dimmed = 1;
        if (ui->idle_dim != NULL)
            ui->idle_dim(ui->idle_context, true,
                         ui->idle_policy.dim_percent);
    }
    if (inactive >= lock_at && !ui->idle_lock_triggered) {
        ui->idle_lock_triggered = 1;
        (void)pxsys_reference_lvgl_set_locked(ui, true);
        if (ui->idle_lock != NULL) ui->idle_lock(ui->idle_context);
    }
}

static void window_changed(void* context,
                           const pxsys_window_snapshot_t* window) {
    pxsys_reference_lvgl_t* ui = (pxsys_reference_lvgl_t*)context;
    int task_switcher_open;
    if (!ui_valid(ui) || window == NULL) return;
    const int chrome_unchanged =
        ui->window.edge_to_edge == window->edge_to_edge &&
        ui->window.status_bar_mode == window->status_bar_mode &&
        ui->window.navigation_bar_mode == window->navigation_bar_mode &&
        ui->window.status_bar_icons == window->status_bar_icons &&
        ui->window.navigation_bar_icons == window->navigation_bar_icons &&
        ui->window.status_bar_color == window->status_bar_color &&
        ui->window.navigation_bar_color == window->navigation_bar_color;
    const int power_changed = ui->window.keep_screen_on != window->keep_screen_on;
    if (ui->window.keep_screen_on && !window->keep_screen_on && !ui->locked)
        lv_display_trigger_activity(lv_obj_get_display(ui->root));
    task_switcher_open = task_switcher_is_open(ui);
    ui->window = *window;
    /* A power-policy update must not rebuild chrome or cancel an active drag. */
    if (chrome_unchanged && (power_changed ||
        (!ui->transient_revealed && !ui->notification_shade_open))) {
        if (power_changed && ui->idle_timer != NULL) idle_policy_poll(ui->idle_timer);
        return;
    }
    ui->transient_revealed = 0;
    if (ui->transient_timer != NULL) lv_timer_pause(ui->transient_timer);
    if (!task_switcher_open) close_task_switcher(ui);
    close_notification_shade(ui);
    rebuild(ui);
}

static pxsys_status_t app_create(void* context,
                                 const pxsys_app_descriptor_t* app,
                                 uint64_t instance_id, void** instance) {
    (void)app;
    (void)instance_id;
    if (context == NULL || instance == NULL) return PXSYS_STATUS_INVALID_ARGUMENT;
    *instance = context;
    return PXSYS_STATUS_OK;
}

static pxsys_status_t app_start(void* context, void* instance,
                                const pxsys_message_t* launch) {
    (void)context;
    (void)instance;
    (void)launch;
    return PXSYS_STATUS_OK;
}

static int page_is_content(reference_page_t page) {
    if (page == REFERENCE_PAGE_HOME || page == REFERENCE_PAGE_SETTINGS)
        return 1;
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    if (page == REFERENCE_PAGE_SOUND_SETTINGS ||
        page == REFERENCE_PAGE_DEVICE_INFO ||
        page == REFERENCE_PAGE_APP_MANAGER ||
        page == REFERENCE_PAGE_FILE_MANAGER)
        return 1;
#endif
    return 0;
}

static pxsys_status_t app_foreground(void* context, void* instance) {
    app_context_t* app = (app_context_t*)instance;
    (void)context;
    if (app == NULL || !ui_valid(app->ui)) return PXSYS_STATUS_BAD_STATE;
    if (page_is_content(app->page)) {
        app->ui->content_owner = app->page;
        app->ui->active_page = app->page == REFERENCE_PAGE_SETTINGS
            ? app->ui->settings_resume_page : app->page;
        app->ui->content_active = 1;
        /* Storage-backed pages re-read their listing whenever they come
         * forward instead of on every status rebuild. */
        if (app->page == REFERENCE_PAGE_APP_MANAGER)
            app->ui->managed_apps_loaded = 0;
        else if (app->page == REFERENCE_PAGE_FILE_MANAGER)
            app->ui->file_entries_loaded = 0;
    } else {
        app->ui->active_chrome |= (uint8_t)(1u << app->page);
    }
    pxsys_lvgl_remove_flags(app->ui->root, LV_OBJ_FLAG_HIDDEN);
    rebuild(app->ui);
    return PXSYS_STATUS_OK;
}

static pxsys_status_t app_background(void* context, void* instance) {
    app_context_t* app = (app_context_t*)instance;
    (void)context;
    if (app == NULL || !ui_valid(app->ui)) return PXSYS_STATUS_BAD_STATE;
    pxsys_reference_lvgl_t* ui = app->ui;
    if (page_is_content(app->page)) {
        if (!ui->content_active || ui->content_owner != app->page) return PXSYS_STATUS_OK;
        if (app->page == REFERENCE_PAGE_SETTINGS) ui->settings_resume_page = ui->active_page == REFERENCE_PAGE_APP_DETAIL
            ? REFERENCE_PAGE_INPUT_METHOD_APPS : ui->active_page;
        if (app->page == REFERENCE_PAGE_HOME) ui->launcher_editing = ui->launcher_long_pressed = 0;
        ui->content_active = 0;
    } else {
        ui->active_chrome &= (uint8_t)~(1u << app->page);
    }
    rebuild(ui);
    return PXSYS_STATUS_OK;
}

static pxsys_status_t app_event(void* context, void* instance,
                                const pxsys_message_t* event) {
    (void)context;
    (void)instance;
    (void)event;
    return PXSYS_STATUS_OK;
}

static pxsys_back_result_t app_back(void* context, void* instance) {
    app_context_t* app = (app_context_t*)instance;
    (void)context;
    if (app == NULL || !ui_valid(app->ui)) return PXSYS_BACK_UNHANDLED;
    pxsys_reference_lvgl_t* ui = app->ui;
    if (ui->content_active && ui->content_owner == app->page && content_back(ui))
        return PXSYS_BACK_HANDLED;
    if (app->page != REFERENCE_PAGE_HOME) return PXSYS_BACK_UNHANDLED;
    if (ui->launcher_editing) {
        ui->launcher_editing = ui->launcher_long_pressed = 0;
        rebuild(ui);
    }
    return PXSYS_BACK_HANDLED;
}

static void app_stop(void* context, void* instance,
                     pxsys_stop_reason_t reason) {
    (void)context;
    (void)instance;
    (void)reason;
}

static void app_destroy(void* context, void* instance) {
    app_context_t* app = (app_context_t*)instance;
    (void)context;
    if (app == NULL || !ui_valid(app->ui)) return;
    pxsys_reference_lvgl_t* ui = app->ui;
    const bool content = page_is_content(app->page);
    const bool visible = content
        ? ui->content_active && ui->content_owner == app->page
        : (ui->active_chrome & (1u << app->page)) != 0;
    if (content) {
        if (navigation_key_owned_by(ui->rendered_view_key, app->page))
            ui->rendered_view_key = 0;
        for (size_t i = 0; i < REFERENCE_NAVIGATION_STATE_COUNT; ++i)
            if (navigation_key_owned_by(ui->navigation_states[i].view_key, app->page))
                ui->navigation_states[i] = (navigation_state_t){0};
        if (app->page == REFERENCE_PAGE_HOME) {
            launcher_drag_finish(ui, NULL);
            ui->launcher_page = 0;
            ui->launcher_focus_key = 0;
            ui->launcher_editing = ui->launcher_long_pressed = 0;
        } else if (app->page == REFERENCE_PAGE_SETTINGS) {
            ui->settings_resume_page = REFERENCE_PAGE_SETTINGS;
            ui->wifi_input_stage = 0;
            memset(ui->wifi_input_draft, 0, sizeof(ui->wifi_input_draft));
            ui->pending_wifi_ssid[0] = '\0';
        } else if (app->page == REFERENCE_PAGE_FILE_MANAGER) {
            ui->file_path[0] = '\0';
            ui->file_edit_mode = 0;
            ui->file_edit_draft[0] = '\0';
            ui->file_clipboard[0] = '\0';
            ui->file_entries_loaded = 0;
        }
        if (visible) ui->content_active = 0;
    } else {
        ui->active_chrome &= (uint8_t)~(1u << app->page);
    }
    if (visible) rebuild(ui);
}

void pxsys_reference_lvgl_config_init(pxsys_reference_lvgl_config_t* config) {
    if (config == NULL) return;
    memset(config, 0, sizeof(*config));
    config->struct_size = sizeof(*config);
    config->features = PXSYS_REFERENCE_UI_ALL;
    config->max_launcher_apps = 24;
    config->navigation_mode = PXSYS_NAVIGATION_BUTTONS;
    config->animations_enabled = PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS ? 1 : 0;
    config->back_gesture_enabled = 1;
    config->allocator.struct_size = sizeof(config->allocator);
}

static int page_registration_enabled(const pxsys_reference_lvgl_t* ui,
                                     size_t index) {
    static const uint32_t kPageFeatures[REFERENCE_APP_COUNT] = {
        PXSYS_REFERENCE_UI_HOME,
        PXSYS_REFERENCE_UI_SETTINGS,
        PXSYS_REFERENCE_UI_STATUS_BAR,
        PXSYS_REFERENCE_UI_NAVIGATION_BAR,
        PXSYS_REFERENCE_UI_SOUND_SETTINGS,
        PXSYS_REFERENCE_UI_DEVICE_INFO,
        PXSYS_REFERENCE_UI_APP_MANAGER,
        PXSYS_REFERENCE_UI_FILE_MANAGER,
    };
    if (index >= REFERENCE_APP_COUNT ||
        !(ui->features & kPageFeatures[index]))
        return 0;
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    switch ((reference_page_t)index) {
        case REFERENCE_PAGE_DEVICE_INFO:
            return ui->device_info != NULL;
        case REFERENCE_PAGE_APP_MANAGER:
            return ui->app_list != NULL && ui->app_action != NULL;
        case REFERENCE_PAGE_FILE_MANAGER:
            return ui->file_list != NULL;
        case REFERENCE_PAGE_SOUND_SETTINGS:
            return 1;
        default:
            break;
    }
#else
    if (index >= REFERENCE_PAGE_SOUND_SETTINGS) return 0;
#endif
    return 1;
}

static pxsys_status_t register_apps(pxsys_reference_lvgl_t* ui) {
    static const char* const app_ids[] = {
        "system.home", "system.settings", "system.status-bar",
        "system.navigation-bar", "system.sound-settings",
        "system.device-info", "system.app-manager", "system.file-manager"};
    static const char* const names[] = {
        "System Home", "System Settings", "System Status Bar",
        "System Navigation Bar", "Sound & display", "About device",
        "Apps", "File Manager"};
    static const char* const name_resource_keys[] = {
        "app.system-home.name", "app.system-settings.name",
        "app.system-status-bar.name", "app.system-navigation-bar.name",
        "settings.sound", "settings.about", "settings.apps",
        "app.system-file-manager.name"};
    static const char* const descriptions[] = {
        "Standard system launcher", "System and device settings", "", "",
        "Volume and brightness", "PXA version, hardware and storage",
        "Installed applications", "Browse and organize device files"};
    static const char* const description_resource_keys[] = {
        "app.system-home.description", "app.system-settings.description", "",
        "", "settings.sound.detail", "settings.about.detail",
        "settings.apps.detail", "app.system-file-manager.description"};
    static const char* const roles[] = {
        PXSYS_ROLE_HOME, PXSYS_ROLE_SETTINGS, PXSYS_ROLE_STATUS_BAR,
        PXSYS_ROLE_NAVIGATION_BAR, PXSYS_ROLE_SOUND_SETTINGS,
        PXSYS_ROLE_DEVICE_INFO, PXSYS_ROLE_APP_MANAGER,
        PXSYS_ROLE_FILE_MANAGER};
    size_t index;
    for (index = 0; index < REFERENCE_APP_COUNT; ++index) {
        pxsys_app_descriptor_t descriptor = {0};
        pxsys_native_app_t native = {0};
        pxsys_role_candidate_t role = {0};
        pxsys_status_t status;
        snprintf(ui->app_ids[index], sizeof(ui->app_ids[index]), "%s", app_ids[index]);
        memcpy(ui->identities[index].publisher_root, ui->publisher_root,
               PXSYS_PUBLISHER_ROOT_BYTES);
        ui->identities[index].app_id = pxsys_string_from_cstr(ui->app_ids[index]);
        ui->contexts[index].ui = ui;
        ui->contexts[index].page = (reference_page_t)index;
        if (!page_registration_enabled(ui, index)) continue;
        descriptor.struct_size = sizeof(descriptor);
        descriptor.identity = ui->identities[index];
        descriptor.display_name = pxsys_string_from_cstr(names[index]);
        descriptor.description = pxsys_string_from_cstr(descriptions[index]);
        descriptor.resource_namespace =
            pxsys_string_from_cstr(REFERENCE_RESOURCE_NAMESPACE);
        descriptor.display_name_resource_key =
            pxsys_string_from_cstr(name_resource_keys[index]);
        descriptor.description_resource_key =
            pxsys_string_from_cstr(description_resource_keys[index]);
        descriptor.version = pxsys_string_from_cstr("1.0.0");
        descriptor.runtime_id = pxsys_string_from_cstr(PXSYS_NATIVE_RUNTIME_ID);
        descriptor.flags = PXSYS_APP_FLAG_SYSTEM | PXSYS_APP_FLAG_ENABLED |
                           PXSYS_APP_FLAG_SINGLE_INSTANCE;
        if (index == REFERENCE_PAGE_SETTINGS || index == REFERENCE_PAGE_FILE_MANAGER)
            descriptor.flags |= PXSYS_APP_FLAG_LAUNCHER;
        status = pxsys_app_registry_register(
            pxsys_standard_system_apps(ui->system), &descriptor);
        if (status != PXSYS_STATUS_OK) return status;
        ui->apps_registered |= (uint8_t)(1u << index);
        native.struct_size = sizeof(native);
        native.identity = ui->identities[index];
        native.context = &ui->contexts[index];
        native.create = app_create;
        native.start = app_start;
        native.foreground = app_foreground;
        native.background = app_background;
        native.event = app_event;
        native.back = app_back;
        native.stop = app_stop;
        native.destroy = app_destroy;
        status = pxsys_native_runtime_register_app(
            pxsys_standard_system_native_runtime(ui->system), &native);
        if (status != PXSYS_STATUS_OK) return status;
        role.struct_size = sizeof(role);
        role.role_id = pxsys_string_from_cstr(roles[index]);
        role.app = ui->identities[index];
        role.priority = 100;
        status = pxsys_role_candidate_register(
            pxsys_standard_system_roles(ui->system), &role);
        if (status != PXSYS_STATUS_OK) return status;
        ui->roles_registered |= (uint8_t)(1u << index);
    }
    return PXSYS_STATUS_OK;
}

static void unregister_apps(pxsys_reference_lvgl_t* ui) {
    size_t index = REFERENCE_APP_COUNT;
    while (index != 0) {
        index--;
        if (ui->roles_registered & (uint8_t)(1u << index))
            (void)pxsys_role_candidates_unregister(
                pxsys_standard_system_roles(ui->system), &ui->identities[index]);
        if (ui->apps_registered & (uint8_t)(1u << index)) {
            (void)pxsys_native_runtime_unregister_app(
                pxsys_standard_system_native_runtime(ui->system), &ui->identities[index]);
            (void)pxsys_app_registry_unregister(
                pxsys_standard_system_apps(ui->system), &ui->identities[index]);
        }
    }
    ui->apps_registered = 0;
    ui->roles_registered = 0;
}

pxsys_status_t pxsys_reference_lvgl_create(
    const pxsys_reference_lvgl_config_t* config,
    pxsys_reference_lvgl_t** output) {
    pxsys_reference_lvgl_t* ui;
    pxsys_status_t status;
    if (output == NULL) return PXSYS_STATUS_INVALID_ARGUMENT;
    *output = NULL;
    if (config == NULL || config->struct_size < offsetof(pxsys_reference_lvgl_config_t, app_detail) ||
        config->system == NULL || config->parent == NULL ||
        config->max_launcher_apps == 0 ||
        config->max_launcher_apps > SIZE_MAX / sizeof(launcher_item_t) ||
        config->max_launcher_apps > (SIZE_MAX - 1u) / LAUNCHER_ORDER_LINE_MAX ||
        config->navigation_mode > PXSYS_NAVIGATION_GESTURES ||
        !languages_valid(config->languages, config->language_count) ||
        config->allocator.struct_size < sizeof(config->allocator) ||
        config->allocator.allocate == NULL || config->allocator.release == NULL)
        return PXSYS_STATUS_INVALID_ARGUMENT;
    ui = (pxsys_reference_lvgl_t*)config->allocator.allocate(
        config->allocator.context, sizeof(*ui));
    if (ui == NULL) return PXSYS_STATUS_NO_MEMORY;
    memset(ui, 0, sizeof(*ui));
    ui->system = config->system;
    ui->settings_resume_page = REFERENCE_PAGE_SETTINGS;
    ui->allocator = config->allocator;
    ui->parent = config->parent;
    ui->text_font = config->text_font;
    ui->title_font = config->title_font != NULL ? config->title_font
                                                : config->text_font;
    memcpy(ui->fonts, config->fonts, sizeof(ui->fonts));
    ui->font_context = config->font_context;
    ui->resolve_font = config->resolve_font;
    ui->app_icon_context = config->app_icon_context;
    ui->resolve_app_icon = config->resolve_app_icon;
#if LV_USE_SNAPSHOT
    if (config->struct_size >= offsetof(pxsys_reference_lvgl_config_t, launcher_thumbnail_bytes) +
                               sizeof(config->launcher_thumbnail_bytes))
        ui->launcher_thumbnail_bytes = config->launcher_thumbnail_bytes;
    if (config->struct_size >= offsetof(pxsys_reference_lvgl_config_t, launcher_raster) +
                               sizeof(config->launcher_raster))
        ui->launcher_raster = config->launcher_raster;
    if (config->struct_size >= offsetof(pxsys_reference_lvgl_config_t, launcher_page_ready) +
                               sizeof(config->launcher_page_ready)) {
        ui->launcher_preview = config->launcher_preview;
        ui->launcher_page_ready = config->launcher_page_ready;
    }
    if (config->struct_size >= offsetof(pxsys_reference_lvgl_config_t, launcher_pool_bytes) +
                               sizeof(config->launcher_pool_bytes)) {
        ui->launcher_poll = config->launcher_poll;
        ui->launcher_pool_bytes = config->launcher_pool_bytes;
    }
#endif
    ui->app_metadata_context = config->app_metadata_context;
    ui->resolve_app_metadata = config->resolve_app_metadata;
    ui->content_insets_context = config->content_insets_context;
    ui->content_insets_changed = config->content_insets_changed;
    ui->languages = config->language_count == 0 ? reference_languages
                                                 : config->languages;
    ui->language_count = config->language_count == 0
                             ? sizeof(reference_languages) /
                                   sizeof(reference_languages[0])
                             : config->language_count;
    ui->input_method_context = config->input_method_context;
    ui->input_method_list = config->input_method_list;
    ui->input_method_select = config->input_method_select;
    ui->input_method_preferences = config->input_method_preferences;
    ui->input_method_managed = config->input_method_managed;
    ui->input_method_focus = config->input_method_focus;
    ui->wallpaper_source = config->wallpaper_source;
    if (ui->fonts[PXSYS_TYPOGRAPHY_BODY] == NULL)
        ui->fonts[PXSYS_TYPOGRAPHY_BODY] = ui->text_font;
    if (ui->fonts[PXSYS_TYPOGRAPHY_TITLE] == NULL)
        ui->fonts[PXSYS_TYPOGRAPHY_TITLE] = ui->title_font;
    ui->features = config->features;
    ui->max_launcher_apps = config->max_launcher_apps;
    ui->navigation_mode = config->navigation_mode;
    ui->back_gesture_enabled = config->back_gesture_enabled ? 1 : 0;
    ui->back_gesture_edge_width = config->back_gesture_edge_width;
    ui->back_gesture_context = config->back_gesture_context;
    ui->back_gesture = config->back_gesture;
    ui->device_info_context = config->device_info_context;
    ui->device_info = config->device_info;
    ui->app_manager_context = config->app_manager_context;
    ui->app_list = config->app_list;
    ui->app_action = config->app_action;
    if (config->struct_size >= offsetof(pxsys_reference_lvgl_config_t, interrupt_launch_animation))
        ui->app_detail = config->app_detail;
    ui->launcher_order_context = config->launcher_order_context;
    ui->launcher_order_save = config->launcher_order_save;
    ui->launcher_order_capacity = LV_MAX(4096u,
        config->max_launcher_apps * LAUNCHER_ORDER_LINE_MAX + 1u);
    if (config->launcher_order_load != NULL && (ui->features & PXSYS_REFERENCE_UI_HOME)) {
        ui->launcher_order = ui->allocator.allocate(ui->allocator.context,
                                                    ui->launcher_order_capacity);
        if (ui->launcher_order != NULL) {
            ui->launcher_order[0] = '\0';
            if (config->launcher_order_load(config->launcher_order_context,
                                             ui->launcher_order, ui->launcher_order_capacity)) {
                ui->launcher_order[ui->launcher_order_capacity - 1u] = '\0';
            } else {
                ui->allocator.release(ui->allocator.context, ui->launcher_order);
                ui->launcher_order = NULL;
            }
        }
    }
    ui->file_manager_context = config->file_manager_context;
    ui->file_list = config->file_list;
    if (config->struct_size >= offsetof(pxsys_reference_lvgl_config_t, file_default_save) + sizeof(config->file_default_save)) {
        ui->file_default_load = config->file_default_load;
        ui->file_default_save = config->file_default_save;
    }
    ui->file_action = config->file_action;
    ui->file_install = config->file_install;
    ui->file_size = config->file_size;
    if (config->struct_size >= offsetof(pxsys_reference_lvgl_config_t, app_data_size) + sizeof(config->app_data_size))
        ui->app_data_size = config->app_data_size;
    if (config->struct_size >= offsetof(pxsys_reference_lvgl_config_t, file_modified) + sizeof(config->file_modified))
        ui->file_modified = config->file_modified;
    ui->idle_policy = config->idle_policy;
    ui->idle_context = config->idle_context;
    ui->idle_save = config->idle_save;
    ui->idle_dim = config->idle_dim;
    ui->idle_lock = config->idle_lock;
    ui->memory_info_context = config->memory_info_context;
    ui->memory_info = config->memory_info;
    ui->preview_overlay_context = config->preview_overlay_context;
    ui->preview_overlay = config->preview_overlay;
    ui->application_presentation_context = config->application_presentation_context;
    ui->capture_application = config->capture_application;
    ui->application_presentation_changed = config->application_presentation_changed;
    if (config->struct_size >= offsetof(pxsys_reference_lvgl_config_t, capture_task_preview))
        ui->interrupt_launch_animation = config->interrupt_launch_animation;
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    if (config->struct_size >= offsetof(pxsys_reference_lvgl_config_t, file_default_load))
        ui->capture_task_preview = config->capture_task_preview;
#endif
    ui->system_overlay_context = config->system_overlay_context;
    ui->system_overlay_changed = config->system_overlay_changed;
    ui->system_overlay_objects_context = config->system_overlay_objects_context;
    ui->system_overlay_objects_changed = config->system_overlay_objects_changed;
    ui->performance_context = config->performance_context;
    ui->performance_get = config->performance_get;
    ui->pxadb_lan_endpoint = config->pxadb_lan_endpoint;
    ui->performance_set = config->performance_set;
    ui->developer_unlocked = !PXSYS_REFERENCE_UI_HIDE_DEVELOPER_OPTIONS;
    ui->wifi_context = config->wifi_context;
    ui->wifi_scan = config->wifi_scan;
    ui->wifi_scan_start = config->wifi_scan_start;
    if (config->struct_size >= offsetof(pxsys_reference_lvgl_config_t, wifi_details) + sizeof(config->wifi_details)) {
        ui->wifi_scan_on_open = config->wifi_scan_on_open;
        ui->wifi_details = config->wifi_details;
    }
    ui->wifi_connect = config->wifi_connect;
#if REFERENCE_BT_SETTINGS
    if (config->struct_size >= offsetof(pxsys_reference_lvgl_config_t, bluetooth) + sizeof(config->bluetooth) &&
        config->bluetooth != NULL && config->bluetooth->read != NULL &&
        config->bluetooth->scan_start != NULL && config->bluetooth->scan_stop != NULL)
        ui->bluetooth = config->bluetooth;
#endif
    if (config->struct_size >= offsetof(pxsys_reference_lvgl_config_t, wifi_connect_saved) + sizeof(config->wifi_connect_saved))
        ui->wifi_connect_saved = config->wifi_connect_saved;
    if (config->struct_size >= offsetof(pxsys_reference_lvgl_config_t, screenshot_result) +
                               sizeof(config->screenshot_result)) {
        ui->screenshot_context = config->screenshot_context;
        ui->screenshot_start = config->screenshot_start;
        ui->screenshot_result = config->screenshot_result;
    }
    if (config->struct_size >= offsetof(pxsys_reference_lvgl_config_t, wifi_join_target) + sizeof(config->wifi_join_target))
        ui->wifi_join_target = config->wifi_join_target;
    if (config->struct_size >= offsetof(pxsys_reference_lvgl_config_t, wifi_join_status) + sizeof(config->wifi_join_status))
        ui->wifi_join_status = config->wifi_join_status;
    ui->wifi_current = config->wifi_current;
    ui->wifi_saved_list = config->wifi_saved_list;
    ui->wifi_forget = config->wifi_forget;
#if PXA_ENABLE_PERMISSIONS
    ui->app_permission_context = config->app_permission_context;
    ui->app_permission_list = config->app_permission_list;
    ui->app_permission_set = config->app_permission_set;
#endif
    ui->animations_enabled =
        PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS && config->animations_enabled;
    memcpy(ui->publisher_root, config->publisher_root,
           PXSYS_PUBLISHER_ROOT_BYTES);
    ui->magic = REFERENCE_MAGIC;
    ui->root = lv_obj_create(ui->parent);
    style_plain(ui->root);
    if (ui->features & PXSYS_REFERENCE_UI_NOTIFICATION_SHADE)
        ui->notification_refresh_hook = lv_display_add_event_cb(
            lv_obj_get_display(ui->root), notification_refresh_event,
            LV_EVENT_REFR_START, ui) != NULL;
    lv_obj_add_event_cb(ui->root, page_background_draw,
                        LV_EVENT_DRAW_MAIN | LV_EVENT_PREPROCESS, ui);
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    ui->app_ime_timer = lv_timer_create(app_input_method_poll, 200, ui);
#endif
    ui->status_refresh_timer = lv_timer_create(status_refresh_poll, 50, ui);
    if (idle_policy_valid(&ui->idle_policy))
        ui->idle_timer = lv_timer_create(idle_policy_poll, 500, ui);
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    ui->wifi_scan_timer = lv_timer_create(wifi_scan_poll, 125, ui);
    if (ui->wifi_scan_timer != NULL) lv_timer_pause(ui->wifi_scan_timer);
#endif
    /* The transparent system-chrome root sits above application surfaces.
     * Only its concrete bars and overlays may participate in hit testing. */
    pxsys_lvgl_remove_flags(ui->root, LV_OBJ_FLAG_CLICKABLE);
    pxsys_lvgl_add_flags(ui->root, LV_OBJ_FLAG_HIDDEN);
    ui->display.struct_size = sizeof(ui->display);
    status = pxsys_display_service_get(
        pxsys_standard_system_display(ui->system), &ui->display);
    if (status != PXSYS_STATUS_OK) goto failed;
    ui->theme.struct_size = sizeof(ui->theme);
    status = pxsys_theme_service_get(
        pxsys_standard_system_theme(ui->system), &ui->theme);
    if (status != PXSYS_STATUS_OK) goto failed;
    ui->system_status.struct_size = sizeof(ui->system_status);
    status = pxsys_system_status_service_get(
        pxsys_standard_system_status(ui->system), &ui->system_status);
    if (status != PXSYS_STATUS_OK) goto failed;
    ui->window.struct_size = sizeof(ui->window);
    status = pxsys_window_service_get(
        pxsys_standard_system_window(ui->system), &ui->window);
    if (status != PXSYS_STATUS_OK) goto failed;
    status = pxsys_resource_catalog_register(
        pxsys_standard_system_resources(ui->system), &reference_catalog_en);
    if (status != PXSYS_STATUS_OK && status != PXSYS_STATUS_ALREADY_EXISTS)
        goto failed;
    ui->resource_catalog_en_registered = status == PXSYS_STATUS_OK;
    status = pxsys_resource_catalog_register(
        pxsys_standard_system_resources(ui->system), &reference_catalog_zh);
    if (status != PXSYS_STATUS_OK && status != PXSYS_STATUS_ALREADY_EXISTS)
        goto failed;
    ui->resource_catalog_zh_registered = status == PXSYS_STATUS_OK;
    ui->locale.struct_size = sizeof(ui->locale);
    status = pxsys_locale_service_get(
        pxsys_standard_system_locale(ui->system), &ui->locale);
    if (status != PXSYS_STATUS_OK) goto failed;
    status = register_apps(ui);
    if (status != PXSYS_STATUS_OK) goto failed;
    status = pxsys_display_service_subscribe(
        pxsys_standard_system_display(ui->system), ui, display_changed);
    if (status != PXSYS_STATUS_OK) goto failed;
    ui->display_subscribed = 1;
    status = pxsys_theme_service_subscribe(
        pxsys_standard_system_theme(ui->system), ui, theme_changed);
    if (status != PXSYS_STATUS_OK) goto failed;
    ui->theme_subscribed = 1;
    status = pxsys_locale_service_subscribe(
        pxsys_standard_system_locale(ui->system), ui, locale_changed);
    if (status != PXSYS_STATUS_OK) goto failed;
    ui->locale_subscribed = 1;
    status = pxsys_system_status_service_subscribe(
        pxsys_standard_system_status(ui->system), ui, system_status_changed);
    if (status != PXSYS_STATUS_OK) goto failed;
    ui->status_subscribed = 1;
    status = pxsys_window_service_subscribe(
        pxsys_standard_system_window(ui->system), ui, window_changed);
    if (status != PXSYS_STATUS_OK) goto failed;
    ui->window_subscribed = 1;
    status = pxsys_toast_service_subscribe(
        pxsys_standard_system_toasts(ui->system), ui, toast_posted);
    if (status != PXSYS_STATUS_OK) goto failed;
    ui->toast_subscribed = 1;
    *output = ui;
    return PXSYS_STATUS_OK;

failed:
    (void)pxsys_reference_lvgl_destroy(ui);
    return status;
}

pxsys_status_t pxsys_reference_lvgl_start(pxsys_reference_lvgl_t* ui) {
    pxsys_intent_t intent = {0};
    pxsys_instance_ref_t instance;
    pxsys_status_t status;
    if (!ui_valid(ui)) return PXSYS_STATUS_INVALID_ARGUMENT;
    /* All three roles are started synchronously before the first frame.
     * Build their combined tree once instead of reopening every launcher
     * icon for the intermediate home/status/navigation configurations. */
    ui->started = 1;
    ++ui->rebuild_suspended;
    if (ui->features & PXSYS_REFERENCE_UI_HOME) {
        status = pxsys_reference_lvgl_home(ui);
        if (status != PXSYS_STATUS_OK && status != PXSYS_STATUS_PENDING)
            goto finished;
    }
    intent.struct_size = sizeof(intent);
    intent.action = pxsys_string_from_cstr("system.intent.main");
    if (ui->features & PXSYS_REFERENCE_UI_STATUS_BAR) {
        status = pxsys_role_host_start(
            pxsys_standard_system_role_host(ui->system), NULL,
            pxsys_string_from_cstr(PXSYS_ROLE_STATUS_BAR), &intent, &instance);
        if (status != PXSYS_STATUS_OK && status != PXSYS_STATUS_PENDING)
            goto finished;
    }
    if (ui->features & PXSYS_REFERENCE_UI_NAVIGATION_BAR) {
        status = pxsys_role_host_start(
            pxsys_standard_system_role_host(ui->system), NULL,
            pxsys_string_from_cstr(PXSYS_ROLE_NAVIGATION_BAR), &intent, &instance);
        if (status != PXSYS_STATUS_OK && status != PXSYS_STATUS_PENDING)
            goto finished;
    }
    status = PXSYS_STATUS_OK;
finished:
    rebuild_resume(ui);
    return status;
}

pxsys_status_t pxsys_reference_lvgl_home(pxsys_reference_lvgl_t* ui) {
    if (!ui_valid(ui)) return PXSYS_STATUS_INVALID_ARGUMENT;
    if (ui->locked) return PXSYS_STATUS_DENIED;
    if (!(ui->features & PXSYS_REFERENCE_UI_HOME))
        return PXSYS_STATUS_NOT_FOUND;
    if (ui->interrupt_launch_animation != NULL) ui->interrupt_launch_animation();
    if (task_switcher_is_open(ui)) close_task_switcher(ui);
    if (ui->notification_shade_open) close_notification_shade(ui);
    capture_current_task(ui, 0);
    application_scale_reset(ui);
    const bool was_editing = ui->launcher_editing != 0;
    ui->launcher_editing = 0;
    ui->launcher_long_pressed = 0;
    if (was_editing) {
        ++ui->rebuild_suspended;
        rebuild(ui);
    }
    const pxsys_status_t status = open_role(ui, PXSYS_ROLE_HOME);
    if (was_editing) rebuild_resume(ui);
    return status;
}

void pxsys_reference_lvgl_refresh_apps(pxsys_reference_lvgl_t* ui) {
    if (!ui_valid(ui)) return;
#if LV_USE_SNAPSHOT
    launcher_discard_thumbnails(ui);
#endif
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    prune_task_previews(ui);
    schedule_task_switcher_refresh(ui);
#endif
    ui->managed_apps_loaded = 0;
    if (!ui->content_active) return;
    if (ui->active_page == REFERENCE_PAGE_APP_DETAIL) ui->active_page = app_detail_parent(ui);
    if (ui->active_page == REFERENCE_PAGE_HOME || ui->active_page == REFERENCE_PAGE_APP_MANAGER ||
        ui->active_page == REFERENCE_PAGE_INPUT_METHOD || ui->active_page == REFERENCE_PAGE_INPUT_METHOD_APPS) {
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
        page_close_dialogs(ui);
#endif
        rebuild(ui);
    }
}

pxsys_status_t pxsys_reference_lvgl_set_navigation_mode(
    pxsys_reference_lvgl_t* ui, pxsys_navigation_mode_t mode) {
    if (!ui_valid(ui) || mode > PXSYS_NAVIGATION_GESTURES)
        return PXSYS_STATUS_INVALID_ARGUMENT;
    if (ui->navigation_mode != mode) {
        ui->navigation_mode = mode;
        rebuild(ui);
    }
    return PXSYS_STATUS_OK;
}

pxsys_status_t pxsys_reference_lvgl_set_animations_enabled(
    pxsys_reference_lvgl_t* ui, bool enabled) {
    if (!ui_valid(ui)) return PXSYS_STATUS_INVALID_ARGUMENT;
#if PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
    ui->animations_enabled = enabled ? 1 : 0;
    if (!enabled) {
        pxa_lvgl_label_motion_stop(&ui->settings_title_motion);
        pxa_lvgl_motion_finish(&ui->navigation_back_motion);
        pxa_lvgl_motion_finish(&ui->application_restore_motion);
        pxa_lvgl_motion_finish(&ui->toast_motion.timeline);
        pxa_lvgl_motion_finish(&ui->volume_osd_motion.timeline);
        pxa_lvgl_motion_finish(&ui->notification_settle_motion);
        if (ui->lock_screen != NULL) {
            pxa_lvgl_motion_cancel(&ui->lock_return_motion);
            lock_gesture_set(ui, 0);
            ui->lock_drag_origin = 0;
        }
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
        pxa_lvgl_motion_finish(&ui->task_transition_motion);
#endif
    }
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    if (!enabled) page_dialog_finish_motion(ui);
#endif
#else
    (void)enabled;
    ui->animations_enabled = 0;
#endif
    return PXSYS_STATUS_OK;
}

bool pxsys_reference_lvgl_animations_enabled(
    const pxsys_reference_lvgl_t* ui) {
    return ui_valid(ui) && ui->animations_enabled;
}

bool pxsys_reference_lvgl_dismiss_overlay(pxsys_reference_lvgl_t* ui) {
    if (!ui_valid(ui)) return false;
    if (ui->power_menu != NULL) {
        pxsys_reference_lvgl_hide_power_menu(ui);
        return true;
    }
    if (ui->locked) return true;
    if (task_switcher_is_open(ui)) {
        close_task_switcher(ui);
        return true;
    }
    if (notification_shade_visible(ui)) {
        if (ui->notification_shade_open) settle_notification_shade(ui, 0);
        return true;
    }
    if (has_transient_chrome(ui) &&
        !(ui->transient_revealed & CHROME_REVEALED_TRANSIENT)) {
        reveal_transient_chrome(ui);
        return true;
    }
    return false;
}

pxsys_status_t pxsys_reference_lvgl_open_with(pxsys_reference_lvgl_t* ui,
    pxsys_instance_ref_t source,const char* path,uint64_t epoch) {
    return pxsys_reference_lvgl_view_file(ui,source,path,epoch,true);
}

pxsys_status_t pxsys_reference_lvgl_view_file(pxsys_reference_lvgl_t* ui,
    pxsys_instance_ref_t source,const char* path,uint64_t epoch,bool choose) {
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    if (!ui_valid(ui) || !path || path[0]!='/' || !epoch) return PXSYS_STATUS_INVALID_ARGUMENT;
    if (ui->locked || ui->content_active || task_switcher_is_open(ui) || ui->power_menu ||
        notification_shade_visible(ui) || ui->app_ime) return PXSYS_STATUS_DENIED;
    if (ui->app_dialog || ui->confirm_dialog) return PXSYS_STATUS_BUSY;
    const char* leaf=strrchr(path,'/')+1;
    if (!*leaf || strlen(leaf)>=sizeof(ui->file_selected.name) ||
        strlen(path)>=sizeof(ui->file_selected.path)) return PXSYS_STATUS_INVALID_ARGUMENT;
    strcpy(ui->file_selected.name,leaf);
    strcpy(ui->file_selected.path,path);
    const pxsys_status_t status = open_file(ui,&ui->file_selected,choose,epoch);
    if (status != PXSYS_STATUS_PENDING) return status;
    ui->chooser_source=source;
    ui->chooser_epoch=epoch;
    lv_obj_set_parent(ui->app_dialog,lv_layer_top());
    lv_obj_move_foreground(ui->app_dialog);
    update_system_overlay(ui);
    return PXSYS_STATUS_OK;
#else
    (void)ui; (void)source; (void)path; (void)epoch; (void)choose;
    return PXSYS_STATUS_UNSUPPORTED;
#endif
}

pxsys_status_t pxsys_reference_lvgl_back(pxsys_reference_lvgl_t* ui) {
    if (!ui_valid(ui)) return PXSYS_STATUS_INVALID_ARGUMENT;
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    if (ui->app_ime != NULL && !ui->locked && ui->power_menu == NULL &&
        !task_switcher_is_open(ui) && !notification_shade_visible(ui)) {
        app_input_method_close(ui);
        return PXSYS_STATUS_OK;
    }
#endif
    navigation_back(ui);
    return PXSYS_STATUS_OK;
}

pxsys_status_t pxsys_reference_lvgl_show_recents(pxsys_reference_lvgl_t* ui) {
    if (!ui_valid(ui)) return PXSYS_STATUS_INVALID_ARGUMENT;
    if (ui->locked) return PXSYS_STATUS_DENIED;
    if (task_switcher_is_open(ui)) close_task_switcher(ui);
    else open_task_switcher(ui);
    return PXSYS_STATUS_OK;
}

lv_obj_t* pxsys_reference_lvgl_key_navigation_scope(pxsys_reference_lvgl_t* ui) {
    if (!ui_valid(ui)) return NULL;
    if (ui->power_menu != NULL) return ui->power_menu;
    if (ui->locked) return ui->lock_screen;
    if (task_switcher_is_open(ui)) return ui->task_switcher;
    if (notification_shade_visible(ui)) return ui->notification_panel;
    if (ui->app_ime != NULL && !lv_obj_is_hidden(ui->app_ime)) return ui->app_ime;
    if (ui->confirm_dialog != NULL) return ui->confirm_dialog;
    if (ui->app_dialog != NULL) return ui->app_dialog;
    if (ui->content_active && ui->active_page == REFERENCE_PAGE_FILE_MANAGER)
        return navigation_page_root(ui);
    /* Input adapters can detach their group while consuming the held Back or
     * Home key after the page has already returned. Reattach its remembered
     * target before the adapter recollects controls; never override live focus. */
    if (ui->content_active && ui->active_page == REFERENCE_PAGE_HOME &&
        ui->rendered_view_key == (uint32_t)REFERENCE_PAGE_HOME + 1u) {
        lv_group_t* group = navigation_keypad_group(ui);
        if (group != NULL && launcher_materialize_all(ui) &&
            lv_group_get_obj_count(group) == 0)
            navigation_state_restore(ui);
    }
    return NULL;
}

lv_obj_t* pxsys_reference_lvgl_launcher_focus_scope(pxsys_reference_lvgl_t* ui) {
    return pxsys_reference_lvgl_is_launcher_visible(ui) ? ui->content : NULL;
}

pxsys_status_t pxsys_reference_lvgl_key_activate(pxsys_reference_lvgl_t* ui,
                                               lv_obj_t* object) {
    if (!ui_valid(ui) || object == NULL) return PXSYS_STATUS_INVALID_ARGUMENT;
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    if (ui->app_ime_timer != NULL && lv_obj_has_class(object, &lv_textarea_class)) {
        ui->key_text_activation = object;
        app_input_method_poll(ui->app_ime_timer);
        ui->key_text_activation = NULL;
        return PXSYS_STATUS_OK;
    }
#endif
    return PXSYS_STATUS_UNSUPPORTED;
}

pxsys_status_t pxsys_reference_lvgl_set_locked(pxsys_reference_lvgl_t* ui,
                                               bool locked) {
    if (!ui_valid(ui)) return PXSYS_STATUS_INVALID_ARGUMENT;
    if ((ui->locked != 0) == locked) {
        if (locked) lock_screen_refresh(ui);
        return PXSYS_STATUS_OK;
    }
    if (locked) {
        close_task_switcher(ui);
        close_notification_shade(ui);
        if (!lock_screen_create(ui)) return PXSYS_STATUS_NO_MEMORY;
        ui->locked = 1;
        ui->gamepad_consuming = ui->gamepad_buttons != 0;
    } else {
        ui->locked = 0;
        lock_screen_destroy(ui);
        /* Unlocking starts a fresh idle interval, including unlocks requested
         * outside the input driver. Restore brightness before leaving dim state. */
        lv_display_trigger_activity(lv_obj_get_display(ui->root));
        ui->idle_lock_triggered = 0;
        if (ui->idle_dimmed) {
            ui->idle_dimmed = 0;
            if (ui->idle_dim != NULL)
                ui->idle_dim(ui->idle_context, false, ui->idle_policy.dim_percent);
        }
    }
    if (ui->lock_changed != NULL)
        ui->lock_changed(ui->lock_changed_context, locked);
    return PXSYS_STATUS_OK;
}

bool pxsys_reference_lvgl_is_locked(const pxsys_reference_lvgl_t* ui) {
    return ui_valid(ui) && ui->locked;
}

bool pxsys_reference_lvgl_is_system_page_visible(const pxsys_reference_lvgl_t* ui) {
    return ui_valid(ui) && !ui->locked && ui->content_active &&
           ui->rendered_view_key != 0;
}

bool pxsys_reference_lvgl_is_launcher_visible(const pxsys_reference_lvgl_t* ui) {
    return pxsys_reference_lvgl_is_system_page_visible(ui) &&
        ui->rendered_view_key == (uint32_t)REFERENCE_PAGE_HOME + 1u;
}

bool pxsys_reference_lvgl_handle_gamepad(pxsys_reference_lvgl_t* ui,
                                        uint32_t buttons) {
    bool consumed;
    if (!ui_valid(ui)) return false;
    consumed = ui->locked || ui->gamepad_consuming;
    ui->gamepad_buttons = buttons;
    if (ui->locked && buttons != 0 && !ui->gamepad_consuming)
        (void)pxsys_reference_lvgl_set_locked(ui, false);
    /* Keep consuming when more buttons join the unlock sequence. The release
     * report is consumed too, so START cannot open Recents after unlocking. */
    ui->gamepad_consuming = consumed && buttons != 0;
    return consumed;
}

pxsys_status_t pxsys_reference_lvgl_set_lock_changed_callback(
    pxsys_reference_lvgl_t* ui, void* context,
    pxsys_reference_lvgl_lock_changed_fn callback) {
    if (!ui_valid(ui)) return PXSYS_STATUS_INVALID_ARGUMENT;
    ui->lock_changed_context = context;
    ui->lock_changed = callback;
    return PXSYS_STATUS_OK;
}

pxsys_status_t pxsys_reference_lvgl_set_power_action_callback(
    pxsys_reference_lvgl_t* ui, void* context,
    pxsys_reference_lvgl_power_action_fn callback) {
    if (!ui_valid(ui)) return PXSYS_STATUS_INVALID_ARGUMENT;
    ui->power_action_context = context;
    ui->power_action = callback;
    return PXSYS_STATUS_OK;
}

pxsys_status_t pxsys_reference_lvgl_set_power_menu_changed_callback(
    pxsys_reference_lvgl_t* ui, void* context,
    pxsys_reference_lvgl_lock_changed_fn callback) {
    if (!ui_valid(ui)) return PXSYS_STATUS_INVALID_ARGUMENT;
    ui->power_menu_changed_context = context;
    ui->power_menu_changed = callback;
    return PXSYS_STATUS_OK;
}

pxsys_status_t pxsys_reference_lvgl_show_power_menu(
    pxsys_reference_lvgl_t* ui) {
    if (!ui_valid(ui)) return PXSYS_STATUS_INVALID_ARGUMENT;
    close_task_switcher(ui);
    close_notification_shade(ui);
    return power_menu_create(ui) ? PXSYS_STATUS_OK : PXSYS_STATUS_NO_MEMORY;
}

void pxsys_reference_lvgl_hide_power_menu(pxsys_reference_lvgl_t* ui) {
    if (!ui_valid(ui) || ui->power_menu == NULL) return;
    lv_obj_delete(ui->power_menu);
    ui->power_menu = NULL;
    if (ui->power_menu_changed != NULL)
        ui->power_menu_changed(ui->power_menu_changed_context, false);
}

bool pxsys_reference_lvgl_power_menu_visible(
    const pxsys_reference_lvgl_t* ui) {
    return ui_valid(ui) && ui->power_menu != NULL;
}

pxsys_status_t pxsys_reference_lvgl_destroy(pxsys_reference_lvgl_t* ui) {
    pxsys_allocator_t allocator;
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    size_t preview_index;
#endif
    if (!ui_valid(ui)) return PXSYS_STATUS_INVALID_ARGUMENT;
    if (ui->started) {
        ++ui->rebuild_suspended;
        pxsys_status_t status = pxsys_task_manager_finish_all(
            pxsys_standard_system_tasks(ui->system), PXSYS_STOP_SHUTDOWN);
        if (status == PXSYS_STATUS_OK) {
            pxsys_role_host_t* host = pxsys_standard_system_role_host(ui->system);
            if (ui->features & PXSYS_REFERENCE_UI_NAVIGATION_BAR) {
                status = pxsys_role_host_stop(host, pxsys_string_from_cstr(PXSYS_ROLE_NAVIGATION_BAR),
                                              PXSYS_STOP_SHUTDOWN);
                if (status == PXSYS_STATUS_NOT_FOUND) status = PXSYS_STATUS_OK;
            }
            if (status == PXSYS_STATUS_OK && (ui->features & PXSYS_REFERENCE_UI_STATUS_BAR)) {
                status = pxsys_role_host_stop(host, pxsys_string_from_cstr(PXSYS_ROLE_STATUS_BAR),
                                              PXSYS_STOP_SHUTDOWN);
                if (status == PXSYS_STATUS_NOT_FOUND) status = PXSYS_STATUS_OK;
            }
        }
        if (status != PXSYS_STATUS_OK) {
            rebuild_resume(ui);
            return status;
        }
        --ui->rebuild_suspended;
    }
    navigation_back_tap_clear(ui);
    close_task_switcher(ui);
    application_scale_reset(ui);
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    if (ui->app_ime != NULL) app_input_method_close(ui);
#endif
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    if (ui->chooser_epoch) page_close_dialogs(ui);
#endif
    if (ui->idle_timer != NULL) lv_timer_delete(ui->idle_timer);
    if (ui->idle_dimmed && ui->idle_dim != NULL)
        ui->idle_dim(ui->idle_context, false, ui->idle_policy.dim_percent);
    if (ui->file_size != NULL)
        (void)ui->file_size(ui->file_manager_context, NULL, NULL, NULL);
    if (ui->system_overlay_visible && ui->system_overlay_changed != NULL)
        ui->system_overlay_changed(ui->system_overlay_context, false);
    if (ui->system_overlay_objects_changed != NULL)
        ui->system_overlay_objects_changed(
            ui->system_overlay_objects_context, NULL, 0);
    if (ui->content_insets_changed != NULL)
        ui->content_insets_changed(ui->content_insets_context, 0, 0);
    (void)lv_async_call_cancel(rebuild_async, ui);
    (void)lv_async_call_cancel(refresh_task_switcher_async, ui);
    (void)lv_async_call_cancel(release_closed_task_switcher, ui);
    if (ui->toast_subscribed)
        (void)pxsys_toast_service_unsubscribe(
            pxsys_standard_system_toasts(ui->system), ui, toast_posted);
    if (ui->window_subscribed)
        (void)pxsys_window_service_unsubscribe(
            pxsys_standard_system_window(ui->system), ui, window_changed);
    if (ui->status_subscribed)
        (void)pxsys_system_status_service_unsubscribe(
            pxsys_standard_system_status(ui->system), ui,
            system_status_changed);
    if (ui->theme_subscribed)
        (void)pxsys_theme_service_unsubscribe(
            pxsys_standard_system_theme(ui->system), ui, theme_changed);
    if (ui->locale_subscribed)
        (void)pxsys_locale_service_unsubscribe(
            pxsys_standard_system_locale(ui->system), ui, locale_changed);
    if (ui->display_subscribed)
        (void)pxsys_display_service_unsubscribe(
            pxsys_standard_system_display(ui->system), ui, display_changed);
    unregister_apps(ui);
    if (ui->resource_catalog_zh_registered)
        (void)pxsys_resource_catalog_unregister(
            pxsys_standard_system_resources(ui->system),
            &reference_catalog_zh);
    if (ui->resource_catalog_en_registered)
        (void)pxsys_resource_catalog_unregister(
            pxsys_standard_system_resources(ui->system),
            &reference_catalog_en);
    if (ui->app_ime_timer != NULL) lv_timer_delete(ui->app_ime_timer);
    if (ui->status_refresh_timer != NULL) lv_timer_delete(ui->status_refresh_timer);
#if REFERENCE_BT_SETTINGS
    bluetooth_page_close(ui);
#endif
    if (ui->wifi_scan_timer != NULL) lv_timer_delete(ui->wifi_scan_timer);
    if (ui->file_size_timer != NULL) lv_timer_delete(ui->file_size_timer);
    if (ui->toast_timer != NULL) lv_timer_delete(ui->toast_timer);
    if (ui->volume_osd_timer != NULL) lv_timer_delete(ui->volume_osd_timer);
    if (ui->transient_timer != NULL) lv_timer_delete(ui->transient_timer);
    pxsys_reference_lvgl_hide_power_menu(ui);
    lock_screen_destroy(ui);
    if (ui->toast != NULL) lv_obj_delete(ui->toast);
    if (ui->volume_osd != NULL) lv_obj_delete(ui->volume_osd);
    if (ui->notification_shade != NULL) lv_obj_delete(ui->notification_shade);
#if PXSYS_REFERENCE_UI_TASK_SWITCHER == PXSYS_TASK_SWITCHER_CARDS && LV_USE_SNAPSHOT
    stop_task_preview_timer(ui);
    for (preview_index = 0; preview_index < PXSYS_REFERENCE_UI_TASK_PREVIEW_COUNT; ++preview_index)
        release_task_preview(ui, &ui->task_previews[preview_index]);
#endif
    delete_task_switcher(ui);
    if (ui->recent_history != NULL) ui->allocator.release(ui->allocator.context, ui->recent_history);
    launcher_drag_finish(ui, NULL);
    if (ui->notification_refresh_hook)
        lv_display_remove_event_cb_with_user_data(lv_obj_get_display(ui->root),
                                                   notification_refresh_event, ui);
    screenshot_clear(ui);
    if (ui->root != NULL) lv_obj_delete(ui->root);
#if PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
    release_settings_list_view(ui);
    release_file_entries(ui);
#endif
    release_settings_row_styles(ui);
    release_managed_apps(ui);
#if LV_USE_SNAPSHOT
    launcher_discard_thumbnails(ui);
#endif
    release_launcher_icons(ui);
    allocator = ui->allocator;
    ui->magic = 0;
    if (ui->launcher_order != NULL) allocator.release(allocator.context, ui->launcher_order);
    allocator.release(allocator.context, ui);
    return PXSYS_STATUS_OK;
}
