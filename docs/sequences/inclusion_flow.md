# Inclusion Flow

This document describes the sequence from starting a Z-Wave inclusion to having a node added and fully interviewed. It covers MQTT topics, the Network Management state machine, and the device interview.

## Overview

1. **Client** starts inclusion via MQTT (`Network/Node/Add` or SmartStart `Network/SmartStart/Update`).
2. **ZPC** enters add mode and waits for the protocol (NCP) to detect a node.
3. For **standard S2 inclusion**, ZPC may publish `RequestedKeys/Report` and/or `RequestedDSK/Report`; the client responds with `GrantKeys` and/or `DSK/Accept`. SmartStart inclusion does not use these topics. ZPC rejects `Network/GrantKeys` and `Network/DSK/Accept` during SmartStart inclusion. ZPC grants the provisioning entry's `UserRequestedKeys` that the node also requests (omitting the field grants every key the node requests; `null` or `[]` grants none) and auto-verifies the DSK against the provisioning entry.
4. When the node is included, ZPC publishes `Network/Node/Add/Report` (`status: success`) and the **Device Interviewer** runs automatically. On security bootstrapping failure, ZPC publishes `Add/Report` with `status: fail` and `reason: node_add_security_fail` (and a DSK when available); interview is **not** started. For SmartStart, that DSK stays provisioned so a later NIF can retry.
5. When each endpoint interview completes, ZPC publishes `Interview/Report`.

## Step-by-step (client / user)

Follow these steps to include an S2-capable end device (e.g. Switch On/Off) with key grant and DSK verification:

