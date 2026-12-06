# engine/render: D3D11 device (hardware or WARP), swap chain, readback, and the Direct3D 9
# fixed-function emulation (R1): FfpState + ffp.hlsl uber-shader, vertex formats, textures,
# buffers, Sprite2D (D3DXSprite behaviour), Dear ImGui debug overlay.

# ffp.hlsl is compiled at run time (D3DCompile, one vertex shader per vertex format); its source
# is embedded into the library as a C++ string.
set(_ffp_inc "${CMAKE_CURRENT_BINARY_DIR}/generated/engine/render/ffp_hlsl.inc")
add_custom_command(
  OUTPUT "${_ffp_inc}"
  COMMAND "${CMAKE_COMMAND}" -D "IN=${CMAKE_CURRENT_SOURCE_DIR}/ffp.hlsl" -D "OUT=${_ffp_inc}"
          -D NAME=kFfpHlsl -P "${CMAKE_CURRENT_SOURCE_DIR}/embed_text.cmake"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ffp.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/embed_text.cmake"
  COMMENT "Embedding ffp.hlsl"
  VERBATIM)

fc_add_module(fc_render
  SOURCES
    device.cpp device.h
    image.cpp image.h
    d3d9_enums.h
    ffp_state.cpp ffp_state.h
    vertex_layout.cpp vertex_layout.h
    texture.cpp texture.h
    buffers.cpp buffers.h
    ffp_device.cpp ffp_device.h
    sprite2d.cpp sprite2d.h
    debug_overlay.cpp debug_overlay.h
    # R2: I3D models (shared resource + per-object instance, CPU skinning, draw).
    model.cpp model.h
    ffp.hlsl
    "${_ffp_inc}"
  DEPS
    fc_core fc_assets fc::stb fc::directxmath fc::imgui d3d11 dxgi dxguid d3dcompiler)
target_include_directories(fc_render PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
# The .hlsl is listed for IDE browsing only; it is not compiled by the build.
set_source_files_properties(ffp.hlsl PROPERTIES HEADER_FILE_ONLY TRUE)
