add_compile_definitions(UNIT_TEST)

# Keep this separate from s2_inclusion_mocks: test_span needs the real
# key-derivation object, which defines the same extraction symbol.
add_library(zwave_s2_key_derivation_mock kderiv_mock.c)
target_link_libraries(zwave_s2_key_derivation_mock PUBLIC zwave_s2_key_derivation PRIVATE mock)

add_unity_test(
  NAME test_zwave_nextnonce
  FILES test_zwave_nextnonce.c
  INCLUDES ../include
  LIBRARIES zwave_s2_next_nonce)

add_unity_test(
  NAME test_zwave_s2_key_derivation
  FILES test_zwave_s2_key_derivation.c
  LIBRARIES zwave_s2_key_derivation)

add_zpc_gtest(
  NAME test_zwave_s2_key_derivation_failures
  SRCS test_zwave_s2_key_derivation_failures.cpp
  LIBS crypto_c_test_support zwave_s2_key_derivation zwave_s2_next_nonce)

add_zpc_gtest(
  NAME test_zwave_s2_commands_supported_report
  SRCS
    test_zwave_s2_commands_supported_report.cpp
    s2_transport_test_stubs.c
    ../src/zwave_s2_transport.c
  INCLUDES
    ../include
    ../src
    ../libs/zw-libs2/include
    ${CMAKE_SOURCE_DIR}/components/zwave/zwave_definitions/include
    ${CMAKE_SOURCE_DIR}/components/zwave/zwave_controller/include
    ${CMAKE_SOURCE_DIR}/components/zwave/zwave_controller/src
    ${CMAKE_SOURCE_DIR}/components/zwave/zwave_network_management/include
    ${CMAKE_SOURCE_DIR}/components/zwave/zwave_rx/include
    ${CMAKE_SOURCE_DIR}/components/zwave/zwave_tx/include
    ${CMAKE_SOURCE_DIR}/components/zwave/zwave_tx_groups/include
    ${CMAKE_SOURCE_DIR}/components/attribute_store/include
    ${CMAKE_SOURCE_DIR}/components/common/include
    ${CMAKE_SOURCE_DIR}/components/crypto_c/include
    ${CMAKE_SOURCE_DIR}/components/platform/log/include
    ${CMAKE_SOURCE_DIR}/components/zwave_api/include)
target_compile_definitions(test_zwave_s2_commands_supported_report PRIVATE ZIPGW ZW_CONTROLLER)
