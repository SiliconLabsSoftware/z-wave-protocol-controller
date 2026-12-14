# The return route queue is compiled directly, instead of linking
# zwave_network_management, so that the test can replace the Z-Wave API calls,
# the clock and the event queue of the state machine.
add_zpc_gtest(
  NAME test_zwave_network_management_return_route_queue
  SRCS test_return_route_queue.cpp
       ../src/zwave_network_management_return_route_queue.c
  LIBS zwave_definitions log pthread
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../src
           ${CMAKE_CURRENT_SOURCE_DIR}/../include
           $<TARGET_PROPERTY:zwave_api,INTERFACE_INCLUDE_DIRECTORIES>
           $<TARGET_PROPERTY:zwave_controller,INTERFACE_INCLUDE_DIRECTORIES>)
