if(POLICY CMP0167)
  cmake_policy(SET CMP0167 NEW)
endif()
find_package(nlohmann_json REQUIRED)

configure_file(include/network_manager_attribute_store.hpp.in
  ${CMAKE_CURRENT_LIST_DIR}/include/generated/network_manager_attribute_store.hpp)

# UCL MQTT library
add_library(
  network_manager
  src/zpc_mqtt_node_interview.c src/zpc_network_management.cpp
  src/zpc_nm_neighbor_discovery.cpp
  src/network_management_mqtt_api.cpp
  src/return_route_requests.cpp
  src/priority_return_route_records.cpp
  src/priority_routing.cpp
  src/default_attribute_store.cpp
  src/default_zwave_network.cpp
  src/default_priority_routing.cpp
)

target_link_libraries(
  network_manager
  PUBLIC zwave_definitions nlohmann_json::nlohmann_json
  PRIVATE zpc_attribute_store timer mqtt threading mqtt_api component_connector device_interviewer utils fmt::fmt zwave_api zwave_controller command_class_wake_up_interface)

target_include_directories(
  network_manager
  PUBLIC include
  PRIVATE $<BUILD_INTERFACE:${CMAKE_CURRENT_LIST_DIR}/include>
  PRIVATE ${CMAKE_CURRENT_LIST_DIR}/include/generated
  PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src
  PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../network_monitor/include)

if(UNIT_TEST)
  add_subdirectory(test)
endif()
