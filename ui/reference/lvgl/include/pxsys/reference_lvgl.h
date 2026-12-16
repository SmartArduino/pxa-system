#ifndef PXSYS_REFERENCE_LVGL_H
#define PXSYS_REFERENCE_LVGL_H

#include <stdint.h>
#include <stddef.h>

#include "lvgl.h"
#include "pxsys/app_metadata.h"
#include "pxsys/bluetooth.h"
#include "pxsys/standard_system.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PXSYS_REFERENCE_UI_HOME UINT32_C(1)
#define PXSYS_REFERENCE_UI_SETTINGS UINT32_C(2)
#define PXSYS_REFERENCE_UI_STATUS_BAR UINT32_C(4)
#define PXSYS_REFERENCE_UI_NAVIGATION_BAR UINT32_C(8)
#define PXSYS_REFERENCE_UI_NOTIFICATION_SHADE UINT32_C(16)
#define PXSYS_REFERENCE_UI_WALLPAPER UINT32_C(32)
/* Built-in Settings pages, appended so existing values stay stable. */
#define PXSYS_REFERENCE_UI_SOUND_SETTINGS UINT32_C(64)
#define PXSYS_REFERENCE_UI_DEVICE_INFO UINT32_C(128)
#define PXSYS_REFERENCE_UI_APP_MANAGER UINT32_C(256)
#define PXSYS_REFERENCE_UI_FILE_MANAGER UINT32_C(512)
#define PXSYS_REFERENCE_UI_ALL UINT32_C(1023)

typedef enum {
    PXSYS_NAVIGATION_BUTTONS = 0,
    PXSYS_NAVIGATION_GESTURES,
} pxsys_navigation_mode_t;

typedef const lv_font_t* (*pxsys_reference_lvgl_resolve_font_fn)(
    void* context, pxsys_typography_role_t role, uint16_t requested_px,
    const pxsys_locale_snapshot_t* locale);

typedef void (*pxsys_reference_lvgl_overlay_objects_fn)(
    void* context, lv_obj_t* const* objects, size_t count);

typedef void (*pxsys_reference_lvgl_release_icon_fn)(void* context);

typedef struct {
    /* LVGL image source borrowed until release is called. */
    const void* source;
    pxsys_reference_lvgl_release_icon_fn release;
    void* release_context;
} pxsys_reference_lvgl_app_icon_t;

typedef bool (*pxsys_reference_lvgl_resolve_app_icon_fn)(
    void* context, const pxsys_app_descriptor_t* app,
    pxsys_reference_lvgl_app_icon_t* icon);

/* Optional platform metadata source for dynamically installed Apps. Native
 * and packaged Apps both return the same system metadata representation. */
typedef bool (*pxsys_reference_lvgl_resolve_app_metadata_fn)(
    void* context, const pxsys_app_descriptor_t* app,
    const pxsys_locale_snapshot_t* locale, pxsys_app_metadata_t* metadata);

typedef void (*pxsys_reference_lvgl_content_insets_fn)(
    void* context, uint16_t top, uint16_t bottom);

typedef void (*pxsys_reference_lvgl_lock_changed_fn)(void* context,
                                                     bool locked);

typedef enum {
    PXSYS_REFERENCE_POWER_ACTION_RESTART = 0,
    PXSYS_REFERENCE_POWER_ACTION_SHUTDOWN,
} pxsys_reference_power_action_t;

typedef void (*pxsys_reference_lvgl_power_action_fn)(
    void* context, pxsys_reference_power_action_t action);

typedef struct {
    pxsys_string_t locale;
    /* Native language name, for example "English" or "简体中文". */
    pxsys_string_t display_name;
} pxsys_reference_language_t;

/* Back-gesture phases. Products may replace the built-in left-edge swipe by
 * installing an override; the reference indicator is then hidden and the
 * override owns the pointer sequence. */
typedef enum {
    PXSYS_REFERENCE_BACK_GESTURE_PRESS = 0,
    PXSYS_REFERENCE_BACK_GESTURE_MOVE,
    PXSYS_REFERENCE_BACK_GESTURE_RELEASE,
    PXSYS_REFERENCE_BACK_GESTURE_CANCEL,
} pxsys_reference_back_gesture_phase_t;

/* Return non-zero to consume the phase. Returning non-zero on PRESS takes
 * ownership of the whole sequence. On RELEASE an override may set *commit to
 * ask the reference UI to run its standard back navigation. */
typedef bool (*pxsys_reference_lvgl_back_gesture_fn)(
    void* context, pxsys_reference_back_gesture_phase_t phase, int32_t x,
    int32_t y, bool* commit);

/* ---- Built-in Settings page providers ---------------------------------- */

