# engine/assets (phases A1, A3, A4a, A4b, A5, A6): IGD archives, VFS, TGA/BMP,
# I3D, ITF, ITC, FLM, MPD, REF.
# A6: effect formats ptc (particle definitions), i2e (sprite animations), aqu (aquarium rooms),
# ref (rod-trace points); docs/formats/ptc.md, i2e.md, aqu.md, ref.md.
# A1: igd (archive reader), vfs (archives + loose files), image (TGA/BMP -> BGRA8).
# A5: mpd (UI screen files: control tree + embedded images; port of SH/tools/mpd_full.py).
# A3: i3d (models: textures, skeleton, meshes, skin, clips), i3d_anim (sampling + skin math).
fc_add_module(fc_assets
  SOURCES
    igd.cpp igd.h
    igd_stream.cpp igd_stream.h
    vfs.cpp vfs.h
    image.cpp image.h
    mpd.cpp mpd.h mpd_classes.inc
    i3d.cpp i3d.h
    i3d_anim.cpp i3d_anim.h
    # A4a + A4b: FLM maps (terrain, water, objects, chairs, height meshes, lamps, fish paths),
    # ITF texture packs, ITC tile sets, the shared chunk reader.
    chunk_file.h
    flm.cpp flm.h
    itf.cpp itf.h
    itc.cpp itc.h
    ptc.cpp ptc.h
    i2e.cpp i2e.h
    aqu.cpp aqu.h
    ref.cpp ref.h
  DEPS
    fc_core nlohmann_json::nlohmann_json)
