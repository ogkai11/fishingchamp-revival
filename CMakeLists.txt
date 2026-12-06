cmake_minimum_required(VERSION 3.25)

project(FishingChampRewrite VERSION 0.0.1 LANGUAGES C CXX)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "FishingChamp rewrite targets Windows x64 only (use: cmake --preset win64).")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Executables and DLLs land in build/win64/bin/<Config>/ (multi-config generator).
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(cmake/deps.cmake)
include(cmake/modules.cmake)

enable_testing()
# Test helpers need the Python that has Pillow + numpy: the one on PATH (Python 3.10 here),
# not whichever the registry lists first. Override with -DPython3_EXECUTABLE=... if needed.
set(Python3_FIND_REGISTRY LAST)
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
execute_process(COMMAND "${Python3_EXECUTABLE}" -I -c "import PIL, numpy"
  RESULT_VARIABLE _fc_py_ok OUTPUT_QUIET ERROR_QUIET)
if(NOT _fc_py_ok EQUAL 0)
  message(WARNING "${Python3_EXECUTABLE} lacks Pillow/numpy: imgdiff tests will fail. "
                  "Run: \"${Python3_EXECUTABLE}\" -m pip install --user pillow numpy")
endif()

# Engine layer (replaces MRenderDX9 / MSoundDX9 / LeCommon / LeInputDI8).
add_subdirectory(engine/core)
add_subdirectory(engine/platform)
add_subdirectory(engine/render)
add_subdirectory(engine/audio)
add_subdirectory(engine/assets)

# Game modules, named after the original source folders (FL_*).
add_subdirectory(fl_data)
add_subdirectory(fl_network)
add_subdirectory(world)
add_subdirectory(fl_objects)
add_subdirectory(fl_2dui)
add_subdirectory(fl_sfx)
add_subdirectory(fl_main)

add_subdirectory(tools)
add_subdirectory(tests)
