#include "fl_objects/aqua/aqua_fish.h"

#include <bit>
#include <cmath>
#include <limits>

#include "engine/core/log.h"

namespace fc::aqua {
namespace {

constexpr const char* kFishCpp = "D:\\LeDevelop\\ProjectF\\Game\\fishingland\\FL_OBJECTS\\Aquarium\\FLAquaFish.cpp";

// Constants of the original, bit-exact.
const float kRandUnit = std::bit_cast<float>(0x38000100u);  // 3.051851e-05 (1/32767)
const float kStep002 = std::bit_cast<float>(0x3CA3D70Au);   // 0.02
const float kStep0066 = std::bit_cast<float>(0x3BDA3C21u);  // 0.00666
const float kArrive = std::bit_cast<float>(0x3D23D70Au);    // 0.04 (squared distance)
const float kTurnRate = std::bit_cast<float>(0x3F5F7CEEu);  // 0.873 rad/s
const float kLevelStep = std::bit_cast<float>(0x3B03126Fu); // 0.002 rad (0xBB03126F = -0.002)
const float kTwoPi = std::bit_cast<float>(0x40C90E56u);     // 6.283
const float kDeadStep = std::bit_cast<float>(0x3727C5ACu);  // 1e-5
const float kHundredth = std::bit_cast<float>(0x3C23D70Au); // 0.01

float rand_unit(MsvcRand& r) { return static_cast<float>(r.rand()) * kRandUnit; }
// rand() & 0x80000001 with the sign fix-up: rand() % 2 (rand() is never negative).
bool rand_odd(MsvcRand& r) { return (r.rand() % 2) != 0; }
// (rand() % 80 + 10) * 0.01: a fraction in [0.10, 0.89].
float rand_fraction(MsvcRand& r) { return static_cast<float>(r.rand() % 0x50 + 10) * kHundredth; }

}  // namespace

// 8 rows of 10 cumulative bounds (row 0 entry 0 is pointer
// never reads it as a bound).
const std::int32_t kAquaMotionTable[8][10] = {
    {0, 16, 17, 18, 19, 20, 22, 23, 24, 0},  // type 0 "C"
    {0, 8, 9, 11, 12, 20, 22, 23, 24, 0},    // type 1 "F"
    {0, 8, 12, 14, 16, 18, 20, 22, 24, 0},   // type 2 "S"
    {0, 2, 4, 5, 6, 7, 15, 16, 24, 0},       // type 3 "H"
    {0, 8, 10, 11, 13, 14, 15, 23, 24, 0},   // type 4 "V"
    {0, 8, 9, 10, 12, 14, 22, 23, 24, 0},    // type 5 "T"
    {0, 6, 8, 14, 15, 21, 22, 23, 24, 0},    // type 6 "U"
    {0, 3, 6, 9, 12, 15, 18, 21, 24, 0},     // type 7 "R"
};

// (the stricmp chain on FISH.FOB).
AquaFishType aqua_type_from_code(const std::string& code) {
  auto is = [&](const char* s) { return _stricmp(code.c_str(), s) == 0; };
  if (is("C")) return AquaFishType::kC;
  if (is("S")) return AquaFishType::kS;
  if (is("U")) return AquaFishType::kU;
  if (is("R")) return AquaFishType::kR;
  if (is("F")) return AquaFishType::kF;
  if (is("T")) return AquaFishType::kT;
  if (is("V")) return AquaFishType::kV;
  if (is("H")) return AquaFishType::kH;
  return AquaFishType::kC;  // (-(stricmp != 0) & -3) + 3 = 0
}

// (FISH.FOB): "T" -> 0, else ("B" -> 1, anything else -> 2).
int aqua_zone_from_code(const std::string& code) {
  if (_stricmp(code.c_str(), "T") == 0) return 0;
  return _stricmp(code.c_str(), "B") != 0 ? 2 : 1;
}

AquaFish::AquaFish() {
  scale_matrix = Mat4::zero();
  pose = Mat4::zero();
  preview = Mat4::zero();
  level_matrix = Mat4::zero();
}

void AquaFish::log(const AquaEnv& env, int line, const std::string& text) const {
  if (env.log) {
    env.log(line, text);
  } else {
    fc::log::linef("{}({}): ERROR: {}", kFishCpp, line, text);
  }
}

// after the model load ("%s\AquaFishes\%s").
void AquaFish::setup(const Spec& spec, const AquaEnv& env) {
  model.local_box = box_corners(spec.box_min, spec.box_max);
  model.radius = spec.length_cm * 0.005f;  // *(model + 0x77C) * 0.005
  set_scale(spec.length_cm * 0.01f);
  set_behaviour(static_cast<std::int32_t>(spec.type), spec.zone, spec.speeds, env);
  fish_id = spec.fish_id;
  dead = spec.dead ? 1 : 0;
}

void AquaFish::set_scale(float s) {
  scale_factor = s;
  scale_matrix = Mat4::scaling(s, s, s);
}

void AquaFish::set_behaviour(std::int32_t t, std::int32_t z, const std::array<float, 4>& sp, const AquaEnv& env) {
  type = t;
  zone = z;
  speeds = sp;
  place_band(env);
  place_random(env);
  start_motion(type);  // the first motion is the type number
}

void AquaFish::place_band(const AquaEnv& env) {
  const float lo = env.tank->fish_y_min();
  const float hi = env.tank->fish_y_max();
  if (zone == 2) {
    y_max = hi;
    y_min = lo;
    return;
  }
  const double half = (static_cast<double>(hi) - lo) * 0.5;
  const float f2 = static_cast<float>(half);
  const float f3 = static_cast<float>(half * static_cast<double>(std::bit_cast<float>(0x3E99999Au)));
  if (zone == 0) {
    y_max = hi;
    zone_flag = 0;
    y_min = static_cast<float>((static_cast<double>(hi) - f2) - f3);
  } else if (zone == 1) {
    zone_flag = 1;
    y_min = lo;
    y_max = f3 + f2 + lo;
  }
}

void AquaFish::place_random(const AquaEnv& env) {
  MsvcRand& rng = *env.rng;
  const AquaTank& tank = *env.tank;
  const float sx = tank.size_x();
  const float sz = tank.size_z();
  const Aabb bb = transformed_aabb(model.local_box, scale_matrix);
  const float len = bb.max.z - bb.min.z;
  const float h = bb.max.y - bb.min.y;
  height = h;
  const float half_h = h * 0.5f;
  const float ax = sx * 0.5f - len;
  const float az = sz * 0.5f - len;
  Vec3 p;
  float floor_y = 0.0f;
  // The original loops until a spot fits; the guard only stops a tank no fish can fit in
  // (never reached with the shipped AQU files; A-L1-09).
  for (int guard = 0;; ++guard) {
    p.x = rand_unit(rng) * ax;
    p.x = (rand_odd(rng) ? 1.0f : -1.0f) * p.x;
    p.z = rand_unit(rng) * az;
    p.z = (rand_odd(rng) ? 1.0f : -1.0f) * p.z;
    floor_y = tank.floor_height_at(p);
    if (!(floor_y < 0.0f) && !(h + h > y_max - floor_y)) break;
    if (guard >= 100000) {
      log(env, 0, "no place for the fish in the tank (rewrite guard)");
      break;
    }
  }
  p.y = static_cast<float>(rng.rand()) * kRandUnit * ((y_max - floor_y) - height) + floor_y + half_h;
  pose = Mat4::identity();
  pose.post_rotate_y(static_cast<float>(rng.rand()) * kRandUnit * kTwoPi);
  pose.set_translation(p);
  model.transform = pose;  // on model
  preview = pose;          // rep movs into
  play_anim(1);
}

void AquaFish::play_anim(int clip) {
  model.anim_clip = clip;
  ++model.anim_requests;
}

void AquaFish::start_motion(int m) {
  curve_elapsed = 0.0f;
  elapsed = 0.0f;
  motion = m;
  motion_ready = 0;
}

int AquaFish::run_motion(int m, float dt, bool commit, const AquaEnv& env) {
  switch (m) {  // the table
    case 0: return motion_curve(dt, commit, env);
    case 1: return motion_straight(dt, commit, env);
    case 2: return motion_rest(dt, commit, env);
    case 3: return motion_sink(dt, commit, env);
    case 4: return motion_bob(dt, commit, env);
    case 5: return motion_circle(dt, commit, env);
    case 6: return motion_u_turn(dt, commit, env);
    case 7: return motion_turn(dt, commit, env);
    case 8: return motion_flee(dt, commit, env);
    case 9: return motion_down(dt, commit, env);
    case 10: return motion_up(dt, commit, env);
    case 11: return motion_to_cell(dt, commit, env);
    default: return 0;  // the original would call through a pointer past the table
  }
}

// "wall intersection": the ray against every wall edge in XZ, then
// against the vertical wall plane; a hit above y max / below y min is moved onto
// the plane y = y max / y = y min.
bool AquaFish::wall_ray(const AquaEnv& env, const Vec3& origin, const Vec3& dir, int* wall, Vec3* hit) const {
  const auto& c = env.tank->corners();
  const int n = static_cast<int>(c.size());
  for (int i = 0; i < n; ++i) {
    const Vec3& a = c[static_cast<std::size_t>(i)];
    const Vec3& b = c[static_cast<std::size_t>((i + 1) % n)];
    Vec3 tmp;
    if (!ray_segment_xz(origin, dir, a, b, &tmp, nullptr)) continue;
    const Plane wall_plane = plane_from_points(a, Vec3{a.x, 1.0f, a.z}, b);
    if (ray_plane(origin, dir, wall_plane, hit, nullptr) <= 0) continue;
    *wall = i;
    if (!(hit->y <= y_max)) {
      const Plane top{0.0f, 1.0f, 0.0f, -y_max};
      if (ray_plane(origin, dir, top, hit, nullptr) > 0) return true;
      continue;
    }
    if (hit->y < y_min) {
      const Plane bottom{0.0f, -1.0f, 0.0f, y_min};
      if (ray_plane(origin, dir, bottom, hit, nullptr) > 0) return true;
      continue;
    }
    return true;
  }
  return false;
}

bool AquaFish::init_curve(const AquaEnv& env) {
  curve_length = 0.0f;
  curve[0] = model.transform.translation();
  if (!pick_curve_points(env)) return false;
  Vec3 samples[5];
  samples[0] = curve[0];
  samples[4] = curve[3];
  float t = 0.25f;  // 0x3E800000, + 0.25
  for (int k = 1; k <= 3; ++k) {
    samples[k] = bezier_point(curve.data(), t, 3);
    t += 0.25f;
  }
  for (int k = 0; k < 4; ++k) curve_length = distance(samples[k], samples[k + 1]) + curve_length;
  ++curve_count;
  return true;
}

bool AquaFish::pick_curve_points(const AquaEnv& env) {
  MsvcRand& rng = *env.rng;
  const auto& c = env.tank->corners();
  const int n = static_cast<int>(c.size());
  int i = 0;
  if (!wall_ray(env, curve[0], model.transform.forward(), &i, &curve[1])) {
    log(env, 0x29F, "Wall Intersection FAILED!");
    return false;
  }
  auto corner = [&](int k) { return c[static_cast<std::size_t>(((k % n) + n) % n)]; };
  if (rand_odd(rng)) {
    const Vec3 a = corner(i + 1), b = corner(i + 2);
    curve[2] = add(a, scale(sub(b, a), rand_fraction(rng)));
    curve[3] = add(b, scale(sub(corner(i + 3), b), rand_fraction(rng)));
  } else {
    const Vec3 a = corner(i + n - 1), b = corner(i + n - 2);
    curve[2] = add(a, scale(sub(corner(i), a), rand_fraction(rng)));
    curve[3] = add(b, scale(sub(a, b), rand_fraction(rng)));
  }
  curve[3] = add(curve[2], scale(sub(curve[3], curve[2]), rand_fraction(rng)));
  // P2.y from P1.y, P3.y from P2.y: +-0.5 in steps of 0.01, clamped to the fish band.
  for (int k = 2; k <= 3; ++k) {
    float v = static_cast<float>(rng.rand() % 100 - 50) * kHundredth + curve[static_cast<std::size_t>(k - 1)].y;
    if (!(v <= y_max)) {
      v = y_max;
    } else if (v < y_min) {
      v = y_min;
    }
    curve[static_cast<std::size_t>(k)].y = v;
  }
  return true;
}

// motion 0
int AquaFish::motion_curve(float dt, bool commit, const AquaEnv& env) {
  if (motion_ready == 0) {
    if (!init_curve(env)) {
      log(env, 0x229, "Initialize Curve FAILED!");
      return 0;
    }
    motion_ready = 1;
  }
  const float t = ((dt + curve_elapsed) * speeds[0]) / curve_length;
  const Vec3 pos = bezier_point(curve.data(), t, 3);
  const Vec3 fwd = bezier_tangent(curve.data(), t);
  const Vec3 world_up{0.0f, 1.0f, 0.0f};
  const Vec3 rgt = normalize(cross(world_up, fwd));
  const Vec3 up = normalize(cross(fwd, rgt));
  Mat4& m = commit ? pose : preview;
  m = Mat4::identity();
  m.set_right(rgt);
  m.set_up(up);
  m.set_forward(fwd);
  m.set_translation(pos);
  if (commit) {
    curve_elapsed = dt + curve_elapsed;
    if (!(t < 1.0f)) return 0;
  }
  moved = 1;
  return 1;
}

bool AquaFish::init_straight(const AquaEnv& env) {
  MsvcRand& rng = *env.rng;
  pose = model.transform;
  const Vec3 fwd = pose.forward();
  const Vec3 pos = pose.translation();
  int wall = 0;
  Vec3 hit;
  if (!wall_ray(env, pos, fwd, &wall, &hit)) return false;
  const float r = model.radius;
  if (!(r + r < distance(pos, hit))) return false;
  line_dir = normalize(sub(hit, pos));
  pose.set_forward(line_dir);
  line_target = add(pos, scale(sub(hit, pos), rand_fraction(rng)));
  return true;
}

// motion 1
int AquaFish::motion_straight(float dt, bool commit, const AquaEnv& env) {
  if (motion_ready == 0) {
    if (!init_straight(env)) return 0;
    motion_ready = 1;
  }
  const Vec3 np = add(pose.translation(), scale(line_dir, dt * speeds[1]));
  if (commit) {
    pose.set_translation(np);
    if (length_sq(sub(line_target, np)) < kArrive) return 0;
  } else {
    preview.set_translation(np);
  }
  moved = 1;
  return 1;
}

void AquaFish::random_duration(int lo, int hi, const AquaEnv& env) {
  duration = static_cast<float>(env.rng->rand()) * kRandUnit * static_cast<float>(hi - lo) + static_cast<float>(lo);
}

void AquaFish::random_angle(const AquaEnv& env) {
  angle_total = static_cast<std::uint16_t>(env.rng->rand() % 0x4000 + 0x1555);
}

void AquaFish::level_setup() {
  level_matrix = Mat4::identity();
  pitch_done = 0;
  roll_done = 0;
  pose = model.transform;
  const float ry = pose.right().y;
  const float fy = pose.forward().y;
  if (ry > 0.0f) {
    roll_dir = 1;
  } else if (ry < 0.0f) {
    roll_dir = 0;
  } else {
    roll_done = 1;
  }
  if (fy > 0.0f) {
    pitch_dir = 1;
  } else if (fy < 0.0f) {
    pitch_dir = 0;
  } else {
    pitch_done = 1;
  }
}

// rolls (about the forward axis) and pitches about the right axis,
// the fish back to level by 0.002 rad per committed frame.
void AquaFish::level_step(bool commit) {
  Mat4 m = model.transform;
  pose = m;
  if (roll_done == 0 && commit) {
    m.set_translation(Vec3{});
    if (roll_dir != 0) {
      m.rotate_about_own_axis(2, -kLevelStep);
      if (!(m.right().y > 0.0f)) roll_done = 1;
    } else {
      m.rotate_about_own_axis(2, kLevelStep);
      if (!(m.right().y < 0.0f)) roll_done = 1;
    }
    pose = m;
    pose.set_translation(model.transform.translation());
  }
  if (pitch_done == 0 && commit) {
    m.set_translation(Vec3{});
    if (pitch_dir != 0) {
      m.rotate_about_own_axis(0, kLevelStep);
      if (!(m.forward().y > 0.0f)) pitch_done = 1;
    } else {
      m.rotate_about_own_axis(0, -kLevelStep);
      if (!(m.forward().y < 0.0f)) pitch_done = 1;
    }
    pose = m;
    pose.set_translation(model.transform.translation());
  }
}

// motion 2
int AquaFish::motion_rest(float dt, bool commit, const AquaEnv& env) {
  if (motion_ready == 0) {
    level_setup();
    random_duration(4, 10, env);
    motion_ready = 1;
  }
  level_step(commit);
  if (roll_done != 0 && pitch_done != 0 && commit) {
    elapsed = dt + elapsed;
    if (!(elapsed < duration)) return 0;
  }
  return 1;
}

// motion 3. The "landed" branch is unreachable: is only set inside it
// (A-L1-08), so a leveled fish keeps sinking until a wall or floor check interrupts it.
int AquaFish::motion_sink(float dt, bool commit, const AquaEnv& env) {
  if (motion_ready == 0) {
    level_setup();
    random_duration(20, 60, env);
    landed = 0;
    motion_ready = 1;
  }
  level_step(commit);
  if (roll_done != 0 && pitch_done != 0) {
    Vec3 pos{};  // [+10..18] zeroed
    pose = model.transform;
    if (landed == 0) {
      pos = pose.translation();
      pos.y = pos.y - dt * kStep002;
      (commit ? pose : preview).set_translation(pos);
    } else {
      if (commit) {
        elapsed = dt + elapsed;
        if (!(elapsed < duration)) return 0;
        if (!(height * 0.5f + y_min < pos.y)) {
          pose.set_translation(Vec3{pos.x, y_min, pos.z});
          landed = 1;
        }
        return 1;
      }
      if (!(height * 0.5f + y_min < pos.y)) preview.set_translation(Vec3{pos.x, y_min, pos.z});
      return 1;
    }
  }
  moved = 1;
  return 1;
}

// motion 4
int AquaFish::motion_bob(float dt, bool commit, const AquaEnv& env) {
  if (motion_ready == 0) {
    level_setup();
    bob_up = rand_odd(*env.rng) ? 1 : 0;
    random_duration(4, 10, env);
    motion_ready = 1;
  }
  level_step(commit);
  if (roll_done != 0 && pitch_done != 0) {
    pose = model.transform;
    Vec3 pos = pose.translation();
    const float step = dt * kStep002;
    pos.y = bob_up != 0 ? pos.y + step : pos.y - step;
    if (!(aabb.max.y <= y_max)) {
      pos.y = pos.y - step;
      bob_up = 0;
    } else {
      const float floor_y = env.tank->floor_height_at(pos);
      if (!(floor_y <= aabb.min.y) && bob_up == 0) {
        pos.y = pos.y + step;
        bob_up = 1;
      }
    }
    if (commit) {
      pose.set_translation(pos);
      elapsed = dt + elapsed;
      if (!(elapsed < duration)) return 0;
    } else {
      preview.set_translation(pos);
    }
  }
  moved = 1;
  return 1;
}

// one step around a circle of radius whose centre lies to the side of
// the fish (right of it when turn_dir is set, left otherwise). Returns the 16-bit angle step.
std::uint16_t AquaFish::circle_step(bool commit, int speed_index, float dt) {
  pose = model.transform;
  const Vec3 p = pose.translation();
  constexpr double kInvPi = 0.3183098861837907;
  const float a_rad = dt * speeds[static_cast<std::size_t>(speed_index)] / circle_radius;
  const int angle = static_cast<int>(static_cast<double>(a_rad * 32768.0f) * kInvPi);  // _ftol
  Vec3 radial, axis;
  if (turn_dir != 0) {
    radial = normalize(pose.right());
    axis = neg(normalize(pose.up()));
  } else {
    radial = neg(normalize(pose.right()));
    axis = normalize(pose.up());
  }
  const Vec3 centre = add(p, scale(radial, circle_radius));
  const Vec3 rel = sub(p, centre);
  const Mat4 rot = Mat4::from_quat(quat_axis_angle_u16(axis, static_cast<std::uint16_t>(angle & 0xFFFF)));
  Vec3 delta = transform_coord(rel, rot);
  delta = sub(delta, rel);
  const Vec3 np = add(p, delta);
  const Vec3 r2 = normalize(turn_dir != 0 ? sub(centre, np) : sub(np, centre));
  const Vec3 up = normalize(pose.up());
  const Vec3 fwd = normalize(cross(r2, up));
  Mat4& m = commit ? pose : preview;
  m = Mat4::identity();
  m.set_right(r2);
  m.set_up(up);
  m.set_forward(fwd);
  m.set_translation(np);
  return static_cast<std::uint16_t>(angle & 0xFFFF);
}

// motion 5
int AquaFish::motion_circle(float dt, bool commit, const AquaEnv& env) {
  if (motion_ready == 0) {
    random_angle(env);
    motion_ready = 1;
    circle_radius = model.radius + model.radius;
  }
  const std::uint16_t a = circle_step(commit, 0, dt);
  if (commit) {
    angle_done = static_cast<std::uint16_t>(angle_done + a);
    if (!(angle_done < angle_total)) {
      angle_total = 0;
      angle_done = 1;
      return 0;
    }
  }
  moved = 1;
  return 1;
}

// motion 6
int AquaFish::motion_u_turn(float dt, bool commit, const AquaEnv&) {
  if (motion_ready == 0) {
    angle_total = 0x8000;
    circle_radius = std::bit_cast<float>(0x3DCCCCCDu);  // 0.1
    motion_ready = 1;
  }
  const std::uint16_t a = circle_step(commit, 2, dt);
  if (commit) {
    angle_done = static_cast<std::uint16_t>(angle_done + a);
    if (!(angle_done < angle_total)) {
      angle_total = 0;
      angle_done = 1;
      start_motion(1);
      moved = 1;
      return 1;
    }
  }
  moved = 0;
  return 1;
}

// motion 7
int AquaFish::motion_turn(float dt, bool commit, const AquaEnv& env) {
  if (motion_ready == 0) {
    random_angle(env);
    motion_ready = 1;
    turn_dir = rand_odd(*env.rng) ? 1 : 0;
  }
  Mat4 m = model.transform;
  m.rotate_about_own_axis(1, dt * (turn_dir != 0 ? kTurnRate : -kTurnRate));
  if (!commit) {
    preview = m;
  } else {
    angle_done = static_cast<std::uint16_t>(angle_done + 0xB6);
    pose = m;
    if (!(angle_done < angle_total)) {
      if (floor_check == 0) floor_check = 1;
      angle_done = 1;
      moved = 1;
      angle_total = 0;
      return 0;
    }
  }
  moved = 0;
  return 1;
}

// motion 8
int AquaFish::motion_flee(float dt, bool commit, const AquaEnv&) {
  pose = model.transform;
  Vec3 pos = pose.translation();
  const float k = commit ? kStep002 : kStep0066;
  pos = add(pos, scale(normalize(sub(target, pos)), dt * k));
  pose.set_translation(pos);
  preview = pose;
  if (length_sq(sub(target, pos)) < kArrive) return 0;
  return 1;
}

// motion 9
int AquaFish::motion_down(float dt, bool commit, const AquaEnv&) {
  pose = model.transform;
  Vec3 pos = pose.translation();
  const float k = commit ? kStep002 : kStep0066;
  pos.y = pos.y - dt * k;
  pose.set_translation(pos);
  preview = pose;
  return 0;
}

// motion 10
int AquaFish::motion_up(float dt, bool commit, const AquaEnv&) {
  pose = model.transform;
  Vec3 pos = pose.translation();
  const float k = commit ? kStep002 : kStep0066;
  pos.y = dt * k + pos.y;
  pose.set_translation(pos);
  preview = pose;
  return 0;
}

// motion 11
int AquaFish::motion_to_cell(float dt, bool commit, const AquaEnv&) {
  pose = model.transform;
  Vec3 pos = pose.translation();
  const float k = commit ? kStep002 : kStep0066;
  pos = add(pos, scale(normalize(sub(target, pos)), dt * k));
  pose.set_translation(pos);
  preview = pose;
  if (length_sq(sub(target, pos)) < kArrive) {
    moved = 1;
    return 0;
  }
  moved = 0;
  return 1;
}

// the midpoint of the wall edge farthest from the fish, at mid band height.
void AquaFish::pick_flee_target(const AquaEnv& env) {
  const auto& c = env.tank->corners();
  const int n = static_cast<int>(c.size());
  const Vec3 pos = model.transform.translation();
  float best = std::bit_cast<float>(0x00800000u);  // FLT_MIN
  int best_i = 0;  // [+1Ch] is uninitialised in the original; any n >= 1 sets it
  for (int i = 0; i < n; ++i) {
    const Vec3 mid = scale(add(c[static_cast<std::size_t>((i + 1) % n)], c[static_cast<std::size_t>(i)]), 0.5f);
    const float d = length_sq(sub(mid, pos));
    if (!(d <= best)) {
      best = d;
      best_i = i;
    }
  }
  const Vec3& a = c[static_cast<std::size_t>(best_i)];
  const Vec3& b = c[static_cast<std::size_t>((best_i + 1) % n)];
  target = add(a, scale(sub(b, a), 0.5f));
  target.y = (y_max + y_min) * 0.5f;
}

// (wall check result 1)
int AquaFish::on_wall(const AquaEnv& env) {
  if (floor_corners == 0) moved = 1;
  if (fleeing == 0 && floor_check != 0) {
    pick_flee_target(env);
    start_motion(8);
  }
  fleeing = 1;
  floor_check = 0;
  motion = 8;
  return 1;
}

// (result 2: the box top is above y max)
int AquaFish::on_too_high() {
  if (floor_corners == 0) moved = 1;
  start_motion(9);
  return 1;
}

// (result 3: the box bottom is below y min)
int AquaFish::on_too_low() {
  if (floor_corners == 0) moved = 1;
  start_motion(10);
  return 1;
}

// (in the reaction table; no caller found, A-L1-07)
int AquaFish::on_feed_counter() {
  if (floor_corners == 0) moved = 1;
  if (fleeing == 0 && floor_check != 0) {
    if (angle_done < angle_total) start_motion(5);
    return 1;
  }
  return 0;
}

int AquaFish::draw_motion(const AquaEnv& env) const {
  const int r = env.rng->rand() % 0x17;
  const auto& row = kAquaMotionTable[type & 7];
  for (int i = 0; i < 0xE; ++i) {
    const int lo = i == 0 ? 0 : (i < 10 ? row[i] : 0);
    const int hi = i + 1 < 10 ? row[i + 1] : 0;
    if (lo <= r && r < hi) return i;
  }
  return 0;
}

int AquaFish::choose_next_motion(const AquaEnv& env) {
  const int m = draw_motion(env);
  if (floor_corners == 0) moved = 1;
  if (type != 3 && m == 3) {
    start_motion(0);
    return 1;
  }
  start_motion(m);
  return 1;
}

int AquaFish::after_clear_check(const AquaEnv& env) {
  if (fleeing != 0) {
    fleeing = 0;
    floor_check = 0;
    start_motion(7);
    return 6;
  }
  if (floor_check != 0 && moved != 0) return check_floor_corners(env) ? 3 : 6;
  return 6;
}

bool AquaFish::check_floor_corners(const AquaEnv& env) {
  const AquaTank& tank = *env.tank;
  const int w = tank.grid_w(), h = tank.grid_h();
  const int hw = w / 2, hh = h / 2;
  auto fl = [](float v) { return static_cast<int>(std::floor(static_cast<double>(v))); };
  const int xmin = fl(aabb.min.x) + hw, xmax = fl(aabb.max.x) + hw;
  const int zmin = fl(aabb.min.z) + hh, zmax = fl(aabb.max.z) + hh;
  const int xs[4] = {xmin, xmax, xmin, xmax};
  const int zs[4] = {zmin, zmin, zmax, zmax};
  floor_corners = 0;
  for (int k = 0; k < 4; ++k) {
    const int idx = zs[k] * w + xs[k];
    corner_down[static_cast<std::size_t>(k)] = 0;
    if (idx < 0 || idx >= w * h) {
      floor_corners = 4;
      return true;
    }
    if (aabb.min.y <= tank.cell_height(idx)) {
      ++floor_corners;
      corner_down[static_cast<std::size_t>(k)] = 1;
    }
  }
  return floor_corners != 0;
}

// (by the number of corners down)
int AquaFish::on_floor(const AquaEnv& env) {
  switch (floor_corners) {
    case 0:
      // "Tile과 충돌하였으나, 충돌점이 없음"
      log(env, 0x1B1, "collided with the floor tile, but no collision point");
      break;
    case 1:
      if (floor_one_corner() == 0) {
        // "Tile과 1점이 충돌하였으나, New Pattern을 설정하는데는 실패"
        log(env, 0x1B6, "one corner hit the floor tile, but setting a new pattern failed");
        return 0;
      }
      break;
    case 2:
      if (floor_two_corners() == 0) {
        log(env, 0x1BD, "two corners hit the floor tile, but setting a new pattern failed");
        return 0;
      }
      break;
    case 3:
    case 4:
      if (floor_many_corners(env) == 0) {
        log(env, 0x1C5, "3-4 corners hit the floor tile, but setting a new pattern failed");
        return 0;
      }
      break;
    default:
      break;
  }
  return 1;
}

// one corner down. Heading into it -> half circle (6); otherwise circle (5)
// around the side the corner lies on.
int AquaFish::floor_one_corner() {
  const Vec3 fwd = model.transform.forward();
  const Vec3 pos = model.transform.translation();
  const Aabb& b = model.world_box;
  Vec3 c;
  if (corner_down[0] != 0) {
    if (fwd.x <= 0.0f && fwd.z <= 0.0f) {
      start_motion(6);
      return 1;
    }
    c = Vec3{b.min.x, 0.0f, b.min.z};
  } else if (corner_down[1] != 0) {
    if (!(fwd.x < 0.0f) && !(fwd.z > 0.0f)) {
      start_motion(6);
      return 1;
    }
    c = Vec3{b.max.x, 0.0f, b.min.z};
  } else if (corner_down[2] != 0) {
    if (!(fwd.x > 0.0f) && !(fwd.z < 0.0f)) {
      start_motion(6);
      return 1;
    }
    c = Vec3{b.min.x, 0.0f, b.max.z};
  } else if (corner_down[3] != 0) {
    if (!(fwd.x < 0.0f) && !(fwd.z < 0.0f)) {
      start_motion(6);
      return 1;
    }
    c = Vec3{b.max.x, 0.0f, b.max.z};
  } else {
    return 0;
  }
  turn_dir = side_of_ray_xz(pos, fwd, c) <= 0 ? 1 : 0;
  start_motion(5);
  return 1;
}

// two corners down (one side of the box).
int AquaFish::floor_two_corners() {
  const Vec3 fwd = model.transform.forward();
  const bool f0 = corner_down[0] != 0, f1 = corner_down[1] != 0;
  const bool f2 = corner_down[2] != 0, f3 = corner_down[3] != 0;
  auto circle = [&](bool dir) {
    turn_dir = dir ? 1 : 0;
    start_motion(5);
    return 1;
  };
  if (f0 && f2) {  // the x-min side
    if (fwd.x < 0.0f) {
      start_motion(6);
      return 1;
    }
    return circle(fwd.z > 0.0f);
  }
  if (f0 && f1) {  // the z-min side
    if (fwd.z < 0.0f) {
      start_motion(6);
      return 1;
    }
    return circle(fwd.x < 0.0f);
  }
  if (!f0 && f1 && f3) {  // the x-max side
    if (fwd.x > 0.0f) {
      start_motion(6);
      return 1;
    }
    return circle(fwd.z < 0.0f);
  }
  if (f2 && f3) {  // the z-max side
    if (fwd.z > 0.0f) {
      start_motion(6);
      return 1;
    }
    return circle(fwd.x > 0.0f);
  }
  return 0;
}

// three or four corners down (or a corner off the grid): look at the 4
// neighbour cells of the cell under the fish.
int AquaFish::floor_many_corners(const AquaEnv& env) {
  cells = {};
  const AquaTank& tank = *env.tank;
  const int w = tank.grid_w(), h = tank.grid_h();
  const Vec3 pos = pose.translation();
  const int cur = tank.grid_index(pos.x, pos.z);
  // The original reads the cell without a bounds check; outside the grid we use -1 (A-L1-10).
  const float h0 = tank.cell_height(cur);
  for (int k = 0; k < 4; ++k) {
    AquaEscapeCell& cell = cells[static_cast<std::size_t>(k)];
    int nb = 0;
    switch (k) {
      case 0:
        nb = cur - w;
        cell.valid = nb < 0 ? 0 : 1;
        break;
      case 1:
        nb = cur - 1;
        cell.valid = (w != 0 && cur % w == 0) ? 0 : 1;
        break;
      case 2:
        nb = cur + w;
        cell.valid = nb >= h * w ? 0 : 1;
        break;
      default:
        nb = cur + 1;
        cell.valid = (w != 0 && cur % w == w - 1) ? 0 : 1;
        break;
    }
    if (cell.valid == 0) continue;
    const float hn = tank.cell_height(nb);
    if (hn < h0) {
      cell.compare = 0;
    } else if (!(hn <= h0)) {
      cell.compare = 2;
    } else {
      cell.compare = 1;
    }
    cell.index = nb;
    cell.centre.x = static_cast<float>(static_cast<double>(w != 0 ? nb % w : 0) + 0.5 - (w / 2));
    cell.centre.y = pos.y;
    cell.centre.z = static_cast<float>(static_cast<double>(w != 0 ? nb / w : 0) + 0.5 - (h / 2));
    cell.dist_sq = length_sq(sub(cell.centre, pos));
  }
  pick_escape_cell(env);
  return 1;
}

void AquaFish::pick_escape_cell(const AquaEnv& env) {
  int lower[4], equal[4], higher[4];
  int n_lower = 0, n_equal = 0, n_higher = 0;
  for (int k = 0; k < 4; ++k) {
    const AquaEscapeCell& c = cells[static_cast<std::size_t>(k)];
    if (c.valid == 0) continue;
    if (c.compare == 0) {
      lower[n_lower++] = k;
    } else if (c.compare == 1) {
      equal[n_equal++] = k;
    } else if (c.compare == 2) {
      higher[n_higher++] = k;
    }
  }
  const float kFltMax = std::numeric_limits<float>::max();
  if (n_lower > 0) {
    float best = kFltMax;
    int best_k = 0;
    for (int i = 0; i < n_lower; ++i) {
      const int k = lower[i];
      if (!(best <= cells[static_cast<std::size_t>(k)].dist_sq)) {
        best = cells[static_cast<std::size_t>(k)].dist_sq;
        best_k = k;
      }
    }
    if (cells[static_cast<std::size_t>(best_k)].index != last_cell) {
      last_cell = cells[static_cast<std::size_t>(best_k)].index;
      target = cells[static_cast<std::size_t>(best_k)].centre;
      start_motion(11);
      return;
    }
  }
  const int* list = equal;
  int count = n_equal;
  for (int round = 0;; ++round) {
    if (count > 0) {
      const float floor_y = env.tank->floor_height_at(pose.translation());
      if (y_max - floor_y > aabb.max.y - aabb.min.y) {
        level_setup();
        bob_up = 1;
        random_duration(4, 10, env);
        start_motion(4);
        motion_ready = 1;
        return;
      }
      float best = kFltMax;
      int best_k = 0;
      int last_k = 0;  // after the loop: the LAST cell of the list (A-L1-11)
      for (int i = 0; i < count; ++i) {
        const int k = list[i];
        last_k = k;
        if (!(best <= cells[static_cast<std::size_t>(k)].dist_sq)) {
          best = cells[static_cast<std::size_t>(k)].dist_sq;
          best_k = k;
        }
      }
      if (cells[static_cast<std::size_t>(best_k)].index != last_cell) {
        last_cell = cells[static_cast<std::size_t>(best_k)].index;
        target = cells[static_cast<std::size_t>(last_k)].centre;
        start_motion(11);
        return;
      }
    }
    if (round + 1 > 1) {
      place_random(env);
      start_motion(0);
      ++escape_failures;
      log(env, 0x5D5, "Couldn't Find Escape Way");
      return;
    }
    list = higher;
    count = n_higher;
  }
}

void AquaFish::float_dead(const AquaEnv& env) {
  const std::uint32_t now = env.time_ms ? env.time_ms() : 0;
  if (dead_timer == 0) {
    dead_timer = now;
    pose.post_rotate_x_degrees(0xB4);  // belly up
    Vec3 p = pose.translation();
    p.y = env.tank->fish_y_max();
    pose.set_translation(p);
    dead_rising = 0;
    dead_velocity = 0.0f;
    return;
  }
  if (now - dead_timer < 0x32) return;
  Vec3 p = pose.translation();
  if (dead_rising == 0) {
    dead_velocity = dead_velocity - kDeadStep;
    p.y = dead_velocity + p.y;
    if (!(env.tank->fish_y_max() - kHundredth <= p.y)) {
      dead_velocity = 0.0f;
      dead_rising = 1;
    }
  } else {
    dead_velocity = dead_velocity + kDeadStep;
    p.y = dead_velocity + p.y;
    if (env.tank->fish_y_max() < p.y) {
      dead_velocity = 0.0f;
      dead_rising = 0;
    }
  }
  pose.set_translation(p);
  dead_timer = env.time_ms ? env.time_ms() : 0;
}

}  // namespace fc::aqua
