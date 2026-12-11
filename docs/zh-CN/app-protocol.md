# 应用与协议模型

[English](../app-protocol.md)

## 1. 应用身份

规范身份是 `<publisher-root>:<app-id>`。publisher root 来自已验证签名链，不能
由 Guest 声明；runtime 与 artifact 类型不属于身份。Component ID 只在应用内
命名执行单元。

## 2. Manifest

Manifest 声明 SDK 范围、components、artifacts、服务、权限、Intent filter、
角色请求和资源。安装器必须在目录提交前完成格式、签名、兼容性和资源边界校验。

## 3. 生命周期

生命周期按 `discovered -> resolved -> starting -> running -> stopping -> stopped`
推进，失败进入 fault。异步 start/stop 必须保留实例所有权到确认完成，不能仅因
页面不可见就销毁应用身份或私有数据。

## 4. Intent 与导航

Intent 描述 action、目标、URI、MIME、flags 和 bounded extras。解析器依据完整
身份、filter、角色和产品策略选择目标。Back、Home、角色启动和跨 runtime 导航
进入同一个 Task/Intent 通道；wire record 使用明确 magic、版本和长度。

### 使用应用打开文件

可安装的界面应用在 `package.json` 中使用 `file_handlers` 声明文件类型，例如
`["video/mp4", "video/x-msvideo"]`。打包工具把声明写入签名覆盖的可选记录 22。
支持 `video/mp4`、`video/x-msvideo`、`audio/mpeg`、`audio/wav`、`image/jpeg`、
`image/png`、`text/plain` 和 `application/pdf`。

文件管理在用户打开文件时匹配已启用的应用，并按完整的发布者和应用身份校验默认项。
只有一个匹配应用时直接打开。长按文件进入「打开方式」，可选本次使用、设为默认或清除默认。

前台文件管理应用可以调用 `Directory::open_with(relative_path)`，或引入 C SDK 的 `pxa_fs_roots.h` 后调用 `pxa_fs_request_open_with_at()`。FS 0.7 的可选能力 `open-with`（bit 10）需要可读目录句柄。成功表示系统已显示选择器。只有用户选定应用后才会投递文件。接收端重新核对挂载代次，旧挂载上的请求在换卡后失效。

普通点按可调用 FS 0.8 的 `Directory::open_default(relative_path)` 或 `pxa_fs_request_open_default_at()`。可选能力 `open-default`（bit 11）优先解析有效默认应用，只有一个候选时直接启动，有多个候选且没有有效默认时显示选择器。没有匹配项返回 `NOT_FOUND`，可回退到应用内预览。成功表示启动请求已接受或选择器已显示。长按「打开方式」继续使用 `open_with`，即使只有一个候选也会显示。两种方式使用相同的单文件授权和挂载代次校验。

Guest 在事件回调中通过 `pxa_file_view.h` 的 `pxa_file_view_parse()` 接收文件名和
只读句柄，用完调用 `pxa_fs_close()`。Host 从选中的存储卷直接读取原文件，并将句柄绑定到
接收组件。授权范围是用户选中的单个文件。旧版 Host 可跳过这项可选声明并正常启动应用。

## 5. 跨应用通信

RPC、topic event 和 service endpoint 都由 Host 注入 caller principal。Guest
不能伪造调用者。可靠事件必须有界并定义背压；大数据使用 handle/stream。

## 6. 服务命名

标准服务使用 `system.*`，厂商扩展使用反向域名，例如
`com.example.sensor.air-quality`。发现按接口 ID、语义版本和 feature bits 协商。

## 7. 系统角色与主题

角色注册只接受产品授权候选。前台角色进入 Task Manager；状态栏等常驻角色由
Role Host 管理。普通 UI 必须使用 background、surface、text、muted、primary、
success、warning、danger 等语义 token，并响应 environment generation。

## 8. 错误、异步工作与安装

状态码区分无效输入、未授权、不支持、资源不足、忙、取消和内部错误。异步工作
由 request token 关联，completion 回到 owner thread。安装使用可恢复 slot 事务；
签名复验、身份锁、fsync 与原子目录发布必须先于可启动状态。
