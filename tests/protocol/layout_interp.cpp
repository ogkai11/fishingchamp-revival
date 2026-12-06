#include "layout_interp.h"

#include <cstring>
#include <map>
#include <sstream>
#include <stdexcept>

namespace fc::test {
namespace {

int scalar_width(const std::string& t) {
  if (t == "u8" || t == "i8") return 1;
  if (t == "u16" || t == "i16") return 2;
  if (t == "u32" || t == "i32" || t == "f32") return 4;
  if (t == "u64") return 8;
  return 0;
}

struct Parser {
  std::vector<std::string> toks;
  std::size_t pos = 0;

  std::vector<LayoutNode> seq(bool until_close) {
    std::vector<LayoutNode> out;
    while (pos < toks.size()) {
      const std::string& t = toks[pos];
      if (t == "]" || t == "}" || t == "}:{") {
        if (!until_close) throw std::runtime_error("unexpected " + t);
        return out;
      }
      out.push_back(item());
    }
    if (until_close) throw std::runtime_error("unclosed block");
    return out;
  }

  LayoutNode item() {
    std::string t = toks[pos++];
    LayoutNode n;
    if (t[0] == '[') {
      n.kind = LayoutNode::Kind::kList;
      std::string spec = t.substr(1);
      const auto colon = spec.find(':');
      if (colon != std::string::npos) {
        n.name = spec.substr(colon + 1);
        spec = spec.substr(0, colon);
      }
      n.fixed = spec.empty() ? -1 : std::stoi(spec);
      n.a = seq(true);
      if (toks[pos++] != "]") throw std::runtime_error("list not closed by ]");
      return n;
    }
    if (t[0] == '?') {
      if (t == "?rem{") {
        n.kind = LayoutNode::Kind::kRem;
        n.a = seq(true);
        if (toks[pos++] != "}") throw std::runtime_error("?rem not closed");
        return n;
      }
      n.kind = LayoutNode::Kind::kCond;
      const auto op = t.find_first_of("=!");
      if (op == std::string::npos || t.back() != '{') throw std::runtime_error("bad condition " + t);
      n.ref = t.substr(1, op - 1);
      n.equal = t[op] == '=';
      n.value = std::stoll(t.substr(op + 2, t.size() - op - 3), nullptr, 0);
      n.a = seq(true);
      const std::string close = toks[pos++];
      if (close == "}:{") {
        n.b = seq(true);
        if (toks[pos++] != "}") throw std::runtime_error("else branch not closed");
      } else if (close != "}") {
        throw std::runtime_error("condition not closed");
      }
      return n;
    }
    if (t.rfind("raw16<", 0) == 0) {
      n.kind = LayoutNode::Kind::kRaw16;
      const auto colon = t.find(':');
      n.cap = std::stoi(t.substr(6, colon - 6));
      if (colon != std::string::npos) n.name = t.substr(colon + 1);
      return n;
    }
    const auto colon = t.find(':');
    n.type = t.substr(0, colon);
    if (colon != std::string::npos) n.name = t.substr(colon + 1);
    const auto at = n.name.find('@');
    if (at != std::string::npos) n.name.resize(at);
    if (n.type == "str8") {
      n.kind = LayoutNode::Kind::kStr8;
      return n;
    }
    n.width = scalar_width(n.type);
    if (n.width == 0) throw std::runtime_error("unknown type " + n.type);
    return n;
  }
};

void collect_refs(const std::vector<LayoutNode>& seq, std::map<std::string, long long>& refs) {
  for (const auto& n : seq) {
    if (n.kind == LayoutNode::Kind::kCond) refs[n.ref] = n.value;
    collect_refs(n.a, refs);
    collect_refs(n.b, refs);
  }
}

struct Gen {
  std::mt19937& rng;
  std::map<std::string, long long> refs;  // field -> value its condition compares with
  std::map<std::string, long long> values;
  RandomBody out;

  std::uint32_t rnd(std::uint32_t lo, std::uint32_t hi) {
    return std::uniform_int_distribution<std::uint32_t>(lo, hi)(rng);
  }
  void put(const void* p, std::size_t n) {
    const auto* b = static_cast<const std::uint8_t*>(p);
    out.bytes.insert(out.bytes.end(), b, b + n);
    out.width_sum += n;
  }

