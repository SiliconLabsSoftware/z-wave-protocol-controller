# Network Management MQTT API

Node IDs in reports are JSON numbers in decimal. For command payloads, each operation documents its accepted `node_id` format. Node Properties, NLS, Remove Failed, and Interview commands accept a JSON number, a decimal string, or a hexadecimal string prefixed with `0x`. Normal `Network/Node/Remove` accepts a JSON integer from 1 through 232 because it targets classic Z-Wave nodes.

> **Breaking change:** Node inventory topics were renamed from the old
> Device-prefixed variants to the Node-prefixed variants. Use:
> `Network/Node/List`, `Network/Node/List/Report`,
> `Network/Node/Properties`, `Network/Node/Properties/Report`.

### Table of Contents
- [Inclusion](#inclusion)
    - [`NETWORK_NODE_ADD`](#network_node_add)
    - [`NETWORK_NODE_ADD_REPORT`](#network_node_add_report)
    - [`NETWORK_NODE_ADD_ABORT`](#network_node_add_abort)
- [Exclusion and Remove Failed](#exclusion-and-remove-failed)
    - [`NETWORK_NODE_REMOVE`](#network_node_remove)
    - [`NETWORK_NODE_REMOVE_REPORT`](#network_node_remove_report)
    - [`NETWORK_NODE_REMOVE_FAILED`](#network_node_remove_failed)
    - [`NETWORK_NODE_REMOVE_FAILED_REPORT`](#network_node_remove_failed_report)
    - [`NETWORK_NODE_REMOVE_ABORT`](#network_node_remove_abort)
- [S2 Security During Inclusion](#s2-security-during-inclusion)
    - [`NETWORK_DSK_ACCEPT`](#network_dsk_accept)
    - [`NETWORK_REQUESTED_KEYS_REPORT`](#network_requested_keys_report)
    - [`NETWORK_GRANT_KEYS`](#network_grant_keys)
    - [`NETWORK_REQUESTED_DSK_REPORT`](#network_requested_dsk_report)
- [Node Inventory and Properties](#node-inventory-and-properties)
    - [`NETWORK_NODE_LIST`](#network_node_list)
    - [`NETWORK_NODE_LIST_REPORT`](#network_node_list_report)
    - [`NETWORK_NODE_PROPERTIES`](#network_node_properties)
    - [`NETWORK_NODE_PROPERTIES_REPORT`](#network_node_properties_report)
    - [`NETWORK_NODE_INTERVIEW`](#network_node_interview)
- [Factory Reset](#factory-reset)
    - [`NETWORK_FACTORY_RESET`](#network_factory_reset)
    - [`NETWORK_FACTORY_RESET_REPORT`](#network_factory_reset_report)
- [Network Layer Security (NLS)](#network-layer-security-nls)
    - [`NETWORK_NLS_ENABLE`](#network_nls_enable)
    - [`NETWORK_NLS_ENABLE_REPORT`](#network_nls_enable_report)
    - [`NETWORK_NLS_STATE`](#network_nls_state)
    - [`NETWORK_NLS_STATE_REPORT`](#network_nls_state_report)
- [Z-Wave Long Range Channel](#z-wave-long-range-channel)
    - [`NETWORK_LR_CHANNEL_SET`](#network_lr_channel_set)
    - [`NETWORK_LR_CHANNEL_SET_REPORT`](#network_lr_channel_set_report)
    - [`NETWORK_LR_CHANNEL_GET`](#network_lr_channel_get)
    - [`NETWORK_LR_CHANNEL_GET_REPORT`](#network_lr_channel_get_report)

## Inclusion

### NETWORK_NODE_ADD

**Command:**
```sh
zpc/<home_id>/Network/Node/Add
```

**Payload:**
```json
{ }
```

### NETWORK_NODE_ADD_REPORT

**Report (published by ZPC):**
```sh
zpc/<home_id>/Network/Node/Add/Report
```

**Payload (success):**
```json
{
  "node_id": 2,
  "dsk": "xxxxx-xxxxx-xxxxx-xxxxx-xxxxx-xxxxx-xxxxx-xxxxx",
  "status": "success"
}
```

Published when a node has been successfully added (inclusion and security bootstrapping succeeded). `dsk` is included when available.

For classic S2 Unauthenticated, S0, and non-secure inclusions, the node's authenticated DSK is not available and the `dsk` field is omitted. A DSK obtained through S2 Authenticated/Access authentication or a matched SmartStart provisioning entry is included.

| Field | Type | Description |
|-------|------|-------------|
| `node_id` | number | Present on success. The NodeID of the added node. |
| `dsk` | string | Present on success when available. The DSK of the added node. |
| `status` | string | Success or failure of the operation. See status codes below. |

**Payload (fail — request rejected):**
```json
{
  "status": "fail",
  "reason": "network_management_busy",
  "activity": "inclusion"
}
```

Published immediately if `Network/Node/Add` is rejected because network management is busy or a factory reset is ongoing. `activity` is present only for `network_management_busy`. A factory reset rejection uses `"reason": "factory_reset_ongoing"` and omits `activity`.

| Field | Type | Description |
|-------|------|-------------|
| `status` | string | Success or failure of the operation. See status codes below. |
| `reason` | string | Present on failure. Why the request was rejected. See reason codes below. |
| `activity` | string | Present when `reason` is `network_management_busy`. Describes what the network management module is currently doing. See activity values below. |

**Payload (fail — security bootstrapping):**
```json
{
  "node_id": 273,
  "dsk": "xxxxx-xxxxx-xxxxx-xxxxx-xxxxx-xxxxx-xxxxx-xxxxx",
  "status": "fail",
  "reason": "node_add_security_fail"
}
```

Published when inclusion assigned a NodeID but S2/S0 bootstrapping failed or secure-add timed out. For SmartStart the DSK is kept and may retry on the next NIF.

| Field | Type | Description |
|-------|------|-------------|
| `node_id` | number | The NodeID assigned during the add attempt. |
| `dsk` | string | The DSK of the joining node when available (SmartStart uses the provisioned DSK even if the S2 challenge did not complete). |
| `status` | string | `"fail"` when security bootstrapping failed. |
| `reason` | string | `node_add_security_fail` — secure-add timeout or S2/S0 kex failure. |

On security failure (classic **and** SmartStart), ZPC publishes this fail report **before** self-destruct/remove-failed of the ghost NodeID. Interview is not started. For SmartStart, the DSK remains in the provisioning cache and add mode stays/re-enables so a later NIF can retry without a client re-provision. For classic inclusion, reinclude with a new `Network/Node/Add` after the ghost is removed.

**Status codes:**

| Code | Meaning |
|------|---------|
| `"success"` | Success |
| `"fail"` | Fail |

**Reason codes:**

| Code | Meaning |
|------|---------|
| `network_management_busy` | Network management is busy. `activity` is present. |
| `factory_reset_ongoing` | Factory reset is ongoing |
| `invalid_parameter` | The request payload is invalid. Used by `Network/Node/Remove`. |
| `node_add_security_fail` | Security bootstrapping failed (secure-add timeout or S2/S0 kex failure). Add only. |

**Activity values:**

| Value | Meaning |
|-------|---------|
| `"inclusion"` | An inclusion (add node) operation is in progress |
| `"exclusion"` | An exclusion (remove node) operation is in progress |
| `"learning"` | Learn mode operation is in progress |
| `"internal"` | An internal operation is in progress |
| `"idle"` | No operation is in progress |
| `"unknown"` | An unknown operation is in progress |

### NETWORK_NODE_ADD_ABORT

**Command:**
```sh
zpc/<home_id>/Network/Node/Add/Abort
```

**Payload:**
```json
{ }
```

Aborts the current network-management operation. `Network/Node/Add/Abort` and `Network/Node/Remove/Abort` call the same abort. While the controller is in add mode, or waiting for the protocol to finish adding the node, the operation is stopped and ZPC returns to idle. No Add report is published. If a Remove Failed operation is in progress, ZPC publishes `Network/Node/RemoveFailed/Report` with `"status": "fail"` and `"reason": "operation_aborted"`.

## Exclusion and Remove Failed

### NETWORK_NODE_REMOVE

**Command:**
```sh
zpc/<home_id>/Network/Node/Remove
```

**Payload:**
```json
{ }
```

To only remove a specific node, provide its NodeID. If another node initiates exclusion, ZPC stops the operation and leaves that node in the network. Omitting `node_id` keeps the existing behavior of accepting any node.

```json
{ "node_id": 2 }
```

`node_id` must be an integer from 1 through 232 (classic Z-Wave NodeIDs).

### NETWORK_NODE_REMOVE_REPORT

**Report (published by ZPC):**
```sh
zpc/<home_id>/Network/Node/Remove/Report
```

**Payload (success):**
```json
{
  "node_id": 2,
  "dsk": "xxxxx-xxxxx-xxxxx-xxxxx-xxxxx-xxxxx-xxxxx-xxxxx",
  "status": "success"
}
```

Published when a node is removed from the network, whether by normal exclusion (`Network/Node/Remove`) or by a successful remove-failed operation (`Network/Node/RemoveFailed`).

The `dsk` field is omitted if no authenticated or provisioned DSK was stored for the node.

When the node is removed, ZPC also clears that node's retained MQTT command-class messages. A client that was still reading those retained messages will see them disappear.

| Field | Type | Description |
|-------|------|-------------|
| `node_id` | number | Present on success. The NodeID of the removed node. |
| `dsk` | string | Present on success when available. The DSK of the removed node. |
| `status` | string | Success or failure of the operation. See status codes below. |

**Payload (fail):**
```json
{
  "status": "fail",
  "reason": "network_management_busy",
  "activity": "exclusion"
}
```

Published immediately if `Network/Node/Remove` is rejected because network management is busy, a factory reset is ongoing, or `node_id` is missing a valid integer from 1 through 232. An invalid payload uses `"reason": "invalid_parameter"` and omits `activity`. A factory reset rejection uses `"reason": "factory_reset_ongoing"` and omits `activity`.

| Field | Type | Description |
|-------|------|-------------|
| `status` | string | Success or failure of the operation. See [status codes](#network_node_add_report) under Add Report. |
| `reason` | string | Present on failure. `network_management_busy`, `factory_reset_ongoing`, or `invalid_parameter`. |
| `activity` | string | Present when `reason` is `network_management_busy`. Same [activity values](#network_node_add_report) as Add Report. |

### NETWORK_NODE_REMOVE_FAILED

**Command:**
```sh
zpc/<home_id>/Network/Node/RemoveFailed
```

**Payload:**
```json
{
  "node_id": 2
}
```

Removes a failing (non-responsive) node from the network. Use this when a node cannot be excluded normally because it is unreachable or non-functional. ZPC first sends a NOP. A failed NOP is what puts the NodeID on the controller failed-node list; ZW_RemoveFailedNode will not start for a NodeID that is not on that list. A non-listening node is accepted only when Network Monitor has marked it offline, so a sleeping NL node is not probed.

| Field | Type | Description |
|-------|------|-------------|
| `node_id` | number or string | The NodeID of the failing node to remove (must be non-zero). Accepts a number, decimal string, or hexadecimal string with `0x` prefix. |

**Behavior:**

- If the node ID is **0 or not in the network**: ZPC does not send a NOP. It publishes `{"node_id": <id>, "status": "fail", "reason": "operation_failed"}` on `zpc/<home_id>/Network/Node/RemoveFailed/Report`.
- If a **factory reset is ongoing**: ZPC does not start the operation. It publishes `{"node_id": <id>, "status": "fail", "reason": "factory_reset_ongoing"}`. `activity` is omitted, including when network management is still idle.
- If **network management is not idle**: ZPC does not start the operation. It publishes `{"node_id": <id>, "status": "fail", "reason": "network_management_busy", "activity": "<activity>"}`.
- If the node is **non-listening** and Network Monitor has not marked it `offline`: ZPC does not send a NOP and does not remove the node. It publishes `{"node_id": <id>, "status": "fail", "reason": "node_not_offline"}`. This check runs only after the factory-reset and busy checks above. A sleeping NL node stays in the network until it misses its wake-up interval and Network Monitor reports it offline.
- If a non-listening node **is offline**, or the node is always-listening or frequently-listening and **not reachable** (NOP fails): the controller proceeds with the removal and reports `{"node_id": <id>, "status": "success"}` on `zpc/<home_id>/Network/Node/RemoveFailed/Report`. A `zpc/<home_id>/Network/Node/Remove/Report` is also published with the node's DSK, just like a normal exclusion.
- If the node is **reachable** (NOP succeeds): the node is not considered failed, so the controller does not remove it and reports `{"status": "fail", "reason": "node_online"}` on `zpc/<home_id>/Network/Node/RemoveFailed/Report`. Use the normal exclusion flow (`zpc/<home_id>/Network/Node/Remove`) instead. `node_online` means the node answered the NOP.

### NETWORK_NODE_REMOVE_FAILED_REPORT

**Report (published by ZPC):**
```sh
zpc/<home_id>/Network/Node/RemoveFailed/Report
```

**Payload (success — node removed):**
```json
{
  "node_id": 2,
  "status": "success"
}
```

**Payload (fail — node answered the NOP):**
```json
{
  "node_id": 2,
  "status": "fail",
  "reason": "node_online"
}
```

**Payload (fail — NL node is not Network Monitor offline):**
```json
{
  "node_id": 2,
  "status": "fail",
  "reason": "node_not_offline"
}
```

When the removal succeeds, a separate [`Network/Node/Remove/Report`](#network_node_remove_report) is also published with the removed node's ID and DSK.

| Field | Type | Description |
|-------|------|-------------|
| `node_id` | number | The NodeID that was requested for removal. |
| `status` | string | `"success"` if the node was removed, `"fail"` otherwise. |
| `reason` | string | Present on failure. See table below. Omitted when `status` is `"success"`. |

**Possible `reason` values:**

| Reason | Status | Description |
|--------|--------|-------------|
| `operation_failed` | `fail` | The remove-failed operation could not be started, or the node ID is 0 or not in the network. |
| `operation_aborted` | `fail` | `Network/Node/Add/Abort` or `Network/Node/Remove/Abort` aborted the operation. |
| `not_removed` | `fail` | The node could not be removed (NOP timed out before a response). |
| `node_online` | `fail` | The node responded to a NOP; it is still reachable and not considered failed. |
| `node_not_offline` | `fail` | The node is non-listening and Network Monitor has not marked it offline. No NOP was sent and the node was not removed. |
| `timeout` | `fail` | Timed out waiting for the protocol to complete the removal. |
| `network_management_busy` | `fail` | Network management is not idle, so the operation was not started. `activity` is present. |
| `factory_reset_ongoing` | `fail` | A factory reset is in progress, so the operation was not started. `activity` is omitted. |

### NETWORK_NODE_REMOVE_ABORT

**Command:**
```sh
zpc/<home_id>/Network/Node/Remove/Abort
```

**Payload:**
```json
{ }
```

Aborts the current network-management operation. `Network/Node/Remove/Abort` and `Network/Node/Add/Abort` call the same abort. If the controller is in remove mode, the operation is stopped and ZPC returns to idle. No Remove report is published. If a Remove Failed operation is in progress, ZPC publishes `Network/Node/RemoveFailed/Report` with `"status": "fail"` and `"reason": "operation_aborted"`.

## S2 Security During Inclusion

### NETWORK_DSK_ACCEPT

**Command:**
```sh
zpc/<home_id>/Network/DSK/Accept
```

**Payload:**
```json
{
  "dsk": "12345"
}
```

During a standard S2 inclusion (started via [`Network/Node/Add`](#network_node_add)), when the node reports its DSK and user verification is needed, ZPC publishes to `zpc/<home_id>/Network/RequestedDSK/Report`. The client should respond by publishing to this topic with the accepted DSK. SmartStart inclusion does not use this topic — DSK verification is handled internally by ZPC against the provisioning entry. ZPC rejects `Network/GrantKeys` and `Network/DSK/Accept` during SmartStart inclusion.

### NETWORK_REQUESTED_KEYS_REPORT

**Report (published by ZPC):**
```sh
zpc/<home_id>/Network/RequestedKeys/Report
```

**Payload:**
```json
{
  "Keys": "0x7",
  "CSA": false
}
```

Published during a standard S2 inclusion (started via [`Network/Node/Add`](#network_node_add)) when the node requests security keys. The client should respond by publishing to `zpc/<home_id>/Network/GrantKeys` with the desired keys (see [NETWORK_GRANT_KEYS](#network_grant_keys)). This topic is **not** published during SmartStart inclusion. SmartStart uses the provisioning entry's `UserRequestedKeys` array of key names instead (omitting the field grants every key the node requests; `null` or `[]` grants none); see [SmartStart MQTT API](../../mqtt_api/doc/smartstart_mqtt_api.md).

### NETWORK_GRANT_KEYS

**Command:**
```sh
zpc/<home_id>/Network/GrantKeys
```

**Payload:**
```json
{
  "Accept": true,
  "Keys": 7,
  "CSA": false
}
```

| Field | Type | Description |
|-------|------|-------------|
| `Accept` | boolean | Whether to accept the key request. |
| `Keys` | number or string | Keys to grant (bitmask; use value from RequestedKeys/Report). |
| `CSA` | boolean | (Optional) Client Side Authentication; use the CSA value from RequestedKeys/Report if present. |

Sent in response to `Network/RequestedKeys/Report` during a standard S2 inclusion to grant or deny the requested security keys. This topic is not used during SmartStart inclusion. ZPC rejects `Network/GrantKeys` and `Network/DSK/Accept` during SmartStart inclusion. The keys to grant are the names in the provisioning entry's `UserRequestedKeys` array (omitting the field grants every key the node requests; `null` or `[]` grants none); see [SmartStart MQTT API](../../mqtt_api/doc/smartstart_mqtt_api.md).

### NETWORK_REQUESTED_DSK_REPORT

**Report (published by ZPC):**
```sh
zpc/<home_id>/Network/RequestedDSK/Report
```

**Payload:**
```json
{
  "DSK": "12345-67890-..."
}
```

Published during a standard S2 inclusion (started via [`Network/Node/Add`](#network_node_add)) when DSK verification is needed. The client should respond by publishing to `zpc/<home_id>/Network/DSK/Accept` with the accepted DSK string. SmartStart inclusion does not publish this topic — DSK verification is performed automatically against the provisioning entry.

## Node Inventory and Properties

### NETWORK_NODE_LIST

**Command:**
```sh
zpc/<home_id>/Network/Node/List
```

**Payload:**
```json
{ }
```

### NETWORK_NODE_LIST_REPORT

**Report (published by ZPC):**
```sh
zpc/<home_id>/Network/Node/List/Report
```

**Payload:**
```json
[
  {
    "node_information": {
      "node_id": 2,
      "listening_protocol": 211,
      "optional_protocol": 156,
      "basic_device_class": 4,
      "generic_device_class": 16,
      "specific_device_class": 0,
      "command_class_list": [113, 114, 115],
      "s2_command_class_list": [113, 114, 115],
      "s0_command_class_list": [113, 114],
      "inclusion_protocol": 0,
      "granted_keys": 2
    },
    "version_report": {
      "z_wave_library_type": 6,
      "z_wave_protocol_version": 7,
      "z_wave_protocol_sub_version": 0,
      "firmware_0_version": 1,
      "firmware_0_sub_version": 0,
      "hardware_version": 1,
      "number_of_firmware_targets": 1
    }
  }
]
```

Every node entry uses the same `node_information` and `version_report` key set. Command class list fields are always arrays; they are empty when no value is available (for example `s2_command_class_list` or `s0_command_class_list` on a non-secure node). Other `node_information` fields may still be `null` when unavailable.

| Field | Type | Description |
|-------|------|-------------|
| `command_class_list` | array | Non-secure Node Information command classes (endpoint 0). Each element is an 8-bit command class identifier (decimal in JSON). Extended command classes (`0xF1`/`0xF2`/`0xF3` wire pairs) are omitted; do not treat extended second bytes as separate CCs. Empty when not yet available. |
| `s2_command_class_list` | array | S2 Commands Supported normal command class identifiers when Security 2 (0x9F) is in `command_class_list`; otherwise empty. Same 8-bit-only encoding as `command_class_list` (extended IDs are not expanded into their second byte). |
| `s0_command_class_list` | array | S0 Commands Supported normal command class identifiers from the `S0_COMMANDS_SUPPORTED_REPORT_GROUP` attribute store (populated when the S0 Commands Supported report is received). Populated when Security 0 (0x98) is in `command_class_list` and the report has been received; otherwise empty. Same 8-bit-only encoding as `command_class_list`. Not read from `command_class_list` or `ATTRIBUTE_ZWAVE_SECURE_NIF`. |
| `inclusion_protocol` | number | `0` = Z-Wave, `1` = Z-Wave Long Range (`zwave_protocol_t`). |
| `granted_keys` | number | Security key bitmask (`zwave_keyset_definitions.h`: `0x80` S0, `0x01` S2 Unauthenticated, `0x02` S2 Authenticated, `0x04` S2 Access). Reflects keys verified in the attribute store (may be `0` until discovery completes; not necessarily the inclusion-time grant). |

### NETWORK_NODE_PROPERTIES

**Command:**
```sh
zpc/<home_id>/Network/Node/Properties
```

**Payload:**
```json
{
  "node_id": 2
}
```

`node_id` accepts a JSON number, a decimal string, or a hexadecimal string prefixed with `0x` (for example, `"0x04"`).

### NETWORK_NODE_PROPERTIES_REPORT

**Report (published by ZPC):**
```sh
zpc/<home_id>/Network/Node/Properties/Report
```

**Payload:**
```json
{
  "node_id": 2,
  "network_status": "online",
  "inclusion_protocol": 1,
  "granted_keys": 7,
  "last_rx_rssi": -50,
  "last_rx_tx_timestamp": 1234567890,
  "last_routing_path": [1, 2, 3, 0],
  "last_tx_ticks": 100,
  "last_number_of_repeaters": 2,
  "last_tx_power": 0,
  "s2_capability": true
}
```

The report always contains the same keys. Fields are `null` when no attribute-store value exists for the node (`s2_capability` is `false` when the node is not S2-capable). `network_status` is always `"online"`, `"offline"`, or `"unknown"`.

| Field | Type | Description |
|-------|------|-------------|
| `network_status` | string | Current availability of node. Same values as described in [`Network/Status/Report`](../../network_monitor/doc/network_status.md). |
| `inclusion_protocol` | number or null | `0` = Z-Wave, `1` = Z-Wave Long Range. |
| `granted_keys` | number or null | Security key bitmask; see Node List report table. |
| `last_rx_tx_timestamp` | number or null | Unix time (seconds) of last successful TX to or RX from the node. |
| `last_rx_rssi` | number or null | RSSI of the last received application frame (dBm). |
| `last_routing_path` | array or null | Last route repeaters `[r0, r1, r2, r3]`. |
| `last_tx_ticks` | number or null | Transmit duration of the last successful frame. |
| `last_number_of_repeaters` | number or null | Repeaters used on the last successful transmission. |
| `last_tx_power` | number or null | TX power used on the last successful transmission. |
| `s2_capability` | boolean | `true` if the node is S2-capable; `false` otherwise. |

### NETWORK_NODE_INTERVIEW

Request a full (re-)interview / capability discovery for an existing node. This is the MQTT entry point for an advanced user (or automation) to start commissioning interview on demand. Completion is reported on the existing [`Interview/Report`](../../device_interviewer/docs/device_interviewer.md#interviewreport) topic (not under `Network/Node/Interview/Report`).

**Command:**
```sh
zpc/<home_id>/Network/Node/Interview
```

**Payload:**
```json
{
  "node_id": 2
}
```

| Field | Type | Description |
|-------|------|-------------|
| `node_id` | number or string | Z-Wave NodeID to interview. Must be non-zero. Accepts a number, decimal string, or hexadecimal string with `0x` prefix. |

Invalid or missing `node_id` is logged and ignored. On success, ZPC fires `COMPONENT_CONNECTOR_NODE_INTERVIEW_REQUESTED`; the Device Interviewer starts (or restarts) the interview state machine for that node. When the interview fully resolves, ZPC publishes `zpc/<home_id>/Interview/Report`.

## Factory Reset

### NETWORK_FACTORY_RESET

**Command:**
```sh
zpc/<home_id>/Network/FactoryReset
```

**Payload:**
```json
{ }
```

Initiates a factory reset of the Z-Wave controller. The controller will leave its current network and start a new one.

If network management is not idle, the reset is not started and
[`Network/FactoryReset/Report`](#network_factory_reset_report) is published immediately with `"status": "fail"`, `"reason": "network_management_busy"`, and `activity`.

### NETWORK_FACTORY_RESET_REPORT

**Report (published by ZPC):**
```sh
zpc/Network/FactoryReset/Report
```

**Payload (success):**
```json
{
  "status": "ready",
  "home_id": "AABBCCDD"
}
```

Published exactly once after a successful factory reset, when the Z-Wave Controller
has entered the new network and is ready to be operated. The topic is global (no
`home_id` segment, like `zpc/Discovery/Report`), so clients can subscribe to a
stable string before issuing the [`Network/FactoryReset`](#network_factory_reset)
command without having to know the new Home ID in advance. The new Home ID is
delivered in the payload's `home_id` field.

| Field | Type | Description |
|-------|------|-------------|
| `status` | string | `"ready"` when the reset chain has completed and ZPC is operational on the new network. |
| `home_id` | string | The new 8-hex-digit Home ID assigned to ZPC after the reset. |

**Payload (fail — request rejected):**
```json
{
  "status": "fail",
  "reason": "network_management_busy",
  "activity": "inclusion"
}
```

Published immediately if `Network/FactoryReset` is rejected because network management is not idle. The reset is not started.

| Field | Type | Description |
|-------|------|-------------|
| `status` | string | `"fail"` when the request is rejected. |
| `reason` | string | `network_management_busy` when network management is not idle. |
| `activity` | string | Present with `network_management_busy`. Same [activity values](#network_node_add_report) as Add Report. |

The report is not retained. A successful reset emits one `"ready"` report. A rejected request emits one `"fail"` report. Plain
ZPC startup and learn-mode joins into another network do not emit this report.

## Network Layer Security (NLS)

### NETWORK_NLS_ENABLE

**Command:**
```sh
zpc/<home_id>/Network/NLS/Enable
```

**Payload:**
```json
{
  "node_id": 2
}
```

Enables Network Layer Security (NLS) for the given node. ZPC queries whether the node supports NLS. If it does, ZPC stores the desired NLS state and reports the result on the report topic. If the node does not support NLS, the report status is `"not supported"`. If NLS support cannot be read, the report status is `"fail"`.

`node_id` accepts a JSON number, a decimal string, or a hexadecimal string prefixed with `0x`.

### NETWORK_NLS_ENABLE_REPORT

**Report (published by ZPC):**
```sh
zpc/<home_id>/Network/NLS/Enable/Report
```

**Payload:**
```json
{
  "node_id": 2,
  "status": "ok"
}
```

| Field | Type | Description |
|-------|------|-------------|
| `node_id` | integer | Node the enable was requested for. |
| `status` | string | `"ok"` if the node supports NLS and the desired state was stored. `"not supported"` if the node does not support NLS. `"fail"` if NLS support could not be read or the desired state could not be stored. |

### NETWORK_NLS_STATE

**Command:**
```sh
zpc/<home_id>/Network/NLS/State
```

**Payload:**
```json
{
  "node_id": 2
}
```

Requests the current Network Layer Security (NLS) state and support for the given node.
If the node is not part of the current Z-Wave network, the report contains the requested `node_id` and a `status` of `"fail"` without NLS state fields.

`node_id` accepts a JSON number, a decimal string, or a hexadecimal string prefixed with `0x`.

### NETWORK_NLS_STATE_REPORT

**Report (published by ZPC):**
```sh
zpc/<home_id>/Network/NLS/State/Report
```

**Payload:**
```json
{
  "node_id": 2,
  "nls_support": true,
  "nls_state": true,
  "status": "ok"
}
```

## Z-Wave Long Range Channel

These commands configure and read the Z-Wave Long Range channel of the Z-Wave module (Set and Get Z-Wave Long Range Channel Serial API commands). They apply only in a Long Range RF region. The channel can also be applied at startup with `zpc.lr_channel`; a channel set over MQTT is applied after the startup configuration, so `zpc.lr_channel` is applied again at the next ZPC start.

Failure `reason` values for both reports:

| `reason` | Meaning |
|----------|---------|
| `not_supported` | The Z-Wave module does not support the command, or the RF region is not a Long Range region. |
| `invalid_payload` | `lr_channel` is missing, or is not `A`, `B` or `auto`. Set only. |
| `operation_failed` | The Z-Wave module rejected the command or did not answer properly. |

### NETWORK_LR_CHANNEL_SET

**Command:**
```sh
zpc/<home_id>/Network/LR/Channel/Set
```

**Payload:**
```json
{
  "lr_channel": "A"
}
```

`lr_channel` is `A`, `B` or `auto` (case-insensitive). `auto` lets the Z-Wave algorithm select the channel. The Set does not read the channel back; use [`NETWORK_LR_CHANNEL_GET`](#network_lr_channel_get) to read it.

The Z-Wave module rejects the command (`operation_failed`) when `A` or `B` is requested and is already the active channel. When automatic channel selection was active and the requested channel is the one it had selected, the module applies the change but still reports a rejection.

### NETWORK_LR_CHANNEL_SET_REPORT

**Report (published by ZPC):**
```sh
zpc/<home_id>/Network/LR/Channel/Set/Report
```

**Payload (success):**
```json
{
  "lr_channel": "A",
  "status": "success"
}
```

**Payload (failure):**
```json
{
  "lr_channel": "A",
  "status": "fail",
  "reason": "operation_failed"
}
```

| Field | Type | Description |
|-------|------|-------------|
| `lr_channel` | string | The requested channel. Omitted when `reason` is `invalid_payload`. |
| `status` | string | `"success"` or `"fail"`. |
| `reason` | string | Present on failure. See the table above. |

### NETWORK_LR_CHANNEL_GET

**Command:**
```sh
zpc/<home_id>/Network/LR/Channel/Get
```

**Payload:**
```json
{ }
```

### NETWORK_LR_CHANNEL_GET_REPORT

**Report (published by ZPC):**
```sh
zpc/<home_id>/Network/LR/Channel/Get/Report
```

**Payload (success):**
```json
{
  "lr_channel": "B",
  "auto_channel_selection_support": true,
  "auto_channel_selection_active": false,
  "status": "success"
}
```

**Payload (failure):**
```json
{
  "status": "fail",
  "reason": "not_supported"
}
```

| Field | Type | Description |
|-------|------|-------------|
| `lr_channel` | string | The channel in use: `"A"` or `"B"`. Present on success. |
| `auto_channel_selection_support` | boolean | Whether the Z-Wave module supports automatic channel selection. Present on success. |
| `auto_channel_selection_active` | boolean | Whether automatic channel selection is active. Present on success. |
| `status` | string | `"success"` or `"fail"`. |
| `reason` | string | Present on failure. See the table above. |
