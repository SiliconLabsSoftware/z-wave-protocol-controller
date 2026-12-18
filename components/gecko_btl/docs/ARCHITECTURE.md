# Gecko bootloader architecture

## Role

`gecko_btl` implements the Gecko UART XMODEM flashing protocol over a caller-supplied byte transport. It has no Z-Wave, MQTT, serial-device or configuration dependency. Image storage, admission, entering the bootloader and application reconnection belong to OTW.

## Structure

- [`include/gecko_btl.hpp`](../include/gecko_btl.hpp) defines `transport`, `bootloader`, typed results, progress callbacks and named timeout/retry constants. `make_gecko_bootloader()` creates the implementation with a borrowed transport that must outlive it.
- [`src/gecko_btl.cpp`](../src/gecko_btl.cpp) checks the GBL header and implements menu wait, upload, cleanup/retry and run.
- [`src/screen_parser.hpp`](../src/screen_parser.hpp) and its implementation parse fragmented bootloader screens, flow-control bytes and block/file errors, including embedded NULs. Results preserve the error code and raw line.

## Call flow

The caller checks `is_gbl_image()`, enters bootloader mode through its own mechanism, and calls `wait_for_menu()`. Menu detection waits for `BL >` without writing. `upload()` sends the single byte `1`, waits for begin-upload and `C`, then sends 128-byte XMODEM-CRC blocks. Blocks carry a wrapping sequence number and its complement, CRC16-CCITT initialized to zero, and `0xFF` final-block padding. Progress follows acknowledged blocks and excludes padding.

ACK advances, NAK retries a block, and CAN leads to bootloader diagnostics. EOT finishes the upload and waits for the completion screen/menu. Recoverable failures return to the menu with bounded CAN cleanup and may retry the whole upload. Explicit image rejection is not retried. The public constants bound block sends, menu waits and whole-upload attempts. Read/write errors return immediately as `transport_error`, without cleanup or retry. A stopped transport returns `stopped` without further protocol work.

`run()` writes only the single byte `2`. The caller decides when running is appropriate and observes whether the application actually starts. This component does not implement other menu operations or signature/version/product validation.

## Integration

`otw::ncp_transport` adapts `zwave_component::ncp_link` to this library's transport and splits reads into stop-aware slices. `otw::session` injects a `bootloader`, owns the Serial API `0x27` entry and `SERIAL_API_STARTED` detection/ACK, and maps typed results to MQTT reasons. The coordinator owns suspension, reconnection, reporting and safe shutdown. Dependencies flow from `otw` to the `gecko_btl` static library, never back through the component connector. The library links the shared CRC16 and logging utilities privately.

## Tests

[`test/test_gecko_btl.cpp`](../test/test_gecko_btl.cpp), [`test/test_gecko_btl_upload.cpp`](../test/test_gecko_btl_upload.cpp) and [`test/test_screen_parser.cpp`](../test/test_screen_parser.cpp) use a mock transport to cover GBL checks, split screens, XMODEM framing/CRC/padding, retry limits, cancellation, diagnostics, I/O errors and stopped operations. OTW session/coordinator tests separately cover mapping, Serial API entry/start and recovery through injected bootloader/link interfaces. Hardware validation belongs to the integrated OTW path. Protocol error cases use mocks.
