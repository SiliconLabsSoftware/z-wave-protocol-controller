add_zpc_gtest(
  NAME test_gecko_btl
  SRCS test_gecko_btl.cpp
  LIBS gecko_btl
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/support)

add_zpc_gtest(
  NAME test_gecko_btl_upload
  SRCS test_gecko_btl_upload.cpp
  LIBS gecko_btl crc16_ccitt
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/support)

add_zpc_gtest(
  NAME test_gecko_btl_screen_parser
  SRCS test_screen_parser.cpp
  LIBS gecko_btl
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../src)
