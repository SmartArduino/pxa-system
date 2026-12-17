# PXA Files Draft 0.6

FS 0.3 preserves private-file operations 1–8 and adds optional scoped directory
roots. The existing private path and quota rules below remain unchanged.
`pxa-fs.json` is the version/opcode authority. Implemented extensions are
OPEN_ROOT (9), REQUEST_ACCESS (10), OPEN_AT (11), STAT_AT (16) and QUERY_ROOT (17),
gated by `scoped-roots`, `user-directory-grants` and `app-media-root` feature bits. Optional
`read-at` (service bit 1, regular-file bit 0) adds bounded positional reads. Other proposed
multi-volume operations are not implemented or advertised yet.

User roots require a signed `fs.user-directory` declaration, exact scope `read`
or `read-write`, and a live Permission handle. Its Core authority binds every
root, descendant and pending picker. The Host intersects this with the specific
directory grant; a permission declaration alone does not authorize a path.
Grant IDs are opaque 16-byte per-identity records; runtime handles are DIRECTORY
type 4 or FILE type 3 and must never be persisted. Closing a parent directory
does not close its independently owned children. Permission revocation does.

OPEN_ROOT uses `kind:u8|reserved:3=0|permission:u64|grant-id:16` (28 B).
Private/cache/temp kinds reserve IDs 1/2/3; the initial scoped provider supports
grant kind 4. With feature bit 6, kind 5 opens the verified app's fixed media
root. Permission and GrantId must both be zero for kind 5: the Host resolves
the app identity and configured storage policy, without a picker or a broad
storage permission. It cannot accept a Guest-selected volume or native path.
An unavailable configured volume returns unavailable, never a fallback root.
The initial ESP mapping is `/PXA/media/<app-key>` on the board-selected SD
volume; future installation placement supplies that selection. This is shared
media storage, not confidential private saves. Its initial rights are read and
enumerate. Its success data is `directory:u64|rights:u32`. REQUEST_ACCESS uses
`permission:u64|rights:u32|flags:u32|purpose-length:u16|purpose:utf8` and returns
`directory:u64|rights:u32|grant-id:16`. Flag 1 requests persistence. Session-only
access returns a zero GrantId. The picker is trusted Host UI; Core cancellation,
revocation or stop prevents a late UI decision from publishing a handle.

### Choosing a directory

The C helper `pxa_fs_request_directory` and C++
`FilesystemService::request_directory` use REQUEST_ACCESS, independently of
file import. The native picker uses the same system theme, fonts, spacing,
paged list and parent navigation as the file picker. Directory mode lists
only folders; entering a folder does not select it. **Select folder** confirms
the current location, including an empty folder or an allowed volume root.
The storage list itself is not a selectable directory. Back ascends to the
parent, then returns to the storage list, then cancels the request.

The Host checks the path's grant eligibility after browsing and again on
confirmation. Removed media, protected paths, invalid mount epochs and
unsupported persistence disable confirmation or fail the request without
granting access. The ESP implementation currently supports read/enumerate
rights and enforces its persisted grant record's 255-byte relative-path limit
without truncating names. Directory selection grants access in place; it does
not recursively import or copy the folder. Hosts must advertise
`user-directory-grants` to offer this operation.

## Import selected files (0.5)

`file-import` (feature bit 8) enables `IMPORT_FILES` (19). This opens the trusted
system file picker in single-selection or multiple-selection mode and copies
regular files into the requesting app's system-assigned media directory. The
Host selects internal storage or SD according to the app's storage binding.
The operation does not expose native source paths, issue directory grants, or
make the media root writable by the Guest. Source files are left intact.
Private save quotas and read-only authenticated package generations are not
used for these copies. Hosts with immutable media bindings do not advertise
this feature; an unavailable bound volume never silently selects another one.

