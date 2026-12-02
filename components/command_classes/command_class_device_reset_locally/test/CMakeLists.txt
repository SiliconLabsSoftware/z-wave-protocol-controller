set(_drl_impl ${CMAKE_CURRENT_LIST_DIR}/../src/command_class_device_reset_locally.cpp)

add_zpc_gtest(
  NAME test_command_class_device_reset_locally
  SRCS
    test_command_class_device_reset_locally.cpp
    test_collaborators.cpp
    mock_agi_connector.hpp
    ${_drl_impl}
    ${CMAKE_CURRENT_LIST_DIR}/../src/command_class_device_reset_locally_mqtt.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/command_class_device_reset_locally_attribute_store.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../generated/src/command_class_device_reset_locally_core.cpp
  LIBS
    command_class_common
    command_class_device_reset_locally_interface
    command_class_association_grp_info_interface
  INCLUDES
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/../inc
    ${CMAKE_CURRENT_LIST_DIR}/../generated/inc)

# Redirect C API calls in the CC .cpp to drl_test_* fakes declared in
# test_collaborators.hpp. Those names must stay in sync with the fake definitions.
set_property(
  SOURCE ${_drl_impl}
  APPEND PROPERTY COMPILE_DEFINITIONS
    timer_set=drl_test_timer_set
    timer_stop=drl_test_timer_stop
    timer_restart=drl_test_timer_restart
    zwave_tx_send_data=drl_test_zwave_tx_send_data
    zwave_tx_scheme_get_node_connection_info=drl_test_zwave_tx_scheme_get_node_connection_info
    zwave_network_management_get_state=drl_test_zwave_network_management_get_state
    zwave_network_management_remove_failed=drl_test_zwave_network_management_remove_failed
    zwave_controller_register_callbacks=drl_test_zwave_controller_register_callbacks
    zwave_controller_register_reset_step=drl_test_zwave_controller_register_reset_step
    zwave_controller_on_reset_step_complete=drl_test_zwave_controller_on_reset_step_complete)
