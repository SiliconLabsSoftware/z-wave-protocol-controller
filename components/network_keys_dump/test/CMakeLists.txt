add_library(network_keys_dump_test_support INTERFACE)
target_link_libraries(network_keys_dump_test_support INTERFACE crypto_api GTest::gmock)
target_include_directories(network_keys_dump_test_support INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/../include ${CMAKE_CURRENT_SOURCE_DIR}/support)

add_zpc_gtest(
  NAME test_network_keys_dump_seal
  SRCS test_seal.cpp
  LIBS network_keys_dump network_keys_dump_test_support crypto_test_support crypto
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../src)

add_zpc_gtest(
  NAME test_network_keys_dump_writer
  SRCS test_writer.cpp
  LIBS network_keys_dump network_keys_dump_test_support crypto_test_support
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../src)

add_zpc_gtest(
  NAME test_network_keys_dump_mqtt
  SRCS test_mqtt.cpp
  LIBS network_keys_dump network_keys_dump_test_support nlohmann_json::nlohmann_json config zwave_network_management zwave_controller)
