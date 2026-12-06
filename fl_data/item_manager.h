// FLItemManager (FL_DATA\FLItemManager.cpp): CHARACTER, ITEM, FISH, EFFECT and CORK tables.
//
// The original is a singleton (0x1D5C bytes, constructor). Its loader
// reads, in this order, from NGR.IGD (archive slot 4):
//   CHARACTER.FOB ITEM.FOB FISH.FOB
//   EFFECT.FOB CORK.FOB then the 4 cash shops (cash_shop.h)
// and logs "CHARACTER DATA READ OK!!", "FISH DATA READ OK!!", "EFFECT DATA READ OK!!",
// "CORK DATA READ OK!!" (ITEM prints nothing on success).
//
// Records are parsed field by field into typed structs (PLAN §1.2 decision 6). Each field names
// the offset it has in the ORIGINAL runtime struct and, for fixed-record files, on disk
// ("disk "). Text fields are the raw bytes of the file (cp949; mostly ASCII): convert with
// fc::text::cp949_to_utf8 for display. Field names that are not proven keep their placeholder
// (chunk id or disk offset) with an alias that cites the report it comes from.
#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "engine/assets/igd_stream.h"
#include "fl_data/load_log.h"

namespace fc::assets {
class Vfs;
}

namespace fc::data {

// Obfuscation keys, set by the FLItemManager constructor (byte offsets in the object).
struct FobKeys {
  static constexpr std::uint8_t kCharacterString = 0xC5;
  static constexpr std::uint8_t kFishString = 0xA9;
  static constexpr std::uint32_t kCharacterDword = 0x07990604;  // (CHARACTER chunk 7703)
  static constexpr std::uint32_t kFishDword = 0x97032393;
  // Header magics checked (CHARACTER) and (FISH).
  static constexpr std::uint32_t kCharacterMagic1 = 0x05660547;  // chunk A001
  static constexpr std::uint32_t kCharacterMagic2 = 0x20030819;  // chunk A002
  static constexpr std::uint32_t kFishMagic1 = 0x93885574;       // chunk B001
  static constexpr std::uint32_t kFishMagic2 = 0x20030831;       // chunk B002
  // Fixed-record file magics.
  static constexpr std::uint32_t kItemMagic = 0x20040617;
  static constexpr std::uint32_t kEffectMagic = 0x20030822;
  static constexpr std::uint32_t kCorkMagic = 0x20030823;
};

inline float bits_to_float(std::uint32_t bits) { return std::bit_cast<float>(bits); }

// ------------------------------------------------------------------ CHARACTER.FOB
// Chunk 0x3000 {u16 count} holding count x 0x3100 records; runtime struct 0x28 bytes at
struct CharacterRecord {
  std::uint16_t id = 0;   // chunk 3101 (1..6)
  std::string code;       // chunk 3102 "C01"
  std::string body;       // chunk 3103 body mesh "C01_0001.i3d"
  std::string icon;       // chunk 3109 portrait "C01_image.bmp"
  std::string head;       // chunk 3104 "C01_h000.i3d"
  std::string top;        // chunk 3105 coat "C01_C000.i3d"
  std::string bottom;     // chunk 3106 pants "C01_P000.i3d"
  std::string gloves;     // chunk 3107 "C01_G000.i3d"
  std::string shoes;      // chunk 3108 "C01_S000.i3d"
  std::string desc;       // chunk 310A description (cp949)
};

// Chunk 0x7000 {u16 count} x 0x7700; runtime struct 0x10 bytes (count).
// Meaning unknown (two rows: 90.0 "ppp.bmp", 80.0 "mmm.bmp"; R01 §2.2 [I]).
struct CharacterPart {
  std::uint16_t id = 0;          // chunk 7701
  std::string name;              // chunk 7702 (cp949)
  std::uint32_t value_bits = 0;  // chunk 7703, after XOR kCharacterDword
  std::string image;             // chunk 7704
  float value() const { return bits_to_float(value_bits); }
};

struct CharacterTable {
  std::uint16_t declared_count = 0;       // (u16 in chunk 3000)
  std::uint16_t declared_part_count = 0;  // (u16 in chunk 7000)
  std::vector<CharacterRecord> characters;
  std::vector<CharacterPart> parts;
  const CharacterRecord* find(std::uint16_t id) const;
};

// open CHARACTER.FOB, check the header, read the characters
// the parts. Returns true only when all three succeed.
bool load_character_fob(assets::IgdStream stream, CharacterTable& out, LoadLog& log);

// ------------------------------------------------------------------ FISH.FOB
// Chunk 0x5000 {u16 count} x 0x5100; runtime struct 0x70 bytes count at
// dword fields are stored XOR kFishDword; most are IEEE floats.
// Meanings: R01 §2.3 and R03 §6.4/§6.8, all [I] unless marked.
struct FishRecord {
  std::uint16_t id = 0;         // chunk 5101 (0..94, equals the row index)
  std::uint16_t enabled = 0;    // chunk 5102 catalog number 1..74, 0 = not in the catalog
  std::uint16_t f5103 = 0;      // chunk 5103 (1 only for 8thFishGod; "category" R03 §6.8)
  std::string name;             // chunk 5104 "Snakehead"
  std::uint32_t f5105 = 0;      // ping factor (R03 §6.4 [P display formula])
  std::uint32_t f5106 = 0;      // length scale: length_cm = bite size * f5106 (R03 §6.4 [I])
  std::uint32_t f5107 = 0;      // ping factor 2 (5000 for the boss) (R03 §6.4)
  std::uint32_t f5108 = 0;      // fight difficulty (R03 §6.8 [I])
  std::uint32_t f5109 = 0;      // fight base float used (R03 §6.8)
  std::uint32_t f510a = 0;
  std::uint32_t f510b = 0;
  std::uint16_t f510c = 0;      // behaviour/animation selector
  std::uint16_t f510d = 0;
  std::uint32_t f5110 = 0;
  std::uint16_t f5111 = 0;
  std::uint16_t f5112 = 0;
  std::uint32_t f5113 = 0;
  std::uint32_t f5114 = 0;
  std::string s5115;
  std::string s5116;
  std::uint32_t f5117 = 0;
  std::uint32_t f5118 = 0;
  std::uint32_t f5119 = 0;
  std::string model_code;       // chunk 511A "F000100"
  std::string image;            // chunk 511B "F000100.bmp" (loads it)
  std::string mesh;             // chunk 511C "F000100_H.i3d"
  std::string texture;          // chunk 511D "F000100.tga" (loads it)
  std::string s511e;            // chunk 511E