/* About device: fixed fields, values supplied by the product. */
#define PXSYS_REFERENCE_DEVICE_VALUE_MAX 48
typedef enum {
    PXSYS_REFERENCE_DEVICE_FIRMWARE_NAME = 0,
    PXSYS_REFERENCE_DEVICE_FIRMWARE_VERSION,
    PXSYS_REFERENCE_DEVICE_SYSTEM_VERSION,
    PXSYS_REFERENCE_DEVICE_DISPLAY,
    PXSYS_REFERENCE_DEVICE_MEMORY,
    PXSYS_REFERENCE_DEVICE_STORAGE,
    PXSYS_REFERENCE_DEVICE_MODEL,
    PXSYS_REFERENCE_DEVICE_PROCESSOR,
    PXSYS_REFERENCE_DEVICE_REMOVABLE_STORAGE,
    PXSYS_REFERENCE_DEVICE_FIELD_COUNT,
} pxsys_reference_device_field_t;

/* Fill values[field] for every requested field; missing fields stay empty. */
typedef void (*pxsys_reference_lvgl_device_info_fn)(
    void* context, char values[PXSYS_REFERENCE_DEVICE_FIELD_COUNT]
                              [PXSYS_REFERENCE_DEVICE_VALUE_MAX]);

/* Current allocatable memory. Values are sampled whenever Recents opens. */
typedef bool (*pxsys_reference_lvgl_memory_info_fn)(
    void* context, uint64_t* available_bytes, uint64_t* total_bytes);

typedef void (*pxsys_reference_lvgl_preview_overlay_fn)(
    void* context, lv_draw_buf_t* image, int32_t screen_x, int32_t screen_y,
    uint32_t content_width, uint32_t content_height, uint32_t padding,
    uint16_t display_width, uint16_t display_height);

/* Capture external application pixels once when an interactive Home drag
 * begins. The UI owns/destroys the returned untransformed RGB565 snapshot. */
typedef lv_draw_buf_t* (*pxsys_reference_lvgl_capture_application_fn)(
    void* context, lv_obj_t* application);

/* Product-owned diagnostics switches. The reference UI only supplies the
 * controls; rendering, logging and persistence remain outside LVGL. */
typedef enum {
    PXSYS_REFERENCE_PERFORMANCE_OVERLAY = 0,
    PXSYS_REFERENCE_PERFORMANCE_LOG,
    PXSYS_REFERENCE_PXADB,
    PXSYS_REFERENCE_PXADB_LAN,
} pxsys_reference_performance_option_t;

typedef bool (*pxsys_reference_lvgl_performance_get_fn)(
    void* context, pxsys_reference_performance_option_t option);
typedef bool (*pxsys_reference_lvgl_performance_set_fn)(
    void* context, pxsys_reference_performance_option_t option, bool enabled);

#define PXSYS_REFERENCE_WIFI_SSID_MAX 33
#define PXSYS_REFERENCE_WIFI_NETWORK_MAX 16
#define PXSYS_REFERENCE_WIFI_SCAN_FAILED ((size_t)-1)
#define PXSYS_REFERENCE_WIFI_SCANNING ((size_t)-2)
typedef struct {
    char ssid[PXSYS_REFERENCE_WIFI_SSID_MAX];
    int8_t rssi;
    uint8_t secured; /* 0 open, 1 protected, 2 unknown */
} pxsys_reference_wifi_network_t;

typedef struct {
    char ssid[PXSYS_REFERENCE_WIFI_SSID_MAX];
    uint8_t bssid[6];
    uint8_t channel;
    int8_t rssi;
    char security[24]; /* Protocol name, e.g. WPA2-Personal. Empty if unknown. */
    char ipv4[16]; /* Present only for the associated network. */
    uint8_t bssid_from_scan; /* Unique SSID/channel match when association address is unavailable. */
} pxsys_reference_wifi_details_t;

typedef enum {
    PXSYS_WIFI_FAILURE_NONE,
    PXSYS_WIFI_FAILURE_AUTH,
    PXSYS_WIFI_FAILURE_HANDSHAKE,
    PXSYS_WIFI_FAILURE_NOT_FOUND,
    PXSYS_WIFI_FAILURE_WEAK_SIGNAL,
    PXSYS_WIFI_FAILURE_SECURITY,
    PXSYS_WIFI_FAILURE_AP_FULL,
    PXSYS_WIFI_FAILURE_ASSOCIATION,
    PXSYS_WIFI_FAILURE_TIMEOUT,
    PXSYS_WIFI_FAILURE_DHCP,
    PXSYS_WIFI_FAILURE_SWITCH,
    PXSYS_WIFI_FAILURE_CREDENTIALS,
    PXSYS_WIFI_FAILURE_CONFIGURE,
    PXSYS_WIFI_FAILURE_START,
    PXSYS_WIFI_FAILURE_OTHER,
} pxsys_reference_wifi_failure_reason_t;

