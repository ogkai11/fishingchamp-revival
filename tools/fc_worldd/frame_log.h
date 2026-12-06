// Frame splitting and frame logging for fc_worldd (phase O1).
//
// A TCP stream carries the original frames back to back: `u16 opcode, u16 body_len, body`
// (receive loop). FrameSplitter cuts a byte stream into whole frames, however the
// bytes were segmented. inspect_frame() names a frame and decodes its body with the W1 codec, so
// the log shows at once when the real client and our world disagree about a layout
// (body longer or shorter than the decoder consumed, or a decode failure).
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace fc::worldd {

class FrameSplitter {
 public:
  // Appends bytes and calls on_frame(header + body) for every complete frame, in order.
  // Returns the number of frames emitted.
  std::size_t feed(std::span<const std::uint8_t> bytes,
                   const std::function<void(std::span<const std::uint8_t> frame)>& on_frame);
  // Bytes of an incomplete frame still waiting for the rest.
  std::size_t pending() const { return buf_.size(); }
  void reset() { buf_.clear(); }

 private:
  std::vector<std::uint8_t> buf_;
};

enum class Dir { kClientToServer, kServerToClient };

struct FrameInfo {
  std::uint16_t opcode = 0;
  std::size_t body_len = 0;
  std::string name;        // catalog name, or "?" for an opcode the catalog does not know
  bool known = false;      // opcode is in the 225-message catalog
  bool decoded = false;    // Deserialize succeeded
  std::size_t consumed = 0;  // body bytes the decoder used
  std::string error;       // decoder error text
  // Known, decoded and every body byte consumed.
  bool clean() const { return known && decoded && consumed == body_len; }
};

// Names and decodes one frame (header + body). A frame shorter than its header says is reported
// as not decoded.
FrameInfo inspect_frame(std::span<const std::uint8_t> frame);

// One log line: "<ms> <C->S|S->C> <link> #<seq> 0x<op> <Name> len=<n> [<problem>] | <hex>".
// hex_limit = max body bytes printed (0 = none).
std::string format_frame_line(double ms, Dir dir, const std::string& link, std::uint64_t seq,
                              const FrameInfo& info, std::span<const std::uint8_t> frame,
                              std::size_t hex_limit);

}  // namespace fc::worldd
