#include "tools/fc_worldd/frame_log.h"

#include <format>

#include "fl_network/generated/messages.h"
#include "fl_network/message.h"
#include "fl_network/stream.h"

namespace fc::worldd {

std::size_t FrameSplitter::feed(std::span<const std::uint8_t> bytes,
                                const std::function<void(std::span<const std::uint8_t> frame)>& on_frame) {
  buf_.insert(buf_.end(), bytes.begin(), bytes.end());
  std::size_t pos = 0, n = 0;
  while (buf_.size() - pos >= net::kFrameHeaderSize) {
    const std::uint8_t* h = buf_.data() + pos;
    const std::size_t body_len = static_cast<std::size_t>(h[2] | (h[3] << 8));
    const std::size_t total = net::kFrameHeaderSize + body_len;
    if (buf_.size() - pos < total) break;
    on_frame(std::span<const std::uint8_t>(h, total));
    pos += total;
    ++n;
  }
  buf_.erase(buf_.begin(), buf_.begin() + static_cast<std::ptrdiff_t>(pos));
  return n;
}

FrameInfo inspect_frame(std::span<const std::uint8_t> frame) {
  FrameInfo fi;
  if (frame.size() < net::kFrameHeaderSize) {
    fi.name = "?";
    fi.error = "short header";
    return fi;
  }
  fi.opcode = static_cast<std::uint16_t>(frame[0] | (frame[1] << 8));
  fi.body_len = static_cast<std::size_t>(frame[2] | (frame[3] << 8));
  const net::MessageInfo* mi = net::msg::find_message_info(fi.opcode);
  if (!mi) {
    fi.name = "?";
    fi.error = "opcode not in the catalog";
    return fi;
  }
  fi.known = true;
  fi.name = std::string(mi->name);
  if (frame.size() != net::kFrameHeaderSize + fi.body_len) {
    fi.error = "frame size differs from its header";
    return fi;
  }
  auto m = mi->create();
  net::StreamReader r(frame.subspan(net::kFrameHeaderSize));
  fi.decoded = m->deserialize(r) && r.ok();
  fi.consumed = r.consumed();
  if (!fi.decoded) fi.error = r.error() ? r.error() : "decode failed";
  return fi;
}

std::string format_frame_line(double ms, Dir dir, const std::string& link, std::uint64_t seq,
                              const FrameInfo& info, std::span<const std::uint8_t> frame,
                              std::size_t hex_limit) {
  std::string s = std::format("{:10.1f} {} {:<5} #{:<4} 0x{:04X} {:<26} len={:<5}", ms,
                              dir == Dir::kClientToServer ? "C->S" : "S->C", link, seq, info.opcode, info.name,
                              info.body_len);
  if (!info.known) {
    s += " [UNKNOWN OPCODE]";
  } else if (!info.decoded) {
    s += std::format(" [DECODE FAILED: {}]", info.error);
  } else if (info.consumed != info.body_len) {
    s += std::format(" [LAYOUT MISMATCH: decoder used {} of {} bytes]", info.consumed, info.body_len);
  }
  if (hex_limit > 0 && frame.size() > net::kFrameHeaderSize) {
    s += " |";
    const auto body = frame.subspan(net::kFrameHeaderSize);
    const std::size_t n = body.size() < hex_limit ? body.size() : hex_limit;
    for (std::size_t i = 0; i < n; ++i) s += std::format(" {:02X}", body[i]);
    if (n < body.size()) s += std::format(" ...(+{})", body.size() - n);
  }
  return s;
}

}  // namespace fc::worldd
