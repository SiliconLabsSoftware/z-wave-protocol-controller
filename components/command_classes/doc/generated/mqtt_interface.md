## MQTT Interface Documentation

### Report bitfield encoding

Reports handled by the generated parser group top-level packed-byte fields under
the parameter name. Each field retains its original bit position: a precision of
2 in bits 7–5 is published as `64`, and a scale of 2 in bits 4–3 is published as
`16`. ZPC normalizes these fields internally and restores their original encoding
when publishing MQTT reports. Generated single-bit flags retain their original
masks too. Handwritten report handlers retain their existing per-command encoding.

Variant-group entries keep their existing typed JSON serialization, including
normalized fields within packed bytes. Command payloads retain each command's
existing input format. Consumers must use the encoding for the specific field;
there is no blanket conversion for every nested JSON value.

### Endpoint addressing for multi-endpoint devices

For devices that support multiple endpoints (e.g. multi-channel devices), include the endpoint identifier in the MQTT topic using the `ep{endpoint_id}` segment:

```
zpc/{home_id}/{node_id}/ep{endpoint_id}/{command_class}/Command/{command_name}
```

- **ep0** — root device (endpoint 0)
- **ep1**, **ep2**, **ep3**, … — endpoint 1, 2, 3, etc.

Example: `zpc/CAFECAFE/4/ep3/ZWaveCC/Command/SwitchBinarySet` targets endpoint 3 of node 4. The node ID is published in decimal.

### Command class MQTT capabilities

| Command Class | MQTT Support | Support | Control |
|---------------|--------------|---------|---------|
| [COMMAND_CLASS_NOTIFICATION](../../command_class_notification/doc/generated/command_class_notification_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_ASSOCIATION](../../command_class_association/doc/generated/command_class_association_mqtt_interface.md) | true | true | true |
| [COMMAND_CLASS_BASIC](../../command_class_basic/doc/generated/command_class_basic_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_BATTERY](../../command_class_battery/doc/generated/command_class_battery_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_CONFIGURATION](../../command_class_configuration/doc/generated/command_class_configuration_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_DOOR_LOCK](../../command_class_door_lock/doc/generated/command_class_door_lock_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_FIRMWARE_UPDATE_MD](../../command_class_firmware_update_md/doc/generated/command_class_firmware_update_md_mqtt_interface.md) | false | true | true |
| [COMMAND_CLASS_INDICATOR](../../command_class_indicator/doc/generated/command_class_indicator_mqtt_interface.md) | true | true | true |
| [COMMAND_CLASS_MANUFACTURER_SPECIFIC](../../command_class_manufacturer_specific/doc/generated/command_class_manufacturer_specific_mqtt_interface.md) | true | true | true |
| [COMMAND_CLASS_METER](../../command_class_meter/doc/generated/command_class_meter_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_MULTI_CHANNEL_ASSOCIATION](../../command_class_multi_channel_association/doc/generated/command_class_multi_channel_association_mqtt_interface.md) | true | true | true |
| [COMMAND_CLASS_MULTI_CHANNEL](../../command_class_multi_channel/doc/generated/command_class_multi_channel_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_NODE_NAMING](../../command_class_node_naming/doc/generated/command_class_node_naming_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_POWERLEVEL](../../command_class_powerlevel/doc/generated/command_class_powerlevel_mqtt_interface.md) | false | true | false |
| [COMMAND_CLASS_SECURITY](../../command_class_security/doc/generated/command_class_security_mqtt_interface.md) | false | true | true |
| [COMMAND_CLASS_SENSOR_BINARY](../../command_class_sensor_binary/doc/generated/command_class_sensor_binary_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_SENSOR_MULTILEVEL](../../command_class_sensor_multilevel/doc/generated/command_class_sensor_multilevel_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_SWITCH_BINARY](../../command_class_switch_binary/doc/generated/command_class_switch_binary_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_SWITCH_MULTILEVEL](../../command_class_switch_multilevel/doc/generated/command_class_switch_multilevel_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_THERMOSTAT_FAN_MODE](../../command_class_thermostat_fan_mode/doc/generated/command_class_thermostat_fan_mode_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_THERMOSTAT_FAN_STATE](../../command_class_thermostat_fan_state/doc/generated/command_class_thermostat_fan_state_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_THERMOSTAT_MODE](../../command_class_thermostat_mode/doc/generated/command_class_thermostat_mode_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_THERMOSTAT_OPERATING_STATE](../../command_class_thermostat_operating_state/doc/generated/command_class_thermostat_operating_state_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_THERMOSTAT_SETBACK](../../command_class_thermostat_setback/doc/generated/command_class_thermostat_setback_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_THERMOSTAT_SETPOINT](../../command_class_thermostat_setpoint/doc/generated/command_class_thermostat_setpoint_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_TIME](../../command_class_time/doc/generated/command_class_time_mqtt_interface.md) | true | true | true |
| [COMMAND_CLASS_USER_CODE](../../command_class_user_code/doc/generated/command_class_user_code_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_VERSION](../../command_class_version/doc/generated/command_class_version_mqtt_interface.md) | true | true | true |
| [COMMAND_CLASS_WAKE_UP](../../command_class_wake_up/doc/generated/command_class_wake_up_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_SWITCH_COLOR](../../command_class_switch_color/doc/generated/command_class_switch_color_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_SCHEDULE](../../command_class_schedule/doc/generated/command_class_schedule_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_ASSOCIATION_GRP_INFO](../../command_class_association_grp_info/doc/generated/command_class_association_grp_info_mqtt_interface.md) | true | true | true |
| [COMMAND_CLASS_DEVICE_RESET_LOCALLY](../../command_class_device_reset_locally/doc/generated/command_class_device_reset_locally_mqtt_interface.md) | false | true | true |
| [COMMAND_CLASS_ZWAVEPLUS_INFO](../../command_class_zwaveplus_info/doc/generated/command_class_zwaveplus_info_mqtt_interface.md) | false | true | true |
| [COMMAND_CLASS_BARRIER_OPERATOR](../../command_class_barrier_operator/doc/generated/command_class_barrier_operator_mqtt_interface.md) | true | false | true |
| [COMMAND_CLASS_SECURITY_2](../../command_class_security_2/doc/generated/command_class_security_2_mqtt_interface.md) | false | true | true |
| [COMMAND_CLASS_SUPERVISION](../../command_class_supervision/doc/generated/command_class_supervision_mqtt_interface.md) | false | true | true |
| [COMMAND_CLASS_INCLUSION_CONTROLLER](../../command_class_inclusion_controller/doc/generated/command_class_inclusion_controller_mqtt_interface.md) | false | true | true |
| [COMMAND_CLASS_USER_CREDENTIAL](../../command_class_user_credential/doc/generated/command_class_user_credential_mqtt_interface.md) | true | false | true |

