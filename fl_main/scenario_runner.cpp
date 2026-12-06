#include "fl_main/scenario_runner.h"

#include <charconv>
#include <cmath>
#include <format>
#include <fstream>
#include <numbers>
#include <sstream>

namespace fc::scenario {
namespace {

using Kind = Command::Kind;

std::string_view trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
  return s;
}

std::vector<std::string_view> split_words(std::string_view line) {
  std::vector<std::string_view> words;
  size_t i = 0;
  while (i < line.size()) {
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
    size_t start = i;
    while (i < line.size() && line[i] != ' ' && line[i] != '\t') ++i;
    if (i > start) words.push_back(line.substr(start, i - start));
  }
  return words;
}

// The text after the first `skip` words of `line` (trimmed).
std::string_view rest_after_words(std::string_view line, size_t skip) {
  size_t i = 0;
  for (size_t w = 0; w < skip; ++w) {
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
    while (i < line.size() && line[i] != ' ' && line[i] != '\t') ++i;
  }
  return trim(line.substr(std::min(i, line.size())));
}

bool valid_shot_name(std::string_view name) {
  if (name.empty() || name.size() > 128) return false;
  for (char c : name) {
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '-' || c == '.';
    if (!ok) return false;
  }
  return name != "." && name != "..";
}

bool valid_identifier(std::string_view name) {
  if (name.empty() || name.size() > 128) return false;
  for (char c : name) {
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '.' || c == '-';
    if (!ok) return false;
  }
  return true;
}

// A UI control reference: identifier characters plus '/' (Class/ControlID paths).
bool valid_control_name(std::string_view name) {
  if (name.empty() || name.size() > 128) return false;
  for (char c : name) {
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '.' || c == '-' || c == '/';
    if (!ok) return false;
  }
  return true;
}

// Decimal or 0x-hex, the whole word.
bool parse_number(std::string_view s, long long& out) {
  int base = 10;
  bool neg = false;
  if (!s.empty() && s[0] == '-') {
    neg = true;
    s.remove_prefix(1);
  }
  if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
    base = 16;
    s.remove_prefix(2);
  }
  if (s.empty()) return false;
  auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), out, base);
  if (ec != std::errc{} || p != s.data() + s.size()) return false;
  if (neg) out = -out;
  return true;
}

bool parse_int(std::string_view s, int& out) {
  auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
  return ec == std::errc{} && p == s.data() + s.size();
}

bool parse_double(std::string_view s, double& out) {
  auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
  return ec == std::errc{} && p == s.data() + s.size() && std::isfinite(out);
}

bool parse_button(std::string_view s, platform::MouseButton& b) {
  if (s == "left") b = platform::MouseButton::Left;
  else if (s == "right") b = platform::MouseButton::Right;
  else if (s == "middle") b = platform::MouseButton::Middle;
  else return false;
  return true;
}

bool parse_compare(std::string_view s, Compare& op) {
  if (s == "==") op = Compare::Eq;
  else if (s == "!=") op = Compare::Ne;
  else if (s == "<") op = Compare::Lt;
  else if (s == "<=") op = Compare::Le;
  else if (s == ">") op = Compare::Gt;
  else if (s == ">=") op = Compare::Ge;
  else return false;
  return true;
}

const char* compare_text(Compare op) {
  switch (op) {
    case Compare::Eq: return "==";
    case Compare::Ne: return "!=";
    case Compare::Lt: return "<";
    case Compare::Le: return "<=";
    case Compare::Gt: return ">";
    case Compare::Ge: return ">=";
  }
  return "?";
}

// The expected value of `expect world`: JSON if it parses (numbers, true/false/null,
// "quoted strings"), else the bare text as a string.
nlohmann::json value_of(const std::string& text) {
  nlohmann::json v = nlohmann::json::parse(text, nullptr, /*allow_exceptions=*/false);
  if (v.is_discarded()) return nlohmann::json(text);
  return v;
}

template <class T>
bool apply(Compare op, const T& a, const T& b) {
  switch (op) {
    case Compare::Eq: return a == b;
    case Compare::Ne: return !(a == b);
    case Compare::Lt: return a < b;
    case Compare::Le: return a < b || a == b;
    case Compare::Gt: return b < a;
    case Compare::Ge: return b < a || a == b;
  }
  return false;
}