typedef struct {
    char ssid[PXSYS_REFERENCE_WIFI_SSID_MAX];
    pxsys_reference_wifi_failure_reason_t reason;
    int32_t driver_code;
} pxsys_reference_wifi_failure_t;

typedef bool (*pxsys_reference_wifi_join_status_fn)(
    void* context, char* target, size_t capacity, pxsys_reference_wifi_failure_t* failure);

typedef bool (*pxsys_reference_wifi_details_fn)(
    void* context, const char* ssid, pxsys_reference_wifi_details_t* out);

typedef size_t (*pxsys_reference_lvgl_wifi_scan_fn)(
    void* context, pxsys_reference_wifi_network_t* networks, size_t capacity);
typedef void (*pxsys_reference_lvgl_wifi_scan_start_fn)(void* context);
typedef bool (*pxsys_reference_lvgl_wifi_connect_fn)(
    void* context, const char* ssid, const char* password);
typedef bool (*pxsys_reference_lvgl_wifi_current_fn)(
    void* context, char* ssid, size_t capacity);
typedef struct {
    char ssid[PXSYS_REFERENCE_WIFI_SSID_MAX];
} pxsys_reference_wifi_saved_t;
typedef size_t (*pxsys_reference_lvgl_wifi_saved_list_fn)(
    void* context, pxsys_reference_wifi_saved_t* networks, size_t capacity);
typedef bool (*pxsys_reference_lvgl_wifi_forget_fn)(
    void* context, const char* ssid);

/* App manager. */
#define PXSYS_REFERENCE_MANAGED_APP_MAX 48
#define PXSYS_REFERENCE_MANAGED_APP_IDENTITY_MAX 130
#define PXSYS_REFERENCE_MANAGED_APP_NAME_MAX 64
#define PXSYS_REFERENCE_MANAGED_APP_VERSION_MAX 32

typedef enum {
    PXSYS_REFERENCE_APP_ACTION_ENABLE = 0,
    PXSYS_REFERENCE_APP_ACTION_DISABLE,
    PXSYS_REFERENCE_APP_ACTION_CLEAR_DATA,
    PXSYS_REFERENCE_APP_ACTION_UNINSTALL,
    /* Callback accepts a queued native placement flow; completion is shown
     * by the platform UI. The reference detail closes without re-enumerating. */
    PXSYS_REFERENCE_APP_ACTION_MOVE,
    PXSYS_REFERENCE_APP_ACTION_MOVE_RESOURCES,
} pxsys_reference_app_action_t;

typedef struct {
    char identity[PXSYS_REFERENCE_MANAGED_APP_IDENTITY_MAX];
    char name[PXSYS_REFERENCE_MANAGED_APP_NAME_MAX];
    char version[PXSYS_REFERENCE_MANAGED_APP_VERSION_MAX];
    uint8_t built_in;
    uint8_t installed;
    uint8_t enabled;
    uint8_t has_private_data;
    uint8_t active;
    uint8_t movable;
    uint8_t resources_movable;
    uint8_t legacy_storage;
    uint8_t archived;
    uint64_t package_bytes; /* Signed file sizes and manifest, zero if unavailable. */
} pxsys_reference_managed_app_t;

typedef enum {
    PXSYS_REFERENCE_APPS_ALL = 0,
    PXSYS_REFERENCE_APPS_INPUT_METHODS,
} pxsys_reference_app_filter_t;

/* Filter before applying capacity, including disabled installed providers.
 * Two-phase enumeration: NULL items returns the filtered required count. */
typedef size_t (*pxsys_reference_lvgl_app_list_fn)(
    void* context, pxsys_reference_managed_app_t* apps, size_t capacity,
    pxsys_reference_app_filter_t filter);
/* Optionally fill live detail fields for the selected application. */
typedef void (*pxsys_reference_lvgl_app_detail_fn)(
    void* context, pxsys_reference_managed_app_t* app);
typedef bool (*pxsys_reference_lvgl_app_action_fn)(
    void* context, const char* identity, pxsys_reference_app_action_t action);
typedef bool (*pxsys_reference_lvgl_launcher_load_fn)(
    void* context, char* order, size_t capacity);
typedef void (*pxsys_reference_lvgl_launcher_save_fn)(
    void* context, const char* order);

/* Declared app permissions. Entries keep manifest order, so permission_index
 * stays stable while the app remains installed. A NULL list provider keeps the
 * detail dialog read-only; a zero count hides the permission section. Text
 * buffers include the NUL terminator. */
#define PXSYS_REFERENCE_APP_PERMISSION_MAX 16
#define PXSYS_REFERENCE_APP_PERMISSION_TEXT_MAX 97

