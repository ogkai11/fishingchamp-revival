#include "fl_objects/fishing/cork_bite.h"

#include <array>
#include <cstdio>

#include "fl_data/item_manager.h"
#include "fl_objects/fishing/fishing_tables.h"
#include "fl_objects/fishing/orig_math.h"

namespace fc::fishing {

int cork_size_class(float s) {
  using namespace tables;
  if (s > kSizeClass5) return 5;
  if (s > kSizeClass4) return 4;
  if (s > kSizeClass3) return 3;  // 50.99 < s <= 80.99
  if (s > kSizeClass2) return 2;  // 30.99 < s <= 50.99
  if (s > kSizeClass1) return 1;  // 10.99 < s <= 30.99
  return 0;
}

namespace {

// Nibble chances by size index (stack arrays built).
constexpr std::array<int, 5> kNibbleKind1 = {100, 60, 20, 10, 0};    // [+ i*4]
constexpr std::array<int, 5> kNibbleKind2 = {100, 80, 60, 30, 10};   // [+ i*4]

bool clip_ok(bool (*clip_exists)(const std::string&), const std::string& name) {
  return clip_exists == nullptr || clip_exists(name);
}

}  // namespace

// FLMyAvatar cork bite-pattern picker.
CorkPick pick_cork_clip(CorkBiteState& st, const data::CorkTable& cork, const CorkPickInput& in,
                        MsvcRand& rng, bool (*clip_exists)(const std::string&)) {
  CorkPick out;
  if (st.remaining < 1) return out;
  out.space_consumed = true;         // (0x39) result ignored, both branches
  const int ci = in.cork_index - 1;
  if (ci < 0 || ci >= static_cast<int>(cork.pairs.size())) return out;  // "vector"
  st.a = static_cast<int>(cork.pairs[static_cast<std::size_t>(ci)][0]);

  if (st.toggle == 0) {
    // ---- nibble branch
    st.toggle = 1;
    st.remaining -= 1;
    int idx = 4;
    if (!(in.raw_size > tables::kNibbleBigSize)) {
      idx = orig::ftol(((static_cast<double>(in.raw_size) - tables::kOne) * tables::kNibbleScale +
                        tables::kOne) *
                       tables::kHalf);
      if (idx > 3) idx = 3;
      if (idx < 0) idx = 0;  // not reachable for sizes >= 0
    }
    const int r = rng.rand() % 100;
    if (ci >= static_cast<int>(cork.singles.size())) return out;
    const int kind = static_cast<int>(cork.singles[static_cast<std::size_t>(ci)]);
    st.nibble_kind = kind;
    int nibble = 0;  // uninitialised in the original for other kinds (A-GC-03)
    if (kind == 1) nibble = r < kNibbleKind1[static_cast<std::size_t>(idx)] ? 1 : 0;
    else if (kind == 2) nibble = r < kNibbleKind2[static_cast<std::size_t>(idx)] ? 1 : 0;
    st.b = kind;
    st.c = st.a;
    if (nibble == 0) {
      CorkPick inner = pick_cork_clip(st, cork, in, rng, clip_exists);
      inner.result = 1;  // the outer call returns 1 whatever the inner one did
      inner.space_consumed = true;
      return inner;
    }
    char name[32];
    std::snprintf(name, sizeof(name), "Cork_0%d%d", kind, st.a);  // "Cork_0%d%d"
    out.clip = name;
    if (!clip_ok(clip_exists, out.clip)) return out;  // "%s - Set Cork Animation FAILED!"
    st.a = 0;
    out.loop = false;
    out.result = 1;
    return out;
  }

  // ---- bite branch
  st.toggle = 0;
  st.remaining -= 1;
  const int cls = cork_size_class(in.raw_size);
  const int base = static_cast<int>(cork.pairs[static_cast<std::size_t>(ci)][1]);
  if (in.fish_id < 0 || in.fish_id >= static_cast<int>(cork.records.size())) return out;
  const auto& rec = cork.records[static_cast<std::size_t>(in.fish_id)];
  const int strength = static_cast<int>(rec[static_cast<std::size_t>(cls)]);
  if (strength < 1) return out;
  st.rec = strength;
  st.base = base;
  int d = strength - base;
  if (d > 3) d = 3;
  if (d < -3) d = -3;
  st.c = d;
  const std::uint32_t r = static_cast<std::uint32_t>(rng.rand() % 100);
  const std::uint32_t p1 = rec[static_cast<std::size_t>(cls * 3 + 6)];
  if (!(p1 < r)) {
    st.b = 1;
  } else {
    const std::uint32_t p2 = rec[static_cast<std::size_t>(cls * 3 + 7)];
    if (!(p2 < r - p1)) {
      st.b = 2;
      st.c = 3;
    } else {
      st.b = 3;
      st.c = 3;
    }
  }
  st.c = 4 - st.c;
  if (in.game_state == 7 && in.level > 10 && in.level < 21) out.hint_strength = st.c;
  char name[32];
  std::snprintf(name, sizeof(name), "Cork_%d%d%d", st.a, st.b, st.c);
  out.clip = name;
  if (!clip_ok(clip_exists, out.clip)) return out;
  out.loop = !(!in.beginner_flag || in.level > 10 || in.game_state == 6);
  const tables::WindowRaw w = [&] {
    const int idx = tables::strike_window_index(st.a, st.b, st.c);
    if (idx < 0 || idx >= tables::kStrikeWindowCount) return tables::WindowRaw{-1, -1};
    return tables::kStrikeWindow[static_cast<std::size_t>(idx)];  // same values as
  }();
  st.win_min = static_cast<float>(w.min);
  st.win_max = static_cast<float>(w.max);
  out.result = 1;
  return out;
}

}  // namespace fc::fishing
