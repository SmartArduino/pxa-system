# 显示配置与标准系统 UI

[English](../display-and-system-ui.md)

## 合约边界

`pxsys_display_profile_t` 以 renderer 无关方式描述逻辑分辨率、密度、刷新率、
safe insets、外形、圆角和 cutout。平台适配把窗口、折叠或硬件模式变化转换成
display service 更新；核心不包含 LVGL 对象或 SDL handle。

PXA Guest 可从 UI 环境读取 `display_shape`（0 矩形、1 圆角矩形、2 圆形、3 自定义）
和 `corner_radii[4]`（左上、右上、右下、左下，逻辑像素）。这组字段通过可选的
环境 TLV 记录传递，旧 Host 未提供时默认为矩形；`safe_insets` 只规定边缘的
静态留白，顶角附近的按钮还需按圆角半径与自身纵坐标向内避让。
Host 在显示 profile 变化时推送 UI 环境更新；圆形显示的交互 UI 应优先排进内接
安全矩形。产品模拟器按 profile 的 `corner_radius` / `round` 绘制不透明遮罩，
遮罩外显示灰色幕布并屏蔽点击，便于通过 PXADB 截图检查真实裁切。

## 参考 UI 分层

- `ui/reference` 用 C99 计算响应式区域与 launcher grid。
- `ui/reference/lvgl` 负责 LVGL 呈现。
- 未来 Qt、Skia 或厂商 renderer 复用相同布局、主题和 display service。

参考系统界面按安全区域较短的一边和 UI 缩放比例，选择紧凑、常规或扩展布局。
系统界面在 200 DPI 及以下使用 100% 的缩放比例，在 300 DPI 达到 150%。
布局输出使用显示像素。Guest UI 通过环境快照分别获取密度和字体缩放。

Home 与 Settings 是普通 Native 应用，以完整身份注册并声明可替换角色。launcher
枚举同一 app registry，Native 与 PXA 不使用不同命名空间。

## Native LVGL 标题栏与动效

### PXA 动效时间轴

`pxa/lvgl/pxa_lvgl_motion.h` 为 Native LVGL 页面提供属性动效。每个时间轴最多同步
四条整数属性轨道，由一个 LVGL 动画按实际经过时间推进。调用方在同一次帧回调中
应用所有属性，并自行决定局部重绘或提交方式。

```c
/* motion 是随界面保存的零初始化 pxa_lvgl_motion_t。 */
const pxa_lvgl_motion_track_t tracks[] = {{0, 70}, {12, 0}, {220, 256}};
const pxa_lvgl_motion_spec_t spec = {
    .tracks = tracks, .count = 3, .duration_ms = 180,
    .frame = apply_card_transform, .completed = card_transition_done,
    .context = card,
};
pxa_lvgl_motion_start(&motion, card, &spec);
```

`pxa_lvgl_motion_start()` 会复制轨道，帧回调按原顺序收到属性值。
`pxa_lvgl_motion_retarget()` 从最后提交的值重定向，位置连续，缓动曲线重新起步。
`pxa_lvgl_motion_cancel()` 停在当前值，`pxa_lvgl_motion_finish()` 到达目标并触发完成回调。
销毁绑定的 LVGL 对象会取消动效，提前释放状态前须 `pxa_lvgl_motion_detach()`。
接口在 LVGL UI 线程调用，状态地址在回调及相关调用返回前保持有效。
动效时长为零会同步应用目标。应用手势回位、最近任务预览和边缘返回收回已使用此时间轴。

Guest 绘制的控件可在 C 中包含 `pxa_tween.h`，或在 C++ 中包含 `pxa/tween.h`。
用零初始化的 `pxa_tween_t` 保存一个整数属性，在现有帧回调中传入单调毫秒时间并调用 `pxa_tween_sample()`。
手势中途改向时调用 `pxa_tween_retarget(&tween, target, now_ms, duration_ms, curve)`，新曲线从该时刻的位置开始。
可选匀速 `PXA_TWEEN_LINEAR` 和先快后慢的 `PXA_TWEEN_EASE_OUT_CUBIC`。时长为零会直接到达目标。这些函数无需堆分配、定时器或 Host 调用。
同一时间线上的位置和透明度可共用一次 `pxa_tween_phase()` 采样，再用 `pxa_tween_lerp()` 映射到各属性。
`PXA_TWEEN_CRITICAL_DAMPED` 使用与系统归位动画相同的无过冲曲线。`pxa_tween_remaining_ms()` 按剩余距离计算归位时长。
反复收到同一目标值时，`pxa_tween_set_target()` 保留原到达时间。需要显式重启动画时使用 `pxa_tween_retarget()`。