typedef struct {
    char name[PXSYS_REFERENCE_APP_PERMISSION_TEXT_MAX];
    char scope[PXSYS_REFERENCE_APP_PERMISSION_TEXT_MAX];
    uint8_t required;
    uint8_t granted;
} pxsys_reference_app_permission_t;

typedef size_t (*pxsys_reference_lvgl_app_permission_list_fn)(
    void* context, const char* identity,
    pxsys_reference_app_permission_t* permissions, size_t capacity);
typedef bool (*pxsys_reference_lvgl_app_permission_set_fn)(
    void* context, const char* identity, size_t permission_index,
    bool granted);

/* File manager. Paths are '/'-rooted logical paths below the storage root. */
#define PXSYS_REFERENCE_FILE_ENTRY_MAX 64
#define PXSYS_REFERENCE_FILE_NAME_MAX 193
#define PXSYS_REFERENCE_FILE_PATH_MAX 512
#define PXSYS_REFERENCE_FILE_LIST_ERROR SIZE_MAX

typedef enum {
    PXSYS_REFERENCE_FILE_ACTION_DELETE = 0,
    PXSYS_REFERENCE_FILE_ACTION_INSTALL,
    PXSYS_REFERENCE_FILE_ACTION_RENAME,
    PXSYS_REFERENCE_FILE_ACTION_MOVE,
    PXSYS_REFERENCE_FILE_ACTION_COPY,
    PXSYS_REFERENCE_FILE_ACTION_MKDIR,
} pxsys_reference_file_action_t;

typedef struct {
    char name[PXSYS_REFERENCE_FILE_NAME_MAX];
    char path[PXSYS_REFERENCE_FILE_PATH_MAX];
    uint64_t size;
    uint64_t modified_unix_seconds;
    uint8_t is_directory;
    uint8_t is_mount; /* An openable storage volume with a protected root. */
} pxsys_reference_file_entry_t;

/* Initialize each returned entry. Return PXSYS_REFERENCE_FILE_LIST_ERROR
 * if the directory cannot be listed. */
typedef size_t (*pxsys_reference_lvgl_file_list_fn)(
    void* context, const char* path, pxsys_reference_file_entry_t* entries,
    size_t capacity);
typedef struct {
    uint8_t publisher_root[PXSYS_PUBLISHER_ROOT_BYTES];
    char app_id[65];
} pxsys_reference_file_handler_key_t;

typedef bool (*pxsys_reference_lvgl_file_default_load_fn)(void*, uint32_t,
    pxsys_reference_file_handler_key_t*);
typedef bool (*pxsys_reference_lvgl_file_default_save_fn)(void*, uint32_t,
    const pxsys_reference_file_handler_key_t*); /* NULL clears the default. */

typedef bool (*pxsys_reference_lvgl_file_action_fn)(
    void* context, const char* path, const char* destination,
    pxsys_reference_file_action_t action);
/* Pass a path to start a scan, then NULL to advance it in bounded steps.
 * A completed scan reports done=true and its recursive byte count. */
typedef bool (*pxsys_reference_lvgl_file_size_fn)(
    void* context, const char* path, uint64_t* size, bool* done);

typedef struct {
    uint16_t dim_after_seconds;
    uint16_t lock_after_seconds;
    uint8_t dim_percent;
} pxsys_reference_idle_policy_t;
typedef bool (*pxsys_reference_lvgl_idle_save_fn)(
    void* context, const pxsys_reference_idle_policy_t* policy);
typedef void (*pxsys_reference_lvgl_idle_dim_fn)(
    void* context, bool enabled, uint8_t percent);
typedef void (*pxsys_reference_lvgl_idle_lock_fn)(void* context);

#ifndef PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS
#define PXSYS_REFERENCE_UI_ENABLE_ANIMATIONS 1
#endif
#ifndef PXSYS_REFERENCE_UI_WIFI
#define PXSYS_REFERENCE_UI_WIFI 1
#endif
#ifndef PXSYS_REFERENCE_UI_CELLULAR
#define PXSYS_REFERENCE_UI_CELLULAR 1
#endif
#ifndef PXSYS_REFERENCE_UI_BATTERY_PERCENT
#define PXSYS_REFERENCE_UI_BATTERY_PERCENT 1
#endif
#ifndef PXSYS_REFERENCE_UI_GESTURE_HANDLE
#define PXSYS_REFERENCE_UI_GESTURE_HANDLE 0
#endif
#ifndef PXSYS_REFERENCE_UI_ENABLE_WALLPAPER
#define PXSYS_REFERENCE_UI_ENABLE_WALLPAPER 1
#endif