// Splits UTF-8 text into code points (each one is typed in its own frame).
std::vector<std::string> utf8_chars(std::string_view s) {
  std::vector<std::string> out;
  size_t i = 0;
  while (i < s.size()) {
    const auto c = static_cast<unsigned char>(s[i]);
    size_t len = 1;
    if (c >= 0xF0) len = 4;
    else if (c >= 0xE0) len = 3;
    else if (c >= 0xC0) len = 2;
    len = std::min(len, s.size() - i);
    out.emplace_back(s.substr(i, len));
    i += len;
  }
  return out;
}

}  // namespace

// ------------------------------------------------------------------------------------ parse

bool parse(std::string_view text, Script& out, std::string& error) {
  out.commands.clear();
  int line_no = 0;
  size_t pos = 0;
  std::vector<size_t> open_repeats;  // Q1: indexes of Repeat commands without their End yet
  while (pos <= text.size()) {
    size_t end = text.find('\n', pos);
    if (end == std::string_view::npos) end = text.size();
    std::string_view line = text.substr(pos, end - pos);
    pos = end + 1;
    ++line_no;

    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (size_t hash = line.find('#'); hash != std::string_view::npos) line = line.substr(0, hash);
    line = trim(line);
    auto w = split_words(line);
    if (w.empty()) {
      if (end == text.size()) break;
      continue;
    }

    Command cmd;
    cmd.line = line_no;
    cmd.source = std::string(line);
    const std::string_view op = w[0];
    auto bad = [&](std::string_view usage) {
      error = std::format("line {}: usage: {}", line_no, usage);
      return false;
    };
    auto need_int = [&](std::string_view s, int& v, int min, std::string_view what) {
      if (!parse_int(s, v) || v < min) {
        error = std::format("line {}: {} needs a whole number >= {}, got '{}'", line_no, what, min, s);
        return false;
      }
      return true;
    };

    if (op == "wait") {
      if (w.size() != 2) return bad("wait <frames>");
      if (!need_int(w[1], cmd.frames, 0, "wait")) {
        error = std::format("line {}: wait needs a frame count >= 0, got '{}'", line_no, w[1]);
        return false;
      }
      cmd.kind = Kind::Wait;
    } else if (op == "waitstate") {
      if (w.size() < 2 || w.size() > 3) return bad("waitstate <n> [timeout-frames]");
      if (!need_int(w[1], cmd.n, 1, "waitstate") || cmd.n > 8) return bad("waitstate <1..8> [timeout-frames]");
      if (w.size() == 3 && !need_int(w[2], cmd.timeout, 1, "waitstate timeout")) return false;
      cmd.kind = Kind::WaitState;
    } else if (op == "waitmsg") {
      if (w.size() < 2 || w.size() > 3 || !valid_identifier(w[1])) return bad("waitmsg <MessageName> [timeout-frames]");
      if (w.size() == 3 && !need_int(w[2], cmd.timeout, 1, "waitmsg timeout")) return false;
      cmd.name = std::string(w[1]);
      cmd.kind = Kind::WaitMsg;
    } else if (op == "move") {
      if (w.size() != 3 || !parse_int(w[1], cmd.x) || !parse_int(w[2], cmd.y)) return bad("move <x> <y>");
      cmd.kind = Kind::Move;
    } else if (op == "click") {
      if (w.size() < 3 || w.size() > 4 || !parse_int(w[1], cmd.x) || !parse_int(w[2], cmd.y) ||
          (w.size() == 4 && !parse_button(w[3], cmd.button)))
        return bad("click <x> <y> [left|right|middle]");
      cmd.kind = Kind::Click;
    } else if (op == "key") {
      if (w.size() < 2 || w.size() > 3) return bad("key <DIK_NAME> [down|up|tap]");
      auto code = platform::dik_from_name(w[1]);
      if (!code) {
        error = std::format("line {}: unknown key '{}' (use DirectInput names, e.g. DIK_SPACE)", line_no, w[1]);
        return false;
      }
      cmd.key = *code;
      if (w.size() == 3) {
        if (w[2] == "down") cmd.key_action = Command::KeyAction::Down;
        else if (w[2] == "up") cmd.key_action = Command::KeyAction::Up;
        else if (w[2] == "tap") cmd.key_action = Command::KeyAction::Tap;
        else return bad("key <DIK_NAME> [down|up|tap]");
      }
      cmd.kind = Kind::Key;
    } else if (op == "button") {
      if (w.size() != 3 || !parse_button(w[1], cmd.button) || (w[2] != "down" && w[2] != "up"))
        return bad("button <left|right|middle> down|up");
      cmd.key_action = w[2] == "down" ? Command::KeyAction::Down : Command::KeyAction::Up;
      cmd.kind = Kind::Button;
    } else if (op == "type") {
      std::string_view rest = rest_after_words(line, 1);
      if (rest.empty()) return bad("type <text>");
      cmd.text = std::string(rest);
      cmd.kind = Kind::Type;
    } else if (op == "circle") {
      if ((w.size() != 6 && w.size() != 8) || !parse_int(w[1], cmd.x) || !parse_int(w[2], cmd.y) ||
          !parse_double(w[3], cmd.radius) || cmd.radius < 0 || !parse_double(w[4], cmd.turns) ||
          !parse_int(w[5], cmd.frames) || cmd.frames < 1 ||
          (w.size() == 8 && (w[6] != "until" || !valid_identifier(w[7]))))
        return bad("circle <cx> <cy> <r> <turns> <frames>=1+ [until <MessageName>]");
      if (w.size() == 8) cmd.name = std::string(w[7]);
      cmd.kind = Kind::Circle;
    } else if (op == "repeat") {
      if (w.size() != 2 || !need_int(w[1], cmd.n, 0, "repeat")) return bad("repeat <n>  (0 = forever)");
      cmd.kind = Kind::Repeat;
      open_repeats.push_back(out.commands.size());
    } else if (op == "if") {
      if (w.size() < 4 || !parse_compare(w[2], cmd.op)) return bad("if <json-pointer> <op> <value>");
      cmd.name = std::string(w[1]);
      try {
        (void)nlohmann::json::json_pointer(cmd.name);
      } catch (const std::exception&) {
        error = std::format("line {}: '{}' is not a JSON pointer (it must start with '/')", line_no, w[1]);
        return false;
      }
      cmd.text = std::string(rest_after_words(line, 3));
      cmd.kind = Kind::If;
      open_repeats.push_back(out.commands.size());
    } else if (op == "end") {
      if (w.size() != 1 || open_repeats.empty()) return bad("end  (closes a repeat or an if)");
      const size_t open = open_repeats.back();
      open_repeats.pop_back();
      Command& head = out.commands[open];
      if (head.kind == Kind::If) {
        head.n = static_cast<int>(out.commands.size());  // where a false condition jumps to
        cmd.n = -1;                                       // closes an if: nothing to do
      } else {
        cmd.n = static_cast<int>(open);
      }
      cmd.kind = Kind::End;
    } else if (op == "flick") {
      if (w.size() != 4 || !parse_int(w[1], cmd.x) || !parse_int(w[2], cmd.y) ||
          !parse_int(w[3], cmd.frames) || cmd.frames < 1)
        return bad("flick <dx> <dy> <frames>=1+");
      cmd.kind = Kind::Flick;
    } else if (op == "ui") {
      if (w.size() >= 3 && w[1] == "click" && valid_control_name(w[2]) && w.size() <= 4) {
        if (w.size() == 4 && !parse_button(w[3], cmd.button)) return bad("ui click <ControlName> [left|right|middle]");
        cmd.name = std::string(w[2]);
        cmd.kind = Kind::UiClick;
      } else if (w.size() == 3 && w[1] == "show" && valid_identifier(w[2])) {
        cmd.name = std::string(w[2]);
        cmd.kind = Kind::UiShow;
      } else if ((w.size() == 5 || w.size() == 6) && w[1] == "msg") {
        long long v[4] = {0, 0, 0, 0};
        for (size_t i = 2; i < w.size(); ++i) {
          if (!parse_number(w[i], v[i - 2])) return bad("ui msg <id> <a> <b> [c]");
        }
        cmd.msg = static_cast<std::uint32_t>(v[0]);
        cmd.x = static_cast<int>(v[1]);
        cmd.y = static_cast<int>(v[2]);
        cmd.n = static_cast<int>(v[3]);
        cmd.kind = Kind::UiMsg;
      } else {
        return bad("ui click <ControlName> [button]  |  ui show <ScreenName>  |  ui msg <id> <a> <b> [c]");
      }
    } else if (op == "chair") {
      if (w.size() < 2 || w.size() > 3 || !parse_int(w[1], cmd.n) || cmd.n < 0 ||
          (w.size() == 3 && !parse_button(w[2], cmd.button)))
        return bad("chair <n> [left|right|middle]");
      cmd.kind = Kind::Chair;
    } else if (op == "pick") {
      // LUI: `pick npc | repair | bait | cook <k> [button]` clicks a pixel whose ray picks that
      // object (the ChairProbe answers targets 1000+: 1000 quest NPC, 1001 repair NPC, 1002 bait
      // spot, 1100 + k cooking tile k).
      int k = 0;
      std::size_t next = 2;
      if (w.size() >= 2 && w[1] == "npc") cmd.n = 1000;
      else if (w.size() >= 2 && w[1] == "repair") cmd.n = 1001;
      else if (w.size() >= 2 && w[1] == "bait") cmd.n = 1002;
      else if (w.size() >= 3 && w[1] == "cook" && parse_int(w[2], k) && k >= 0) cmd.n = 1100 + k, next = 3;
      else return bad("pick npc | repair | bait | cook <k> [left|right|middle]");
      if (w.size() > next + 1 || (w.size() == next + 1 && !parse_button(w[next], cmd.button)))
        return bad("pick npc | repair | bait | cook <k> [left|right|middle]");
      cmd.kind = Kind::Chair;
    } else if (op == "front") {
      std::string_view rest = rest_after_words(line, 1);
      if (rest.empty()) return bad("front <verb> [args...]");
      cmd.text = std::string(rest);
      cmd.kind = Kind::Front;
    } else if (op == "sound") {
      std::string_view rest = rest_after_words(line, 1);
      if (rest.empty()) return bad("sound <verb> [args...]");
      cmd.text = std::string(rest);
      cmd.kind = Kind::Sound;
    } else if (op == "state") {
      if (w.size() != 2 || !parse_int(w[1], cmd.n) || cmd.n < 1 || cmd.n > 8) return bad("state <1..8>");
      cmd.kind = Kind::State;
    } else if (op == "waitworld") {  // G4a: wait until a world/avatar value holds
      if (w.size() < 5 || !need_int(w[1], cmd.timeout, 1, "waitworld timeout") || !parse_compare(w[3], cmd.op))
        return bad("waitworld <timeout-frames> <json-pointer> <op> <value>");
      cmd.name = std::string(w[2]);
      try {
        (void)nlohmann::json::json_pointer(cmd.name);
      } catch (const std::exception&) {
        error = std::format("line {}: '{}' is not a JSON pointer (it must start with '/')", line_no, w[2]);
        return false;
      }
      cmd.text = std::string(rest_after_words(line, 4));
      cmd.kind = Kind::WaitWorld;
    } else if (op == "expect") {
      if (w.size() < 2) return bad("expect state|ui|world|fsm ...");
      if (w[1] == "state") {
        if (w.size() != 3 || !parse_int(w[2], cmd.n) || cmd.n < 0 || cmd.n > 8) return bad("expect state <0..8>");
        cmd.kind = Kind::ExpectState;
      } else if (w[1] == "fsm") {
        if (w.size() != 3 || !parse_int(w[2], cmd.n)) return bad("expect fsm <n>");
        cmd.kind = Kind::ExpectFsm;
      } else if (w[1] == "ui") {
        if (w.size() != 4 || !valid_control_name(w[2]) ||
            (w[3] != "visible" && w[3] != "hidden" && w[3] != "enabled" && w[3] != "disabled"))
          return bad("expect ui <ControlName> visible|hidden|enabled|disabled");
        cmd.name = std::string(w[2]);
        cmd.expect_visible = w[3] == "visible" || w[3] == "enabled";
        cmd.n = (w[3] == "enabled" || w[3] == "disabled") ? 1 : 0;  // FIX2: 1 = the enabled flag
        cmd.kind = Kind::ExpectUi;
      } else if (w[1] == "world") {
        if (w.size() < 5 || !parse_compare(w[3], cmd.op)) return bad("expect world <json-pointer> <op> <value>");
        cmd.name = std::string(w[2]);
        try {
          (void)nlohmann::json::json_pointer(cmd.name);
        } catch (const std::exception&) {
          error = std::format("line {}: '{}' is not a JSON pointer (it must start with '/')", line_no, w[2]);
          return false;
        }
        cmd.text = std::string(rest_after_words(line, 4));
        cmd.kind = Kind::ExpectWorld;
      } else {
        return bad("expect state|ui|world|fsm ...");
      }
    } else if (op == "shot") {
      if (w.size() != 2 || !valid_shot_name(w[1])) {
        error = std::format("line {}: usage: shot <name>  (name: letters, digits, _ - .)", line_no);
        return false;
      }
      cmd.kind = Kind::Shot;
      cmd.name = std::string(w[1]);
    } else if (op == "quit") {
      if (w.size() != 1) {
        error = std::format("line {}: quit takes no arguments", line_no);
        return false;
      }
      cmd.kind = Kind::Quit;
    } else {
      error = std::format(
          "line {}: unknown command '{}' (wait, waitstate, waitmsg, move, click, key, type, circle, "
          "flick, ui, chair, pick, state, expect, waitworld, repeat, if, end, shot, quit)",
          line_no, op);
      return false;
    }
    out.commands.push_back(std::move(cmd));
    if (end == text.size()) break;
  }
  if (!open_repeats.empty()) {
    error = std::format("line {}: repeat/if without end", out.commands[open_repeats.back()].line);
    return false;
  }
  return true;
}

