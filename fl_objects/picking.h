// Mouse picking in the main game (phase G3): the screen-to-ray step of FLMouse / Le3D and the
// LeHMap pick functions the MainGame mouse handler and the click target search
// use. All of it is the original's arithmetic, with its quirks:
//
//   screen ray viewport fixed at 1024x768
//                origin = row 3 of inverse(view), direction (not normalised) =
//                ((2x/W - 1) / P11) * row 0 + (-(2y/H - 1) / P22) * row 1 + row 2 of inverse(view)
//   sphere list: the FIRST object in list order whose
//                test passes. compares the squared distance from the centre to
//                the ray LINE (behind the eye too) with the bounding radius itself (not squared).
//   height mesh: per height-mesh object whose sphere passes, the quads' triangles
//                (0,1,2) and (0,2,3) with (no t >= 0 check); the first hit wins.
//   terrain: the ray meets the plane y = 0; the tile under that point
//                height within +-0.001 of 0 -> done; otherwise searches rings of tiles
//                around it for one whose triangles (0,1,2) / (1,3,2) the ray crosses
//                plane, ray-plane with t >= 0, inside test.
#pragma once

#include <functional>
#include <optional>
#include <vector>

#include "engine/assets/flm.h"
#include "fl_objects/camera.h"
#include "fl_objects/le3d_math.h"

namespace fc::objects {

struct Ray {
  Vec3 origin;
  Vec3 dir;  // not normalised
};

// with the view/projection of `camera` and the fixed 1024x768 viewport.
Ray screen_ray(int x, int y, const FLCamera& camera, int width = 1024, int height = 768);

// squared distance from `centre` to the ray's line, or -1 when it is above
// `radius` (the radius value itself, compared with a squared distance).
float ray_sphere_test(const Vec3& centre, float radius, const Ray& ray);

// One pickable object: bounding-sphere centre and radius.
struct PickSphere {
  int object = -1;  // caller's index (FLM object index)
  Vec3 centre;
  float radius = 0;
};
// (chairs): the first sphere in list order that passes, or -1.
int pick_first_sphere(const std::vector<PickSphere>& list, const Ray& ray);

// Moller-Trumbore as the original does it (the hit distance is not checked).
// On a hit, u/v are the barycentric weights of v1/v2.
bool ray_triangle(const Ray& ray, const Vec3& v0, const Vec3& v1, const Vec3& v2, float& t, float& u, float& v);

// height meshes (bridges, decks). `spheres` are the height-mesh objects in the
// LeHMap order with `object` = FLM object index; the object's height_mesh link gives
// the record. Returns the hit point.
std::optional<Vec3> pick_height_mesh(const assets::FlmMap& map, const std::vector<PickSphere>& spheres,
                                     const Ray& ray);

// `tile_listed(i)` is the FLTerrain flag of tile i
// (tiles of the visible list; null = every tile). Returns the tile and the hit point, or -1.
int pick_terrain(const assets::FlmTerrain& terrain, const Ray& ray, const std::function<bool(int)>& tile_listed,
                 Vec3& hit);

}  // namespace fc::objects
