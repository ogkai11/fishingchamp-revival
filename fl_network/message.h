// Message base class and catalog record (FL_NETWORK).
//
// message-object (report 03 §1, example CheckInReply):
//   deleting dtor Create (new empty instance) GetOpcode
//   GetName (CamelCase) Deserialize(stream) Serialize(stream)
// The 225 concrete messages are generated (fl_network/generated/messages.h).
#pragma once

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

#include "fl_network/stream.h"

namespace fc::net {

enum class Direction : std::uint8_t {
  kServerToClient,  // registered with a handler in the client's PacketManager
  kClientToServer,  // built on the stack by a Send* function, never registered
  kBoth,            // registered and also sent by the client (Ping, trades, TMTModifyRelay)
};

struct MessageInfo;

class Message {
 public:
  virtual ~Message() = default;
  virtual std::unique_ptr<Message> create() const = 0;
  virtual std::uint16_t get_opcode() const = 0;
  virtual std::string_view get_name() const = 0;
  virtual bool deserialize(StreamReader& r) = 0;
  virtual void serialize(StreamWriter& w) const = 0;
  virtual const MessageInfo& info() const = 0;                 // catalog record (ours)
};

// One row of the generated catalog table.
struct MessageInfo {
  std::uint16_t opcode;
  std::string_view name;        // CamelCase, as GetName returns ("ZoneListReply")
  std::string_view upper_name;  // UPPER_SNAKE handler name ("ZONELIST_REPLY"); empty if unregistered
  Direction direction;
  std::string_view layout;      // wire layout in the gen_messages.py layout language
  int fixed_body_size;          // body bytes when no field is variable-sized, else -1
  int min_body_size;            // body bytes with empty strings/lists and false conditions
  std::uint32_t orig_vtable;
  std::uint32_t orig_deserialize;
  std::uint32_t orig_serialize;
  std::uint32_t orig_handler;   // 0 = not registered in the client
  std::string_view core;        // report 03 'core' flag (required/useful/optional/skip or empty)
  bool layout_overridden;       // layout comes from data/protocol/layout_overrides.json
  std::unique_ptr<Message> (*create)();

  bool registered() const { return orig_handler != 0; }
};

// Serializes a message body (no frame header). Returns false if the writer failed
// (for example a short string longer than 0xFF bytes).
bool encode_body(const Message& m, std::vector<std::uint8_t>& body);

// Frame = u16 opcode, u16 body_len, body (receive loop reads the same header).
inline constexpr std::size_t kFrameHeaderSize = 4;
bool encode_frame(const Message& m, std::vector<std::uint8_t>& frame);

}  // namespace fc::net