bool load(const std::filesystem::path& file, Script& out, std::string& error) {
  std::ifstream in(file, std::ios::binary);
  if (!in) {
    error = "cannot open scenario file: " + file.string();
    return false;
  }
  std::stringstream buf;
  buf << in.rdbuf();
  std::string text = buf.str();
  if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
      static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
    text.erase(0, 3);  // UTF-8 BOM
  }
  if (!parse(text, out, error)) {
    error = file.filename().string() + " " + error;
    return false;
  }
  return true;
}

// ----------------------------------------------------------------------------------- runner

void Runner::fail(const Command& cmd, const std::string& why, FrameActions& out) {
  failed_ = true;
  busy_ = false;
  out.failed = true;
  out.error = std::format("line {}: '{}': {}", cmd.line, cmd.source, why);
}

void Runner::click_at(Host& host, int x, int y, platform::MouseButton b) {
  click_x_ = x;
  click_y_ = y;
  host.input().inject_cursor(x, y);
  host.input().inject_button(b, true);
}

std::uint64_t& Runner::consumed(const std::string& name) {
  for (auto& [n, c] : consumed_) {
    if (n == name) return c;
  }
  return consumed_.emplace_back(name, 0).second;
}

bool Runner::check_expect(const Command& cmd, Host& host, std::string& why) {
  switch (cmd.kind) {
    case Kind::ExpectState: {
      const int s = host.active_state();
      if (s == cmd.n) return true;
      why = std::format("active state is {}, expected {}", s, cmd.n);
      return false;
    }
    case Kind::ExpectFsm: {
      if (!probes_.fsm) {
        why = "the avatar FSM is not available yet (phase G3)";
        return false;
      }
      auto s = probes_.fsm->local_avatar_state();
      if (!s) {
        why = "there is no local avatar";
        return false;
      }
      if (*s == cmd.n) return true;
      why = std::format("avatar FSM state is {}, expected {}", *s, cmd.n);
      return false;
    }
    case Kind::ExpectUi: {
      if (!probes_.ui) {
        why = "the UI is not available yet (phase U1)";
        return false;
      }
      const bool enabled_check = cmd.n == 1;
      auto v = enabled_check ? probes_.ui->control_enabled(cmd.name) : probes_.ui->control_visible(cmd.name);
      if (!v) {
        why = std::format("no control named '{}'", cmd.name);
        return false;
      }
      if (*v == cmd.expect_visible) return true;
      why = std::format("control '{}' is {}", cmd.name,
                        enabled_check ? (*v ? "enabled" : "disabled") : (*v ? "visible" : "hidden"));
      return false;
    }
    case Kind::If:
    case Kind::WaitWorld:
    case Kind::ExpectWorld: {
      if (!probes_.world) {
        why = "the world service is not available yet (phase W2)";
        return false;
      }
      auto got = probes_.world->query(cmd.name);
      if (!got) {
        why = std::format("'{}' does not exist in the world state", cmd.name);
        return false;
      }
      const nlohmann::json want = value_of(cmd.text);
      bool ok = false;
      bool comparable = true;
      if (got->is_number() && want.is_number()) {
        ok = apply(cmd.op, got->get<double>(), want.get<double>());
      } else if (got->is_string() && want.is_string()) {
        ok = apply(cmd.op, got->get<std::string>(), want.get<std::string>());
      } else if (cmd.op == Compare::Eq || cmd.op == Compare::Ne) {
        ok = (*got == want) == (cmd.op == Compare::Eq);
      } else {
        comparable = false;
      }
      if (ok) return true;
      why = comparable ? std::format("{} is {}, expected {} {}", cmd.name, got->dump(), compare_text(cmd.op), want.dump())
                       : std::format("{} is {}: cannot compare with {} {}", cmd.name, got->dump(),
                                     compare_text(cmd.op), want.dump());
      return false;
    }
    default:
      why = "not an expect command";
      return false;
  }
}

