add_zpc_gtest(NAME test_otw_session SRCS test_otw_session.cpp LIBS otw)
add_zpc_gtest(NAME test_otw_images SRCS test_otw_images.cpp LIBS otw nlohmann_json::nlohmann_json)
add_zpc_gtest(NAME test_otw_coordinator SRCS test_otw_coordinator.cpp LIBS otw nlohmann_json::nlohmann_json)

add_zpc_gtest(NAME test_otw_stop SRCS test_otw_stop.cpp LIBS otw)
