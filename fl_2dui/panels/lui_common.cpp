#include "fl_2dui/panels/lui_common.h"

#include <algorithm>
#include <cctype>

#include "fl_2dui/managers/game_in_control.h"
#include "fl_2dui/panels/item_ui.h"
#include "fl_2dui/panels/lui_bridge.h"
#include "fl_2dui/ui_root.h"
#include "fl_2dui/widgets/control.h"

namespace fc::ui::lui {

namespace {
LuiBridge* g_bridge = nullptr;
std::map<std::string, std::unique_ptr<render::Texture>>& cache() {
  static std::map<std::string, std::unique_ptr<render::Texture>> c;
  return c;
}
}  // namespace

LuiBridge* bridge() { return g_bridge; }
void set_bridge(LuiBridge* b) { g_bridge = b; }

const render::Texture* archive_texture(UiRoot& root, int archive, std::string_view name) {
  std::string key = std::to_string(archive) + ":" + std::string(name);
  std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  auto& c = cache();
  if (auto it = c.find(key); it != c.end()) return it->second.get();
  auto t = std::make_unique<render::Texture>();
  if (!load_archive_texture(root, archive, name, *t) || !t->valid()) t.reset();
  return (c[key] = std::move(t)).get();
}

void release_textures() { cache().clear(); }

void draw_scaled(UiRenderer& r, const render::Texture* t, int x, int y, int w, int h) {
  if (!t || !t->valid()) return;
  if (w <= 0 || h <= 0 || (w == t->width() && h == t->height())) {
    r.draw(*t, x, y);
    return;
  }
  render::Matrix m;
  m.m[0][0] = static_cast<float>(w) / static_cast<float>(t->width());
  m.m[1][1] = static_cast<float>(h) / static_cast<float>(t->height());
  m.m[3][0] = static_cast<float>(x);
  m.m[3][1] = static_cast<float>(y);
  r.draw_transformed(*t, m);
}

Control* child(Control& panel, std::uint32_t id) {
  for (auto& c : panel.children()) {
    if (c->control_id() == id) return c.get();
  }
  return nullptr;
}

void set_text(Control& panel, std::uint32_t id, std::string_view cp949) {
  if (auto* e = child_as<EditBox>(panel, id)) e->set_text_cp949(cp949);
}

std::string group(std::int64_t v) { return items::group_digits(v); }

}  // namespace fc::ui::lui