| Step | Action | Details |
|------|--------|---------|
| **1** | Wait for ZPC to be running | Ensure ZPC is started and connected to the MQTT broker and NCP. |
| **2** | Fetch home ID from ZPC | Publish to `zpc/Discovery` with payload `{}`. Subscribe to `zpc/Discovery/Report` and read the `home_id` from the response. |
| **3** | Send Add Node request to ZPC | Publish to `zpc/<home_id>/Network/Node/Add` with payload `{}`. ZPC enters add mode. |
| **4** | Push BTN1 on end device (learn mode) | Put the end device into inclusion/learn mode (e.g. push BTN1 per device manual). The device will try to join the network. |
| **5** | Wait for RequestedKeys/Report | Subscribe to `zpc/<home_id>/Network/RequestedKeys/Report`. When ZPC receives a key request from the node, it publishes the requested keys (and CSA flag) here. |
| **6** | Grant keys to ZPC | Publish to `zpc/<home_id>/Network/GrantKeys` with payload e.g. `{"Accept": true, "Keys": <keys>, "CSA": <csa>}` using the keys value (and optional CSA flag) from the RequestedKeys report. |
| **7** | Wait for RequestedDSK/Report | Subscribe to `zpc/<home_id>/Network/RequestedDSK/Report`. When DSK verification is needed, ZPC publishes the DSK string here. |
| **8** | Send DSK Accept to ZPC | Publish to `zpc/<home_id>/Network/DSK/Accept` with payload `{"dsk": "<first_5_digits_or_full_DSK>"}` (e.g. first 5 digits from the device or full DSK from the report). |
| **9** | Wait for Add/Report | Subscribe to `zpc/<home_id>/Network/Node/Add/Report`. On success ZPC publishes `{"node_id": <id>, "status": "success"}` and includes `"dsk": "..."` only when an authenticated or provisioned DSK is available. Security-failure reports likewise include a DSK only when available. |
| **10** | Wait for Interview/Report and print result | Subscribe to `zpc/<home_id>/Interview/Report`. ZPC publishes one report per endpoint when its interview finishes, with `node_id`, `endpoint_id`, and numeric `status` (`0` = success). The endpoint 0 report also contains `node_information` (device classes, protocol capabilities, Command Class lists, inclusion protocol, and granted keys) and `version_report` (Z-Wave library/protocol, firmware, and hardware versions). These objects use the same schema as `Network/Node/List/Report`. Successful reports are sent after post-interview requests finish; failures and cancellations are reported too. See the [Device Interviewer MQTT API](../../components/device_interviewer/docs/device_interviewer.md#interviewreport) for the complete schema. |

## MQTT topics involved

| Step | Topic | Direction |
|------|--------|-----------|
| Start inclusion | `zpc/<home_id>/Network/Node/Add` | Client → ZPC |
| Abort inclusion | `zpc/<home_id>/Network/Node/Add/Abort` | Client → ZPC |
| (S2) Keys requested | `zpc/<home_id>/Network/RequestedKeys/Report` | ZPC → Client |
| (S2) Grant keys | `zpc/<home_id>/Network/GrantKeys` | Client → ZPC |
| (S2) DSK requested | `zpc/<home_id>/Network/RequestedDSK/Report` | ZPC → Client |
| (S2) Accept DSK | `zpc/<home_id>/Network/DSK/Accept` | Client → ZPC |
| Node added | `zpc/<home_id>/Network/Node/Add/Report` | ZPC → Client |
| Interview done (per endpoint) | `zpc/<home_id>/Interview/Report` | ZPC → Client |

SmartStart: the client may first publish the full provisioning list via `zpc/<home_id>/Network/SmartStart/Update` (each publish replaces the previous list); when a provisioned node powers up, ZPC starts inclusion automatically. If an entry allows multiple protocols, the first Prime can start inclusion immediately when it announces the highest-priority protocol; otherwise ZPC continues protocol discovery to choose the preferred protocol. S2 key grant and DSK verification are handled internally by ZPC. ZPC grants the entry's `UserRequestedKeys` that the node also requests (omitting the field grants every key the node requests; `null` or `[]` grants none), and auto-verifies the DSK against the provisioning entry. A selected key the node does not request is not granted, and ZPC logs a warning with the bitmask of those keys. The `RequestedKeys/Report`, `GrantKeys`, `RequestedDSK/Report`, and `DSK/Accept` steps (5–8 above) are skipped for SmartStart inclusion. ZPC rejects `Network/GrantKeys` and `Network/DSK/Accept` during SmartStart inclusion. See [SmartStart MQTT API](../../components/mqtt_api/doc/smartstart_mqtt_api.md).

## Sequence diagram

```mermaid
sequenceDiagram
    participant Client
    participant MqttApi as ZPC MQTT API
    participant NM as Network Management
    participant NCP as NCP / Protocol
    participant DI as Device Interviewer

    Client->>MqttApi: Publish Network/Node/Add
    MqttApi->>NM: zwave_network_management_add_node
    NM->>NCP: Add node to network
    NM-->>NM: NM_IDLE to NM_WAITING_FOR_ADD

    alt Standard S2 key grant (not SmartStart)
        NCP->>NM: Keys request
        NM->>MqttApi: publish RequestedKeys/Report
        MqttApi->>Client: RequestedKeys/Report
        Client->>MqttApi: Publish GrantKeys
        MqttApi->>NM: Grant keys
    end

    alt Standard S2 DSK verification (not SmartStart)
        NCP->>NM: DSK report
        NM->>MqttApi: publish RequestedDSK/Report
        MqttApi->>Client: RequestedDSK/Report
        Client->>MqttApi: Publish DSK/Accept
        MqttApi->>NM: DSK accept
    end

    Note over NM,NCP: SmartStart skips client MQTT for keys and DSK (ZPC grants keys and auto-accepts DSK from provisioning)

    NCP->>NM: Node found / protocol done
    NM-->>NM: NM_NODE_FOUND to NM_WAIT_FOR_PROTOCOL to NM_WAIT_FOR_SECURE_ADD
    NCP->>NM: Security (S2/S0) done
    NM-->>NM: return to NM_IDLE
    NM->>MqttApi: Node added event
    MqttApi->>Client: Network/Node/Add/Report

    NM->>DI: COMPONENT_CONNECTOR_NODE_ADDED
    DI->>NCP: Interview (NIF, Version, Associations, etc.)
    NCP->>DI: Reports
    DI->>MqttApi: Interview done per endpoint
    MqttApi->>Client: Interview/Report (per endpoint)
```

## Network Management states (inclusion)

The Network Management state machine (see `components/zwave/zwave_definitions/include/zwave_network_management_types.h` and `components/zwave/zwave_network_management/src/nm_state_machine.c`) moves through these states during a typical inclusion:

| State | Description |
|-------|-------------|
| `NM_IDLE` | No operation in progress |
| `NM_WAITING_FOR_ADD` | Add mode started; waiting for protocol to detect a node |
| `NM_NODE_FOUND` | Node detected; waiting for protocol to assign NodeID/HomeID |
| `NM_WAIT_FOR_PROTOCOL` | Waiting for protocol to finish adding the node |
| `NM_WAIT_FOR_SECURE_ADD` | Node added by protocol; S0 or S2 bootstrapping in progress |
| (back to) `NM_IDLE` | Inclusion complete (or failed/timeout) |

After the node is added, the **Device Interviewer** is triggered by the node-added event. Interview steps (NIF, Version, Z-Wave Plus Info, Wake Up, Associations, lifeline, multi-channel endpoints, etc.) are described in [Device Interviewer](../../components/device_interviewer/docs/device_interviewer.md).

## See also

- [Network Management MQTT API](../../components/network_manager/doc/network_management_mqtt_api.md) — All network topics and payloads
- [SmartStart MQTT API](../../components/mqtt_api/doc/smartstart_mqtt_api.md) — SmartStart topic
- [MQTT API index](../../components/mqtt_api/doc/mqtt_api_index.md) — Central MQTT API list
- [Exclusion flow](exclusion_flow.md) — Remove node sequence
