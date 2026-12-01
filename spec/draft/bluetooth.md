# Bluetooth discovery 0.1

A component declares the optional `bluetooth` service in its package manifest.
Include `pxa_bluetooth.h` from the Guest C SDK. Call
`pxa_bluetooth_request_capabilities` to determine which discovery transports
this host exposes. Bit 0 is BLE and bit 1 is Classic. Switching adapter power
belongs to system Settings. Scanning while power is off can return BAD_STATE.
A manifest that requires a particular transport may declare the service feature
`le-discovery` or `classic-discovery`. The activation bits match the runtime
capability mask, so a Classic-only application can be rejected on a BLE-only board
before its component is started.

1. Request permission `bluetooth.scan` scoped to `nearby`.
2. From the foreground component call `pxa_bluetooth_request_scan_open` with that
   permission handle and one supported transport. The completion returns a
   component-owned scan handle. BUSY means another discovery is in progress.
3. Call `pxa_bluetooth_request_scan_read` with the handle, previous generation
   and first index. A previous generation of zero requests records. Reusing the
   latest generation returns just metadata while nothing has changed. A page
   contains at most four devices. For following pages request records with zero
   and increasing first indices. Restart at index zero if the generation changes.
   A zero scanning flag marks completion; inspect last_error for radio failures.
4. Close the scan handle using `pxa_close_handle` as soon as the results are
   consumed. Closing, permission revocation, leaving foreground and component
   teardown release the session. After natural completion, another scan can
   supersede the result cache. Reads on a displaced session return NOT_FOUND.

Methods use Core 2 payload-only calls and reliable token-addressed completions.
The address and UTF-8 name returned by `pxa_bluetooth_device_at` borrow the
completion payload for the duration of the callback. An empty name indicates
that the device advertised no name. Device addresses use display order. LE
address type is provider-reported, and should be retained alongside the
address and transport when deduplicating. Private addresses can rotate.

The machine-readable wire format is in [pxa-bluetooth.json](pxa-bluetooth.json).
