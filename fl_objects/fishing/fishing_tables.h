// Constant tables and scalars of the fishing code, copied from FishingChamp.exe.
//
// Every value cites its virtual address. For this exe, file offset = VA - (PLAN §5.4);
// tests/assets/test_fishing_tables_real.cpp re-reads each table from the original exe and
// compares it byte for byte, so a typo here fails the build's acceptance run.
#pragma once

#include <array>
#include <cstdint>

namespace fc::fishing::tables {

// ---------------------------------------------------------------- scalars
inline constexpr float kAimStep = 0.00305f;          // rad per pixel of mouse x
inline constexpr float kAimMax = 0.61f;              // (and -0.61)
inline constexpr double kCastStyleThreshold = 0.3499999940395355;  // (double of 0.35f)
inline constexpr float kCorkLandingY = -0.2f;        // 0xBE4CCCCD written
inline constexpr float kStrikeWeak = 700.0f;         // pixels per second
inline constexpr float kStrikeStrong = 1000.0f;
inline constexpr float kStrikeWindowTime = 0.1f;
inline constexpr float kMinusOne = -1.0f;
inline constexpr float kZero = 0.0f;                 // (also the fight-end distance)
inline constexpr float kBobBase = 15.0f;             // S3 impatience period base
inline constexpr float kRandToUnit = 3.0518509447574615e-05f;
inline constexpr float kFour = 4.0f;
inline constexpr float kTwo = 2.0f;
inline constexpr float kOne = 1.0f;
inline constexpr float kBeginnerSizeScale = 0.15f;   // (level < 11)
inline constexpr float kMonsterHpPeriod = 3.0f;      // UpdateMonsterHpReq period
inline constexpr double kReelTurnFraction = 0.1592356687898089;  // (~1/(2*pi))
inline constexpr double kReelSameQuadrantMax = 4.72;
inline constexpr double kReelSameQuadrantMin = -4.72;
// Cork bite pattern picker (raw bite size thresholds).
inline constexpr float kSizeClass5 = 150.99f;
inline constexpr float kSizeClass4 = 80.99f;
inline constexpr float kSizeClass3 = 50.99f;
inline constexpr float kSizeClass2 = 30.99f;
inline constexpr float kSizeClass1 = 10.99f;
inline constexpr float kNibbleBigSize = 101.0f;
inline constexpr float kNibbleScale = 0.1f;      // (also the 0.1 s granularity)
inline constexpr float kHalf = 0.5f;
// FLFish::SetSize thresholds.
inline constexpr float kSize15 = 15.0f, kSize20 = 20.0f, kSize40 = 40.0f, kSize50 = 50.0f,
                       kSize60 = 60.0f, kSize75 = 75.0f, kSize90 = 90.0f, kSize100 = 100.0f,
                       kSize110 = 110.0f, kSize130 = 130.0f, kSize150 = 150.0f, kSize200 = 200.0f,
                       kSize300 = 300.0f;
inline constexpr float kHitPause = 0.03f;
inline constexpr float kDangerMargin = 8.0f;
inline constexpr float kHitSwing = 33.333335876464844f;
inline constexpr float kHudArrowX = 520.0f;
inline constexpr float kHudArrowHalf = 23.0f;
inline constexpr float kHudArrowY = 244.0f;
inline constexpr float kTurnBonusScale = 0.01f;    // (also the special-mode drain period)
inline constexpr float kTutorialTurnScale = 0.7f;
inline constexpr float kReelGap1 = 0.015f;
inline constexpr float kReelGap2 = 0.02f;
inline constexpr float kReelGap3 = 0.035f;
inline constexpr float kReelGap4 = 0.05f;
inline constexpr float kOppScale = 0.04545454680919647f;
inline constexpr float kSizeTierScale = 0.05f;
inline constexpr float kPullTenths = -10.0f;
inline constexpr float kHudFrameTime = 0.033f;     // (FishFace/Status/Combo frame step)

// ---------------------------------------------------------------- tables (.data)
// ThrowCorkReq third float, [char_type][style] (style 1/2 used; 3 = boss cast).
inline constexpr std::array<float, 16> kCastPower = {
    2.4000000953674316f, 2.4000000953674316f, 2.4000000953674316f, 1.399999976158142f,
    3.200000047683716f, 3.5999999046325684f, 3.5999999046325684f, 1.399999976158142f,
    200.0f, 200.0f, 200.0f, 1.399999976158142f,
    2.299999952316284f, 3.700000047683716f, 3.700000047683716f, 1.2999999523162842f};

// S3 boss-cast chance compared with the cork clip frame, [char_type][style].
inline constexpr std::array<float, 16> kBossCastFrame = {
    82.0f, 82.0f, 82.0f, 53.0f, 52.0f, 52.0f, 52.0f, 52.0f,
    200.0f, 200.0f, 200.0f, 52.0f, 80.0f, 122.0f, 122.0f, 50.0f};

// cast clip frame at which the cork lands, [char_type][style].
inline constexpr std::array<float, 16> kCastLandFrame = {
    180.0f, 190.0f, 190.0f, 55.0f, 777.0f, 764.0f, 200.0f, 45.0f,
    200.0f, 200.0f, 200.0f, 70.0f, 180.0f, 160.0f, 160.0f, 46.0f};

// strike window per cork clip "Cork_%d%d%d" (A = cork type, B = bite kind,
// C = strength), indexed ((A*3 + B)*7 + C), {min, max} cork-clip frames as int32
// (read with FILD). -1 = no window. Indexes 0..2 overlap the float
// table above (raw bits), they are never selected (A >= 1 for real bites, A = 0 nibbles hit 8..17).
struct WindowRaw {
  std::int32_t min, max;
};
inline constexpr int kStrikeWindowCount = 92;  // max index (3*3+3)*7+7 = 91
inline constexpr std::array<WindowRaw, kStrikeWindowCount> kStrikeWindow = {{
    {1128792064, 1112539136}, {1117782016, 1123287040}, {1123287040, 1112014848}, {1, 2}, {3, 4},
    {5, 6}, {7, 8}, {3, 9}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1},
    {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1},
    {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {15, 29}, {27, 57}, {38, 82}, {45, 105},
    {31, 75}, {35, 65}, {45, 59}, {35, 60}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1},
    {-1, -1}, {16, 46}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {10, 24},
    {14, 44}, {19, 63}, {19, 79}, {17, 61}, {15, 45}, {13, 27}, {30, 55}, {-1, -1}, {-1, -1},
    {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {30, 60}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1},
    {-1, -1}, {-1, -1}, {10, 24}, {14, 44}, {19, 63}, {19, 79}, {17, 61}, {15, 45}, {13, 27},
    {30, 55}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {30, 60}, {-1, -1},
    {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}}};