  // Float views of the dword fields (the bits are IEEE floats in every row).
  float fl5105() const { return bits_to_float(f5105); }
  float fl5106() const { return bits_to_float(f5106); }
  float fl5107() const { return bits_to_float(f5107); }
  float fl5108() const { return bits_to_float(f5108); }
  float fl5109() const { return bits_to_float(f5109); }
  float fl510a() const { return bits_to_float(f510a); }
  float fl510b() const { return bits_to_float(f510b); }
  float fl5110() const { return bits_to_float(f5110); }
  float fl5113() const { return bits_to_float(f5113); }
  float fl5114() const { return bits_to_float(f5114); }
  float fl5117() const { return bits_to_float(f5117); }
  float fl5118() const { return bits_to_float(f5118); }
  float fl5119() const { return bits_to_float(f5119); }
  // Aliases (R03 §6.4/§6.8 [I]: meaning inferred from the client's use, not proven).
  float length_scale() const { return fl5106(); }  // R03 §6.4 [I]
  float ping_factor_a() const { return fl5105(); }  // R03 §6.4 [P display formula]
  float ping_factor_b() const { return fl5107(); }  // R03 §6.4 [P display formula]
  std::uint16_t category() const { return f5103; }  // R03 §6.8 [I]: " category"
};

struct FishTable {
  std::uint16_t declared_count = 0;
  int enabled_count = 0;             // rows whose chunk 5102 is non-zero
  std::vector<FishRecord> records;
  // The original indexes the table by fish id (record i has id i in the shipped file).
  const FishRecord* find(std::uint16_t id) const;
};

// header check, then.
bool load_fish_fob(assets::IgdStream stream, FishTable& out, LoadLog& log);

// ------------------------------------------------------------------ ITEM.FOB
// u32 magic, u32 count, count x 0x2FC-byte disk records, each copied into a 0x2A4-byte runtime
struct ItemRecord {
  std::int32_t index = 0;                 // runtime: record number in file order
  std::array<std::uint8_t, 3> key{};      // (category, region, number) per R01 §2.4
  std::uint32_t code = 0;                 // (disk): the id the client looks items up
                                          //   by (compares it) = key_value()
  std::string name;                       // (disk, char[0x40])
  std::uint8_t kind = 0;                  // (disk, low byte of a u32)
  std::uint32_t v4c = 0;
  std::uint32_t v50 = 0;
  std::uint32_t v54 = 0;
  std::uint32_t v58 = 0;                  // (disk), u16 view
  std::int32_t v5c = 0;                   // (disk), as float
  std::uint16_t w60 = 0;
  std::uint16_t w62 = 0;
  std::uint32_t v64 = 0;
  std::uint8_t b68 = 0;                   // (disk, low byte)
  std::uint32_t v6c = 0;
  std::uint32_t v70 = 0;
  std::uint32_t v74 = 0;
  std::uint32_t v78 = 0;
  std::string model;                      // (disk) "C01_H200.i3d"
  std::string s9c;                        // (disk) "B", "C04_FL007.i3d"
  std::string texture;                    // (disk) "C01_H200.tga"
  std::string icon;                       // (disk) "LC01_H200.tga"
  std::string desc;                       // (disk, char[0x200], ends with "\n")