bool Runner::start(const Command& cmd, Host& host, FrameActions& out) {
  platform::Input& in = host.input();
  std::string why;
  switch (cmd.kind) {
    case Kind::Wait:
      return cmd.frames == 0;
    case Kind::WaitState:
      return host.active_state() == cmd.n;
    case Kind::WaitMsg: {
      if (!probes_.messages) {
        fail(cmd, "message tracing is not available yet (phase W1/W2)", out);
        return false;
      }
      if (!probes_.messages->known(cmd.name)) {
        fail(cmd, std::format("unknown message name '{}'", cmd.name), out);
        return false;
      }
      return continue_busy(host, out);  // may already be there; frame counter stays 0
    }
    case Kind::WaitWorld:
      return continue_busy(host, out);
    case Kind::Move:
      in.inject_cursor(cmd.x, cmd.y);
      return false;
    case Kind::Click:
      click_at(host, cmd.x, cmd.y, cmd.button);
      return false;
    case Kind::Button:
      in.inject_button(cmd.button, cmd.key_action == Command::KeyAction::Down);
      return true;
    case Kind::Key:
      switch (cmd.key_action) {
        case Command::KeyAction::Down: in.inject_key(cmd.key, true); return true;
        case Command::KeyAction::Up: in.inject_key(cmd.key, false); return true;
        case Command::KeyAction::Tap: in.inject_key(cmd.key, true); return false;
      }
      return true;
    case Kind::Type: {
      const auto chars = utf8_chars(cmd.text);
      in.inject_text(chars.front());
      return false;
    }
    case Kind::Circle:
    case Kind::Flick:
      start_x_ = in.cursor_x();
      start_y_ = in.cursor_y();
      cur_.frame = 0;
      [[fallthrough]];
    default:
      break;
  }
  switch (cmd.kind) {
    case Kind::Circle: {
      const double t = 2.0 * std::numbers::pi * cmd.turns * 1.0 / cmd.frames;
      in.inject_cursor(static_cast<int>(std::lround(cmd.x + cmd.radius * std::cos(t))),
                       static_cast<int>(std::lround(cmd.y + cmd.radius * std::sin(t))));
      return false;
    }
    case Kind::Flick:
      in.inject_cursor(static_cast<int>(std::lround(start_x_ + cmd.x * 1.0 / cmd.frames)),
                       static_cast<int>(std::lround(start_y_ + cmd.y * 1.0 / cmd.frames)));
      return false;
    case Kind::UiClick: {
      if (!probes_.ui) {
        fail(cmd, "the UI is not available yet (phase U1)", out);
        return false;
      }
      auto p = probes_.ui->control_center(cmd.name);
      if (!p) {
        fail(cmd, std::format("no control named '{}'", cmd.name), out);
        return false;
      }
      click_at(host, p->x, p->y, cmd.button);
      out.log.push_back(std::format("Scenario: ui click {} at ({}, {})", cmd.name, p->x, p->y));
      return false;
    }
    case Kind::UiShow: {
      if (!probes_.ui) {
        fail(cmd, "the UI is not available yet (phase U1)", out);
        return false;
      }
      if (!probes_.ui->show_screen(cmd.name, why)) fail(cmd, why, out);
      return !failed_;
    }
    case Kind::UiMsg: {
      if (!probes_.ui) {
        fail(cmd, "the UI is not available yet (phase U1)", out);
        return false;
      }
      if (!probes_.ui->broadcast(cmd.msg, cmd.x, cmd.y, cmd.n, why)) fail(cmd, why, out);
      return !failed_;
    }
    case Kind::Chair: {
      if (!probes_.chairs) {
        fail(cmd, "chairs are not available yet (phase G3)", out);
        return false;
      }
      auto p = probes_.chairs->chair_screen_pos(cmd.n);
      if (!p) {
        std::string seen;  // L4c: the chairs that ARE clickable now, to pick one
        for (int i = 0, n = 0; i < 400 && n < 12; ++i) {
          if (auto q = probes_.chairs->chair_screen_pos(i)) seen += std::format(" {}@({},{})", i, q->x, q->y), ++n;
        }
        fail(cmd, std::format("no chair {} on this map (or it is off screen); on screen:{}", cmd.n, seen.empty() ? " none" : seen), out);
        return false;
      }
      click_at(host, p->x, p->y, cmd.button);
      out.log.push_back(std::format("Scenario: chair {} at ({}, {})", cmd.n, p->x, p->y));
      return false;
    }
    case Kind::State:
      host.request_state(cmd.n);
      return true;
    case Kind::Repeat:
      loops_.emplace_back(pc_ - 1, cmd.n == 0 ? -1 : cmd.n);
      return true;
    case Kind::If: {
      std::string ignored;
      // A missing value counts as false (the world has no such field yet).
      if (!check_expect(cmd, host, ignored)) pc_ = static_cast<size_t>(cmd.n) + 1;  // past its end
      return true;
    }
    case Kind::End: {
      if (cmd.n < 0) return true;  // the end of an if
      auto& [at, left] = loops_.back();
      if (left < 0 || --left > 0) {
        pc_ = at + 1;  // the first command of the block
      } else {
        loops_.pop_back();
      }
      return true;
    }
    case Kind::Front:
      if (!probes_.front) {
        fail(cmd, "the headless front end is not available", out);
        return false;
      }
      if (!probes_.front->act(cmd.text, why)) {
        fail(cmd, "front " + cmd.text + ": " + why, out);
        return false;
      }
      out.log.push_back("Scenario: front " + cmd.text);
      return true;
    case Kind::Sound:
      if (!probes_.sound) {
        fail(cmd, "sound is not available yet (phase S1)", out);
        return false;
      }
      if (!probes_.sound->act(cmd.text, why)) {
        fail(cmd, "sound " + cmd.text + ": " + why, out);
        return false;
      }
      out.log.push_back("Scenario: sound " + cmd.text);
      return true;
    case Kind::ExpectState:
    case Kind::ExpectUi:
    case Kind::ExpectWorld:
    case Kind::ExpectFsm:
      if (!check_expect(cmd, host, why)) fail(cmd, "expect failed: " + why, out);
      return !failed_;
    case Kind::Shot:
      out.shots.push_back(cmd.name);
      return true;
    case Kind::Quit:
      quit_ = true;
      out.quit = true;
      return true;
    default:
      return true;
  }
}

