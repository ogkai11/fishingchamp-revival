// .AQU aquarium room layouts (Aquarium.IGD: AQ_A01_01..AQ_A03_01, AQ_ST01; 12 files).
// Phase A6. Byte spec: docs/formats/aqu.md.
//
// FLAquariumProc::LoadAquarium(CIGDFile*, name) (FL_MAIN\Procedure\
// FLAquariumProc.cpp, error lines 0x2FD / 0x3AB). One fread per field, no tags, no sizes. The
// default room name "AQ_ST01.AQU" is the string (used).
// Embedded names (textures, models, particle files) are opened from the same archive between
// CIGDFile::Push/Pop, so they consume no bytes of the .AQU itself.
// "form" below = the aquarium form object (FLAquaForm, FL_OBJECTS\Aquarium).
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace fc::assets {

struct AquVec3 {
  float x = 0, y = 0, z = 0;
};

// 0x24 bytes. Normal mode copies 5 of them to; viewer/visit
// modes (game sub-state 2 or 3) copy only record 5 (reads).
// Read as three vectors; the meaning (camera presets: two unit vectors + a point) is inferred
// from the values (A-A6-04).
struct AquView {
  AquVec3 a, b, c;
};

struct AquObject {          // per placed model (loop)
  std::string model;        // char[256], e.g. "Artifact\AQ_A01_OBJ_BaseObj_003_Lv01.i3d";
                            //   the client keeps dir + base name ("%s%s"), upper-cases
                            //   it and loads it from Aquarium.IGD
  std::array<float, 16> transform{};  // first 0x40 of the 0x44 bytes -> (LeMatrix,
                                      //   row-major D3D layout, translation in [12..14])
  std::uint32_t matrix_tag = 0;       // last 4 of the 0x44 bytes (LeMatrix; 1 in every
                                      //   shipped file)
  std::uint32_t flags = 0;  // -> model; bit 2 (& 4) -> during the load
};

struct AquParticle {        // per particle system (loop)
  std::string ptc;          // char[256], e.g. "AQ_A01_05_c.PTC" -> LeParticleSys::Load
  AquVec3 position;         // -> SetPosition; colour-key span and kill height derive
                            //   from the water height (see fl_sfx/core)
};

struct AquSprite {          // per glowing sprite (loop)
  AquVec3 position;
  std::uint32_t size_bits = 0;  // 2.0f in AQ_A03_01 (A-A6-04)
  std::string texture;      // char[256] -> (Aquarium.IGD)
};

struct AquFile {
  std::vector<AquView> views;     // u32 count + count x 0x24
  float size_x = 0;
  float size_y = 0;
  float size_z = 0;
  float form_80 = 0;
  float water_height = 0;         // read back as the
                                  //   kill height + colour span of the room particles (A-A6-04)
  std::int32_t wall_count = 0;    // wall layout switch
                                  //   also the last index of the wall-texture loop (inclusive)
  std::int32_t wall_mode = 0;     // argument (0: else)
  AquVec3 ambient;                // (3 floats)
  AquVec3 light_dir;              // (applied when the light exists)
  std::string water_texture;      // char[256] ITF pack ("Swater_01.itf"), slot 0xB24
  std::uint32_t water_param = 0;  // -> slot 0xB24
  std::string reflect_texture;    // char[256] ITF pack ("Wreflect.itf"), slot 0xB28
  std::uint32_t reflect_param = 0;  // -> slot 0xB28
  std::vector<std::string> wall_textures;  // wall_count + 1 x char[256] (loop, `<=`)
  std::vector<AquObject> objects;          // u32 count + records
  std::uint32_t pair_count = 0;
  std::uint32_t form_14 = 0;
  std::uint32_t form_18 = 0;
  std::vector<std::array<std::uint32_t, 2>> pairs;  // pair_count x 8 bytes
  std::vector<AquParticle> particles;  // u32 count + records
  std::vector<AquSprite> sprites;      // u32 count + records
  std::size_t bytes_consumed = 0;
};

// False with a message on a short read or a count that cannot fit the bytes left.
bool parse_aqu(std::span<const std::uint8_t> bytes, AquFile& out, std::string& error);

}  // namespace fc::assets