#define PXSYS_TASK_SWITCHER_LIST 0
#define PXSYS_TASK_SWITCHER_CARDS 1
#ifndef PXSYS_REFERENCE_UI_TASK_SWITCHER
#define PXSYS_REFERENCE_UI_TASK_SWITCHER PXSYS_TASK_SWITCHER_CARDS
#endif
#ifndef PXSYS_REFERENCE_UI_TASK_PREVIEW_COUNT
#define PXSYS_REFERENCE_UI_TASK_PREVIEW_COUNT 4
#endif
/* Built-in left-edge back gesture. Products can disable it and use the
 * runtime override hook instead. */
#ifndef PXSYS_REFERENCE_UI_BACK_GESTURE
#define PXSYS_REFERENCE_UI_BACK_GESTURE 1
#endif
/* Built-in Sound, About, Apps and Files settings pages. Providers supplied by
 * the product fill them; without a provider the page stays unregistered. */
#ifndef PXSYS_REFERENCE_UI_BUILTIN_SETTINGS
#define PXSYS_REFERENCE_UI_BUILTIN_SETTINGS 1
#endif
#ifndef PXSYS_REFERENCE_UI_HIDE_DEVELOPER_OPTIONS
#define PXSYS_REFERENCE_UI_HIDE_DEVELOPER_OPTIONS 0
#endif

typedef void (*pxsys_reference_input_method_emit_fn)(void *context,
    const char *identity, pxsys_string_t name, bool selected);
typedef void (*pxsys_reference_input_method_list_fn)(void *context,
    pxsys_reference_input_method_emit_fn emit, void *emit_context);
typedef bool (*pxsys_reference_input_method_select_fn)(void *context, const char *identity);
/* UI policy, independent of the PXA runtime. Products map these defaults to
 * their input engine. Password fields always override the starting language. */
typedef enum { PXSYS_INPUT_LAYOUT_AUTO, PXSYS_INPUT_LAYOUT_FULL, PXSYS_INPUT_LAYOUT_NINE } pxsys_reference_keyboard_layout_t;
typedef enum { PXSYS_INPUT_CHINESE, PXSYS_INPUT_ENGLISH } pxsys_reference_input_language_t;
typedef struct { uint8_t layout, language; } pxsys_reference_input_method_preferences_t;
static inline bool pxsys_reference_input_method_preferences_valid(pxsys_reference_input_method_preferences_t value) {
    return value.layout<=PXSYS_INPUT_LAYOUT_NINE && value.language<=PXSYS_INPUT_ENGLISH;
}
/* Read or atomically persist Host keyboard defaults, without running an IME. */
typedef bool (*pxsys_reference_input_method_preferences_fn)(void *context,
    pxsys_reference_input_method_preferences_t *preferences,bool save);