bool Runner::continue_busy(Host& host, FrameActions& out) {
  const Command& cmd = *cur_.cmd;
  platform::Input& in = host.input();
  const int f = cur_.frame;  // frames of this command already used
  switch (cmd.kind) {
    case Kind::Wait:
      return f >= cmd.frames;
    case Kind::Move:
      return true;  // D = 1
    case Kind::Click:
    case Kind::UiClick:
    case Kind::Chair:
      if (f == 1) {
        in.inject_button(cmd.button, false);
        return false;
      }
      return true;  // D = 2
    case Kind::Key:
      if (f == 1) {
        in.inject_key(cmd.key, false);
        return false;
      }
      return true;
    case Kind::Type: {
      const auto chars = utf8_chars(cmd.text);
      if (f < static_cast<int>(chars.size())) {
        in.inject_text(chars[static_cast<size_t>(f)]);
        return false;
      }
      return true;
    }
    case Kind::Circle: {
      if (f >= cmd.frames) return true;
      if (!cmd.name.empty() && probes_.messages && probes_.messages->count(cmd.name) > consumed(cmd.name)) {
        return true;  // Q1: `until <MessageName>` arrived
      }
      const double t = 2.0 * std::numbers::pi * cmd.turns * static_cast<double>(f + 1) / cmd.frames;
      in.inject_cursor(static_cast<int>(std::lround(cmd.x + cmd.radius * std::cos(t))),
                       static_cast<int>(std::lround(cmd.y + cmd.radius * std::sin(t))));
      return false;
    }
    case Kind::Flick: {
      if (f >= cmd.frames) return true;
      const double k = static_cast<double>(f + 1) / cmd.frames;
      in.inject_cursor(static_cast<int>(std::lround(start_x_ + cmd.x * k)),
                       static_cast<int>(std::lround(start_y_ + cmd.y * k)));
      return false;
    }
    case Kind::WaitWorld: {
      std::string why;
      if (check_expect(cmd, host, why)) return true;
      if (f >= cmd.timeout) fail(cmd, std::format("timeout after {} frames ({})", f, why), out);
      return false;
    }
    case Kind::WaitState:
      if (host.active_state() == cmd.n) return true;
      if (f >= cmd.timeout) {
        fail(cmd, std::format("timeout after {} frames (active state {})", f, host.active_state()), out);
      }
      return false;
    case Kind::WaitMsg: {
      const std::uint64_t seen = probes_.messages->count(cmd.name);
      std::uint64_t* used = &consumed(cmd.name);
      if (seen > *used) {
        *used = seen;
        return true;
      }
      if (f >= cmd.timeout) fail(cmd, std::format("timeout after {} frames", f), out);
      return false;
    }
    default:
      return true;
  }
}

