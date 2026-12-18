#ifndef PXA_WAMR_ENGINE_H
#define PXA_WAMR_ENGINE_H

#include <stddef.h>
#include <stdint.h>

#include "pxa/activation.h"
#include "pxa/runtime.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Layer 2 reference adapter: WAMR implementation of the Component engine
 * (`pxa_component_engine_t`). Mirrors the legacy C++ WAMR host semantics:
 *  - loads one Artifact (portable Wasm or AOT) per Component from the package
 *    root through a seekable Artifact reader (or legacy read_artifact);
 *  - binds the `pxa.core.v2` natives;
 *  - calls the guest exports pxa_app_start / pxa_app_on_event / pxa_app_stop;
 *  - optional guest-call deadline: poll pxa_wamr_engine_poll_deadlines from a
 *    host timer to abort overdue calls with wasm_runtime_terminate. Hosts that
 *    need an operator decision can take an expired deadline, then extend or
 *    terminate that active call explicitly.
 *
 * The adapter is single-owner-thread. The component table lives in the
 * caller-supplied workspace. WAMR uses a fixed pool there unless the Host
 * provides the runtime allocator callbacks, in which case all WAMR allocations
 * are made and released on demand. By default each Component also gets a
 * distinct maximum-sized module buffer in the workspace. Hosts may instead
 * provide the paired Artifact allocator callbacks. The adapter releases each
 * temporary Artifact after loading when WAMR reports that its underlying
 * buffer is freeable. With open_artifact, ordinary AOT is read directly into
 * its final code mapping; temporary metadata is released before instantiation.
 * Custom sections use the buffered loader to preserve borrowed payloads.
 * Interpreted Wasm retains its source until unload. XIP is unsupported.
 * Event delivery copies into a reusable Guest buffer owned by the instance.
 */

/* A UI launch with full display geometry, a 63-byte locale and text
 * direction uses 258 bytes including service version and record headers. */
#define PXA_WAMR_ENGINE_MAX_CONFIG_BYTES ((size_t)264)

typedef void (*pxa_wamr_synchronize_fn)(void *context);
typedef void *(*pxa_wamr_artifact_allocate_fn)(void *context, size_t size);
typedef void (*pxa_wamr_artifact_release_fn)(void *context, void *memory);
typedef void *(*pxa_wamr_runtime_allocate_fn)(void *context, size_t size);
typedef void *(*pxa_wamr_runtime_reallocate_fn)(void *context, void *memory,
                                                size_t size);
typedef void (*pxa_wamr_runtime_release_fn)(void *context, void *memory);

/* Owner-thread native maintenance only: never enter Guest code or destroy the
 * active instance. deadline_us=0 performs a nonblocking maintenance pass.
 * Otherwise pump native completions/input and wait at most until the absolute
 * monotonic deadline. Return OK to retry the mailbox, WOULD_BLOCK on timeout,
 * or CANCELLED to leave this Guest call before deferred lifecycle mutation.
 * Cancellation unwinds the stack: stop that instance after return, then
 * process the retained command. Never resume or re-enter a cancelled loop.
 * The Host must make its maintenance/wakeup protocol free of lost wakeups. */
typedef pxa_status_t (*pxa_wamr_cooperate_fn)(void *context,
    pxa_component_t component, uint64_t deadline_us);

/* One open, seekable Artifact. Short reads are allowed; zero before EOF is
 * an I/O error. The owner thread closes it on every success/failure path.
 * Keeping the same handle avoids reopening a different file between reads. */
typedef struct {
    void *context;
    uint64_t size;
    pxa_status_t (*read_at)(void *context, uint64_t offset, uint8_t *output,
                           size_t capacity, size_t *size);
    void (*close)(void *context);
} pxa_wamr_artifact_reader_t;
typedef pxa_status_t (*pxa_wamr_artifact_open_fn)(
    void *context, pxa_bytes_t path, pxa_wamr_artifact_reader_t *output);

/* POSIX/VFS implementation, shared by desktop, Flash filesystems and SD.
 * No file-sized allocation or stdio cache; ignores context. */
pxa_status_t pxa_wamr_open_artifact_file(
    void *context, pxa_bytes_t path, pxa_wamr_artifact_reader_t *output);

