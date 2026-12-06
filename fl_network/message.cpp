#include "fl_network/message.h"

namespace fc::net {

bool encode_body(const Message& m, std::vector<std::uint8_t>& body) {
  body.clear();
  StreamWriter w(&body);
  m.serialize(w);
  return w.ok();
}

// The original writes the 4-byte header and the body through SockBuf (send path
// socket). The body length must fit the u16 header field.
bool encode_frame(const Message& m, std::vector<std::uint8_t>& frame) {
  frame.assign(kFrameHeaderSize, 0);
  StreamWriter w(&frame);
  m.serialize(w);
  if (!w.ok()) return false;
  const std::size_t body = frame.size() - kFrameHeaderSize;
  if (body > 0xFFFF) return false;
  const std::uint16_t op = m.get_opcode();
  const auto len = static_cast<std::uint16_t>(body);
  frame[0] = static_cast<std::uint8_t>(op & 0xFF);
  frame[1] = static_cast<std::uint8_t>(op >> 8);
  frame[2] = static_cast<std::uint8_t>(len & 0xFF);
  frame[3] = static_cast<std::uint8_t>(len >> 8);
  return true;
}

}  // namespace fc::net
