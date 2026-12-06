// Small helpers shared by the LUI panels (quest, cooking, cash windows): archive textures by
// name (FLApp texture manager release), scaled draws (the
// sprite Draw with a destination size the original uses for the 16 x 16 grade emblems) and the
// child lookups every OnInit does by ControlID.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>

#include "engine/render/texture.h"
#include "fl_2dui/panels/panel.h"
#include "fl_2dui/ui_renderer.h"

namespace fc::ui::lui {

// Archive slots of FLApp's texture manager: 2 Interface, 3 ItemIcon, 5 Misc.
inline constexpr int kArchInterface = 2, kArchItemIcon = 3, kArchMisc = 5;

// A texture of an IGD archive by name (case-insensitive key), loaded once per UI root; nullptr
// when missing or without a device (logic tests)..
const render::Texture* archive_texture(UiRoot& root, int archive, std::string_view name);
// Releases every cached texture (for the quest icons; the UI root going away).
void release_textures();

// Draws `t` with its top-left at (x, y), scaled to w x h (w/h <= 0: native size).
void draw_scaled(UiRenderer& r, const render::Texture* t, int x, int y, int w = 0, int h = 0);

// The DIRECT child with ControlID `id` (the panels' OnInit loops over their children; a deep
// search would find e.g. a list box's scroll bar, which also has ControlID 2).
Control* child(Control& panel, std::uint32_t id);
template <class T>
T* child_as(Control& panel, std::uint32_t id) { return dynamic_cast<T*>(child(panel, id)); }
// cp949 text into the edit box with ControlID `id` (no-op without one).
void set_text(Control& panel, std::uint32_t id, std::string_view cp949);
// ',' groups like every three digits ("%d" then commas).
std::string group(std::int64_t v);

}  // namespace fc::ui::lui
