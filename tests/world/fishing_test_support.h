// Helpers for the W4 fishing tests: the real game tables, a fishing host that records what the
// service sends, and a hash for the golden test.
#pragma once

#include <cstdint>
#include <ctime>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"
#include "fl_data/game_data.h"
#include "fl_network/generated/messages.h"
#include "fl_network/message.h"
#include "fl_network/stream.h"
#include "world/fishing.h"
#include "world/profile.h"

namespace fc::test {

// The real install (label assets: REQUIREs the game folder).
inline const assets::Vfs& real_vfs() {
  static assets::Vfs v;
  static bool mounted = false;
  if (!mounted) {
    std::string error;
    const auto dir = config::resolve_game_dir(std::nullopt, paths::exe_dir()).path;
    mounted = v.mount(dir, error);
    if (!mounted) throw std::runtime_error("game folder " + text::wide_to_utf8(dir.wstring()) + ": " + error);
  }
  return v;
}

inline const data::GameData& real_data() {
  static data::GameData d;
  static bool loaded = false;
  if (!loaded) {
    data::LoadLog log;
    if (!data::load_game_data(real_vfs(), d, log)) throw std::runtime_error("game data failed to load");
    loaded = true;
  }
  return d;
}

// 64-bit FNV-1a.
struct Fnv64 {
  std::uint64_t h = 0xCBF29CE484222325ull;
  void bytes(const void* p, std::size_t n) {
    const auto* b = static_cast<const std::uint8_t*>(p);
    for (std::size_t i = 0; i < n; ++i) {
      h ^= b[i];
      h *= 0x100000001B3ull;
    }
  }
  template <class T>
  void add(const T& v) {
    bytes(&v, sizeof v);
  }
};

// A fishing host over one character, recording every message the service sends.
struct RecordingHost {
  world::CharacterRecord ch;
  std::vector<std::unique_ptr<net::Message>> sent;
  int saves = 0;
  std::time_t now = 1180699200;  // 2007-06-01 12:00 UTC

  world::FishingHost host() {
    world::FishingHost h;
    h.character = [this] { return &ch; };
    h.send = [this](const net::Message& m) {
      std::vector<std::uint8_t> frame;
      if (!net::encode_frame(m, frame)) throw std::runtime_error("cannot encode");
      auto copy = net::msg::find_message_info(m.get_name())->create();
      // round-trip through the codec, so the recorded message is what the client would decode
      net::StreamReader r(std::span<const std::uint8_t>(frame).subspan(4));
      if (!copy->deserialize(r) || r.remaining() != 0) throw std::runtime_error("decode mismatch");
      sent.push_back(std::move(copy));
    };
    h.save = [this] { ++saves; };
    h.now = [this] { return now; };
    return h;
  }

  template <class T>
  const T* last() const {
    for (auto it = sent.rbegin(); it != sent.rend(); ++it) {
      if (auto* p = dynamic_cast<const T*>(it->get())) return p;
    }
    return nullptr;
  }
  std::vector<std::string> names(std::size_t from = 0) const {
    std::vector<std::string> v;
    for (std::size_t i = from; i < sent.size(); ++i) v.emplace_back(sent[i]->get_name());
    return v;
  }
};

}  // namespace fc::test
