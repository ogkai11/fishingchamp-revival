// The fishing constants and tables embedded in fl_objects/fishing/fishing_tables.h, compared
// byte for byte with the original FishingChamp.exe in the install folder (label "assets").
// For this exe, file offset = VA - (.text/ /initialized .data, PLAN §5.4).
#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "fl_objects/fishing/fishing_tables.h"

namespace T = fc::fishing::tables;

namespace {

const std::vector<unsigned char>& exe() {
  static std::vector<unsigned char> bytes;
  if (bytes.empty()) {
    const auto dir = fc::config::resolve_game_dir(std::nullopt, fc::paths::exe_dir()).path;
    std::ifstream f(dir / "FishingChamp.exe", std::ios::binary);
    REQUIRE(f.good());
    bytes.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    REQUIRE(bytes.size() == 6709248u);  // the 2007 build (SHA-1 aec92d6e...)
  }
  return bytes;
}

template <class V>
V at(std::uint32_t va) {
  V v;
  std::memcpy(&v, exe().data() + (va - 0x400000u), sizeof(V));
  return v;
}

template <class Arr>
void check_floats(const Arr& a, std::uint32_t va) {
  for (std::size_t i = 0; i < a.size(); ++i) {
    INFO("VA 0x" << std::hex << va << " index " << std::dec << i);
    CHECK(at<float>(va + static_cast<std::uint32_t>(i * 4)) == a[i]);
  }
}

}  // namespace

