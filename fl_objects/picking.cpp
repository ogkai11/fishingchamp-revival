#include "fl_objects/picking.h"

#include <cmath>

namespace fc::objects {
namespace {

Vec3 v3(const assets::Vec3f& v) { return {v.x, v.y, v.z}; }

Vec3 vertex(const assets::FlmTerrain& t, int tile, int k) {
  const assets::FlmVertex& v = t.vertices[static_cast<std::size_t>(tile) * 4 + static_cast<std::size_t>(k)];
  return {v.pos[0], v.pos[1], v.pos[2]};
}

// the point is inside the (convex) polygon when, for every edge, the cross product
// of the edge with (p - edge start) does not point against the polygon normal.
bool inside_polygon(const Vec3& p, const Vec3* poly, int n) {
  const Vec3 normal = cross(poly[1] - poly[0], poly[n - 1] - poly[0]);
  for (int i = 0; i < n; ++i) {
    const Vec3 e = poly[(i + 1) % n] - poly[i];
    const Vec3 w = p - poly[i];
    if (dot(normal, cross(e, w)) < 0.0f) return false;
  }
  return true;
}

// the ray against the two triangles of `tile` (k = 0: v0 v1 v2; k = 1: v1 v3 v2).
bool ray_tile(const assets::FlmTerrain& t, int tile, const Ray& ray, Vec3& hit) {
  if (tile < 0 || static_cast<std::size_t>(tile) * 4 + 3 >= t.vertices.size()) return false;
  for (int k = 0; k < 2; ++k) {
    Vec3 tri[3];
    if (k == 0) {
      tri[0] = vertex(t, tile, 0), tri[1] = vertex(t, tile, 1), tri[2] = vertex(t, tile, 2);
    } else {
      tri[0] = vertex(t, tile, 1), tri[1] = vertex(t, tile, 3), tri[2] = vertex(t, tile, 2);
    }
    // plane through the 3 points.
    const auto pl = assets::plane_from_points({tri[0].x, tri[0].y, tri[0].z}, {tri[1].x, tri[1].y, tri[1].z},
                                              {tri[2].x, tri[2].y, tri[2].z});
    // ray-plane; 0 when the ray is parallel, the point only for t >= 0.
    const float denom = ray.dir.x * pl[0] + ray.dir.y * pl[1] + ray.dir.z * pl[2];
    if (denom == 0.0f) continue;
    const float tt = (-pl[3] - (ray.origin.x * pl[0] + ray.origin.y * pl[1] + ray.origin.z * pl[2])) / denom;
    if (tt < 0.0f) continue;  // returns 0 for t < 0
    const Vec3 p = ray.origin + ray.dir * tt;
    if (inside_polygon(p, tri, 3)) {
      hit = p;
      return true;
    }
  }
  return false;
}

}  // namespace

Ray screen_ray(int x, int y, const FLCamera& camera, int width, int height) {
  const render::Matrix proj = camera.projection();
  render::Matrix inv;
  if (!render::invert(camera.view(), inv)) return {};
  const float fx = ((static_cast<float>(x) + static_cast<float>(x)) / static_cast<float>(width) - 1.0f) / proj.m[0][0];
  const float fy = -(((static_cast<float>(y) + static_cast<float>(y)) / static_cast<float>(height) - 1.0f) / proj.m[1][1]);
  Ray r;
  r.origin = {inv.m[3][0], inv.m[3][1], inv.m[3][2]};
  r.dir = {inv.m[0][0] * fx + inv.m[1][0] * fy + inv.m[2][0], inv.m[0][1] * fx + inv.m[1][1] * fy + inv.m[2][1],
           inv.m[0][2] * fx + inv.m[1][2] * fy + inv.m[2][2]};
  return r;
}

float ray_sphere_test(const Vec3& centre, float radius, const Ray& ray) {
  const Vec3 v = centre - ray.origin;
  const float t = dot(ray.dir, v) / dot(ray.dir, ray.dir);
  const Vec3 closest = ray.origin + ray.dir * t;
  const float d2 = length_sq(centre - closest);
  return radius < d2 ? -1.0f : d2;
}

int pick_first_sphere(const std::vector<PickSphere>& list, const Ray& ray) {
  for (const PickSphere& s : list) {
    if (ray_sphere_test(s.centre, s.radius, ray) >= 0.0f) return s.object;
  }
  return -1;
}

bool ray_triangle(const Ray& ray, const Vec3& v0, const Vec3& v1, const Vec3& v2, float& t, float& u, float& v) {
  const Vec3 e1 = v1 - v0, e2 = v2 - v0;
  const Vec3 p = cross(ray.dir, e2);
  float det = dot(e1, p);
  Vec3 tv;
  if (det > 0.0f) {
    tv = ray.origin - v0;
  } else {
    tv = v0 - ray.origin;
    det = -det;
  }
  if (det < 1e-6f) return false;
  u = dot(tv, p);
  if (u < -1e-6f || u > det) return false;
  const Vec3 q = cross(tv, e1);
  v = dot(ray.dir, q);
  if (v < -1e-6f || u + v > det) return false;
  const float inv = 1.0f / det;
  t = dot(e2, q) * inv;
  u *= inv;
  v *= inv;
  return true;
}

std::optional<Vec3> pick_height_mesh(const assets::FlmMap& map, const std::vector<PickSphere>& spheres,
                                     const Ray& ray) {
  static constexpr int kTris[2][3] = {{0, 1, 2}, {0, 2, 3}};
  for (const PickSphere& s : spheres) {
    if (ray_sphere_test(s.centre, s.radius, ray) < 0.0f) continue;
    if (s.object < 0 || s.object >= static_cast<int>(map.objects.size())) continue;
    const int hm = map.objects[static_cast<std::size_t>(s.object)].height_mesh;
    if (hm < 0 || hm >= static_cast<int>(map.height_meshes.size())) continue;
    const assets::FlmHeightMesh& mesh = map.height_meshes[static_cast<std::size_t>(hm)];
    const int quads = static_cast<int>(std::min<std::uint32_t>(mesh.quad_count, 10u));
    for (int q = 0; q < quads; ++q) {
      const auto& quad = mesh.quads[static_cast<std::size_t>(q)];
      for (const auto& tri : kTris) {
        const Vec3 a = v3(quad[static_cast<std::size_t>(tri[0])]), b = v3(quad[static_cast<std::size_t>(tri[1])]),
                   c = v3(quad[static_cast<std::size_t>(tri[2])]);
        float t = 0, u = 0, v = 0;
        if (ray_triangle(ray, a, b, c, t, u, v)) return a + (c - a) * v + (b - a) * u;
      }
    }
  }
  return std::nullopt;
}

// (+ ring search)
int pick_terrain(const assets::FlmTerrain& t, const Ray& ray, const std::function<bool(int)>& tile_listed, Vec3& hit) {
  if (ray.dir.y == 0.0f) return -1;
  const float s = -ray.origin.y / ray.dir.y;
  if (s < 0.0f) return -1;
  Vec3 p = ray.origin + ray.dir * s;
  assets::Vec3f q{p.x, p.y, p.z};
  const int tile = assets::terrain_height_in_place(t, q);
  if (tile < 0) return -1;
  if (-0.001f <= q.y && q.y <= 0.001f) {
    hit = {q.x, 0.0f, q.z};
    return tile;
  }
  if (ray_tile(t, tile, ray, hit)) return tile;
  const int w = t.grid_x;
  const int n = t.grid_x * t.grid_z;
  auto listed = [&](int i) { return i >= 0 && i < n && (!tile_listed || tile_listed(i)); };
  int ring = 1, row = 0, count = 2;
  int top = tile - w;
  for (;;) {
    bool out_top = false, out_right = false, out_bottom = false, out_left = false;
    int i = top;
    for (int k = 0; k < count; ++k, ++i) {  // top row, to the right
      if (i < 0) {
        out_top = true;
        break;
      }
      if (listed(i) && ray_tile(t, i, ray, hit)) return i;
    }
    i = ring - row + tile;
    for (int k = 0; k < count; ++k, i += w) {  // right column, down
      if (n <= i) {
        out_right = true;
        break;
      }
      if (listed(i) && ray_tile(t, i, ray, hit)) return i;
    }
    i += -1 - w;
    for (int k = 0; k < count; ++k, --i) {  // bottom row, to the left
      if (n <= i) {
        out_bottom = true;
        break;
      }
      if (listed(i) && ray_tile(t, i, ray, hit)) return i;
    }
    i = row - ring + tile;
    for (int k = 0; k < count; ++k, i -= w) {  // left column, up
      if (i < 0) {
        out_left = true;
        break;
      }
      if (listed(i) && ray_tile(t, i, ray, hit)) return i;
    }
    if (out_top && out_right && out_bottom && out_left) return -1;
    ++ring;
    row += w;
    top += -1 - w;
    count += 2;
    // Safety net for our port only: the original can only stop when all four sides leave the
    // grid; the ring size bounds it the same way.
    if (count > 2 * (t.grid_x + t.grid_z) + 4) return -1;
  }
}

}  // namespace fc::objects
