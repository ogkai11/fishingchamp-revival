// The name tag over every avatar: "Name" with the grade emblem on the left and the level emblem
// on the right (phase L6c; the original shows "OldSalt [6]" over the bots, RE\oracle\oracle_bots.png).
//
// Original (FishingChamp.exe; the tag object is avatar, the emblems):
//   MainGame Init: D3DXCreateFont(height 12, width 0, weight 0, mips 0, italic 0,
//                  DEFAULT_CHARSET, face "굴림체" (cp949 bytes B1 BC B8 B2 C3 BC)) at
//                  The font is created through the A-API, so the face string
//                  is read in the system ANSI code page: on a non-Korean Windows the name does not
//                  exist and GDI substitutes; we pass the same bytes the same way (A-L6C-07).
//   per frame (after the avatar animated; state 7 only, set):
//                  the local avatar while not seated: x = 512, y = 350 - camera zoom step
//                  (kind 2: zoom step + 410). Everyone else: the avatar position with
//                  y += Dum_Hair's bind height (body node table) + 0.5, through
//                  view x projection to the 1024x768 viewport; a value within 2 px of the
//                  previous tag's (globals) snaps to it.
//   half width = GetTextExtentPoint32(name).cx * 0.51; rect = (ftol(x - hw),
//                  ftol(y - 30), ftol(x + hw), ftol(y)); the shadow rect
//   DrawText(DT_NOCLIP) at the shadow rect in 0xFF5B0000, then at the rect in
//                  0xFFFF6969 (avatar; GM colours for 1 / 2 are not used offline).
//   emblem quads (XYZRHW + UV, alpha blend + alpha test, TRIANGLESTRIP):
//                  grade EM_GRADE_%03d.TGA at (left - 29, top - 1) .. (left - 3, top + 12), or
//                  top - 8 .. top + 18 for grades above 7; level EM_LEVEL_%03d.TGA at
//                  (right + 3, top - 1) .. (right + 29, top + 12). Textures from Misc.IGD
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "engine/render/texture.h"
#include "fl_objects/le3d_math.h"

namespace fc::assets {
class Vfs;
}
namespace fc::render {
class FfpDevice;
}
namespace fc::objects {
class FLCamera;
class BaseAvatar;
}  // namespace fc::objects
namespace fc::ui {
class GdiFont;
class FontCache;
class UiRenderer;
}  // namespace fc::ui

namespace fc::fl_main {

struct NameTagEntry {
  std::string name_cp949;
  int level = 0;          // (others) / player info (EM_LEVEL_%03d)
  int grade = 0;          // (EM_GRADE_%03d)
  objects::Vec3 anchor;   // avatar position + (0, Dum_Hair bind y + 0.5, 0)
  bool fixed = false;     // the local avatar while standing: (fixed_x, fixed_y)
  float fixed_x = 0, fixed_y = 0;
};

struct DrawnTag {
  std::string name_cp949;
  int left = 0, top = 0, right = 0, bottom = 0;
};

class NameTags {
 public:
  NameTags();
  ~NameTags();
  bool create(render::FfpDevice& dev, const assets::Vfs& vfs, std::string& error);

  // The anchor for an avatar body standing at `pos` (Dum_Hair bind y + 0.5).
  static objects::Vec3 anchor(const objects::BaseAvatar* body, const objects::Vec3& pos);
  // local branch: (512, 350 - zoom) or (512, zoom + 410) for kind 2.
  static std::pair<float, float> local_fixed(int kind, int zoom_step);

  void draw(render::FfpDevice& dev, const objects::FLCamera& cam, const std::vector<NameTagEntry>& tags);
  const std::vector<DrawnTag>& drawn() const { return drawn_; }

 private:
  const render::Texture* emblem(const char* fmt, int n);

  const assets::Vfs* vfs_ = nullptr;
  ID3D11Device* device_ = nullptr;
  std::unique_ptr<ui::UiRenderer> ui_;
  std::unique_ptr<ui::FontCache> fonts_;
  ui::GdiFont* font_ = nullptr;
  std::map<std::string, std::unique_ptr<render::Texture>> emblems_;  // nullptr entry = missing
  float last_x_ = 0, last_y_ = 0;
  std::vector<DrawnTag> drawn_;
};

}  // namespace fc::fl_main
