# OTW NCP firmware update

Over-The-Wire (OTW) updates the controller's Network Co-Processor (NCP) firmware over its existing serial connection. ZPC stays running, publishes progress over MQTT, reconnects to the NCP and continues operation after a successful update. End-node firmware updates use the separate [OTA API](../../ota/docs/ota.md). Their images and sessions are independent.

## Prerequisites

Use a 700- or 800-series NCP with the Gecko UART XMODEM OTW bootloader and a signed `.gbl` image built for that product and bootloader key. 500-series controllers are unsupported. Start with an NCP running the Serial API. Recovery of an NCP already stuck in its bootloader at startup is outside this feature's scope.

The bootloader enforces upgrade-only versions and the same 16-byte application product ID. This application product ID differs from the Z-Wave product identification fields in `Info`. Prebuilt images crossing 7.19 → 7.20 or 7.20 → 7.21+ can fail because their application product ID changed. Obtain a compatible image before attempting those upgrades.

ZPC checks the `.gbl` extension, file readability and initial GBL tag (`EB 17 A6 03`). It does not compare firmware versions, verify signatures or decide product compatibility. The bootloader makes those decisions. Rejection before program data is written can preserve the existing application. A later transfer failure can leave no runnable application.

Serial is the supported deployment path. A transparent TCP-to-UART bridge that preserves the connection across reboot may work, but OTW over IP and USB devices that re-enumerate on reboot have not been verified.

## Startup configuration

Merge these settings into the existing `zpc` section of your configuration file, retaining the working serial and MQTT settings.

```yaml
zpc:
  otw_auto_update: false
  otw_image_path: ''
  otw_auto_update_delay: 20
  otw_cache_path: '/tmp/otw_cache'
  otw_max_image_size: 10485760
```

| Option (CLI name) | Default | Meaning |
|---|---|---|
| `zpc.otw_auto_update` | `false` | Offer the host image once after startup when enabled. |
| `zpc.otw_image_path` | empty string | Set the host path to the automatic update's `.gbl` file. ZPC must be able to read it. |
| `zpc.otw_auto_update_delay` | `20` | Set the delay in seconds from OTW worker startup. Zero makes the attempt immediately due. Negative values fail configuration. |
| `zpc.otw_cache_path` | `/tmp/otw_cache` | Set the directory for images uploaded over MQTT. ZPC needs write permission. |
| `zpc.otw_max_image_size` | `10485760` | Set the maximum MQTT image size in bytes (10 MiB by default). Zero rejects nonempty uploads. Negative values fail configuration. This limit does not bound the automatic host file. |

Enable automatic updates by setting `otw_auto_update: true` and `otw_image_path` to a compatible host file. Start ZPC with `zpc --conf /path/to/config.yaml`. The automatic image need not be in the MQTT cache. The old `zpc.ncp_update` and `zpc.ncp_version` options have been removed.

Each process start offers the configured image once, even if that version is already installed. A refusal or failure consumes the attempt. There is no timer retry. An existing end-node OTA session (including one waiting for activation or reconnect) yields `ota_in_progress`. Abort it with `OTA/Abort` before trying OTW manually. Busy network management or factory reset yields `network_busy`. If the timer expires during a manual update, the worker reports `already_running` when it next checks the expired deadline, possibly at the end of the current update. It does not start another transfer. Automatic attempts have no `Start/Report`. Their outcome appears on `Progress/Report` and in `Info`.

## MQTT reference

All topics below are relative to `zpc/<home_id>/OTW/`, using the running controller's exact Home ID. All reports are non-retained. Subscribe before sending commands. Commands should be non-retained too.

| Command | Payload | Response topic and payload |
|---|---|---|
| `Info` | Ignored, e.g. `{}` | `Info/Report` returns cached NCP information and `last_outcome`. |
| `UploadImage` | `{"image_name":"ncp.gbl","data":[235,23,166,3,...]}` | `UploadImage/Report` returns `{"status":"success"}` or failure below. The `...` illustrates omitted bytes. Send the complete file. |
| `ListImages` | Ignored | `ListImages/Report` returns `{"images":["ncp.gbl"]}` (sorted filenames). |
| `RemoveImage` | `{"image_name":"ncp.gbl"}` | `RemoveImage/Report` returns `{"status":"success"}` or failure below. |
| `Start` | `{"image_name":"ncp.gbl"}` | `Start/Report` returns `{"status":"success"}` when admitted. Completion follows separately. |