typedef struct {
    uint32_t struct_size;
    pxsys_standard_system_t* system;
    lv_obj_t* parent;
    const lv_font_t* text_font;
    const lv_font_t* title_font;
    uint8_t publisher_root[PXSYS_PUBLISHER_ROOT_BYTES];
    uint32_t features;
    size_t max_launcher_apps;
    pxsys_allocator_t allocator;
    pxsys_navigation_mode_t navigation_mode;
    uint8_t animations_enabled;
    /* Optional semantic font mapping. Missing roles fall back to text_font or
     * title_font, preserving small product ports with only one or two fonts. */
    const lv_font_t* fonts[PXSYS_TYPOGRAPHY_ROLE_COUNT];
    void* font_context;
    pxsys_reference_lvgl_resolve_font_fn resolve_font;
    /* Optional backend resource hook. It keeps package/native icon ownership
     * outside the system core and lets products replace the standard source. */
    void* app_icon_context;
    pxsys_reference_lvgl_resolve_app_icon_fn resolve_app_icon;
    /* Compatibility surfaces can reserve visible system chrome without
     * depending on the reference layout implementation. */
    void* content_insets_context;
    pxsys_reference_lvgl_content_insets_fn content_insets_changed;
    /* Borrowed for the UI lifetime. NULL selects the built-in en/zh list. */
    const pxsys_reference_language_t* languages;
    size_t language_count;
    /* Optional installed input methods. Enumeration borrows each entry only
     * during emit, so Hosts need no fixed catalog/name buffers. */
    void *input_method_context;
    pxsys_reference_input_method_list_fn input_method_list;
    pxsys_reference_input_method_select_fn input_method_select;
    pxsys_reference_input_method_preferences_fn input_method_preferences;
    bool (*input_method_managed)(void *context, void *textarea);
    /* Optional system-native editor hook. Return true when ownership was taken. */
    bool (*input_method_focus)(void *context, void *textarea);
    /* Optional borrowed LVGL image source. NULL uses the built-in adaptive
     * wallpaper; the WALLPAPER feature bit or compile option can remove it. */
    const void* wallpaper_source;
    /* Optional dynamic metadata source, appended to preserve older config
     * initializers. Catalog-backed metadata remains the normal fallback. */
    void* app_metadata_context;
    pxsys_reference_lvgl_resolve_app_metadata_fn resolve_app_metadata;
    /* Back gesture, appended to preserve older config initializers. The
     * built-in edge swipe stays active when back_gesture is NULL. edge_width 0
     * selects 20 logical pixels measured from the safe-area edge; shaped or
     * inset panels therefore keep the gesture reachable. */
    uint8_t back_gesture_enabled;
    uint16_t back_gesture_edge_width;
    void* back_gesture_context;
    pxsys_reference_lvgl_back_gesture_fn back_gesture;
    /* Optional providers for built-in Settings pages and File Manager.
     * A missing provider keeps its role and entry points unavailable. */
    void* device_info_context;
    pxsys_reference_lvgl_device_info_fn device_info;
    void* app_manager_context;
    pxsys_reference_lvgl_app_list_fn app_list;
    pxsys_reference_lvgl_app_action_fn app_action;
    void* file_manager_context;
    pxsys_reference_lvgl_file_list_fn file_list;
    pxsys_reference_lvgl_file_action_fn file_action;
    pxsys_reference_lvgl_file_size_fn file_size;
    /* Optional Recents memory indicator, appended for source compatibility. */
    void* memory_info_context;
    pxsys_reference_lvgl_memory_info_fn memory_info;
    void* preview_overlay_context;
    pxsys_reference_lvgl_preview_overlay_fn preview_overlay;
    void* system_overlay_context;
    pxsys_reference_lvgl_lock_changed_fn system_overlay_changed;
    /* Optional product diagnostics controls. A missing getter keeps this
     * section out of Settings. */
    void* performance_context;
    pxsys_reference_lvgl_performance_get_fn performance_get;
    pxsys_reference_lvgl_performance_set_fn performance_set;
    /* Optional station-mode Wi-Fi selection. A scan_start callback lets
     * Settings open immediately and poll the scan result in the background. */
    void* wifi_context;
    pxsys_reference_lvgl_wifi_scan_fn wifi_scan;
    pxsys_reference_lvgl_wifi_connect_fn wifi_connect;
    /* Optional app permission provider, appended for source compatibility.
     * The Apps detail dialog lists declared permissions and writes toggles
     * back through app_permission_set. */
    void* app_permission_context;
    pxsys_reference_lvgl_app_permission_list_fn app_permission_list;
    pxsys_reference_lvgl_app_permission_set_fn app_permission_set;
    /* Starts a background scan; wifi_scan polls without blocking when set. */
    pxsys_reference_lvgl_wifi_scan_start_fn wifi_scan_start;
    /* Reads the currently connected station SSID; false means disconnected. */
    pxsys_reference_lvgl_wifi_current_fn wifi_current;
    void* launcher_order_context;
    pxsys_reference_lvgl_launcher_load_fn launcher_order_load;
    pxsys_reference_lvgl_launcher_save_fn launcher_order_save;
    pxsys_reference_lvgl_wifi_saved_list_fn wifi_saved_list;
    pxsys_reference_lvgl_wifi_forget_fn wifi_forget;
    /* A zero dim timeout disables the idle policy. The display backend must
     * apply dimming without changing the saved user brightness. */
    pxsys_reference_idle_policy_t idle_policy;
    void* idle_context;
    pxsys_reference_lvgl_idle_save_fn idle_save;
    pxsys_reference_lvgl_idle_dim_fn idle_dim;
    pxsys_reference_lvgl_idle_lock_fn idle_lock;
    void* system_overlay_objects_context;
    pxsys_reference_lvgl_overlay_objects_fn system_overlay_objects_changed;
    /* External Surface renderers hand output to LVGL during Home motion and
     * Recents. NULL hooks preserve ordinary LVGL-only application behavior. */
    void* application_presentation_context;
    pxsys_reference_lvgl_capture_application_fn capture_application;
    pxsys_reference_lvgl_lock_changed_fn application_presentation_changed;
    /* Optional system-owned asynchronous installer. It owns confirmation and
     * completion; returning true accepts the request without doing file I/O. */
    bool (*file_install)(void *context, const char *path);
    /* Optional local display of Wi-Fi debug pairing information. */
    bool (*pxadb_lan_endpoint)(char *address, size_t address_size,
                              char *pairing, size_t pairing_size);
    pxsys_reference_lvgl_app_detail_fn app_detail;
    /* Called on Home, Back and Recents before their normal navigation action. */
    void (*interrupt_launch_animation)(void);
    /* Optional external Surface thumbnail. Return an owned RGB565 buffer
     * sampled every step logical pixels in the viewport, or NULL. */
    lv_draw_buf_t* (*capture_task_preview)(void* context,
        const pxsys_rect_t* viewport, uint32_t step);
    /* Per-type file preferences, consulted only on a file-open action. */
    pxsys_reference_lvgl_file_default_load_fn file_default_load;
    pxsys_reference_lvgl_file_default_save_fn file_default_save;
    /* Queues a join using credentials held by the Wi-Fi provider. */
    bool (*wifi_connect_saved)(void* context, const char* ssid);
    /* Borrowed optional native Settings provider; must outlive the UI. */
    const pxsys_bt_provider_t* bluetooth;
    /* Optional system-owned screenshot provider. PENDING accepts a job.
     * The result callback reports PENDING until the file is saved or failed. */
    void* screenshot_context;
    pxsys_status_t (*screenshot_start)(void* context, uint16_t width, uint16_t height);
    pxsys_status_t (*screenshot_result)(void* context);
    /* Selected identity starts private-storage accounting, NULL advances it.
     * A NULL size and done cancel the scan and release open directories. */
    pxsys_reference_lvgl_file_size_fn app_data_size;
    /* Optional on-demand directory timestamp for the properties page. */
    uint64_t (*file_modified)(void* context, const char* path);
    /* Opening may reuse a fresh survey. wifi_scan_start explicitly refreshes. */
    pxsys_reference_lvgl_wifi_scan_start_fn wifi_scan_on_open;
    /* NULL SSID requests the associated BSSID, otherwise the scanned AP. */
    pxsys_reference_wifi_details_fn wifi_details;
    /* Empty SSID when idle. False means the snapshot is temporarily unavailable. */
    bool (*wifi_join_target)(void*, char* ssid, size_t capacity);
    /* Atomic snapshot. Supersedes wifi_join_target when present. A failed
     * manual join can still be reported after fallback to another network. */
    pxsys_reference_wifi_join_status_fn wifi_join_status;
    /* Maximum bytes for display-sized thumbnails retained while Home is hidden.
     * Zero releases all icons when leaving Home. Requires LV_USE_SNAPSHOT. */
    size_t launcher_thumbnail_bytes;
    /* Optional read-through cache for exact-sized ARGB8888 launcher rasters.
     * Called synchronously on the UI owner. The buffer remains UI-owned. */
    bool (*launcher_raster)(void*, const pxsys_app_descriptor_t*, lv_draw_buf_t*, bool save);
    /* Display-only rows while the registry is loading. With all outputs
     * NULL, return the count. Otherwise fill one row or raster, returning
     * zero on miss. Strings are borrowed until the next catalog refresh. */
    size_t (*launcher_preview)(void*, size_t, pxsys_app_identity_t*, const char**, lv_draw_buf_t*);
    void (*launcher_page_ready)(size_t apps, bool preview);
    /* Optional async BGRA8888 provider. Return 0 while pending, 1 with a
     * tightly packed result valid until the next poll, or -1 on failure.
     * preview_row is one-based, or zero for live apps. side=0 cancels. */
    int (*launcher_poll)(void*, const pxsys_app_descriptor_t*, size_t preview_row,
                         uint32_t side, const uint8_t** pixels);
    size_t launcher_pool_bytes; /* Active Home only. Zero keeps windowed eviction. */
} pxsys_reference_lvgl_config_t;

