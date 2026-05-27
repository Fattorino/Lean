project(lean_tools)



add_executable(lean_bag_record lean_bag_record.cpp)
target_include_directories(lean_bag_record PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../third_party)
target_link_libraries(lean_bag_record PRIVATE lean_core)

add_executable(lean_bag_play lean_bag_play.cpp)
target_include_directories(lean_bag_play PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../third_party)
target_link_libraries(lean_bag_play PRIVATE lean_core)

add_executable(lean_bag_info lean_bag_info.cpp)
target_include_directories(lean_bag_info PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../third_party)

include(GNUInstallDirs)
install(TARGETS lean_bag_record lean_bag_play lean_bag_info DESTINATION ${CMAKE_INSTALL_BINDIR})