inline constexpr std::uint32_t kStrikeWindowVa = 0x0089BBB4;
// the same table again; copies the selected row to.
inline constexpr std::uint32_t kCorkWindowCopyVa = 0x007C374C;

inline constexpr int strike_window_index(int a, int b, int c) { return (a * 3 + b) * 7 + c; }

// tension-system timed triggers per round, four thresholds (seconds).
// Only rows 0 and 1 hold data (the bytes after them are the "TensionCombo Init Fail" strings),
// is only ever 0 or 1 (callers pass 1). Resolves R02 §5.5 "[?]".
inline constexpr std::array<std::array<float, 4>, 2> kRoundTriggers = {{
    {0.0f, 0.0f, 0.0f, 0.0f},
    {0.0f, 0.0f, 0.45f, 0.0f}}};

// FishFaceAni: per mood {frame count, first frame, unused}.
struct FaceMood {
  std::int32_t frames, first, extra;
};
// Moods 0..3 index the base images (TB_FISH_000..007); 4..7 are loaded into by
// (FIX6: the fish skills 4..6 and the critical hit 7, TB_FISH_008..015).
inline constexpr std::array<FaceMood, 8> kFaceMoods = {
    {{2, 0, 1}, {2, 2, 2}, {2, 4, 3}, {2, 6, 4}, {2, 8, 5}, {2, 10, 6}, {2, 12, 7}, {2, 14, 0}}};
