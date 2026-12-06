// Network log (FL_NETWORK). is the original's network logger:
// (level, category, fmt, ...), level 0 = info, 1 = error. Its texts are kept
// ("PacketManager::createPacket - PID(%d) is not register", ...).
//
// Default sink: lines at kInfo and above go to Log.txt (fc::log) with a "[net] " prefix;
// kDebug lines (handler registration, every dispatched packet) are dropped.
#pragma once

#include <format>
#include <functional>
#include <string>
#include <string_view>

namespace fc::net {

enum class NetLogLevel { kDebug = 0, kInfo = 1, kError = 2 };

using NetLogSink = std::function<void(NetLogLevel, std::string_view)>;

// Replaces the sink (nullptr restores the default). Returns the previous sink.
NetLogSink set_net_log_sink(NetLogSink sink);
void set_net_log_min_level(NetLogLevel level);

void net_log(NetLogLevel level, std::string_view text);

template <class... Args>
void net_logf(NetLogLevel level, std::format_string<Args...> fmt, Args&&... args) {
  net_log(level, std::format(fmt, std::forward<Args>(args)...));
}

}  // namespace fc::net
