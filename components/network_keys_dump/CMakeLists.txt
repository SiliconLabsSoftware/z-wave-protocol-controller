find_package(nlohmann_json REQUIRED)

add_library(network_keys_dump
  src/seal_x25519.cpp
  src/network_keys_dump_writer.cpp
  src/network_keys_dump_mqtt_api.cpp
  src/default_network_keys_dump.cpp)

target_include_directories(
  network_keys_dump
  PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_LIST_DIR}/include>
  PRIVATE $<BUILD_INTERFACE:${CMAKE_CURRENT_LIST_DIR}/src>)

target_link_libraries(
  network_keys_dump
  PUBLIC  mqtt_api
          crypto_api
  PRIVATE crypto
          common
          config
          log
          zwave_s2
          # The mqtt_api public header transitively pulls in headers from
          # zwave_definitions / zwave_network_management / zwave_controller.
          # mqtt_api links these PRIVATE, so each consumer must re-declare
          # them. This mirrors components/discovery's pattern exactly.
          zwave_definitions
          zwave_network_management
          zwave_controller
          fmt::fmt
          nlohmann_json::nlohmann_json)

if(UNIT_TEST)
  add_subdirectory(test)
endif()
