# Third-party dependencies, fetched at configure time with exact pins.
#
# Every dependency is downloaded as a source archive of a fixed tag (or commit
# for stb, which has no tags) and checked against a SHA-256 hash, so a
# configure either gets exactly these bytes or fails.
#
# To bump a dependency: change the URL, download it once, put the new
# `sha256sum` in URL_HASH, and note the change in the commit message.

include(FetchContent)

# CMake 3.24+: extract archives with the download timestamp so rebuilds stay incremental.
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()

# ---------------------------------------------------------------- SDL3
# Window, input, audio. Built as a static library so no SDL3.dll has to sit next to the exe.
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
set(SDL_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
FetchContent_Declare(SDL3
  URL https://github.com/libsdl-org/SDL/archive/refs/tags/release-3.4.20.tar.gz
  URL_HASH SHA256=5cb56d4223a41283f3c2baf6f1263fba171692409ae405a50417a7c8e7e28deb
  SYSTEM)

# ---------------------------------------------------------------- DirectXMath
# D3DX-style left-handed math (XMMatrixPerspectiveFovLH and friends). Header only.
FetchContent_Declare(DirectXMath
  URL https://github.com/microsoft/DirectXMath/archive/refs/tags/jun2026.tar.gz
  URL_HASH SHA256=cb46002679b16a25fd11d0a2a13f6a7c7bf9c51bf04258fb5485e5b839da8474
  SYSTEM)

# ---------------------------------------------------------------- stb
# stb_image_write for PNG screenshots. stb has no release tags: pinned to a commit.
FetchContent_Declare(stb
  URL https://github.com/nothings/stb/archive/9600522de53973336fa033a289858a4354cbb04c.tar.gz
  URL_HASH SHA256=8546b1281cf61e4b5229e9eb05055d765f1b076f6ba03aab377df09a20fb613b
  SYSTEM)

# ---------------------------------------------------------------- nlohmann/json
# Config, rules, save files, dumps. The release asset json.tar.xz is the small source-only archive.
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)
FetchContent_Declare(nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
  SYSTEM)

# ---------------------------------------------------------------- Catch2 v3
set(CATCH_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
set(CATCH_INSTALL_EXTRAS OFF CACHE BOOL "" FORCE)
set(CATCH_BUILD_TESTING OFF CACHE BOOL "" FORCE)
FetchContent_Declare(Catch2
  URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.16.1.tar.gz
  URL_HASH SHA256=d16bd1b8b2364918bd472cb216394acb93bde6784890df0d91bccfb3f28d777d
  SYSTEM)

# ---------------------------------------------------------------- Dear ImGui
# Debug overlay only (behind --debug-ui, later phases). No CMake project upstream: target defined below.
FetchContent_Declare(imgui
  URL https://github.com/ocornut/imgui/archive/refs/tags/v1.92.9b.tar.gz
  URL_HASH SHA256=21d8a0a565e85dce943e375db00812c2f3f0ab21f3f0f7964e364a63422d7f99
  SYSTEM)

FetchContent_MakeAvailable(SDL3 DirectXMath stb nlohmann_json Catch2 imgui)

# stb: header-only, no CMake project upstream.
if(NOT TARGET fc_stb)
  add_library(fc_stb INTERFACE)
  target_include_directories(fc_stb SYSTEM INTERFACE "${stb_SOURCE_DIR}")
  add_library(fc::stb ALIAS fc_stb)
endif()

# DirectXMath: use the headers directly (its own CMake project is an install-oriented package).
if(NOT TARGET fc_directxmath)
  add_library(fc_directxmath INTERFACE)
  target_include_directories(fc_directxmath SYSTEM INTERFACE "${directxmath_SOURCE_DIR}/Inc")
  add_library(fc::directxmath ALIAS fc_directxmath)
endif()

# Dear ImGui core + SDL3 platform backend + D3D11 renderer backend.
if(NOT TARGET fc_imgui)
  add_library(fc_imgui STATIC
    "${imgui_SOURCE_DIR}/imgui.cpp"
    "${imgui_SOURCE_DIR}/imgui_demo.cpp"
    "${imgui_SOURCE_DIR}/imgui_draw.cpp"
    "${imgui_SOURCE_DIR}/imgui_tables.cpp"
    "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp")
  target_include_directories(fc_imgui SYSTEM PUBLIC "${imgui_SOURCE_DIR}" "${imgui_SOURCE_DIR}/backends")
  target_link_libraries(fc_imgui PUBLIC SDL3::SDL3-static d3d11 dxgi d3dcompiler)
  add_library(fc::imgui ALIAS fc_imgui)
endif()

list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
