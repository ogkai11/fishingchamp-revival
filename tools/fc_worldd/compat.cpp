#include "tools/fc_worldd/compat.h"

#include <algorithm>
#include <sstream>

namespace fc::worldd {

namespace {
constexpr std::uint16_t kZoneListReq = 0x3E;
constexpr std::uint16_t kZoneListReply = 0x3F;

std::uint16_t opcode_of(std::span<const std::uint8_t> f) {
  return f.size() >= 2 ? static_cast<std::uint16_t>(f[0] | (f[1] << 8)) : 0xFFFF;
}
}  // namespace

const std::vector<std::string>& CompatFilter::rule_names() {
  static const std::vector<std::string> names = {"zonelist-solicited"};
  return names;
}

bool CompatFilter::enable(const std::string& list, std::string& error) {
  std::stringstream ss(list);
  std::string item;
  while (std::getline(ss, item, ',')) {
    if (item.empty()) continue;
    if (item == "all") {
      for (const auto& n : rule_names())
        if (!enabled(n)) rules_.push_back(n);
      continue;
    }
    const auto& names = rule_names();
    if (std::find(names.begin(), names.end(), item) == names.end()) {
      error = "unknown compat rule '" + item + "'";
      return false;
    }
    if (!enabled(item)) rules_.push_back(item);
  }
  return true;
}

bool CompatFilter::enabled(const std::string& rule) const {
  return std::find(rules_.begin(), rules_.end(), rule) != rules_.end();
}

bool CompatFilter::pass(Dir dir, const std::string& link, std::span<const std::uint8_t> frame, std::string& why) {
  const std::uint16_t op = opcode_of(frame);
  if (enabled("zonelist-solicited") && link == "game") {
    if (dir == Dir::kClientToServer && op == kZoneListReq) {
      ++zone_list_requests_;
    } else if (dir == Dir::kServerToClient && op == kZoneListReply) {
      if (zone_list_requests_ > 0) {
        --zone_list_requests_;
      } else {
        why = "zonelist-solicited: unsolicited ZoneListReply in state 2 crashes the original handler 0x4978B0";
        return false;
      }
    }
  }
  return true;
}

}  // namespace fc::worldd
