// Test helper: an independent interpreter of the layout language that tools/gen_messages.py
// stores in MessageInfo::layout. It builds random but valid message bodies straight from the
// layout text, so the generated C++ serialize/deserialize code is checked against a second,
// separately written reading of the same layout.
#pragma once

#include <cstddef>
#include <cstdint>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace fc::test {

struct LayoutNode {
  enum class Kind { kScalar, kStr8, kRaw16, kList, kCond, kRem } kind = Kind::kScalar;
  std::string type;   // scalar type (u8 ... u64)
  std::string name;
  int width = 0;      // scalar width in bytes
  int cap = 0;        // raw16: reader limit
  int fixed = -1;     // list: fixed count, -1 = u32 count prefix
  std::string ref;    // cond: field name
  bool equal = true;  // cond: == (true) or != (false)
  long long value = 0;
  std::vector<LayoutNode> a;  // list record / cond then-branch / rem body
  std::vector<LayoutNode> b;  // cond else-branch
};

// Throws std::runtime_error on a syntax error.
std::vector<LayoutNode> parse_layout(std::string_view text);

struct RandomBody {
  std::vector<std::uint8_t> bytes;
  std::size_t width_sum = 0;  // sum of the widths of every field emitted (count prefixes included)
  int branches_taken = 0;     // conditions that evaluated true (coverage)
};

// A random body that the original reader would accept field for field.
RandomBody random_body(const std::vector<LayoutNode>& layout, std::mt19937& rng);

// Body size with empty strings and lists, zero scalars (so conditions on "== 0" are taken).
std::size_t default_body_size(const std::vector<LayoutNode>& layout);

}  // namespace fc::test
