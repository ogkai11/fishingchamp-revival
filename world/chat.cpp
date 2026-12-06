// Chat on the offline world (phase HUD). The original server relayed a ChatReq to the players
// of the zone, the sender included: the client prints its own line only when the ChatNotify comes
// back (the sender's handler adds nothing to the chat log for types != 100; the line
// appears through ChatNotify). Offline the zone has one player, so the world echoes
// the request to the sender (ASSUMPTION A-HUD-01: object id, name and channel as sent).
#include <format>

#include "engine/core/log.h"
#include "engine/core/text.h"
#include "fl_network/generated/messages.h"
#include "world/world_service.h"

namespace fc::world {

namespace msg = fc::net::msg;

void WorldService::register_chat_handler() {
  packets_.replace_handler<msg::ChatReq>([this](net::Connection& c, msg::ChatReq& m) {
    if (&c != &game_conn_) return;
    const CharacterRecord* ch = selected();
    if (!session_.in_zone || !ch) {
      fc::log::line("[world] ChatReq outside a zone ignored");
      return;
    }
    msg::ChatNotify n;
    n.object_id = session_.object_id;
    n.sender_name = ch->name;
    n.text = m.text;
    n.channel_kind = m.channel;
    send(game_conn_, n);
    fc::log::line(std::format("[world] chat (type {}) from '{}': {}", m.channel, text::cp949_to_utf8(ch->name),
                              text::cp949_to_utf8(m.text)));
  });
}

}  // namespace fc::world