`image_name` is a filename ending in lowercase `.gbl`, with a nonempty stem and no slash, backslash, NUL or `..`. `Start` uses this name in the OTW cache, never a host path. Upload transfers the entire image in one JSON message as a nonempty array of integers from 0 through 255. Configure broker/client message limits for the JSON payload, which is larger than the binary file. Upload replaces an existing name atomically and does not validate the GBL contents. `Start` performs the header check.

Image operation failures have `{"status":"fail","reason":"..."}`. Upload reasons are `invalid_image_name`, `image_too_large` and `write_failed`. Malformed/missing/empty byte arrays also produce `write_failed`. Remove reasons are `invalid_image_name`, `image_not_found` and `write_failed`. Listing an absent or unreadable directory can return an empty array. The list is not a validation of image contents.

Start refusal reasons are `image_not_found`, `invalid_image`, `not_supported`, `ota_in_progress`, `network_busy`, `already_running` and `serial_error`. `ota_in_progress` also includes `detail` advising `OTA/Abort`. Malformed Start payloads yield `invalid_image`. A valid Start receives `{"status":"fail","reason":"already_running"}` while an earlier request is still being checked, without queuing another update. Once the MQTT request filter is enabled, incoming commands receive no reply. During shutdown, Start requests receive no reply. Admission success does not mean flashing succeeded.

### Information and progress

A successful `Info/Report` has these fields (without a `status` field).

| Field | Type | Meaning |
|---|---|---|
| `chip_type`, `chip_revision` | integer | NCP chip identifiers. |
| `application_version` | string | Serial API application major.minor, e.g. `"7.23"`. No application patch/build is available here. |
| `protocol_version` | string | Protocol major.minor.revision, e.g. `"7.23.1"`. |
| `protocol_build_number` | integer | Protocol build. |
| `manufacturer_id`, `product_type`, `product_id` | integer | Z-Wave product identifiers. |
| `last_outcome` | object or null | Last completed manual or automatic outcome in this process. Initially null. Not persisted across restarts. |

If the snapshot is unavailable, Info returns `{"status":"fail","reason":"info_unavailable","last_outcome":null}` (or the previous outcome instead of null). Info is cached, not a fresh serial query.

Live `Progress/Report` messages contain `state`, `sent_bytes`, `total_bytes` and integer `percentage` (0–100). States are `suspending_zwave_api`, `entering_bootloader`, `uploading`, `starting_application` and `resuming_zwave_api`. Bytes count acknowledged image data, excluding XMODEM padding. A whole-upload retry can restart the count. Reaching 100% only means the bytes were acknowledged.

The final message uses the same topic with a different shape. Success is `{"status":"success","application_version":"7.23","protocol_version":"7.23.1","protocol_build_number":123}` (illustrative versions). Version fields are included when available. Failure is `{"status":"fail","reason":"image_rejected","detail":"The bootloader rejected the image.","bootloader_error":"file error 0x18"}`. `bootloader_error` is included only for bootloader block/file errors. A failure may include `"ncp_in_bootloader":true` when ZPC observed the bootloader. Final messages have no `state`, byte counts or percentage. `last_outcome` has this same final-message shape.

### Manual workflow

In Bash or zsh, replace the Home ID and image path below. Use your broker's connection/authentication options in both terminals.

```sh
otw_mqtt=(-h localhost -p 1883)
otw_topic='zpc/01234567/OTW'
mosquitto_sub "${otw_mqtt[@]}" -t "$otw_topic/+/Report" -v
```

In a second terminal, set the same variables, query information and upload a complete file.

```sh
otw_mqtt=(-h localhost -p 1883)
otw_topic='zpc/01234567/OTW'
mosquitto_pub "${otw_mqtt[@]}" -t "$otw_topic/Info" -m '{}'
python3 -c 'import json,pathlib,sys; p=pathlib.Path(sys.argv[1]); print(json.dumps({"image_name":p.name,"data":list(p.read_bytes())}))' /path/to/ncp.gbl |
  mosquitto_pub "${otw_mqtt[@]}" -t "$otw_topic/UploadImage" -s
```

Wait for `UploadImage/Report` with `{"status":"success"}` in the subscriber terminal. Then list the cached images and request the update.

```sh
mosquitto_pub "${otw_mqtt[@]}" -t "$otw_topic/ListImages" -m '{}'
mosquitto_pub "${otw_mqtt[@]}" -t "$otw_topic/Start" -m '{"image_name":"ncp.gbl"}'
```