FrameActions Runner::step(Host& host) {
  FrameActions out;
  while (!quit_ && !failed_) {
    if (busy_) {
      ++cur_.frame;
      if (!continue_busy(host, out)) break;  // this frame belongs to the busy command
      busy_ = false;
      if (failed_) break;
    }
    if (pc_ >= script_.commands.size()) break;
    const Command& cmd = script_.commands[pc_++];
    out.log.push_back(std::format("Scenario line {}: {} (frame {})", cmd.line, cmd.source, frame_));
    cur_ = Busy{&cmd, 0};
    if (!start(cmd, host, out)) {
      if (failed_) break;
      busy_ = true;
      break;  // the command used this frame
    }
  }
  ++frame_;
  return out;
}

FrameActions Runner::finish_after_app_quit(Host& host) {
  FrameActions out;
  if (failed_ || quit_) {
    out.failed = failed_;
    return out;
  }
  if (busy_) {
    const Command& cmd = *cur_.cmd;
    // A click/tap whose last frame (the release) already ran is complete: the release itself
    // may be what ended the game (U1: OK on the "disconnected" box -> SetState(8)).
    const bool last_frame_ran =
        ((cmd.kind == Kind::Click || cmd.kind == Kind::UiClick || cmd.kind == Kind::Chair ||
          (cmd.kind == Kind::Key && cmd.key_action == Command::KeyAction::Tap)) &&
         cur_.frame >= 1) ||
        cmd.kind == Kind::Move;
    if ((cmd.kind == Kind::WaitState && host.active_state() == cmd.n) || last_frame_ran) {
      busy_ = false;
    } else {
      fail(cmd, "the application quit while this command was still running", out);
      return out;
    }
  }
  while (pc_ < script_.commands.size()) {
    const Command& cmd = script_.commands[pc_++];
    out.log.push_back(std::format("Scenario line {}: {} (after quit)", cmd.line, cmd.source));
    std::string why;
    switch (cmd.kind) {
      case Kind::ExpectState:
      case Kind::ExpectWorld:
      case Kind::ExpectFsm:
        if (!check_expect(cmd, host, why)) {
          fail(cmd, "expect failed: " + why, out);
          return out;
        }
        break;
      case Kind::Quit:
        quit_ = true;
        out.quit = true;
        return out;
      default:
        fail(cmd, "the application quit before this command ran", out);
        return out;
    }
  }
  return out;
}

}  // namespace fc::scenario
