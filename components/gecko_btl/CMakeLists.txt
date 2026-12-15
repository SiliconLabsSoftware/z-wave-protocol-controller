add_library(gecko_btl src/gecko_btl.cpp src/screen_parser.cpp)

target_include_directories(
  gecko_btl
  PUBLIC  include
  PRIVATE src)

if(UNIT_TEST)
  add_subdirectory(test)
endif()
