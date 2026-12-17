/* PXA reactors are single-threaded. WASI SDK 35 shares the implementation
 * of musl's untimed stdio lock wait with timed sleeps. Specialize only the
 * untimed call: a changed word returns immediately, and a real wait would
 * deadlock, which traps as in wasi-libc's single-thread implementation.
 * Explicit timed waits and poll_oneoff still require normal import checks. */
#if !defined(__wasi__) || defined(__wasm_atomics__)
#error "PXA's untimed wait is only for single-threaded WASI reactors"
#endif

#ifdef __cplusplus
extern "C"
#endif
void __wrap___futexwait(volatile void *word, int expected, int private_lock)
{
    (void)private_lock;
    if (*(volatile int *)word == expected)
        __builtin_trap();
}
