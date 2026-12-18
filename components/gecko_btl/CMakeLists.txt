add_library(gecko_btl src/gecko_btl.cpp src/screen_parser.cpp)

target_include_directories(
  gecko_btl
  PUBLIC  include
  PRIVATE src)

target_link_libraries(gecko_btl PRIVATE crc16_ccitt log)

if(UNIT_TEST)
  add_subdirectory(test)
endif()