TEST_CASE("assets.fishing_tables_match_exe", "[assets][fishing]") {
  // Scalars.
  CHECK(at<float>(0x005BBD88) == T::kAimStep);
  CHECK(at<float>(0x005BBD80) == T::kAimMax);
  CHECK(at<float>(0x005BBD84) == -T::kAimMax);
  CHECK(at<double>(0x005BBD78) == T::kCastStyleThreshold);
  CHECK(at<std::uint32_t>(0x0042BE18 + 6) == 0xBE4CCCCDu);
  CHECK(at<float>(0x005BBDB4) == T::kStrikeWeak);
  CHECK(at<float>(0x005BBDB0) == T::kStrikeStrong);
  CHECK(at<float>(0x005BB62C) == T::kStrikeWindowTime);
  CHECK(at<float>(0x005BBBE8) == T::kMinusOne);
  CHECK(at<float>(0x005BB5F4) == T::kZero);
  CHECK(at<float>(0x005BB60C) == T::kBobBase);
  CHECK(at<float>(0x005BBBDC) == T::kRandToUnit);
  CHECK(at<float>(0x005BB618) == T::kBeginnerSizeScale);
  CHECK(at<float>(0x005BB9EC) == T::kMonsterHpPeriod);
  CHECK(at<double>(0x005BBDA0) == T::kReelTurnFraction);
  CHECK(at<double>(0x005BBD98) == T::kReelSameQuadrantMax);
  CHECK(at<double>(0x005BBD90) == T::kReelSameQuadrantMin);
  CHECK(at<float>(0x005BBBD4) == T::kSizeClass5);
  CHECK(at<float>(0x005BBBD0) == T::kSizeClass4);
  CHECK(at<float>(0x005BBBCC) == T::kSizeClass3);
  CHECK(at<float>(0x005BBBC8) == T::kSizeClass2);
  CHECK(at<float>(0x005BBBC4) == T::kSizeClass1);
  CHECK(at<float>(0x005BBBC0) == T::kNibbleBigSize);
  CHECK(at<float>(0x005BBBBC) == T::kNibbleScale);
  CHECK(at<float>(0x005BB6A0) == T::kHitPause);
  CHECK(at<float>(0x005BBA1C) == T::kDangerMargin);
  CHECK(at<float>(0x005BC0E8) == T::kHitSwing);
  CHECK(at<float>(0x005BC0E4) == T::kHudArrowX);
  CHECK(at<float>(0x005BC0E0) == T::kHudArrowHalf);
  CHECK(at<float>(0x005BC0DC) == T::kHudArrowY);
  CHECK(at<float>(0x005BB910) == T::kTurnBonusScale);
  CHECK(at<float>(0x005BBC94) == T::kTutorialTurnScale);
  CHECK(at<float>(0x005BC0D4) == T::kReelGap1);
  CHECK(at<float>(0x005BB90C) == T::kReelGap2);
  CHECK(at<float>(0x005BC0D0) == T::kReelGap3);
  CHECK(at<float>(0x005BC0CC) == T::kReelGap4);
  CHECK(at<float>(0x005BC0C8) == T::kOppScale);
  CHECK(at<float>(0x005BC0D8) == T::kSizeTierScale);
  CHECK(at<float>(0x005BC0C4) == T::kPullTenths);
  CHECK(at<float>(0x005BC09C) == T::kHudFrameTime);
  // Arrow ctor immediates (etc.).
  CHECK(at<std::uint32_t>(0x00439D23 + 6) == 0x42F00000u);
  CHECK(at<std::uint32_t>(0x00439DE5 + 6) == 0x41880000u);
  CHECK(at<std::uint32_t>(0x00439E31 + 6) == 0x180u);
  for (std::size_t i = 1; i < T::kSizeTierBonus.size(); ++i) {
    INFO("size tier " << i);
    // (the imm sits after the 6-byte opcode).
    static constexpr std::uint32_t kSites[15] = {0, 0x00439EED, 0x00439EF7, 0x00439F01, 0x00439F0B,
                                                 0x00439F15, 0x00439F1F, 0x00439F2E, 0x00439F38,
                                                 0x00439F5A, 0x00439F73, 0x00439F7D, 0x00439FDB,
                                                 0x00439FF4, 0x00439FFE};
    float v;
    const std::uint32_t imm = at<std::uint32_t>(kSites[i] + 6);
    std::memcpy(&v, &imm, 4);
    CHECK(v == T::kSizeTierBonus[i]);
  }

  // Tables.
  check_floats(T::kCastPower, 0x0089B8DC);
  check_floats(T::kBossCastFrame, 0x0089BB8C);
  check_floats(T::kCastLandFrame, 0x007C36A4);
  for (int i = 0; i < T::kStrikeWindowCount; ++i) {
    INFO("strike window " << i);
    const auto& w = T::kStrikeWindow[static_cast<std::size_t>(i)];
    CHECK(at<std::int32_t>(T::kStrikeWindowVa + static_cast<std::uint32_t>(i * 8)) == w.min);
    CHECK(at<std::int32_t>(T::kStrikeWindowVa + static_cast<std::uint32_t>(i * 8 + 4)) == w.max);
    CHECK(at<std::int32_t>(T::kCorkWindowCopyVa + static_cast<std::uint32_t>(i * 8)) == w.min);
    CHECK(at<std::int32_t>(T::kCorkWindowCopyVa + static_cast<std::uint32_t>(i * 8 + 4)) == w.max);
  }
  for (std::size_t r = 0; r < T::kRoundTriggers.size(); ++r) {
    check_floats(T::kRoundTriggers[r], 0x00A4C8E0 + static_cast<std::uint32_t>(r * 16));
  }
  // Row 2 is text ("TensionCombo Init Fail!"), so only rows 0..1 are a table.
  CHECK(std::memcmp(exe().data() + (0x00A4C8E0 + 32 - 0x400000), "TensionCombo", 12) == 0);
  for (std::size_t m = 0; m < T::kFaceMoods.size(); ++m) {
    const std::uint32_t va = 0x00A4BC98 + static_cast<std::uint32_t>(m * 12);
    CHECK(at<std::int32_t>(va) == T::kFaceMoods[m].frames);
    CHECK(at<std::int32_t>(va + 4) == T::kFaceMoods[m].first);
    CHECK(at<std::int32_t>(va + 8) == T::kFaceMoods[m].extra);
  }
  for (std::size_t i = 0; i < 2; ++i) check_floats(T::kFaceSize[i], 0x00A4BD34 + static_cast<std::uint32_t>(i * 8));
  for (std::size_t i = 0; i < 30; ++i) {
    check_floats(T::kFaceWobble[i], 0x00A4BD84 + static_cast<std::uint32_t>(i * 8));
    check_floats(T::kStatusWobble[i], 0x00A4C5D8 + static_cast<std::uint32_t>(i * 8));
  }
  for (std::size_t i = 0; i < 6; ++i) check_floats(T::kStatusSize[i], 0x00A4C6D8 + static_cast<std::uint32_t>(i * 8));
  CHECK(at<std::int32_t>(0x00A4C3C0) == T::kRoundFrames[0]);
  CHECK(at<std::int32_t>(0x00A4C3C8) == T::kRoundFrames[1]);
  CHECK(at<std::int32_t>(0x00A4C6CC) == T::kStatusFrames[0]);
  CHECK(at<std::int32_t>(0x00A4C6D4) == T::kStatusFrames[1]);
  // Strike grade thresholds and bonuses (avatar ctor).
  CHECK(at<std::uint32_t>(0x004221F4 + 6) == 0x42200000u);  // 40
  CHECK(at<std::uint32_t>(0x004221FE + 6) == 0x42A00000u);  // 80
  CHECK(at<std::uint32_t>(0x00422208 + 6) == 0x42C80000u);  // 100
  CHECK(at<std::uint32_t>(0x00422224 + 6) == 0x3F800000u);  // 1 %
  CHECK(at<std::uint32_t>(0x0042222E + 6) == 0x40000000u);  // 2 %
}