The Core 2.x request payload is
`flags:u32 | extensions-length:u16 | purpose-length:u16 | extensions:ascii | purpose:utf8`.
Flag 1 permits multiple selection; zero permits exactly one file. Other flag
bits are invalid. Extensions are a case-insensitive, comma-separated list such
as `nes` or `gb,gbc`, without dots, wildcards or empty segments (maximum 128
bytes). An empty list accepts all regular files. Purpose is 1–256 UTF-8 bytes,
without NUL or ASCII controls; the system displays it alongside the app name.
The C helper is `pxa_fs_request_import`; the C++ API is
`co_await FilesystemService::import_files(extensions, purpose, multiple)`.
Both copy request text before returning; neither retains borrowed arguments.
Pass `multiple=false` to the C++ helper (or zero to the C helper) to select one
file. Selecting a different file replaces the previous selection in this mode;
the user still confirms with the Import button.

Successful completion has the normal status prefix followed by
`imported:u32 | failed:u32 | skipped:u32 | first-error:i32` (16 body bytes).
Per-file errors do not abort the remaining batch. `first-error` is zero exactly
when `failed` is zero. Selecting a file already in the destination skips it.
Occupied names receive a numbered suffix, preserving the extension and UTF-8
boundaries. Publication never replaces an existing file. Names are kept at their
actual length subject to the destination filesystem's own naming limits.

Copies stream through a 4 KiB buffer and publish only after a complete write and
flush. A cancelled request, application stop, or invalidated mount epoch stops
the current copy and removes its temporary file while that volume is still
available. Already-published files remain. After removal or power loss, a
hidden `.import-*.part` may remain on the original volume; it is never reported
as an imported ROM. Clients refresh their media listing after cancellation as
well as success. No upper selection count is imposed beyond allocation and
wire-count limits; the picker pages directory entries and only retains selected
paths. Import code runs only while the user is in the picker, not on game frames.
Host Back navigation is consumed by the active picker before a Guest Window
Back event is dispatched: it ascends directories while browsing and cancels an
active copy. Native shells keep ownership of their existing controller focus.
The fixed location bar provides an explicit Up action; at a volume root it
returns to the storage list. Back from the storage list closes the picker.
Returning to a parent restores the directory page, focused entry and visible
scroll position, without clearing selections from other folders. Cancel and
Import (with the selected count) remain in the footer. The panel, list, actions
and selection/focus states use system semantic colors, spacing and radius;
title, body, caption and action text use the corresponding system fonts.

OPEN_AT uses `directory:u64|flags:u32|path-length:u16|path:utf8`; success is
`handle:u64|kind:u8|reserved:3=0|file-features:u64|size:u64` (28 B). STAT_AT uses
`directory:u64|path-length:u16|path:utf8`; success is `kind:u8|reserved:7=0|size:u64`.
QUERY_ROOT uses one DIRECTORY u64; its 72-byte success layout is in the JSON.
Success lengths exclude the common status. Errors have only status:i32.

Scoped paths are bounded UTF-8 relative paths. The protocol ceilings are
1024 B total, without a separate segment-byte ceiling. Smaller filesystem
limits are reported by QUERY_ROOT. Absolute paths, NUL, dot/parent segments, backslash, colon, trailing
dot/space and case variants of `.pxa-*` segments are rejected. Native FAT also
rejects generated short aliases by checking tilde-bearing segments against
actual directory entries; literal `~` in a long filename remains valid.
A Host may use that backend only on a link-free
mount without nested mounts; POSIX instead opens directory descriptors with
no-follow traversal and refuses non-regular or hard-linked files.

Every read/open/seek checks the original mount epoch, grant revision and rights.
Duplicate volume identities are ambiguous and inaccessible. Remounting cannot
revive an old handle. The ESP adapter supports user-selected writable roots and read-only app media. Both support
FILE READ, FS SEEK and optional READ_AT. It does not promise hotplug. No SD
installation guarantee follows from data-read support.

READ_AT uses FILE I/O operation 16 with an exact
`offset:u64|cookie:u64|requested:u32|reserved:u32=0|data[requested]` buffer.
The return value is the number of data bytes (zero at EOF); data starts at
byte 24. Requests contain 1–4096 data bytes. The sequential cursor is unchanged.
Nonzero cookies must increase for each FILE; completed calls retire their
cookie, including backend errors. Invalid headers and overflowing ranges are
rejected before retirement. Reusing a retired cookie returns cancelled.
Operation 17 accepts exactly one nonzero cookie:u64 and idempotently retires
cookies up to that value. Closing the FILE invalidates its entire generation.

