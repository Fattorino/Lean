cmake_minimum_required(VERSION 3.16)
project(lean_core)

# Python message generation tools
find_package(Python3 REQUIRED COMPONENTS Interpreter)


# Build the core library
add_library(lean_core src/node.cpp src/shm_manager.cpp)
target_include_directories(lean_core PUBLIC 
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/third_party>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(lean_core PUBLIC rt pthread)
set_target_properties(lean_core PROPERTIES EXPORT_NAME core)

add_subdirectory(tools)

include(GNUInstallDirs)

# Install lean_core
install(TARGETS lean_core EXPORT leanTargets
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

# Install headers
install(DIRECTORY include/lean DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY third_party/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

# Install CMake Configuration
install(EXPORT leanTargets
    FILE leanTargets.cmake
    NAMESPACE lean::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/lean
)

# Generate and install leanConfig.cmake
include(CMakePackageConfigHelpers)
configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/leanConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/leanConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/lean
    PATH_VARS CMAKE_INSTALL_DATADIR
)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/leanConfig.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/lean
)

# Install scripts and templates
install(DIRECTORY scripts templates DESTINATION ${CMAKE_INSTALL_DATADIR}/lean
        USE_SOURCE_PERMISSIONS)

install(PROGRAMS scripts/lean DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES scripts/lean-completion.bash DESTINATION ${CMAKE_INSTALL_DATADIR}/bash-completion/completions RENAME lean)

# Install lean_launch.py globally into Python site-packages/dist-packages
execute_process(
    COMMAND ${Python3_EXECUTABLE} -c "import sys; print('dist-packages' if any('dist-packages' in p for p in sys.path) else 'site-packages')"
    OUTPUT_VARIABLE PYTHON_PACKAGES_DIR
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
install(PROGRAMS scripts/lean_launch.py scripts/lean.py DESTINATION lib/python${Python3_VERSION_MAJOR}.${Python3_VERSION_MINOR}/${PYTHON_PACKAGES_DIR})
