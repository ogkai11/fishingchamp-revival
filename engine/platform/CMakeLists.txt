# engine/platform: SDL3 window and event pump, DIK keycode map and LeInputDI8-style
# keyboard/mouse (G1).
fc_add_module(fc_platform
  SOURCES
    window.cpp window.h
    dik.cpp dik.h
    input.cpp input.h
  DEPS
    fc_core SDL3::SDL3-static winmm)
