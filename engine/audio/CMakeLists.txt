# engine/audio (phase S1): WAV PCM reader, software mixer with resampling, SDL3 audio stream
# output (or a null device for --no-audio).
fc_add_module(fc_audio
  SOURCES
    wav.cpp wav.h
    mixer.cpp mixer.h
    device.cpp device.h
  DEPS
    fc_core SDL3::SDL3-static)
