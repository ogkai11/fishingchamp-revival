# engine/core: logging, config, timing, text encodings, MSVC rand.
fc_add_module(fc_core
  SOURCES
    log.cpp log.h
    paths.cpp paths.h
    config.cpp config.h
    text.cpp text.h
    timer.cpp timer.h
    msvc_rand.h
  DEPS
    nlohmann_json::nlohmann_json)