typedef struct {
    uint32_t struct_size;
    void *host_context;
    /* Required unless open_artifact is configured: read one Artifact file
     * into `output` (bounded). A call with
     * output == NULL and capacity == 0 queries its size without reading it. */
    pxa_status_t (*read_artifact)(void *host_context, pxa_bytes_t path,
                                  uint8_t *output, size_t capacity,
                                  size_t *size);
    /* Required when call_timeout_us != 0: monotonic microseconds. */
    uint64_t (*now_us)(void *host_context);
    /* Optional: called before pxa_app_start, with the runtime component
     * handle resolved. Hosts bind per-component services (e.g. Window) here,
     * mirroring the legacy C++ Start() semantics. */
    pxa_status_t (*prepare_start)(void *host_context, pxa_component_t component,
                                  uint64_t instance_id, uint8_t kind);
    uint64_t call_timeout_us; /* 0 disables deadline tracking */
    uint32_t guest_stack_size; /* default 16384 when 0 */
    /* Heap inserted by WAMR for Host-side Guest-memory allocations. This is
     * separate from a libc heap implemented by the Wasm module. */
    uint32_t host_managed_heap_size; /* default 16384 when 0 */
    uint16_t max_components;
    /* Enables the capability-checked WASI Preview 1 reactor environment. */
    uint8_t wasi_enabled;
    /* Fixed WAMR pool size, default 1 MiB when zero. Ignored when the runtime
     * allocator callbacks below are configured. */
    size_t pool_bytes;
    /* Largest Artifact when module buffers live in the engine workspace.
     * With an artifact allocator, zero disables the preflight size limit and
     * lets the allocator accept or reject each exact-sized Artifact. */
    size_t max_module_bytes;
    /* Optional pair used only for active-call/deadline state. Configure both
     * when watchdog APIs can run on a thread other than the owner thread. */
    void *synchronization_context;
    pxa_wamr_synchronize_fn enter_critical;
    pxa_wamr_synchronize_fn leave_critical;
    /* Optional pair. When absent, max_components independent module buffers
     * are included in the engine workspace. When present, the adapter queries
     * the Artifact size and makes an exact-sized allocation for buffered loads
     * (Wasm, custom-section AOT, or the legacy reader). WAMR's
     * ownership result determines whether it is released after loading or
     * retained until wasm_runtime_unload() completes. */
    void *artifact_allocator_context;
    pxa_wamr_artifact_allocate_fn allocate_artifact;
    pxa_wamr_artifact_release_fn release_artifact;
    /* Optional all-or-none callbacks for on-demand WAMR allocations. The
     * reallocator must preserve the old allocation when it returns NULL. */
    void *runtime_allocator_context;
    pxa_wamr_runtime_allocate_fn allocate_runtime;
    pxa_wamr_runtime_reallocate_fn reallocate_runtime;
    pxa_wamr_runtime_release_fn release_runtime;
    /* Preferred over read_artifact. Ordinary AOT is read in bounded chunks
     * directly into its final executable mapping. Wasm retains a bounded-by-
     * file-size buffer for the interpreter. XIP is deliberately unsupported.
     * read_artifact remains optional for existing embedders. */
    pxa_wamr_artifact_open_fn open_artifact;
    /* Opt-in Core 2.1 main-loop support; requires now_us. No extra thread. */
    pxa_wamr_cooperate_fn cooperate;
} pxa_wamr_engine_config_t;

typedef struct pxa_wamr_engine pxa_wamr_engine_t;

/* Metadata and return value for one guest event callback. Payload bytes are
 * intentionally not exposed because the adapter releases its temporary
 * guest buffer before returning. */
typedef struct {
    pxa_request_token_t request_token;
    size_t payload_size;
    int32_t guest_result;
    uint16_t service;
    uint16_t opcode;
    /* Set after the event has been removed from the mailbox. */
    uint8_t event_consumed;
    /* Stop this instance after the native call returns, then process the
     * deferred lifecycle command. Never deliver another event to this loop. */
    uint8_t cooperative_cancelled;
} pxa_wamr_event_result_t;

/* WAMR allocation occupancy and high-water mark since engine initialization.
 * total_bytes is zero for an on-demand allocator with no adapter-level cap. */
typedef struct {
    uint32_t total_bytes;
    uint32_t current_bytes;
    uint32_t peak_bytes;
    /* Live default linear-memory address ranges, sampled after instantiate
     * and every Guest callback. Includes Guest stack/data/heap, not just live
     * malloc bytes; free() does not reduce these ranges. Platform mmap/reserve
     * paths can bypass the WAMR allocator, while embedded heap paths overlap
     * current_bytes. Do not blindly sum the two counters as physical RAM. */
    uint64_t linear_current_bytes;
    uint64_t linear_peak_bytes;
    /* Artifact buffer capacity still retained by the adapter, separate from
     * WAMR allocator accounting. Fixed buffers are part of engine workspace. */
    uint64_t artifact_buffer_bytes;
    /* Retained Guest event-buffer capacities, included in linear memory and
     * possibly WAMR allocator bytes above; not additional physical memory. */
    uint64_t event_buffer_bytes;
} pxa_wamr_memory_snapshot_t;

size_t pxa_wamr_engine_workspace_size(const pxa_wamr_engine_config_t *config);
pxa_status_t pxa_wamr_engine_init(void *workspace, size_t workspace_size,
                                  const pxa_wamr_engine_config_t *config,
                                  pxa_wamr_engine_t **output,
                                  pxa_component_engine_t *engine_output);
