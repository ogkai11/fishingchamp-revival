// One aquarium fish: a headless port of FLAquaFish (FL_OBJECTS\Aquarium\FLAquaFish.cpp,
// 0x29C bytes, created by FLAquaFishMng::AddFish).
//
// The fish moves by "motions". The manager (aqua_fish_mng) calls the motion function of
// the table twice per frame: once with commit = 0 and 3x the frame time (a look-ahead
// pose that the wall check reads), then with commit = 1 and the real frame time
// (the pose that becomes the model transform). A motion that returns 0 is finished and a
// new one is drawn from the behaviour table.
//
//   0 swim along a cubic Bezier curve between the walls (init)
//   1 swim straight towards a point near a wall (init)
//   2 level out, then rest for 4..10 s
//   3 level out, then sink (bottom dwellers, type 3)
//   4 level out, then bob up and down for 4..10 s
//   5 swim a circle (radius 2x model radius)
//   6 half circle of radius 0.1, then motion 1
//   7 turn on the spot by +-0.873 rad/s
//   8 flee to the farthest wall's midpoint (target)
//   9 sink one step / 10 rise one step
//  11 swim to a floor cell (escape from the floor) (target)
//
// Every member keeps the original offset in a comment (PLAN §1.2 decision 6). The engine model
// the original points to is folded into `model` (its transform node, radius
// local bound box and world box).
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>

#include "engine/core/msvc_rand.h"
#include "fl_objects/aqua/aqua_math.h"
#include "fl_objects/aqua/aqua_tank.h"

namespace fc::aqua {

// What a fish needs from the rest of the aquarium (the original reaches it through FLApp
// AquariumProc -> form, and the CRT rand()).
struct AquaEnv {
  const AquaTank* tank = nullptr;
  MsvcRand* rng = nullptr;  // the CRT rand() sequence shared by every fish
  // timeGetTime() for the dead-fish float. Tests pass a fake clock.
  std::function<std::uint32_t()> time_ms;
  // LeCLogger lines (FLAquaFish.cpp(line): ERROR: text). Null = fc::log.
  std::function<void(int line, const std::string& text)> log;
};

// Behaviour type from FISH.FOB (string compares).
enum class AquaFishType : std::int32_t {
  kC = 0,  // "C" (81 species)
  kF = 1,  // "F"
  kS = 2,  // "S"
  kH = 3,  // "H" bottom dwellers: the only type that may draw motion 3
  kV = 4,  // "V"
  kT = 5,  // "T"
  kU = 6,  // "U"
  kR = 7,  // "R"
};
// Height zone from FISH.FOB: "T" -> 0 (upper band), "B" -> 1 (lower band),
// anything else (all 95 rows say "E") -> 2 (the whole fish height range of the tank).
AquaFishType aqua_type_from_code(const std::string& code);
int aqua_zone_from_code(const std::string& code);

struct AquaFishModel {
  Mat4 transform;                 // model node: reads, writes
  float radius = 0.0f;            // model * 0.005
  std::array<Vec3, 8> local_box{};  // bound object: the 8 corners of the mesh box
  Aabb world_box;
  int anim_clip = -1;             // last clip asked for ("%s_%03d")
  int anim_requests = 0;
};

// One floor cell candidate of the floor escape (4 x 0x1C bytes).
struct AquaEscapeCell {
  std::int32_t index = 0;    // grid index of the neighbour cell
  std::int32_t compare = 0;  // 0 lower, 1 same height, 2 higher than the current cell
  std::int32_t valid = 0;    // the neighbour exists
  float dist_sq = 0.0f;      // centre - position|^2
  Vec3 centre;               // cell centre (y = current position y)
};

class AquaFish {
 public:
  // constructor (+ reset).
  AquaFish();

  // The AddFish set-up after the model is loaded
  // radius = length * 0.005, scale, then
  // which places the fish and starts motion = type, id, dead flag.
  struct Spec {
    std::int32_t fish_id = 0;       // FISH.FOB id
    float length_cm = 0.0f;         // the bag's length
    AquaFishType type = AquaFishType::kC;
    std::int32_t zone = 2;
    std::array<float, 4> speeds{};  // FISH.FOB and one more dword (A-L1-05)
    Vec3 box_min, box_max;          // local mesh box of the aquarium model (A-L1-06)
    bool dead = false;              // freshness <= 0
  };
  void setup(const Spec& spec, const AquaEnv& env);

  // sets type/zone/speeds, then.
  void set_behaviour(std::int32_t type, std::int32_t zone, const std::array<float, 4>& speeds, const AquaEnv& env);
  // scale and the scale matrix.
  void set_scale(float s);

  // ---- motions (table) ----
  int run_motion(int motion, float dt, bool commit, const AquaEnv& env);
  int motion_curve(float dt, bool commit, const AquaEnv& env);
  int motion_straight(float dt, bool commit, const AquaEnv& env);
  int motion_rest(float dt, bool commit, const AquaEnv& env);
  int motion_sink(float dt, bool commit, const AquaEnv& env);
  int motion_bob(float dt, bool commit, const AquaEnv& env);
  int motion_circle(float dt, bool commit, const AquaEnv& env);
  int motion_u_turn(float dt, bool commit, const AquaEnv& env);
  int motion_turn(float dt, bool commit, const AquaEnv& env);
  int motion_flee(float dt, bool commit, const AquaEnv& env);
  int motion_down(float dt, bool commit, const AquaEnv& env);
  int motion_up(float dt, bool commit, const AquaEnv& env);
  int motion_to_cell(float dt, bool commit, const AquaEnv& env);