  // Aliases from R01 §2.4 [I] (data patterns, not proven by code).
  std::uint32_t buy_price() const { return v70; }    // R01 §2.4 [I]
  std::uint32_t sell_price() const { return v74; }   // R01 §2.4 [I] (buy/10 or buy/100)
  std::uint16_t stack_size() const { return w60; }   // R01 §2.4 [I] (100 for bait)
  std::uint8_t category() const { return key[0]; }   // R01 §2.4 [I]
  // The 3 key bytes as one integer, (k0 << 16) | (k1 << 8) | k2. Equals `code` in all 1309
  // shipped rows and the shop files' field (checked by assets.fob.item / .shops), so
  // `code` is the key in integer form (R01 §2.4 compared the bytes in the wrong order).
  std::uint32_t key_value() const {
    return (static_cast<std::uint32_t>(key[0]) << 16) | (static_cast<std::uint32_t>(key[1]) << 8) |
           static_cast<std::uint32_t>(key[2]);
  }
};

struct ItemTable {
  std::uint32_t magic = 0;
  std::int32_t declared_count = 0;
  std::vector<ItemRecord> records;
  // index of the first record whose `code` equals `code`, or -1.
  int find_by_code(std::uint32_t code) const;
  // First record with these 3 key bytes, or nullptr (used to resolve shop keys).
  const ItemRecord* find_by_key(std::uint8_t k0, std::uint8_t k1, std::uint8_t k2) const;
};

// Returns false on a bad magic or a short file; records read so far are kept.
bool load_item_fob(assets::IgdStream stream, ItemTable& out, LoadLog& log);

// ------------------------------------------------------------------ EFFECT.FOB
// u32 magic, u32 count, count x 0x4C records (vector)..
struct EffectRecord {
  std::uint32_t a = 0;      // (2 in every row)
  std::uint32_t group = 0;  // (1, 2, 3, ... group number [I])
  std::string name;         // char[30] cp949 ("토너먼트 1그룹" = "tournament group 1")
  std::string file;         // char[30] "B0001.I2E" (in Effect.IGD)
  std::uint16_t w44 = 0;
  std::uint16_t w46 = 0;
  std::uint16_t w48 = 0;
  // disk (u16, 64 in the shipped rows) is NOT copied by the loader: the runtime is
  // uninitialised stack. Kept here for inspection only.
  std::uint16_t disk_w4a = 0;
};

struct EffectTable {
  std::uint32_t magic = 0;
  std::int32_t declared_count = 0;
  std::vector<EffectRecord> records;
};

bool load_effect_fob(assets::IgdStream stream, EffectTable& out, LoadLog& log);

// ------------------------------------------------------------------ CORK.FOB
// u32 magic, N x 0x60 records (24 u32, vector), M x (u32,u32) (vector),
// K x u32 (vector).. Meaning OPEN (R01 §2.8, R03 §6.8).
struct CorkTable {
  std::uint32_t magic = 0;
  std::vector<std::array<std::uint32_t, 24>> records;
  std::vector<std::array<std::uint32_t, 2>> pairs;
  std::vector<std::uint32_t> singles;
};

bool load_cork_fob(assets::IgdStream stream, CorkTable& out, LoadLog& log);

// ------------------------------------------------------------------ FLItemManager
struct ItemManager {
  CharacterTable characters;
  ItemTable items;
  FishTable fish;
  EffectTable effects;
  CorkTable cork;
};

// Opens `name` in NGR.IGD (slot 4, as (4)); logs the original open failure.
bool open_ngr(const assets::Vfs& vfs, const char* name, assets::IgdStream& out, LoadLog& log,
              const char* where);

// (FOB part): CHARACTER, ITEM, FISH, EFFECT, CORK in the original order.
// Every loader runs even when an earlier one fails, like the original. True when all succeed.
bool load_item_manager(const assets::Vfs& vfs, ItemManager& out, LoadLog& log);

}  // namespace fc::data