// face sprite size per zoom flag.
inline constexpr std::array<std::array<float, 2>, 2> kFaceSize = {{{184.0f, 184.0f}, {395.0f, 395.0f}}};
// face wobble positions, 30 frames (0.033 s each).
inline constexpr std::array<std::array<float, 2>, 30> kFaceWobble = {{
    {421, 292}, {420, 289}, {419, 295}, {420, 291}, {420, 292}, {421, 292}, {419, 293}, {421, 291},
    {419, 291}, {420, 292}, {418, 292}, {421, 294}, {419, 293}, {420, 291}, {420, 292}, {420, 291},
    {421, 290}, {417, 294}, {421, 293}, {420, 292}, {419, 291}, {419, 290}, {421, 289}, {418, 293},
    {420, 292}, {419, 293}, {419, 290}, {421, 294}, {421, 292}, {420, 292}}};
// TensionRound: frames per banner type, {count, unused}.
inline constexpr std::array<std::int32_t, 2> kRoundFrames = {0, 5};
// TensionStatus: pulse frames per type, sizes
// wobble positions.
inline constexpr std::array<std::int32_t, 2> kStatusFrames = {0, 5};
inline constexpr std::array<std::array<float, 2>, 6> kStatusSize = {{
    {128, 256}, {159, 316}, {214, 429}, {251, 503}, {268, 537}, {128, 256}}};
inline constexpr std::array<std::array<float, 2>, 30> kStatusWobble = {{
    {513, 256}, {512, 253}, {511, 259}, {512, 255}, {512, 256}, {513, 256}, {511, 257}, {513, 255},
    {511, 255}, {512, 256}, {510, 256}, {513, 258}, {511, 257}, {512, 255}, {512, 256}, {512, 255},
    {513, 254}, {509, 258}, {513, 257}, {512, 256}, {511, 255}, {511, 254}, {513, 253}, {510, 257},
    {512, 256}, {511, 257}, {511, 254}, {513, 258}, {513, 256}, {512, 256}}};

// Arrow constructor constants.
inline constexpr float kArrowRadius = 120.0f;  // (0x42F00000)
inline constexpr float kArrowOppBase = 17.0f;  // (0x41880000)
inline constexpr std::int32_t kArrowDangerY = 0x180;
// pull bonus per size tier ftol((size - 1) * 0.05).
inline constexpr std::array<float, 15> kSizeTierBonus = {0, 10, 15, 20, 25, 30, 35, 40, 45, 50,
                                                         55, 60, 65, 70, 75};
// Strike grade thresholds and distance bonus %
// (avatar ctor).
inline constexpr float kGrade1Below = 40.0f, kGrade2Below = 80.0f, kGrade3Max = 100.0f;
inline constexpr std::array<float, 4> kGradeBonusPct = {0.0f, 0.0f, 1.0f, 2.0f};  // by grade 0..3

// Avatar animation ids used by the fishing states (R02 §5.2; call sites cited where used).
namespace anim {
inline constexpr int kIdle = 0, kSit = 6, kReady = 7, kCastBase = 8, kCastBoss = 0xB,
                     kCorkFloat = 0xC, kImpatient = 0xD, kBiteReact = 0xE, kBiteWait = 0xF,
                     kStrikeMiss = 0x10, kReelIn = 0x11, kStrike = 0x12, kStrikeFail = 0x13,
                     kHookBase = 0x14, kLost = 0x1A, kRise = 0x1C, kRise2 = 0x1D, kLiftBase = 0x1E;
}

}  // namespace fc::fishing::tables
