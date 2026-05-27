
####### Expanded from @PACKAGE_INIT@ by configure_package_config_file() #######
####### Any changes to this file will be overwritten by the next CMake run ####
####### The input file was leanConfig.cmake.in                            ########

get_filename_component(PACKAGE_PREFIX_DIR "${CMAKE_CURRENT_LIST_DIR}/../../../" ABSOLUTE)

macro(set_and_check _var _file)
  set(${_var} "${_file}")
  if(NOT EXISTS "${_file}")
    message(FATAL_ERROR "File or directory ${_file} referenced by variable ${_var} does not exist !")
  endif()
endmacro()

macro(check_required_components _NAME)
  foreach(comp ${${_NAME}_FIND_COMPONENTS})
    if(NOT ${_NAME}_${comp}_FOUND)
      if(${_NAME}_FIND_REQUIRED_${comp})
        set(${_NAME}_FOUND FALSE)
      endif()
    endif()
  endforeach()
endmacro()

####################################################################################

include("${CMAKE_CURRENT_LIST_DIR}/leanTargets.cmake")

set_and_check(LEAN_MSG_COMPILER "${PACKAGE_PREFIX_DIR}/share/lean/scripts/generate_msgs.py")
set_and_check(LEAN_MSG_TEMPLATES "${PACKAGE_PREFIX_DIR}/share/lean/templates")
set_and_check(LEAN_PARAM_COMPILER "${PACKAGE_PREFIX_DIR}/share/lean/scripts/generate_params.py")
set_and_check(LEAN_CLI_GENERATOR "${PACKAGE_PREFIX_DIR}/share/lean/scripts/generate_cli_registry.py")

macro(lean_generate_cli EXECUTABLE_NAME)
    set(REGISTRY_OUT_DIR ${CMAKE_BINARY_DIR}/generated/lean_cli)
    set(REGISTRY_HPP ${REGISTRY_OUT_DIR}/lean_cli_registry.hpp)
    set(REGISTRY_CPP ${REGISTRY_OUT_DIR}/lean_cli_registry.cpp)

    file(MAKE_DIRECTORY ${REGISTRY_OUT_DIR})

    add_custom_command(
        OUTPUT ${REGISTRY_HPP} ${REGISTRY_CPP}
        COMMAND ${Python3_EXECUTABLE} ${LEAN_CLI_GENERATOR}
                ${REGISTRY_OUT_DIR}
                ${LEAN_ALL_GENERATED_HEADERS}
        DEPENDS ${LEAN_ALL_GENERATED_HEADERS} ${LEAN_CLI_GENERATOR}
        COMMENT "Generating CLI registry"
    )

    add_custom_target(generate_cli_registry DEPENDS ${REGISTRY_HPP} ${REGISTRY_CPP})

    add_executable(${EXECUTABLE_NAME} ${LEAN_MSG_TEMPLATES}/lean_cli.cpp ${REGISTRY_CPP})
    target_include_directories(${EXECUTABLE_NAME} PRIVATE ${REGISTRY_OUT_DIR} ${CMAKE_BINARY_DIR}/generated)
    target_link_libraries(${EXECUTABLE_NAME} PRIVATE lean::core)
    add_dependencies(${EXECUTABLE_NAME} generate_cli_registry)
endmacro()


macro(lean_generate_messages PKG_NAME)
    file(GLOB MSG_FILES "${CMAKE_CURRENT_SOURCE_DIR}/msg/*.msg")
    set(MSG_OUT_DIR ${CMAKE_BINARY_DIR}/generated/${PKG_NAME}/msg)
    set(GENERATED_HEADERS "")
    file(MAKE_DIRECTORY ${MSG_OUT_DIR})

    foreach(MSG_FILE IN LISTS MSG_FILES)
        get_filename_component(MSG_NAME ${MSG_FILE} NAME_WE)
        set(HEADER_OUT ${MSG_OUT_DIR}/${MSG_NAME}.hpp)
        list(APPEND GENERATED_HEADERS ${HEADER_OUT})

        add_custom_command(
            OUTPUT ${HEADER_OUT}
            COMMAND ${Python3_EXECUTABLE} ${LEAN_MSG_COMPILER}
                    ${MSG_FILE} 
                    ${LEAN_MSG_TEMPLATES}
                    ${MSG_OUT_DIR}
                    --namespace ${PKG_NAME}
            DEPENDS ${MSG_FILE} 
                    ${LEAN_MSG_COMPILER}
                    ${LEAN_MSG_TEMPLATES}/message.hpp.j2
            COMMENT "Generating C++ header for ${MSG_NAME}.msg in ${PKG_NAME}"
        )
    endforeach()

    set(LEAN_ALL_GENERATED_HEADERS ${LEAN_ALL_GENERATED_HEADERS} ${GENERATED_HEADERS} CACHE INTERNAL "All generated headers")

    add_custom_target(${PKG_NAME}_generate_msgs DEPENDS ${GENERATED_HEADERS})

    add_library(${PKG_NAME}_messages INTERFACE)
    target_include_directories(${PKG_NAME}_messages INTERFACE ${CMAKE_BINARY_DIR}/generated)
    add_dependencies(${PKG_NAME}_messages ${PKG_NAME}_generate_msgs)
endmacro()

macro(lean_generate_parameters PKG_NAME)
    file(GLOB TOML_FILES "${CMAKE_CURRENT_SOURCE_DIR}/config/*.toml")
    
    set(GENERATED_HEADERS "")
    set(OUTPUT_DIR "${CMAKE_BINARY_DIR}/generated/${PKG_NAME}/params")
    
    foreach(TOML_FILE IN LISTS TOML_FILES)
        get_filename_component(BASENAME ${TOML_FILE} NAME_WE)
        set(OUTPUT_HEADER "${OUTPUT_DIR}/${BASENAME}.hpp")
        
        add_custom_command(
            OUTPUT ${OUTPUT_HEADER}
            COMMAND ${Python3_EXECUTABLE} ${LEAN_PARAM_COMPILER}
                --input ${TOML_FILE}
                --output ${OUTPUT_HEADER}
                --pkg ${PKG_NAME}
                --template-dir ${LEAN_MSG_TEMPLATES}
            DEPENDS ${TOML_FILE} ${LEAN_PARAM_COMPILER} ${LEAN_MSG_TEMPLATES}/params.hpp.j2
            COMMENT "Generating parameters for ${PKG_NAME} from ${BASENAME}.toml"
        )
        list(APPEND GENERATED_HEADERS ${OUTPUT_HEADER})
    endforeach()
    
    add_custom_target(${PKG_NAME}_generate_params DEPENDS ${GENERATED_HEADERS})
    
    add_library(${PKG_NAME}_parameters INTERFACE)
    target_include_directories(${PKG_NAME}_parameters INTERFACE ${CMAKE_BINARY_DIR}/generated)
    add_dependencies(${PKG_NAME}_parameters ${PKG_NAME}_generate_params)
    target_link_libraries(${PKG_NAME}_parameters INTERFACE lean::core)
endmacro()

check_required_components(lean)