> When MQTT Support is `false`, the linked documentation lists only TX (report/notification) commands. ZPC publishes those reports to MQTT but does not handle `Command/*` topics for that command class.

### Command Classes 

- [COMMAND_CLASS_NOTIFICATION](../../command_class_notification/doc/generated/command_class_notification_mqtt_interface.md)
- [COMMAND_CLASS_ASSOCIATION](../../command_class_association/doc/generated/command_class_association_mqtt_interface.md)
- [COMMAND_CLASS_BASIC](../../command_class_basic/doc/generated/command_class_basic_mqtt_interface.md)
- [COMMAND_CLASS_BATTERY](../../command_class_battery/doc/generated/command_class_battery_mqtt_interface.md)
- [COMMAND_CLASS_CONFIGURATION](../../command_class_configuration/doc/generated/command_class_configuration_mqtt_interface.md)
- [COMMAND_CLASS_DOOR_LOCK](../../command_class_door_lock/doc/generated/command_class_door_lock_mqtt_interface.md)
- [COMMAND_CLASS_FIRMWARE_UPDATE_MD](../../command_class_firmware_update_md/doc/generated/command_class_firmware_update_md_mqtt_interface.md)
- [COMMAND_CLASS_INDICATOR](../../command_class_indicator/doc/generated/command_class_indicator_mqtt_interface.md)
- [COMMAND_CLASS_MANUFACTURER_SPECIFIC](../../command_class_manufacturer_specific/doc/generated/command_class_manufacturer_specific_mqtt_interface.md)
- [COMMAND_CLASS_METER](../../command_class_meter/doc/generated/command_class_meter_mqtt_interface.md)
- [COMMAND_CLASS_MULTI_CHANNEL_ASSOCIATION](../../command_class_multi_channel_association/doc/generated/command_class_multi_channel_association_mqtt_interface.md)
- [COMMAND_CLASS_MULTI_CHANNEL](../../command_class_multi_channel/doc/generated/command_class_multi_channel_mqtt_interface.md)
- [COMMAND_CLASS_NODE_NAMING](../../command_class_node_naming/doc/generated/command_class_node_naming_mqtt_interface.md)
- [COMMAND_CLASS_POWERLEVEL](../../command_class_powerlevel/doc/generated/command_class_powerlevel_mqtt_interface.md)
- [COMMAND_CLASS_SECURITY](../../command_class_security/doc/generated/command_class_security_mqtt_interface.md)
- [COMMAND_CLASS_SENSOR_BINARY](../../command_class_sensor_binary/doc/generated/command_class_sensor_binary_mqtt_interface.md)
- [COMMAND_CLASS_SENSOR_MULTILEVEL](../../command_class_sensor_multilevel/doc/generated/command_class_sensor_multilevel_mqtt_interface.md)
- [COMMAND_CLASS_SWITCH_BINARY](../../command_class_switch_binary/doc/generated/command_class_switch_binary_mqtt_interface.md)
- [COMMAND_CLASS_SWITCH_MULTILEVEL](../../command_class_switch_multilevel/doc/generated/command_class_switch_multilevel_mqtt_interface.md)
- [COMMAND_CLASS_THERMOSTAT_FAN_MODE](../../command_class_thermostat_fan_mode/doc/generated/command_class_thermostat_fan_mode_mqtt_interface.md)
- [COMMAND_CLASS_THERMOSTAT_FAN_STATE](../../command_class_thermostat_fan_state/doc/generated/command_class_thermostat_fan_state_mqtt_interface.md)
- [COMMAND_CLASS_THERMOSTAT_MODE](../../command_class_thermostat_mode/doc/generated/command_class_thermostat_mode_mqtt_interface.md)
- [COMMAND_CLASS_THERMOSTAT_OPERATING_STATE](../../command_class_thermostat_operating_state/doc/generated/command_class_thermostat_operating_state_mqtt_interface.md)
- [COMMAND_CLASS_THERMOSTAT_SETBACK](../../command_class_thermostat_setback/doc/generated/command_class_thermostat_setback_mqtt_interface.md)
- [COMMAND_CLASS_THERMOSTAT_SETPOINT](../../command_class_thermostat_setpoint/doc/generated/command_class_thermostat_setpoint_mqtt_interface.md)
- [COMMAND_CLASS_TIME](../../command_class_time/doc/generated/command_class_time_mqtt_interface.md)
- [COMMAND_CLASS_USER_CODE](../../command_class_user_code/doc/generated/command_class_user_code_mqtt_interface.md)
- [COMMAND_CLASS_VERSION](../../command_class_version/doc/generated/command_class_version_mqtt_interface.md)
- [COMMAND_CLASS_WAKE_UP](../../command_class_wake_up/doc/generated/command_class_wake_up_mqtt_interface.md)
- [COMMAND_CLASS_SWITCH_COLOR](../../command_class_switch_color/doc/generated/command_class_switch_color_mqtt_interface.md)
- [COMMAND_CLASS_SCHEDULE](../../command_class_schedule/doc/generated/command_class_schedule_mqtt_interface.md)
- [COMMAND_CLASS_ASSOCIATION_GRP_INFO](../../command_class_association_grp_info/doc/generated/command_class_association_grp_info_mqtt_interface.md)
- [COMMAND_CLASS_DEVICE_RESET_LOCALLY](../../command_class_device_reset_locally/doc/generated/command_class_device_reset_locally_mqtt_interface.md)
- [COMMAND_CLASS_ZWAVEPLUS_INFO](../../command_class_zwaveplus_info/doc/generated/command_class_zwaveplus_info_mqtt_interface.md)
- [COMMAND_CLASS_BARRIER_OPERATOR](../../command_class_barrier_operator/doc/generated/command_class_barrier_operator_mqtt_interface.md)
- [COMMAND_CLASS_SECURITY_2](../../command_class_security_2/doc/generated/command_class_security_2_mqtt_interface.md)
- [COMMAND_CLASS_SUPERVISION](../../command_class_supervision/doc/generated/command_class_supervision_mqtt_interface.md)
- [COMMAND_CLASS_INCLUSION_CONTROLLER](../../command_class_inclusion_controller/doc/generated/command_class_inclusion_controller_mqtt_interface.md)
- [COMMAND_CLASS_USER_CREDENTIAL](../../command_class_user_credential/doc/generated/command_class_user_credential_mqtt_interface.md)
