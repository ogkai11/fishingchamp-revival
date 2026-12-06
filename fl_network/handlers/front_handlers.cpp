#include "fl_network/handlers/front_handlers.h"

#include <cstring>

#include "fl_network/generated/messages.h"

namespace fc::net {

namespace {
constexpr std::uint32_t kUiInfoBox = 0x2089000;
}

void register_front_handlers(NetClient& net, GameGlobals& g, ClientApp& app) {
  GameGlobals* gp = &g;
  ClientApp* ap = &app;
  // CharDeleteReply
  net.packets().replace_handler<msg::CharDeleteReply>([gp, ap](Connection&, msg::CharDeleteReply& m) {
    if (m.status != 1) return;  // other statuses: nothing (the original only handles 1)
    const std::string name = m.name.substr(0, 31);  // copied into a 0x20-byte buffer
    ap->ui_broadcast(kUiInfoBox, 2, 9, 0);          // "Character deleted."
    for (std::size_t i = 0; i < gp->chars.size(); ++i) {
      if (_stricmp(gp->chars[i].name.c_str(), name.c_str()) != 0) continue;
      gp->chars[i] = CharSlot{};  // 0x560 dwords
      gp->chars[i].f60 = 0;
      gp->selected_char = 0xFF;
      for (EquipSlot& e : gp->char_equipment[i]) e = EquipSlot{};  // 0x2E0 dwords
      return;
    }
  });
}

}  // namespace fc::net
