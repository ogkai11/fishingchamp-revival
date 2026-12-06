# Helpers shared by every module of the rewrite.

# Compiler settings for OUR code (third-party targets keep their own flags).
# /W4 /WX: warnings are errors in our code, so a clean build stays clean.
function(fc_target_defaults target)
  get_target_property(_type ${target} TYPE)
  if(_type STREQUAL "INTERFACE_LIBRARY")
    return()
  endif()
  target_compile_features(${target} PUBLIC cxx_std_20)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /WX /permissive- /utf-8 /Zc:__cplusplus /external:W0)
  endif()
  target_compile_definitions(${target} PRIVATE
    WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
endfunction()

# fc_add_module(<target> [SOURCES ...] [DEPS ...])
#
# Declares one module library. A module with no sources yet is an INTERFACE
# placeholder: later phases add SOURCES and it becomes a STATIC library, and
# everything that already links the target keeps working unchanged.
function(fc_add_module target)
  cmake_parse_arguments(ARG "" "" "SOURCES;DEPS" ${ARGN})
  if(ARG_SOURCES)
    add_library(${target} STATIC ${ARG_SOURCES})
    target_include_directories(${target} PUBLIC "${PROJECT_SOURCE_DIR}")
    if(ARG_DEPS)
      target_link_libraries(${target} PUBLIC ${ARG_DEPS})
    endif()
    fc_target_defaults(${target})
  else()
    add_library(${target} INTERFACE)
    target_include_directories(${target} INTERFACE "${PROJECT_SOURCE_DIR}")
    if(ARG_DEPS)
      target_link_libraries(${target} INTERFACE ${ARG_DEPS})
    endif()
  endif()
  add_library(fc::${target} ALIAS ${target})
endfunction()
