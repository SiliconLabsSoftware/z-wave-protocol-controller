# The wrappers under test are compiled directly, instead of linking zwave_api,
# so the test can replace the Serial API session (zwapi_send_command_with_response)
# and the node ID mode (zwapi_get_node_id_basetype) without duplicate symbols.
add_zpc_gtest(
  NAME test_zwapi_return_routes
  SRCS test_zwapi_return_routes.cpp
       ../src/zwapi_protocol_controller.c
       ../src/zwapi_protocol_rx_dispatch.c
       ../src/zwapi_utils.c
  LIBS zwave_definitions log
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../src
           ${CMAKE_CURRENT_SOURCE_DIR}/../include
           ${CMAKE_CURRENT_SOURCE_DIR}/../platform/${COMPATIBLE_PLATFORM}
           $<TARGET_PROPERTY:zwave_controller,INTERFACE_INCLUDE_DIRECTORIES>)