Wait for the final `Progress/Report` before sending more requests. Query `Info` again to inspect the recovered versions and outcome. A command arriving just before the MQTT filter opens can still be dropped, even after the final report is received. Retry `Info` if it receives no reply after the final report. Delete the cached image afterwards with `RemoveImage`.

```sh
mosquitto_pub "${otw_mqtt[@]}" -t "$otw_topic/RemoveImage" -m '{"image_name":"ncp.gbl"}'
```

## During the update

ZPC drops every incoming MQTT request during the admitted update, including `Info`, another `Start` and factory reset. Dropped requests receive no reply and are never replayed. Outgoing reports continue. There is no OTW abort command.

Queued Z-Wave frames fail to their callers. A frame already sent to the NCP can be aborted. Other threads' Serial API requests are refused while OTW owns the port. Devices cannot communicate through the controller during this interval. After the transfer, ZPC reconnects, reapplies the configured RF region, TX power, LR settings and node ID base type, refreshes network information and reopens TX before publishing the outcome and accepting requests again.

```mermaid
sequenceDiagram
    participant Client as MQTT client
    participant Timer as Startup timer
    participant ZPC
    participant NCP
    alt Manual update
        Client->>ZPC: OTW/Start
    else Automatic update
        Timer->>ZPC: Automatic deadline
    end
    ZPC->>ZPC: Check image, OTA and network activity
    ZPC->>ZPC: Filter MQTT and recheck activity
    opt Manual update admitted
        ZPC-->>Client: OTW/Start/Report (admitted)
    end
    ZPC->>ZPC: Flush TX
    ZPC->>NCP: Serial API 0x27 (enter bootloader)
    NCP-->>ZPC: Gecko menu
    ZPC->>NCP: 1, XMODEM-CRC blocks, EOT
    ZPC-->>Client: Upload progress
    NCP-->>ZPC: Upload result and menu
    ZPC->>NCP: 2 (run application, when possible)
    ZPC->>NCP: Reconnect and reapply configuration
    ZPC->>ZPC: Refresh network information and reopen TX
    ZPC-->>Client: Final outcome
    ZPC->>ZPC: Accept MQTT requests again
```

## Failures and safe shutdown

| Final reason | Meaning |
|---|---|
| `ota_in_progress`, `network_busy`, `already_running` | Automatic attempt refused. Resolve activity before a later attempt. |
| `invalid_image`, `not_supported`, `serial_error` | Invalid image, unsupported controller or communication failure. |
| `no_bootloader`, `timeout`, `retry_limit` | Menu absent, protocol response timeout or block retry limit reached. |
| `stuck_in_bootloader`, `application_not_started` | Failed return to the menu or bootloader menu observed after running the application. |
| `resume_failed` | Z-Wave reconnection or recovery failed. |
| `block_header_error`, `transfer_cancelled` | Block error `0x21` or `0x18` (cancelled/incomplete). |
| `gbl_version_unsupported`, `image_checksum_error`, `image_unparsable` | File errors `0x41`, `0x43` or `0x44`. |
| `signature_mismatch`, `invalid_image`, `no_key`, `image_rejected` | File errors `0x45`, `0x4f`, `0x50` or `0x18`. Rejection can reflect version or product rules. Inspect the image's provenance. |
| `unknown_block_error`, `unknown_file_error` | Unrecognized bootloader error. Inspect `bootloader_error`. |

An automatic missing or unreadable file is reported as `invalid_image`. Bootloader errors include a readable `detail` and raw error line. The line is diagnostic text, not a fixed format to parse. ZPC attempts reconnection after a transfer failure. If that succeeds, it continues running with the available firmware and reports the original failure. If reconnection fails, it reports `resume_failed` for an otherwise successful transfer, or preserves the original failure, then exits through the normal connection-loss path. MQTT queue draining at shutdown is bounded and delivery still depends on the broker connection.

**`ncp_in_bootloader: true` means the NCP may need manual recovery before ZPC can start again.** This flag reflects observed bootloader behavior. Its absence does not prove that an application is runnable. A silent application-start wait is resolved by reconnection. Flash is written during upload, so do not assume a failed transfer preserves the old firmware.

A first SIGINT (Ctrl+C) or SIGTERM during an admitted update defers shutdown until the update and recovery finish, with no timeout. A second signal forces shutdown, abandoning the transfer without cancel, reconnect or final OTW report. For an abandoned update, the previous `last_outcome` is retained. Forced shutdown can leave the NCP in the bootloader and require manual recovery. A synchronous Serial API reconnect already in progress must return before the worker can finish stopping. When OTW is idle, one signal shuts ZPC down normally. No new update starts after a stop request.