typedef struct pxsys_reference_lvgl pxsys_reference_lvgl_t;

void pxsys_reference_lvgl_config_init(pxsys_reference_lvgl_config_t* config);
pxsys_status_t pxsys_reference_lvgl_create(
    const pxsys_reference_lvgl_config_t* config,
    pxsys_reference_lvgl_t** output);
pxsys_status_t pxsys_reference_lvgl_start(pxsys_reference_lvgl_t* ui);
/* Retry after a pending runtime stop has been reported. The UI remains alive
 * on failure so outstanding task callbacks still have a valid context. */
pxsys_status_t pxsys_reference_lvgl_destroy(pxsys_reference_lvgl_t* ui);
/* Brings the system launcher to the foreground through the role host. */
pxsys_status_t pxsys_reference_lvgl_home(pxsys_reference_lvgl_t* ui);
void pxsys_reference_lvgl_refresh_apps(pxsys_reference_lvgl_t* ui);
pxsys_status_t pxsys_reference_lvgl_set_navigation_mode(
    pxsys_reference_lvgl_t* ui, pxsys_navigation_mode_t mode);
pxsys_status_t pxsys_reference_lvgl_set_animations_enabled(
    pxsys_reference_lvgl_t* ui, bool enabled);
bool pxsys_reference_lvgl_animations_enabled(
    const pxsys_reference_lvgl_t* ui);