### 标题栏控件

`pxa/lvgl/pxa_lvgl_page_header.h` 提供标题栏、返回键和自定义操作按钮。
通过 `pxa_lvgl_page_header_style_t` 传入主题颜色、字体和已按显示配置缩放的尺寸。
标题占用剩余宽度，并在窄屏上使用省略号。操作按钮可挂接自己的图标和回调。

`pxa/lvgl/pxa_lvgl_label_motion.h` 提供 `pxa_lvgl_label_slide_in()`。
为每个标题准备一个零初始化的 `pxa_lvgl_label_motion_t`，并将它保留到标题销毁。
以像素传入带方向的起始偏移和毫秒时长，可选用 LVGL 缓动函数。
动效只移动字形并刷新其覆盖范围，标签的布局位置保持固定。
关闭动效时调用 `pxa_lvgl_label_motion_stop()`，标题会回到最终位置。

`pxa/lvgl/pxa_lvgl_motion_curves.h` 提供可直接传给 `lv_anim_set_path_cb()` 的临界阻尼曲线。
它根据实际经过时间采样，适合需要从当前位置收回且没有过冲的手势反馈。
系统边缘返回指示器在未达到提交阈值时用它收回。

## 替换与裁剪

Home、Settings、status bar、navigation bar 和 notification shade 可独立裁剪。
Wi-Fi、蜂窝、数字电量、gesture handle、task switcher 模式和预览数量都有 CMake/
Kconfig 选项。产品也可注册高优先级 Native 或 PXA 角色 provider；替换呈现不会
fork 应用模型。

## 平台职责

硬件 port 在创建系统前提供实际 profile，并从 UI owner thread 发布模式变化。
板级几何留在产品层。safe inset、系统栏高度和内容 padding 是三个独立概念，
不能重复预留。手势导航模式下，窗口快照的 `system_bar_insets` 同时包含底部
Home 手势条和左侧 Back 手势条，Guest 应用据此把可交互控件放在系统手势区之外；
`pxsys_reference_layout_gesture_strip_height()` 与
`pxsys_reference_layout_back_gesture_width()` 是唯一的手势条几何来源。

## System chrome 与导航

状态栏和控制中心只读取 `pxsys_system_status_snapshot_t`，所有 toggle/level 操作
通过标准 service 回调产品。按钮模式提供 Back/Home/Recents；手势模式提供边缘
Back、底部 Home 与暂停进入 Recents。两者进入同一 Task/Runtime 合约。PXA 应用
先收到 `PXA_WINDOW_BACK_REQUESTED`；未消费时系统关闭顶层 task，并有限制防止
应用永久拦截 Back。

PXA 应用切换前后台时，Host 发送 service 17 的
`PXA_SYSTEM_LIFECYCLE_EVENT`（`0x8005`）：单字节载荷 `0` 表示后台，`1`
表示前台。游戏收到后台事件后应暂停模拟和音效、清除按住的输入，并在恢复时重置
计时基准；后台仍可以接收系统事件和异步完成事件。失去前台后直出立即停刷，恢复后
必须收到新的完整帧才能重新直出。

状态栏、导航栏、返回手势反馈、控制中心、toast、权限与电源弹窗出现时临时切换
到 LVGL 合成；所有浮层消失并提交新帧后恢复直出。最近任务预览叠加最后呈现的
Surface 画面；GuestMapped 帧无法借用时，可由板级接口读取已显示帧。预览数量
有上限，内存不足时自动释放缓存并跳过截图；内存更紧张的产品可选列表模式。