  void scalar(const LayoutNode& n, bool top, long long forced, bool force) {
    std::uint64_t v = (static_cast<std::uint64_t>(rnd(0, 0xFFFFFFFFu)) << 32) | rnd(0, 0xFFFFFFFFu);
    // Small values now and then, so "== 1" style conditions and zero cases are exercised.
    if (rnd(0, 3) == 0) v = rnd(0, 2);
    if (top && refs.count(n.name) && rnd(0, 1) == 0) v = static_cast<std::uint64_t>(refs[n.name]);
    if (force) v = static_cast<std::uint64_t>(forced);
    put(&v, static_cast<std::size_t>(n.width));  // little-endian low bytes
    if (top) {
      long long sv = 0;
      if (n.type == "u8") sv = static_cast<std::uint8_t>(v);
      else if (n.type == "i8") sv = static_cast<std::int8_t>(v);
      else if (n.type == "u16") sv = static_cast<std::uint16_t>(v);
      else if (n.type == "i16") sv = static_cast<std::int16_t>(v);
      else if (n.type == "u32") sv = static_cast<std::uint32_t>(v);
      else if (n.type == "i32") sv = static_cast<std::int32_t>(v);
      else sv = static_cast<long long>(v);
      values[n.name] = sv;
    }
  }

  void seq(const std::vector<LayoutNode>& s, bool top) {
    for (const auto& n : s) node(n, top);
  }

  void node(const LayoutNode& n, bool top) {
    switch (n.kind) {
      case LayoutNode::Kind::kScalar:
        scalar(n, top, 0, false);
        break;
      case LayoutNode::Kind::kStr8: {
        std::uint32_t len = rnd(0, 9) == 0 ? 255 : rnd(0, 40);
        const auto l8 = static_cast<std::uint8_t>(len);
        put(&l8, 1);
        for (std::uint32_t i = 0; i < len; ++i) {
          const auto c = static_cast<std::uint8_t>(rnd(0, 255));
          put(&c, 1);
        }
        break;
      }
      case LayoutNode::Kind::kRaw16: {
        const auto len = static_cast<std::uint16_t>(rnd(0, static_cast<std::uint32_t>(n.cap - 1)));
        put(&len, 2);
        for (std::uint32_t i = 0; i < len; ++i) {
          const auto c = static_cast<std::uint8_t>(rnd(0, 255));
          put(&c, 1);
        }
        break;
      }
      case LayoutNode::Kind::kList: {
        std::uint32_t count = n.fixed >= 0 ? static_cast<std::uint32_t>(n.fixed) : rnd(0, 4);
        if (n.fixed < 0) put(&count, 4);
        for (std::uint32_t i = 0; i < count; ++i) seq(n.a, false);
        break;
      }
      case LayoutNode::Kind::kCond: {
        auto it = values.find(n.ref);
        if (it == values.end()) throw std::runtime_error("condition on unread field " + n.ref);
        const bool hit = (it->second == n.value) == n.equal;
        if (hit) ++out.branches_taken;
        seq(hit ? n.a : n.b, true);
        break;
      }
      case LayoutNode::Kind::kRem:
        if (rnd(0, 1) == 0) {
          ++out.branches_taken;
          scalar(n.a.front(), true, 1, true);  // the flag the writer tests
          seq(std::vector<LayoutNode>(n.a.begin() + 1, n.a.end()), true);
        }
        break;
    }
  }
};

std::size_t default_size(const std::vector<LayoutNode>& s, std::map<std::string, long long>& values, bool top) {
  std::size_t total = 0;
  for (const auto& n : s) {
    switch (n.kind) {
      case LayoutNode::Kind::kScalar:
        total += static_cast<std::size_t>(n.width);
        if (top) values[n.name] = 0;
        break;
      case LayoutNode::Kind::kStr8: total += 1; break;
      case LayoutNode::Kind::kRaw16: total += 2; break;
      case LayoutNode::Kind::kList:
        if (n.fixed < 0) {
          total += 4;
        } else {
          std::map<std::string, long long> dummy;
          total += static_cast<std::size_t>(n.fixed) * default_size(n.a, dummy, false);
        }
        break;
      case LayoutNode::Kind::kCond: {
        const bool hit = (values.at(n.ref) == n.value) == n.equal;
        total += default_size(hit ? n.a : n.b, values, top);
        break;
      }
      case LayoutNode::Kind::kRem: break;  // flag 0: not written
    }
  }
  return total;
}

}  // namespace

std::vector<LayoutNode> parse_layout(std::string_view text) {
  Parser p;
  std::istringstream in{std::string(text)};
  for (std::string t; in >> t;) p.toks.push_back(t);
  return p.seq(false);
}

RandomBody random_body(const std::vector<LayoutNode>& layout, std::mt19937& rng) {
  Gen g{rng, {}, {}, {}};
  collect_refs(layout, g.refs);
  g.seq(layout, true);
  return std::move(g.out);
}

std::size_t default_body_size(const std::vector<LayoutNode>& layout) {
  std::map<std::string, long long> values;
  return default_size(layout, values, true);
}

}  // namespace fc::test