void pxa_wamr_engine_deinit(pxa_wamr_engine_t *engine);
pxa_status_t pxa_wamr_engine_memory_snapshot(
    const pxa_wamr_engine_t *engine, pxa_wamr_memory_snapshot_t *output);

/* Bind the runtime the pxa.core.v2 natives dispatch into. */
void pxa_wamr_engine_set_runtime(pxa_wamr_engine_t *engine,
                                 pxa_runtime_t *runtime);

/* Optional start configuration (e.g. job schedule) passed to
 * pxa_app_start. Keyed by instance_id; call before activation. */
pxa_status_t pxa_wamr_engine_set_config(pxa_wamr_engine_t *engine,
                                        uint64_t instance_id,
                                        pxa_bytes_t config);
/* Host policy for pxa_app_start only, on the engine owner thread. Set from
 * prepare_start after instantiation. Zero uses the engine default. */
pxa_status_t pxa_wamr_engine_set_start_timeout(pxa_wamr_engine_t *engine,
    pxa_component_t component, uint32_t timeout_us);

/* Deliver one pending event to the guest. Returns PXA_STATUS_WOULD_BLOCK when
 * the mailbox is empty. Negative results mean the guest or event contract
 * failed and the Host should fault the Component. */
pxa_status_t pxa_wamr_engine_deliver_event(pxa_wamr_engine_t *engine,
                                           pxa_runtime_t *runtime,
                                           pxa_component_t component);

/* As above, also returns the event metadata, consumption state, and Guest
 * callback result. RESOURCE_LIMIT with event_consumed == 0 leaves the event
 * queued and the Component intact, allowing the Host to retry after memory is
 * available. This also lets Hosts resolve events whose result has Host
 * semantics, such as PXA_WINDOW_BACK_REQUESTED. */
pxa_status_t pxa_wamr_engine_deliver_event_result(
    pxa_wamr_engine_t *engine, pxa_runtime_t *runtime,
    pxa_component_t component, pxa_wamr_event_result_t *output);

/* Abort guest calls that exceeded the deadline. Call from a host timer.
 * Cross-thread use requires the synchronization callbacks in the config.
 * Returns 1 when a call was terminated. */
int pxa_wamr_engine_poll_deadlines(pxa_wamr_engine_t *engine,
                                   uint64_t now_us);

/* Atomically expire only the specified Component's active call. A Host can
 * isolate an optional service timeout without stopping a foreground app or
 * racing a completed call followed by a call in a different Component. */
int pxa_wamr_engine_poll_component_deadline(pxa_wamr_engine_t *engine,
                                           pxa_component_t component,
                                           uint64_t now_us);

/* Take one expired deadline without terminating the guest call. The deadline
 * is disarmed so this returns 1 only once until the host extends it. */
int pxa_wamr_engine_take_expired_deadline(pxa_wamr_engine_t *engine,
                                          uint64_t now_us);

/* True until the reported call ends, reaches a valid event wait, or the Host
 * resolves it. A later call does not keep an older timeout prompt alive. */
int pxa_wamr_engine_expired_call_pending(const pxa_wamr_engine_t *engine);
/* Atomically act only on the reported, still unresponsive call. Returns zero
 * after recovery, preventing stale UI decisions from stopping a healthy call.
 * wait != 0 grants another timeout interval; wait == 0 terminates that call. */
int pxa_wamr_engine_resolve_expired_call(pxa_wamr_engine_t *engine,
                                        int wait, uint64_t now_us);

/* Extend an active call from now by its configured deadline. */
int pxa_wamr_engine_extend_active_deadline(pxa_wamr_engine_t *engine,
                                           uint64_t now_us);

/* Terminate the active guest call. Returns 1 when a call was terminated. */
int pxa_wamr_engine_terminate_active_call(pxa_wamr_engine_t *engine);

/* 1 while a guest call is executing. */
int pxa_wamr_engine_busy(const pxa_wamr_engine_t *engine);

/* Owner-thread diagnostic for a failed instance's linear-memory mapping.
 * A zero requested size means no such failure was recorded. Reading clears it. */
typedef struct {
    size_t requested_bytes;
    size_t largest_block_bytes;
} pxa_wamr_memory_failure_t;
pxa_wamr_memory_failure_t pxa_wamr_engine_take_memory_failure(pxa_wamr_engine_t *engine);
/* Optional execution modes backed by this configured engine. Use this when
 * building package activation profiles; version numbers alone are insufficient. */
uint32_t pxa_wamr_engine_execution_models(const pxa_wamr_engine_t *engine);
/* Bit (1u << PXA_ARTIFACT_*) for formats supported by the actual engine build. */
uint32_t pxa_wamr_engine_artifact_kinds(const pxa_wamr_engine_t *engine);
/* Build-only admission inventory, safe before initialization and after teardown.
 * It does not allocate an engine or promise that a future load will succeed. */
uint32_t pxa_wamr_engine_build_artifact_kinds(void);

#ifdef __cplusplus
}
#endif

#endif
