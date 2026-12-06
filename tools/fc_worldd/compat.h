// Adapter-side workarounds for world/client incompatibilities found by the oracle (phase O1).
//
// The world library is shared with our own client and is owned by other phases, so fc_worldd
// does not change its behaviour. When the ORIGINAL client cannot digest something the world
// sends, the bridge may drop that frame - explicitly, by a named rule, logged per frame, and only
// with --compat (docs/oracle.md lists each rule and the world-side fix it stands in for).
//
// Rules (all OFF by default; LEGACY - the current world needs none of them):
//   zonelist-solicited (A-O1-02, world bug O1-BUG-1, FIXED in world/ by A-W2-18; kept only to
//     serve an older world build): the world pushes ZoneListReply (0x3F)
//     right after GSLoginReply, while the client is still in state 2 (ServerChoice). The original
//     handler fills the zone table, then calls a method on the in-game UI object
//     which does not exist yet: the handler
//     throws, PacketManager::execute logs "[fatal] ... Packet(ZoneListReply:63)" (nb.log), and
//     Connection::processInput abandons the rest of the receive buffer - the ChannelListReply
//     behind it is lost and the client hangs on "Connecting / Please wait". With the rule on, a
//     ZoneListReply passes only when the client asked for it with ZoneListReq (0x3E).
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "tools/fc_worldd/frame_log.h"

namespace fc::worldd {

class CompatFilter {
 public:
  // Rule names as given to --compat (comma list); "all" enables every rule.
  static const std::vector<std::string>& rule_names();
  // Enables rules from a comma list. False + error on an unknown name.
  bool enable(const std::string& list, std::string& error);
  bool enabled(const std::string& rule) const;
  bool any() const { return !rules_.empty(); }

  // Called for every whole frame. Returns false when the frame must not be delivered; `why`
  // then names the rule.
  bool pass(Dir dir, const std::string& link, std::span<const std::uint8_t> frame, std::string& why);

 private:
  std::vector<std::string> rules_;
  int zone_list_requests_ = 0;  // ZoneListReq seen and not answered yet
};

}  // namespace fc::worldd