This provider profile is bounded and synchronous: no retained Guest pointer,
worker, pending lane, WOULD_BLOCK or async readiness is advertised. The future
asynchronous lane proposal requires separate completion/readiness integration;
it is not implemented by pretending a synchronous callback is asynchronous.
The Host callback is an optional roots-backend tail, checked by struct_size;
old providers retain their existing layout and feature behavior. READ_AT is
advertised per regular file only when the provider implements it. RootInfo
capability bit 0 and max_read_at_bytes=4096 describe this support.

C and C++ SDK calls borrow a caller-owned header/data packet and perform no
allocation or result copy. C also exposes the existing opcode 8 through
build_replace, sharing the canonical path builder with rename.

FS v1 exposes only the private, persistent App data domain. A Host maps one
FS service instance to one verified `(publisher-key-id, app-id)` identity;
every Component in that App sees the same tree. Package assets, system assets,
cache, temporary files, user-granted documents and Secrets are separate
services or domains and are not addressable through FS v1.

The Guest never sees a Host path, descriptor or filesystem implementation.
All names are relative to the App private root and identify bytes, not a
platform-normalized display name. The Host must not apply Unicode case folding
or normalization.

### Staged file creation and replacement in a selected directory

A read-write user-directory grant can request READ, ENUMERATE, WRITE and CREATE
(15). QUERY_ROOT capability bit 1 advertises exclusive staged creation on that
directory. Reopening a grant through a read permission restricts the returned
directory and descendants to the intersection of the grant and permission.
OPEN_AT with the standalone staged-create flag (128) accepts one UTF-8 child
name. Open the parent directory first for nested destinations. The returned
FILE accepts sequential WRITE calls. File I/O operation 18 takes the expected
length as one little-endian u64 and returns zero after publishing the complete
file. Closing an unpublished handle discards its temporary data on an available
volume. An occupied destination returns BUSY, including a concurrent create at
publication. Applications must check write counts and publication status.
QUERY_ROOT capability bit 2 advertises staged replacement. OPEN_AT with
standalone flag 256 accepts one existing regular leaf and requires WRITE.
A missing target returns NOT_FOUND. Write the complete new contents to the
returned FILE and publish with operation 18. Until publication the original
remains available. Closing or losing the handle before publication discards the
staged contents. A provider may report BUSY if the target changed during staging.
On native FAT the Host retains the old name in its reserved recovery directory
during publication and recovers interrupted renames when the directory reopens.

The size limit is set by the destination filesystem. The fixed app media root
and private atomic-write API have their own rights and limits.

### File management in a selected directory

A user-directory picker may grant READ, ENUMERATE, WRITE, CREATE and REMOVE
together (31). QUERY_ROOT capability bit 3 indicates full management support.
Older grants retain their rights. Request a new grant through the picker when
the user wants to manage an existing directory. A read-only permission always
narrows the result, including descendants.

Each operation returns a status with no extra payload. Names are UTF-8 scoped
path segments. Open each immediate parent before issuing the request.

- MKDIR_AT (26) and REMOVE_AT (27) take a parent handle (u64), byte length
  (u16) and name. Creation requires WRITE and CREATE. Removal requires WRITE
  and REMOVE and accepts regular files or empty directories.
- RENAME_AT (28) takes source and destination parent handles (two u64), both
  name lengths (two u16), then the two names. It requires removal rights at
  the source and creation rights at the destination. It never replaces a
  destination. Cross-volume rename returns UNSUPPORTED.
- CHECK_COPY_AT (29) uses the same two-parent payload. It requires READ at
  the source and creation rights at the destination. It rejects existing
  targets and copying a directory into itself or a descendant, including
  through overlapping grants. This check reserves nothing. Use exclusive
  creation and check the publication result.

## Paths

A path is valid UTF-8, between one and 255 bytes, and consists of `/`-joined
segments. A segment is between one and 255 bytes, cannot be `.` or `..`, and
cannot contain NUL, ASCII control characters, `\\` or `/`. Paths have no
leading or trailing `/` and no empty segment. The byte form is canonical: two
different UTF-8 byte sequences are two different names even if a UI happens to
render them alike.

