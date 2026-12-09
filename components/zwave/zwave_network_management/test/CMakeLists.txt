set(_nm_fsm ${CMAKE_CURRENT_LIST_DIR}/../src/nm_state_machine.c)

add_zpc_gtest(
  NAME test_nm_open_window
  SRCS
    test_nm_open_window.cpp
    nm_open_window_stubs.c
    ${_nm_fsm}
    ${CMAKE_CURRENT_LIST_DIR}/../src/state_logging.c
  INCLUDES
    ${CMAKE_CURRENT_LIST_DIR}/../src
    ${CMAKE_CURRENT_LIST_DIR}/../include
    ${CMAKE_CURRENT_LIST_DIR}/../../zwave_definitions/include
    ${CMAKE_CURRENT_LIST_DIR}/../../zwave_controller/include
    ${CMAKE_CURRENT_LIST_DIR}/../../zwave_controller/src
    ${CMAKE_CURRENT_LIST_DIR}/../../zwave_transports/s0/include
    ${CMAKE_CURRENT_LIST_DIR}/../../zwave_transports/s2/include
    ${CMAKE_CURRENT_LIST_DIR}/../../zwave_transports/s2/libs/zw-libs2/include
    ${CMAKE_CURRENT_LIST_DIR}/../../zwave_tx/include
    ${CMAKE_CURRENT_LIST_DIR}/../../../zwave_api/include
    ${CMAKE_CURRENT_LIST_DIR}/../../../common/include
    ${CMAKE_CURRENT_LIST_DIR}/../../../platform/log/include
    ${CMAKE_CURRENT_LIST_DIR}/../../../platform/timer/include
    ${CMAKE_CURRENT_LIST_DIR}/../../../smartstart/include
    ${CMAKE_CURRENT_LIST_DIR}/../../../mqtt/include
    ${CMAKE_CURRENT_LIST_DIR}/../../../utils/include)

# The production translation unit calls these symbols. The test provides the
# nm_test_* definitions and records the calls that prove the open window.
set_property(
  SOURCE ${_nm_fsm}
  APPEND PROPERTY COMPILE_DEFINITIONS
    timer_set=nm_test_timer_set
    timer_stop=nm_test_timer_stop
    zwapi_add_node_to_network=nm_test_zwapi_add_node_to_network
    zwapi_remove_node_from_network=nm_test_zwapi_remove_node_from_network
    zwapi_remove_node_id_from_network=nm_test_zwapi_remove_node_id_from_network
    network_management_stop_ongoing_operations=nm_test_network_management_stop_ongoing_operations
    network_management_refresh_cached_node_list=nm_test_network_management_refresh_cached_node_list)
