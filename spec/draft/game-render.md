# PXA GameRender Service 1.6.0

GameRender 1.6 adds `rgb565-batches` (feature bit 7) and
`EXECUTE_RGB565` (Handle I/O `0x10d`) on compute contexts. Ordered fills and
RGB565LE blits can draw directly into application-owned logical frames or an
acquired Surface. Blits support exact nearest-neighbour scaling, horizontal
flip, transparent zero and per-command channel brightness. See the
[compute protocol](game-render-compute.md#rgb565-batches) for memory ownership,
sampling and validation rules. No palette conversion or extra framebuffer is
required; presentation remains a separate Surface operation.

GameRender 1.4 adds `priority-tile-batches` (feature bit 6) and
`EXECUTE_PRIORITY_TILES` (Handle I/O `0x10a`). A compute context accepts a
bounded batch of 8×8 INDEX8 tile and RGB565LE palette snapshots, writing
borrowed RGB565LE color and 8-bit priority planes. Index zero is transparent.
A pixel is written only when `compare_depth > priority`, then receives the
command's `write_depth`. Flips and cropping preserve command order for each
output pixel. This operation does not allocate a display or present a frame.

The 32-byte header and 24-byte command layouts are generated from
`pxa-game-render.json`. Sources use packet-relative offsets; both output
planes use Guest linear-memory offsets and a common pitch in pixels.
`destination` addresses the first cropped output pixel. Palettes contain
4, 16, or 256 entries; every tile index must fit the palette. The entire
packet and both output planes must be disjoint. All commands and source
ranges are validated before any writes, including commands after a valid
prefix. Any error leaves both planes unchanged: a backend rejects before
starting, or finishes and joins all ranges successfully. This allows safe
local fallback without copying the output planes. Borrowing ends on return.

The C SDK provides `pxa_game_render_tiles.h`; C++ provides
`game::PriorityTileBatch` and `RasterContext::execute`. Both builders use
caller-owned bounded storage, with commands at the front and snapshots at
the back. Reserve or copy sources, append commands, then execute. Snapshot
mutable caches before reuse. On older Hosts, negotiate feature bit 6 or
handle `UNSUPPORTED` by drawing the batch locally. Do not reorder fallback
rendering across a queued batch.

With Clang targeting Wasm, defining `PXA_GAME_RENDER_WASM_PACKED_CODEC=1`
uses layout-checked bulk-memory copies for command encoding. Source
snapshots retain `memmove` semantics. Other targets use the portable encoder.

Host worker ranges use priority-plane bytes as pixel ownership units. Each
range also owns the corresponding RGB565 pixels. A backend must align both
output-plane boundaries for its cache/coherency requirements, or execute
serially; `pxa_raster_compute_partition_safe` checks this additional constraint.


GameRender 1.3 adds `exact-indexed-blit` (feature bit 5) and
`BLIT_INDEXED_RECT` (Handle I/O `0x109`). It uses the same 64-byte descriptor
and validation rules as `BLIT_INDEXED_FRAME` (`0x108`), but samples exactly
`sx = floor(x * source_width / target_width)` and
`sy = floor(y * source_height / target_height)`. Equal dimensions preserve
every source pixel. The older operation retains its 320×240 logical grid.

The target offset may point inside an acquired RGB565LE Surface; its pitch
remains the pitch of the whole Surface. This permits letterboxing without a
temporary framebuffer, full-screen conversion, or image upload. Only the
specified rectangle is written. Palette and source bytes, optional cursor,
and the descriptor must be disjoint from all written bytes. Validation failure
writes nothing. No borrowed pointer survives the synchronous call: a parallel
backend must finish all disjoint byte ranges before returning, including an
odd byte boundary through a RGB565 pixel. Presentation is a separate Surface
operation after completion.

The C SDK exposes `pxa_game_render_blit_indexed_rect`, and C++ exposes
`game::RasterContext::blit_rect`. Clients can require the feature or fall back
on `UNSUPPORTED`; they must not silently use `0x108` as an exact sampler.

Compute contexts are created by `CREATE_RASTER_CONTEXT` (3), with no Surface,
framebuffer or persistent texture allocation. Generic sampled texture runs and
compute telemetry use the [compute protocol](game-render-compute.md).
Applications must be rebuilt against the current SDK; engine projection,
depth conversion and hardware-specific audio models belong to applications.

GameRender is the low-overhead 2D and software-3D path. It owns persistent
palettes and textures, validates compact draw lists, and rasterizes into
Host-owned RGB565 buffers. Surface remains the API for applications that
already own complete pixel frames.

The service ID is 18. `CREATE_CONTEXT` returns a
`PXA_RESOURCE_GAME_RENDER_CONTEXT` handle plus the supported command mask and
resource limits. Closing the handle releases all renderer resources and removes
its visible layer.

## Context creation

`CREATE_CONTEXT` accepts an eight-byte request: `width:u16, height:u16,
buffer_count:u8, flags:u8, reserved:u8, scratch_mode:u8`. A zero
`scratch_mode` preserves the depth buffer used by earlier clients. The
optional twelve-byte form appends `max_draw_bytes:u32`; this must be between
32 and 49152 bytes. The successful result after status is `handle:u32,
capabilities:u32, max_draw_bytes:u32, max_texture_dimension:u16,
max_textures:u8, reserved:u8`.

The signed Core v1 preview keeps the same creation request but returns a native
Host `handle:u64` in the successful result. The remaining fields keep their
order and width. The result after `status:i32` is 20 bytes for
`CREATE_CONTEXT` and 32 bytes for `CREATE_AUTO_CONTEXT`; the complete success
payloads are 24 and 36 bytes. The 64-bit Handle has a one-based 32-bit slot
index and a 32-bit generation, and is used unchanged by typed I/O and close.
Core v0 still receives the 32-bit result described above.

`CREATE_AUTO_CONTEXT` uses `width` and `height` set to zero and replaces the
reserved byte with `requested_scale:u8`; zero asks the target board for
its default. A nonzero request must be one of the board-declared scales.
It accepts the same scratch mode and optional DrawList limit.
The board owns the supported integer scale set and its default; the generic
service only validates the request and resolves the target. Its successful
result extends the legacy fields with
`display_width:u16, display_height:u16, render_width:u16, render_height:u16,
render_scale:u8, supported_scale_mask:u8, reserved:[2]`. Guests use display
coordinates for input and UI, and convert them to render-buffer coordinates
through the SDK helper.

`PREFER_DIRECT_SCANOUT` is advisory. A Host may still compose when trusted UI
or system overlays are visible. The ESP profile supports one Surface or
GameRender context at a time because both ultimately target the same panel.
The service imposes no configured width or height ceiling; non-zero dimensions
are passed to the backend, which may return a resource error if allocation is
not possible.

The scratch mode is fixed for the context lifetime:

| Mode | Scratch bytes per render buffer | Use |
| --- | ---: | --- |
| `DEPTH16` (0) | `2 × width × height` | Depth-tested polygons, painter depth, and legacy coverage lists |
| `NONE` (1) | 0 | Clear, flat quads, sprites, and painter polygons without coverage |
| `COVERAGE_2BIT` (2) | `2 × ceil(width / 8) × height` | Two one-bit coverage planes |

Hosts reject a DrawList that requires a scratch mode unavailable in the
context. Requesting a nonzero `max_draw_bytes` reserves bounded mailbox
storage during context creation, removing DrawList growth allocations from
frame submission. The returned `max_draw_bytes` is the accepted limit. The
ESP backend keeps three DrawList slots, so a bounded context reserves three
times that limit; choose the smallest limit that accommodates the largest
frame. An absent limit keeps the legacy grow-on-demand behavior.

## Resource and frame IO

The context handle accepts the following operations; `BIND_ASSETS` requires
Core v1 and service feature bit 0 (`asset-bindings`):

```text
PXA_GAME_RENDER_IO_UPLOAD     0x100
PXA_GAME_RENDER_IO_SUBMIT     0x101
PXA_GAME_RENDER_IO_TELEMETRY  0x102
PXA_GAME_RENDER_IO_BIND_ASSETS 0x103
PXA_GAME_RENDER_IO_DIAGNOSTICS 0x104
PXA_GAME_RENDER_IO_SUBMIT_TRACE 0x105
```

`BIND_ASSETS` accepts an atomic batch of texture/palette resource handles,
with handle zero meaning explicit unbind. The exact layout and ownership
rules are in [Assets](assets.md#async-service-and-ownership). Every handle is
validated before any binding changes. The backend retains new references;
the caller may close its Guest handles after a successful bind. Old frames
continue using their captured objects. This performs no file I/O, decoding,
or pixel copying, and does not change the DrawList wire format.

Uploads install a 256-entry RGB565 palette, a lit RGB565 palette with up to 256
rows of 256 entries, or an INDEX8 texture in a persistent slot. Resources
remain resident across frames. An upload atomically replaces a binding for
subsequent submissions. Every accepted frame retains an immutable snapshot of
its bindings, including its palette, until rasterization finishes or the frame
is dropped. Uploading after the first frame is supported on ESP and desktop;
replacing a binding cannot change a previously submitted frame. Pixel data is
shared by reference rather than copied per frame. Closing the context cancels
queued frames and defers destruction of resources used by an executing frame.
CPU-rasterized source textures are released after rasterization, independently
of the displayed framebuffer's lifetime. Allocations and last-reference frees
run outside the surface critical section.
Clear and RGB565 flat-quad lists do not require a palette upload; commands
that read palette entries are rejected when the corresponding resource is
missing.

`REGION_UPLOAD` (context bit 16) extends `UPLOAD` only. Never put this bit
in a DrawList's required mask. On a context without it, send a full resource.
For Raster ABI 1.7 the 20-byte little-endian `PXUR` header is `magic:u32,
major:u16, minor:u16, kind:u8, slot:u8, x:u8, y:u8, width:u16, height:u16,
payload_bytes:u32`. Kinds 1–3 still require `x = y = 0`.

- Kind 4 replaces an INDEX8 rectangle at `(x,y)` in a bound texture. Send
  `width × height` bytes, packed left to right, top to bottom.
- Kind 5 replaces `height` entire RGB565LE palette rows starting at row `y`.
  Set `slot = x = 0` and `width = 256`. Send `512 × height` bytes.

Neither operation resizes the binding. Empty or out-of-bounds patches are
invalid; an absent binding returns `NOT_FOUND`. Under serialized binding access,
the reference backends may apply a small patch in place when the binding is
the sole owner. Any retained handle, cache entry or frame snapshot forces a
copy. Budget for both copies. A failed allocation or a concurrent replacement
does not publish a partial patch. After `WOULD_BLOCK`, recheck the binding
before retrying; this is not a compare-and-swap against a Guest generation.

By default submit validates and copies a complete, bounded DrawList into a latest-wins
mailbox. It never waits for rasterization, display rotation, TE, or SPI. The
presenter rasterizes only the newest pending list and counts replaced lists as
dropped frames. With `BORROW_COMMANDS`, the backend consumes the command
bytes synchronously instead; display remains asynchronous.

Raster ABI 1.7 supports clear, flat quad, textured depth quad, sprite, sprite
batch, and triangle batch records. Sprite batches share texture, blend flags,
and optional solid color across compact 16-byte instances. Triangle batches
share texture or solid color across screen-space 12-byte vertices; every three
vertices form one depth-tested triangle. Coordinates and UV values use signed
12.4 fixed point and depth uses reciprocal-compatible Q8 values.

Hosts advertising `PAINTER_POLYGON` also accept the painter flag on textured
quad and triangle-batch records. Painter polygons are convex affine scanlines,
execute in list order without reading or writing depth, and use each vertex's
light value as a row in the lit palette. Solid painter polygons carry an
8-bit palette index instead of RGB565. `TRANSPARENT_INDEX0` skips texel zero.

Hosts advertising `LIT_PALETTE_DEPTH` also accept the `LIT_PALETTE` flag on
depth-tested textured quad and triangle-batch records. The light value selects
a row in the uploaded lit palette, avoiding per-pixel RGB565 multiplication
without changing depth testing or affine/perspective UV selection.

Hosts advertising `DEPTH_CUTOUT` accept `TRANSPARENT_INDEX0` on depth-tested
textured quad and triangle-batch records. Texel index zero skips both color and
depth writes, providing low-cost cutout or ordered-dither transparency without
an alpha buffer, blending pass, or additional full-frame storage.

Hosts advertising `FIXED_ALPHA_BLEND` accept `BLEND_75` on textured painter or
depth-tested polygons. Each covered pixel combines three parts source and one
part destination RGB565 using shifts and masks. The depth-tested form reads depth but
does not write it, allowing back-to-front translucent surfaces without an
alpha buffer or another full-frame allocation.

Hosts advertising `COVERAGE_MASK` use two one-bit planes
for near-to-far opaque coverage and deferred translucent coverage. Textured
painter quads may carry perspective UVs when `PAINTER_PERSPECTIVE` is also
advertised; `AFFINE_UV` remains an explicit cheaper option. Starting with ABI
1.7, `SOLID_COLOR | PAINTER | AFFINE_UV | COVERAGE_MASK` carries direct RGB565
(rather than a palette index) so opaque billboards participate in the same
coverage test as textured terrain.

The 104-byte telemetry record reports submitted and dropped frames, draw bytes,
covered pixels, host raster time, queue/presentation time, command counts,
rejected lists, and last-frame values.

### Optional display-context diagnostics

Both operations return the exact buffer length on success. Older Hosts may
return `UNSUPPORTED`; the 104-byte telemetry record is unchanged. The layouts
in `pxa-game-render.json` are little-endian. Counters are scoped to one context.

`DIAGNOSTICS` takes 72 bytes. The texture mask and palette flag describe the
current bindings, not allocations retained by earlier frames. The revision
advances once per successful upload or binding batch, including unbinds.
Uploaded bytes include headers but not failed uploads or asset bindings.
The last submit and upload statuses reflect the most recent attempts;
`would-block` counts backpressured submissions. These are independent of the
last validation fault, which remains available after a successful frame.

Fault reasons: 0 none, 1 header/list, 2 record, 3 missing texture, 4 missing
palette, 5 zero projected area, 6 stale frame ID. For a record fault, offset
is measured from the start of the DrawList and command index is zero-based.
An index of `UINT32_MAX` means no specific command, slot 255 means no texture.
Ignore fault details when reason is zero. No validation rule is relaxed.

`SUBMIT_TRACE` takes 200 bytes. Set the first `u32` to 0 to read, 1 to clear
and start, or 2 to stop without clearing. Start requires a Host clock. The
result contains `enabled:u32, count:u32` and at most eight 24-byte samples,
oldest first. Each sample records frame ID, Host receive time in microseconds,
synchronous submit duration (saturated to `UINT32_MAX` microseconds), and
status, including failed attempts. Timestamps do not indicate panel visibility.
Tracing starts disabled and adds no clock reads while disabled.