Names whose segment begins `.pxa-` are Host-reserved and are invalid in FS v1.
They allow independently versioned private-data services to keep recovery state
outside the Guest namespace and FS logical-byte accounting.

Every traversal stays within a Host-owned private-root boundary. A POSIX Host
uses descriptor-relative traversal; a linkless filesystem Host validates the
canonical relative path before combining it with the Host-owned root. A Host
rejects a symbolic link, device, socket, FIFO, unsupported file kind or a
regular file with more than one link when those kinds exist. It never resolves
a guest path through a link. These rules apply to every existing parent and
final entry.

## Requests and Handles

`pxa-fs.json` assigns service 5 version 0.1.0. `open`, directory mutation,
`stat` and `seek` are ordinary asynchronous Core requests. Their result begins
with the common `status:i32`; a successful `open` adds `handle:u32`, and a
successful `stat` adds `kind:u8|size:u64`.
The Core v1 preview returns a native `handle:u64` instead. `seek` and
`read-directory` accept that same 64-bit Handle in their request payloads;
typed `pxa_io` and Core close validate its full generation. The v0 layouts
remain available only to Core v0 Components.

An open result is a Component-owned `file` Handle. It is not transferable,
including to another Component of the same App. The Component uses `pxa_io`
operation `read` or `write` for sequential bytes and uses `seek` to move the
shared file position. Files do not block: a normal regular-file read returns
zero only at end of file. Closing the Core Handle closes the file exactly once.
Component stop, fault and authority revocation close all of its files through
the existing Core Handle rules.
The desktop product simulator binds its POSIX private-file root to the signed
publisher key ID and App ID, separate from Storage recovery data.

`open-flags` has read, write, create, exclusive, truncate, append and
directory bits. The directory bit opens an existing directory Handle and may
only be combined with read. `read-directory` returns at most one entry from
that Handle per request: `entry-name`, `entry-kind` and `entry-size`, or a
zero-length `end-of-directory` record. Entry order is unspecified. This small
page size keeps results bounded and does not expose a platform directory cursor.

Directory entry names are length-delimited UTF-8 and are not constrained by the
legacy private-root path limit. SDK decoders must preserve the complete name;
owned results allocate storage from its actual byte length. The underlying
volume and control-message envelope determine the usable range. Scoped open-at
uses the scoped path profile, so a longer entry can be opened relative to its
directory without passing through a legacy private-root path buffer.

The Host reserves completion storage from the actual encoded directory entry
size and writes its records directly into the Runtime event pool. A failed
reservation retains that entry until a later request retries it, so transient
backpressure cannot silently skip a file. A backend's borrowed entry name must
remain valid until the next read-directory on the same resource or its close.

For regular files, at least read or write is required; exclusive requires
create; truncate and append require write.
A Host creates new files with private permissions only.
`remove` removes a regular file or an empty directory; it returns `busy` when
the target regular file is still open in the App. `rename` does not replace an
existing destination in v1. `make-directory` creates exactly one directory;
parents must already exist.

## Quota and Failure Semantics

Each App has a Host-assigned byte quota, reported as a startup resource limit.
Usage is the sum of logical sizes of regular files in the App private tree;
directory metadata, LittleFS encoding overhead and free-space estimates are
not Guest-visible quota units. A write that would exceed the quota fails with
`quota-exceeded` and writes no bytes. Truncation releases logical usage before
the successful open result. Removing a closed regular file releases its size.

No FS v1 operation recursively removes a tree. A failed request makes no
partial protocol-visible result. A Host may report `resource-limit` before
opening a file when its component or App file-handle limit is exhausted.

FS 0.2 adds optional `replace` (opcode 8), with the same path records as `rename`.
It atomically publishes a completed regular file over a closed regular file in
its private filesystem, or into an absent destination. Directories, links and
open source/destination files are rejected. Failure leaves the old destination
intact. A backend without replacement support returns `unsupported`. The POSIX
and ESP LittleFS adapters use the filesystem rename operation and subtract the
replaced file from disk quota usage after success. No body buffer is allocated.