  // ---- reactions the manager calls (table) ----
  int on_wall(const AquaEnv& env);         // (wall check result 1)
  int on_too_high();                       // (result 2) -> motion 9
  int on_too_low();                        // (result 3) -> motion 10
  int on_floor(const AquaEnv& env);        // (floor hit)
  int choose_next_motion(const AquaEnv& env);
  int on_feed_counter();                   // (in the table, never called; A-L1-07)
  // after a clear wall check. 6 = nothing to do, 3 = the fish touches the floor.
  int after_clear_check(const AquaEnv& env);
  // start motion m (resets).
  void start_motion(int m);

  // counts the AABB corners at or below the floor (flags).
  // Returns true when any corner is down (4 = a corner is outside the grid).
  bool check_floor_corners(const AquaEnv& env);
  // a dead fish turns belly up and bobs at the water line.
  void float_dead(const AquaEnv& env);
  // plays clip `clip` of the model (headless: records it).
  void play_anim(int clip);

  // ---- state (original offsets) ----
  Aabb aabb;                    // world AABB copied from the model
  std::uint32_t dead_timer = 0; // timeGetTime of the last dead-float step
  std::int32_t dead = 0;        // dead flag (AddFish param 8)
  float dead_velocity = 0.0f;
  std::int32_t dead_rising = 0;
  std::int32_t f30 = 0;         // (the aquarium camera reads it)
  std::int32_t fish_id = 0;
  std::int32_t type = 0;        // behaviour type 0..7
  std::int32_t zone = 0;        // height zone 0..2
  std::array<float, 4> speeds{};  // curve speed, straight speed, circle speed
  float curve_elapsed = 0.0f;   // (also the "elapsed" the motions reset)
  float scale_factor = 0.0f;
  std::int32_t motion = 0;
  std::int32_t zone_flag = 0;   // 1 for the lower band
  std::int32_t motion_ready = 0;  // the motion's init ran
  float height = 0.0f;          // model box height
  Mat4 scale_matrix;
  Mat4 pose;                    // committed pose -> model transform
  Mat4 preview;                 // look-ahead pose for the wall check
  AquaFishModel model;          // (the engine model object)
  float y_min = 0.0f;
  float y_max = 0.0f;
  float curve_length = 0.0f;
  std::array<Vec3, 4> curve{};  // P0, P1, P2, P3
  Vec3 line_target;             // motion 1 end point
  Vec3 line_dir;                // motion 1 direction
  std::int32_t turn_dir = 1;    // circle / turn direction
  float circle_radius = 0.0f;
  std::uint16_t angle_total = 0;  // (16-bit angle units, 65536 = one turn)
  std::uint16_t angle_done = 0;
  std::int32_t bob_up = 1;
  std::int32_t roll_done = 0;
  std::int32_t pitch_done = 0;
  std::int32_t roll_dir = 0;
  std::int32_t pitch_dir = 0;
  std::int32_t landed = 0;      // (set only in a branch it gates: never 1, A-L1-08)
  float duration = 0.0f;
  float elapsed = 0.0f;
  Mat4 level_matrix;            // (set to identity, not read)
  std::int32_t fleeing = 0;
  std::int32_t floor_check = 1; // floor check enabled (cleared by wall hits)
  std::int32_t floor_corners = 0;  // 0..4
  std::array<std::int32_t, 4> corner_down{};  // (xmin,zmin) (xmax,zmin) (xmin,zmax) (xmax,zmax)
  std::int32_t moved = 1;
  std::int32_t last_cell = -1;  // last floor escape cell
  std::array<AquaEscapeCell, 4> cells{};
  Vec3 target;                  // flee / escape point

  // Counters for tests and logs (not in the original).
  int curve_count = 0;
  int escape_failures = 0;

 private:
  // Helpers named after their functions.
  void place_band(const AquaEnv& env);
  void place_random(const AquaEnv& env);
  bool init_curve(const AquaEnv& env);
  bool pick_curve_points(const AquaEnv& env);
  bool init_straight(const AquaEnv& env);
  bool wall_ray(const AquaEnv& env, const Vec3& origin, const Vec3& dir, int* wall, Vec3* hit) const;
  void pick_flee_target(const AquaEnv& env);
  void level_setup();
  void level_step(bool commit);
  void random_duration(int lo, int hi, const AquaEnv& env);
  void random_angle(const AquaEnv& env);
  std::uint16_t circle_step(bool commit, int speed_index, float dt);
  int floor_one_corner();
  int floor_two_corners();
  int floor_many_corners(const AquaEnv& env);
  void pick_escape_cell(const AquaEnv& env);
  int draw_motion(const AquaEnv& env) const;
  void log(const AquaEnv& env, int line, const std::string& text) const;
};

// The behaviour table: row `type` (0..7), 10 cumulative bounds; motion i is drawn
// when bound[i] <= rand() % 23 < bound[i + 1] (row 0 bound 0 is pointer the code
// never uses as a bound: takes 0 for i == 0).
extern const std::int32_t kAquaMotionTable[8][10];

}  // namespace fc::aqua
