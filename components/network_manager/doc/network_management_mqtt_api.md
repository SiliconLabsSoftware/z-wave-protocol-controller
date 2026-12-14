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
- [Priority Routing](#priority-routing)
    - [`NETWORK_NODE_PRIORITY_ROUTE_SET`](#network_node_priority_route_set)
    - [`NETWORK_NODE_PRIORITY_ROUTE_GET`](#network_node_priority_route_get)
    - [`NETWORK_NODE_PRIORITY_ROUTE_CLEAR`](#network_node_priority_route_clear)
    - [`NETWORK_NODE_PRIORITY_RETURN_ROUTE_SET`](#network_node_priority_return_route_set)
    - [`NETWORK_NODE_PRIORITY_RETURN_ROUTE_GET`](#network_node_priority_return_route_get)
    - [`NETWORK_NODE_RETURN_ROUTE_DELETE`](#network_node_return_route_delete)
    - [`NETWORK_NODE_RETURN_ROUTE_DELETE_SUC`](#network_node_return_route_delete_suc)
    - [Failure reasons](#priority-routing-failure-reasons)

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
  "reason": "6401",
  "activity": "inclusion"
}
```

Published immediately if `Network/Node/Add` is rejected due to any of the following reasons:
- Network management is busy
- Reset is ongoing

| Field | Type | Description |
|-------|------|-------------|
| `status` | string | Success or failure of the operation. See status codes below. |
| `reason` | string | Present on failure. Why the request was rejected. See reason codes below. |
| `activity` | string | Present when `reason` is `6401` (`NETWORK_MANAGEMENT_BUSY`). Describes what the network management module is currently doing. See activity values below. |

**Payload (fail — security bootstrapping):**
```json
{
  "node_id": 273,
  "dsk": "xxxxx-xxxxx-xxxxx-xxxxx-xxxxx-xxxxx-xxxxx-xxxxx",
  "status": "fail",
  "reason": 6404
}
```

Published when inclusion assigned a NodeID but S2/S0 bootstrapping failed or secure-add timed out. For SmartStart the DSK is kept and may retry on the next NIF.

| Field | Type | Description |
|-------|------|-------------|
| `node_id` | number | The NodeID assigned during the add attempt. |
| `dsk` | string | The DSK of the joining node when available (SmartStart uses the provisioned DSK even if the S2 challenge did not complete). |
| `status` | string | `"fail"` when security bootstrapping failed. |
| `reason` | number | `6404` (`NODE_ADD_SECURITY_FAIL`) — secure-add timeout or S2/S0 kex failure. |

On security failure (classic **and** SmartStart), ZPC publishes this fail report **before** self-destruct/remove-failed of the ghost NodeID. Interview is not started. For SmartStart, the DSK remains in the provisioning cache and add mode stays/re-enables so a later NIF can retry without a client re-provision. For classic inclusion, reinclude with a new `Network/Node/Add` after the ghost is removed.

**Status codes:**

| Code | Meaning |
|------|---------|
| `"success"` | Success |
| `"fail"` | Fail |

**Reason codes:**

| Code | Meaning |
|------|---------|
| `6401` (`zpc_status_t::NETWORK_MANAGEMENT_BUSY`) | Network management is busy |
| `6402` (`zpc_status_t::FACTORY_RESET_ONGOING`) | Factory reset is ongoing |
| `6404` (`NODE_ADD_SECURITY_FAIL`) | Security bootstrapping failed (secure-add timeout or S2/S0 kex failure) |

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

Aborts an ongoing add node (inclusion) operation. The abort works while the controller is in add mode and while ZPC is waiting for the protocol to finish adding the node. The operation is stopped and ZPC returns to idle. No report is published.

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
  "reason": "6401",
  "activity": "exclusion"
}
```

Published immediately if `Network/Node/Remove` is rejected due to any of the following reasons:
- Network management is busy
- Reset is ongoing

| Field | Type | Description |
|-------|------|-------------|
| `status` | string | Success or failure of the operation. See [status codes](#network_node_add_report) under Add Report. |
| `reason` | string | Present on failure. Why the request was rejected. Same reason codes as Add Report except `6404` (security fail) does not apply to remove. |
| `activity` | string | Present when `reason` is `6401` (`NETWORK_MANAGEMENT_BUSY`). Same [activity values](#network_node_add_report) as Add Report. |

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
- If the node is **non-listening** and Network Monitor has not marked it `offline`: ZPC does not send a NOP and does not remove the node. It publishes `{"node_id": <id>, "status": "fail", "reason": "node_not_offline"}`. A sleeping NL node stays in the network until it misses its wake-up interval and Network Monitor reports it offline.
- If a non-listening node **is offline**, or the node is always-listening or frequently-listening and **not reachable** (NOP fails): the controller proceeds with the removal and reports `{"status": "ok", "reason": "operation_successful"}` on `zpc/<home_id>/Network/Node/RemoveFailed/Report`. A `zpc/<home_id>/Network/Node/Remove/Report` is also published with the node's DSK, just like a normal exclusion.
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
  "status": "ok",
  "reason": "operation_successful"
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
| `status` | string | `"ok"` if the node was successfully removed, `"fail"` otherwise. |
| `reason` | string | The detailed reason for the result. See table below. |

**Possible `reason` values:**

| Reason | Status | Description |
|--------|--------|-------------|
| `operation_successful` | `ok` | The node was successfully removed from the network. |
| `operation_failed` | `fail` | The remove-failed operation could not be started. |
| `operation_aborted` | `fail` | The operation was aborted by the user. |
| `not_removed` | `fail` | The node could not be removed (NOP timed out before a response). |
| `node_online` | `fail` | The node responded to a NOP; it is still reachable and not considered failed. |
| `node_not_offline` | `fail` | The node is non-listening and Network Monitor has not marked it offline. No NOP was sent and the node was not removed. |
| `timeout` | `fail` | Timed out waiting for the protocol to complete the removal. |
| `not_ready` | `fail` | The network management is not in an idle state to start the operation. |

### NETWORK_NODE_REMOVE_ABORT

**Command:**
```sh
zpc/<home_id>/Network/Node/Remove/Abort
```

**Payload:**
```json
{ }
```

Aborts an ongoing remove node (exclusion) operation. If the controller is currently in remove mode, the operation is stopped and ZPC returns to idle. No report is published.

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
[`Network/FactoryReset/Report`](#network_factory_reset_report) is published immediately with `"status": "fail"` and `"reason": 6401`.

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
  "reason": 6401,
  "status": "fail"
}
```

Published immediately if `Network/FactoryReset` is rejected because network management is not idle. The reset is not started.

| Field | Type | Description |
|-------|------|-------------|
| `reason` | number | `6401` (`NETWORK_MANAGEMENT_BUSY`) when network management is not idle. |
| `status` | string | `"fail"` when the request is rejected. |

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

## Priority Routing

Priority routing lets a client choose the route Z-Wave frames take.

- **Controller priority route:** the route the controller tries first when ZPC sends to a node. Set, get and clear.
- **End device priority return route:** the route a node uses when it sends to a destination. Assign, read back what ZPC assigned, and delete.

In all commands, `node_id` accepts a JSON number, a decimal string, or a hexadecimal string prefixed with `0x`. It must be a classic Z-Wave node of the network other than ZPC itself. Long Range nodes use no repeaters, so they are refused with `not_supported`.

A route is made of `repeaters` and a `speed`:

| Field | Type | Description |
|-------|------|-------------|
| `repeaters` | array of numbers | Up to four classic node IDs (1 to 232) the frame is relayed through, in order. An empty array is a direct route. A repeater cannot be one of the ends of the route. |
| `speed` | string | `"9.6k"`, `"40k"` or `"100k"`. |

Every command gets exactly one report. A failed report has the shape `{"status": "fail", "node_id": 5, "reason": "..."}`. `node_id` is present once it could be read from the command. See the [failure reasons](#priority-routing-failure-reasons).

### NETWORK_NODE_PRIORITY_ROUTE_SET

**Command:**
```sh
zpc/<home_id>/Network/Node/PriorityRoute/Set
```

**Payload:**
```json
{
  "node_id": 5,
  "repeaters": [2, 3],
  "speed": "100k"
}
```

Stores the application priority route for the node on the controller. ZPC then reads the route back from the controller and reports it.

**Report (published by ZPC):**
```sh
zpc/<home_id>/Network/Node/PriorityRoute/Set/Report
```

**Payload (success):**
```json
{
  "status": "success",
  "node_id": 5,
  "type": "application",
  "repeaters": [2, 3],
  "speed": "100k"
}
```

The report shows what the controller stored, not what was asked. The controller may choose another speed, for example 100k in regions with three channels, and 40k for FLiRS nodes. A different speed is not an error.

If the controller holds a route that is not the application priority route, or other repeaters than the ones set, the report is `{"status": "fail", "reason": "route_not_applied"}`. ZPC then puts back the application priority route the node had before the Set. If the node had none, ZPC clears the priority route so that the controller learns routes again. The report also has the `type`, `repeaters` and `speed` of the route the controller holds after that.

### NETWORK_NODE_PRIORITY_ROUTE_GET

**Command:**
```sh
zpc/<home_id>/Network/Node/PriorityRoute/Get
```

**Payload:**
```json
{
  "node_id": 5
}
```

Reads the best route the controller holds for the node.

**Report (published by ZPC):**
```sh
zpc/<home_id>/Network/Node/PriorityRoute/Get/Report
```

**Payload:**
```json
{
  "status": "success",
  "node_id": 5,
  "type": "application",
  "repeaters": [2, 3],
  "speed": "100k"
}
```

| Field | Type | Description |
|-------|------|-------------|
| `type` | string | `"application"` for a priority route set by a client, `"last_working"`, `"next_to_last_working"` for routes the controller learned, or `"none"`. |
| `repeaters` | array of numbers | The repeaters of the route. Omitted when `type` is `"none"`. |
| `speed` | string | The speed of the route. Omitted when `type` is `"none"`. |

### NETWORK_NODE_PRIORITY_ROUTE_CLEAR

**Command:**
```sh
zpc/<home_id>/Network/Node/PriorityRoute/Clear
```

**Payload:**
```json
{
  "node_id": 5
}
```

Releases the application priority route of the node. The controller goes back to learning routes on its own.

**Report (published by ZPC):**
```sh
zpc/<home_id>/Network/Node/PriorityRoute/Clear/Report
```

**Payload:**
```json
{
  "status": "success",
  "node_id": 5
}
```

### NETWORK_NODE_PRIORITY_RETURN_ROUTE_SET

**Command:**
```sh
zpc/<home_id>/Network/Node/PriorityReturnRoute/Set
```

**Payload:**
```json
{
  "node_id": 7,
  "destination_node_id": 1,
  "repeaters": [4],
  "speed": "40k"
}
```

Assigns a priority return route to the end device `node_id`: the route it uses to send to `destination_node_id`.

| Field | Type | Description |
|-------|------|-------------|
| `destination_node_id` | number or string | Optional. A node of the network, or ZPC. Defaults to the node ID of ZPC. The destination cannot be `node_id`. ZPC is assumed to be the SUC, so a route to ZPC is assigned as the SUC return route. |

The report is published when the controller finishes the assignment, which can take a while. A request that is refused right away gets its failure report at once.

- **Always listening and FLiRS nodes:** assigned immediately. The controller beams to a FLiRS node as part of the transmission.
- **Sleeping (Wake Up) nodes:** the controller sends the frames at once and does not wait for the node, so ZPC holds the request until the node's next Wake Up Notification and assigns it then. The hold is persistent, so it survives a restart of ZPC. While held, a new request of the same kind for the same node and destination replaces the held one, and the replaced request is reported as `superseded`. Held requests are assigned in the order they were made, and a replacing request counts as the newest. A held request is reported as `timeout` if the node is marked offline, and as `node_not_found` if the node is removed.
- **Busy controller:** the controller allows one assignment or delete at a time. It cannot run during inclusion, exclusion or another assignment, so these requests are queued and a full queue is reported as `busy`.

**Report (published by ZPC):**
```sh
zpc/<home_id>/Network/Node/PriorityReturnRoute/Set/Report
```

**Payload (success):**
```json
{
  "status": "success",
  "node_id": 7,
  "destination_node_id": 1,
  "repeaters": [4],
  "speed": "40k"
}
```

**Payload (fail):**
```json
{
  "status": "fail",
  "node_id": 7,
  "reason": "operation_failed"
}
```

The controller sends the assignment as several frames, and the first one that fails stops the operation. The node can then hold some of the routes without the priority one. ZPC reports `operation_failed` and does not remember the route.

### NETWORK_NODE_PRIORITY_RETURN_ROUTE_GET

**Command:**
```sh
zpc/<home_id>/Network/Node/PriorityReturnRoute/Get
```

**Payload:**
```json
{
  "node_id": 7
}
```

Reports the priority return routes ZPC assigned to the node. Return routes live in the end device and there is no way to read them back, so this is ZPC's own record, stored in its database. It is not read from the device, and it does not list the ordinary return routes that the controller calculated on its own.

ZPC drops the record of a node when the routes on the device change: when the node is removed or included again, when ZPC deletes or reassigns the return routes of the node (including its own assignments, for example for an association), and when an assignment fails. ZPC does not assign a dropped route again. Set it again if it is still wanted.

**Report (published by ZPC):**
```sh
zpc/<home_id>/Network/Node/PriorityReturnRoute/Get/Report
```

**Payload:**
```json
{
  "status": "success",
  "node_id": 7,
  "source": "zpc_record",
  "routes": [
    {
      "destination_node_id": 1,
      "repeaters": [4],
      "speed": "40k"
    }
  ]
}
```

| Field | Type | Description |
|-------|------|-------------|
| `source` | string | Always `"zpc_record"`. |
| `routes` | array | The priority return routes ZPC holds for the node. Empty if there are none. |

### NETWORK_NODE_RETURN_ROUTE_DELETE

**Command:**
```sh
zpc/<home_id>/Network/Node/ReturnRoute/Delete
```

**Payload:**
```json
{
  "node_id": 7
}
```

Deletes the ordinary return routes stored on the end device. The return route to the SUC is stored separately, so use [`NETWORK_NODE_RETURN_ROUTE_DELETE_SUC`](#network_node_return_route_delete_suc) for that one. Delete does not assign new routes. To replace a priority return route, delete and then set it again.

The same rules as for [`NETWORK_NODE_PRIORITY_RETURN_ROUTE_SET`](#network_node_priority_return_route_set) apply to sleeping nodes and to a busy controller. On success, ZPC drops the records of the routes that were deleted.

**Report (published by ZPC):**
```sh
zpc/<home_id>/Network/Node/ReturnRoute/Delete/Report
```

**Payload:**
```json
{
  "status": "success",
  "node_id": 7
}
```

A failure has `"status": "fail"` and a `reason`, for example `operation_failed`.

### NETWORK_NODE_RETURN_ROUTE_DELETE_SUC

**Command:**
```sh
zpc/<home_id>/Network/Node/ReturnRoute/DeleteSuc
```

**Payload:**
```json
{
  "node_id": 7
}
```

Deletes the return route to the SUC (ZPC) stored on the end device. Everything else works as for [`NETWORK_NODE_RETURN_ROUTE_DELETE`](#network_node_return_route_delete). On success, ZPC drops the record of the route to ZPC.

**Report (published by ZPC):**
```sh
zpc/<home_id>/Network/Node/ReturnRoute/DeleteSuc/Report
```

**Payload:**
```json
{
  "status": "success",
  "node_id": 7
}
```

### Priority Routing Failure reasons

| Reason | When |
|--------|------|
| `invalid_parameter` | The payload is not valid JSON, a field is missing, or a value is out of range. This includes more than four repeaters, a repeater that is not a classic node or that is one of the ends of the route, an unknown speed, and `node_id` that is ZPC. |
| `node_not_found` | The node, or the destination, is not in the network. Also reported for a held request when the node is removed. |
| `not_supported` | The node is a Long Range node, or the controller does not support the Serial API commands. |
| `busy` | Network management is busy or its queue is full. Has an `activity` field with the same [activity values](#network_node_add_report) as Add Report. |
| `timeout` | The controller did not answer, or a held request was given up on because the node went offline. |
| `operation_failed` | The controller refused the command or its status was not OK. ZPC logs the status. |
| `route_not_applied` | Only for [`NETWORK_NODE_PRIORITY_ROUTE_SET`](#network_node_priority_route_set): the controller does not hold the route that was set. |
| `superseded` | Only for return route requests: a request held for a sleeping node was replaced by a newer one. |
