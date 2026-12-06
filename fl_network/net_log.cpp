#include "fl_network/net_log.h"

#include "engine/core/log.h"

namespace fc::net {
namespace {

NetLogSink& sink() {
  static NetLogSink s;
  return s;
}

NetLogLevel& min_level() {
  static NetLogLevel l = NetLogLevel::kInfo;
  return l;
}

}  // namespace

NetLogSink set_net_log_sink(NetLogSink s) {
  NetLogSink old = std::move(sink());
  sink() = std::move(s);
  return old;
}

void set_net_log_min_level(NetLogLevel level) { min_level() = level; }

void net_log(NetLogLevel level, std::string_view text) {
  if (sink()) {
    sink()(level, text);
    return;
  }
  if (level < min_level()) return;
  std::string line = "[net] ";
  line += text;
  fc::log::line(line);
}

}  // namespace fc::net