bool pxsys_reference_lvgl_dismiss_overlay(pxsys_reference_lvgl_t* ui);
/* Number of full-width display rows covered by the opaque notification shade.
 * Call on the LVGL thread when the overlay objects are published. */
int32_t pxsys_reference_lvgl_covered_top(const pxsys_reference_lvgl_t* ui);
/* Hardware Back follows the same page/dialog/task path as the navigation bar.
 * Call from the LVGL task (or under its lock). */
pxsys_status_t pxsys_reference_lvgl_back(pxsys_reference_lvgl_t* ui);
pxsys_status_t pxsys_reference_lvgl_show_recents(pxsys_reference_lvgl_t* ui);
/* Call on the LVGL owner. Dismisses the control center before capture. */
pxsys_status_t pxsys_reference_lvgl_take_screenshot(pxsys_reference_lvgl_t* ui);
/* Called on the LVGL owner when an external runtime has foregrounded a task. */
/* Called with the UI locked after the Host resolved a readable public file.
 * Success presents a chooser. Launch is deferred until the user selects a handler. */
pxsys_status_t pxsys_reference_lvgl_view_file(pxsys_reference_lvgl_t* ui,
    pxsys_instance_ref_t source,const char* path,uint64_t mount_epoch,bool choose);
pxsys_status_t pxsys_reference_lvgl_open_with(pxsys_reference_lvgl_t* ui,
    pxsys_instance_ref_t source,const char* path,uint64_t mount_epoch);
void pxsys_reference_lvgl_task_foregrounded(pxsys_reference_lvgl_t* ui,
    const pxsys_app_identity_t* app, pxsys_instance_ref_t instance);
/* Release the thumbnail and refresh an open switcher after runtime teardown. */
void pxsys_reference_lvgl_task_destroyed(pxsys_reference_lvgl_t* ui,
    pxsys_instance_ref_t instance);
/* Borrowed topmost modal scope for product-owned keypad focus. NULL means the
 * normal application and shell layers are available. Never retain across UI
 * mutations; modal scopes include the lock screen and built-in keyboard. */
lv_obj_t* pxsys_reference_lvgl_key_navigation_scope(pxsys_reference_lvgl_t* ui);
/* Borrowed icon grid for directional focus on the unlocked desktop. */
lv_obj_t* pxsys_reference_lvgl_launcher_focus_scope(pxsys_reference_lvgl_t* ui);
/* Explicit keypad confirmation of a text editor opens its input method.
 * Merely moving hardware focus to an editor does not summon the keyboard. */
pxsys_status_t pxsys_reference_lvgl_key_activate(pxsys_reference_lvgl_t* ui,
                                               lv_obj_t* object);
pxsys_status_t pxsys_reference_lvgl_set_locked(pxsys_reference_lvgl_t* ui,
                                               bool locked);
bool pxsys_reference_lvgl_is_locked(const pxsys_reference_lvgl_t* ui);
/* An unlocked built-in page covers the application viewport. Call under the LVGL lock. */
bool pxsys_reference_lvgl_is_system_page_visible(const pxsys_reference_lvgl_t* ui);
/* The launcher owns the visible content. Call on the LVGL task or under its lock. */
bool pxsys_reference_lvgl_is_launcher_visible(const pxsys_reference_lvgl_t* ui);
/* Shared policy for every gamepad product. Call each input poll, including zero,
 * on the LVGL task before shortcuts, focus navigation or application delivery.
 * Aggregate physical and injected buttons. Any fresh press unlocks; true means
 * hide keypad focus/cursor and consume all buttons through their final release.
 * A sequence already held when locking must be released before it can unlock.
 * Products consume a sleeping screen's wake press/release before this call. */
bool pxsys_reference_lvgl_handle_gamepad(pxsys_reference_lvgl_t* ui,
                                        uint32_t buttons);
pxsys_status_t pxsys_reference_lvgl_set_lock_changed_callback(
    pxsys_reference_lvgl_t* ui, void* context,
    pxsys_reference_lvgl_lock_changed_fn callback);
pxsys_status_t pxsys_reference_lvgl_set_power_action_callback(
    pxsys_reference_lvgl_t* ui, void* context,
    pxsys_reference_lvgl_power_action_fn callback);
pxsys_status_t pxsys_reference_lvgl_set_power_menu_changed_callback(
    pxsys_reference_lvgl_t* ui, void* context,
    pxsys_reference_lvgl_lock_changed_fn callback);
pxsys_status_t pxsys_reference_lvgl_show_power_menu(
    pxsys_reference_lvgl_t* ui);
void pxsys_reference_lvgl_hide_power_menu(pxsys_reference_lvgl_t* ui);
bool pxsys_reference_lvgl_power_menu_visible(
    const pxsys_reference_lvgl_t* ui);

#ifdef __cplusplus
}
#endif

#endif