### FS 0.6：后台原子写入（可选）

`async-atomic-write`（feature bit 9）将私有文件的打开、写入、关闭与原子替换交给原生后台执行器。普通 `FILE` 读写接口继续同步。Guest 必须检查能力或处理 `UNSUPPORTED`，不能把事件式请求等同于后台 I/O。

- `atomic-begin (20)`：`temporary_len:u16 | destination_len:u16 | reserved:u32=0 | expected:u64 | temporary:utf8 | destination:utf8`，成功返回 `session:u64`。路径使用既有私有相对路径规则，两者必须不同。
- `atomic-write (21)`：`session:u64 | data:bytes[1..2048]`，成功返回 `written:u32`。Host 在请求返回前复制数据，每个会话最多一个未完成操作，收到结果后再发送下一块。
- `atomic-commit (22)`：`session:u64`，要求已写字节数等于声明值。后台检查关闭结果后原子替换目标，完成结果表示发布完成。失败保留原目标并清理临时文件。
- `atomic-abort (23)`：`session:u64`，关闭并移除临时文件，结束会话；关闭或删除失败会返回错误。

结果沿用 Core 的 `status:i32` 前缀。会话只属于创建它的 Component，使用带代数的标识符，不能传入 `pxa_io`，也不能跨 Component 共享。文件上限为 16 MiB；临时文件和旧文件共同占用私有存储配额。会话数、复制缓冲和执行队列均有界，队列忙时返回 `WOULD_BLOCK`。同一应用的活跃会话不能复用或交叉占用临时、目标路径。

会话占用与普通文件共用的资源预算；Host 可以只提供一个会话。应用不能假设至少能并发保存两个文件。写入或提交因队列忙而未被接受时，会话和已完成字节数保持不变，可在稍后重试同一操作。后台返回零进展或超出本次请求长度的写入结果会作为 I/O 错误终止会话，不能发布不完整文件。

普通同步 FS 操作与后台写入共享后端保护锁，同一应用在保存期间调用同步打开、读取、关闭或目录操作仍可能等待后台 I/O。需要保持前台响应的应用应等待异步完成事件，避免在等待期间使用同步 FS 轮询保存状态。请求被接受后遵循 Core 的提交语义，取消请求不保证撤销已接受的操作；需要放弃一个空闲会话时使用 `atomic-abort`。

Host 只在 Runtime 所在线程提交完成事件；工作线程不访问 Guest 内存、Runtime 或 Core 句柄表。取消、Component 停止后不交付迟到结果，尚未发布的数据会尝试清理；介质断开等原因可能保留临时文件，后续新会话可覆盖其临时路径；原子替换已经发生时，取消不能撤回它。激活销毁按“标记取消 → 排空执行器 → 关闭和清理 → 释放后端及工作区”执行。掉电时的介质持久性取决于底层文件系统，原子替换不等于跨文件系统事务。

## 用其他应用打开（FS 0.7 / 0.8）

可选能力 `open-with`（bit 10）的 `OPEN_WITH_AT`（24）接收一个本组件持有的可读 DIRECTORY 句柄和相对文件名。请求体为小端 u64 句柄、u16 字节长度及 UTF-8 路径。成功响应仅含状态码，表示系统已显示选择器。用户可以取消，也可以选择声明该文件类型的已安装应用。

FS 0.8 增加可选的 `open-default`（bit 11）。`OPEN_DEFAULT_AT`（25）采用与 24 相同的请求格式、只读授权与挂载校验。有效默认或唯一候选直接启动，多候选无有效默认时显示同一选择器。无匹配（含未识别类型）返回 NOT_FOUND。成功仅表示请求启动已获接纳或选择器已显示。旧 Host 不识别此操作时返回 UNSUPPORTED，调用方可继续使用 24 或内置预览。

ESP Host 在处理这次请求时验证目录权限、文件类型和前台调用方。系统选择器按需查询已安装清单，接收方通过既有 VIEW 事件取得单个只读文件句柄。挂载代次随请求传递，换卡后原请求失效。旧 Host 或缺少选择器的 Host 返回 UNSUPPORTED，未找到处理应用返回 NOT_FOUND。
