#include "engine/platform/dik.h"

#include <SDL3/SDL_scancode.h>

#include <array>
#include <format>

namespace fc::platform {
namespace {

struct NamedDik {
  const char* name;  // without the "DIK_" prefix, upper case
  Dik code;
};

// Primary names first (dik_name() returns the first name listed for a code), then the
// <dinput.h> aliases.
constexpr NamedDik kNames[] = {
    {"ESCAPE", 0x01}, {"1", 0x02}, {"2", 0x03}, {"3", 0x04}, {"4", 0x05}, {"5", 0x06},
    {"6", 0x07}, {"7", 0x08}, {"8", 0x09}, {"9", 0x0A}, {"0", 0x0B}, {"MINUS", 0x0C},
    {"EQUALS", 0x0D}, {"BACK", 0x0E}, {"TAB", 0x0F}, {"Q", 0x10}, {"W", 0x11}, {"E", 0x12},
    {"R", 0x13}, {"T", 0x14}, {"Y", 0x15}, {"U", 0x16}, {"I", 0x17}, {"O", 0x18}, {"P", 0x19},
    {"LBRACKET", 0x1A}, {"RBRACKET", 0x1B}, {"RETURN", 0x1C}, {"LCONTROL", 0x1D}, {"A", 0x1E},
    {"S", 0x1F}, {"D", 0x20}, {"F", 0x21}, {"G", 0x22}, {"H", 0x23}, {"J", 0x24}, {"K", 0x25},
    {"L", 0x26}, {"SEMICOLON", 0x27}, {"APOSTROPHE", 0x28}, {"GRAVE", 0x29}, {"LSHIFT", 0x2A},
    {"BACKSLASH", 0x2B}, {"Z", 0x2C}, {"X", 0x2D}, {"C", 0x2E}, {"V", 0x2F}, {"B", 0x30},
    {"N", 0x31}, {"M", 0x32}, {"COMMA", 0x33}, {"PERIOD", 0x34}, {"SLASH", 0x35},
    {"RSHIFT", 0x36}, {"MULTIPLY", 0x37}, {"LMENU", 0x38}, {"SPACE", 0x39}, {"CAPITAL", 0x3A},
    {"F1", 0x3B}, {"F2", 0x3C}, {"F3", 0x3D}, {"F4", 0x3E}, {"F5", 0x3F}, {"F6", 0x40},
    {"F7", 0x41}, {"F8", 0x42}, {"F9", 0x43}, {"F10", 0x44}, {"NUMLOCK", 0x45}, {"SCROLL", 0x46},
    {"NUMPAD7", 0x47}, {"NUMPAD8", 0x48}, {"NUMPAD9", 0x49}, {"SUBTRACT", 0x4A},
    {"NUMPAD4", 0x4B}, {"NUMPAD5", 0x4C}, {"NUMPAD6", 0x4D}, {"ADD", 0x4E}, {"NUMPAD1", 0x4F},
    {"NUMPAD2", 0x50}, {"NUMPAD3", 0x51}, {"NUMPAD0", 0x52}, {"DECIMAL", 0x53},
    {"OEM_102", 0x56}, {"F11", 0x57}, {"F12", 0x58}, {"F13", 0x64}, {"F14", 0x65},
    {"F15", 0x66}, {"KANA", 0x70}, {"ABNT_C1", 0x73}, {"CONVERT", 0x79}, {"NOCONVERT", 0x7B},
    {"YEN", 0x7D}, {"ABNT_C2", 0x7E}, {"NUMPADEQUALS", 0x8D}, {"PREVTRACK", 0x90}, {"AT", 0x91},
    {"COLON", 0x92}, {"UNDERLINE", 0x93}, {"KANJI", 0x94}, {"STOP", 0x95}, {"AX", 0x96},
    {"UNLABELED", 0x97}, {"NEXTTRACK", 0x99}, {"NUMPADENTER", 0x9C}, {"RCONTROL", 0x9D},
    {"MUTE", 0xA0}, {"CALCULATOR", 0xA1}, {"PLAYPAUSE", 0xA2}, {"MEDIASTOP", 0xA4},
    {"VOLUMEDOWN", 0xAE}, {"VOLUMEUP", 0xB0}, {"WEBHOME", 0xB2}, {"NUMPADCOMMA", 0xB3},
    {"DIVIDE", 0xB5}, {"SYSRQ", 0xB7}, {"RMENU", 0xB8}, {"PAUSE", 0xC5}, {"HOME", 0xC7},
    {"UP", 0xC8}, {"PRIOR", 0xC9}, {"LEFT", 0xCB}, {"RIGHT", 0xCD}, {"END", 0xCF},
    {"DOWN", 0xD0}, {"NEXT", 0xD1}, {"INSERT", 0xD2}, {"DELETE", 0xD3}, {"LWIN", 0xDB},
    {"RWIN", 0xDC}, {"APPS", 0xDD}, {"POWER", 0xDE}, {"SLEEP", 0xDF}, {"WAKE", 0xE3},
    {"WEBSEARCH", 0xE5}, {"WEBFAVORITES", 0xE6}, {"WEBREFRESH", 0xE7}, {"WEBSTOP", 0xE8},
    {"WEBFORWARD", 0xE9}, {"WEBBACK", 0xEA}, {"MYCOMPUTER", 0xEB}, {"MAIL", 0xEC},
    {"MEDIASELECT", 0xED},
    // <dinput.h> aliases ("alternate names for keys")
    {"BACKSPACE", 0x0E}, {"NUMPADSTAR", 0x37}, {"LALT", 0x38}, {"CAPSLOCK", 0x3A},
    {"NUMPADMINUS", 0x4A}, {"NUMPADPLUS", 0x4E}, {"NUMPADPERIOD", 0x53}, {"NUMPADSLASH", 0xB5},
    {"RALT", 0xB8}, {"UPARROW", 0xC8}, {"PGUP", 0xC9}, {"LEFTARROW", 0xCB}, {"RIGHTARROW", 0xCD},
    {"DOWNARROW", 0xD0}, {"PGDN", 0xD1}, {"CIRCUMFLEX", 0x90},
};

char upper(char c) { return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c; }

bool iequals(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (upper(a[i]) != upper(b[i])) return false;
  }
  return true;
}

// SDL3 scancode -> DIK, by physical key position (both follow the PC/AT set-1 layout).
std::array<Dik, SDL_SCANCODE_COUNT> build_sdl_table() {
  std::array<Dik, SDL_SCANCODE_COUNT> t{};
  auto set = [&](SDL_Scancode sc, Dik d) { t[static_cast<size_t>(sc)] = d; };
  const Dik letters[26] = {dik::A, dik::B, dik::C, dik::D, dik::E, dik::F, dik::G, dik::H, dik::I,
                           dik::J, dik::K, dik::L, dik::M, dik::N, dik::O, dik::P, dik::Q, dik::R,
                           dik::S, dik::T, dik::U, dik::V, dik::W, dik::X, dik::Y, dik::Z};
  for (int i = 0; i < 26; ++i) set(static_cast<SDL_Scancode>(SDL_SCANCODE_A + i), letters[i]);
  // SDL: 1..9 then 0; DIK: 1..9 = 0x02..0x0A, 0 = 0x0B
  for (int i = 0; i < 10; ++i) set(static_cast<SDL_Scancode>(SDL_SCANCODE_1 + i), static_cast<Dik>(0x02 + i));
  set(SDL_SCANCODE_RETURN, dik::RETURN);
  set(SDL_SCANCODE_ESCAPE, dik::ESCAPE);
  set(SDL_SCANCODE_BACKSPACE, dik::BACK);
  set(SDL_SCANCODE_TAB, dik::TAB);
  set(SDL_SCANCODE_SPACE, dik::SPACE);
  set(SDL_SCANCODE_MINUS, dik::MINUS);
  set(SDL_SCANCODE_EQUALS, dik::EQUALS);
  set(SDL_SCANCODE_LEFTBRACKET, dik::LBRACKET);
  set(SDL_SCANCODE_RIGHTBRACKET, dik::RBRACKET);
  set(SDL_SCANCODE_BACKSLASH, dik::BACKSLASH);
  set(SDL_SCANCODE_NONUSHASH, dik::BACKSLASH);  // same set-1 code 0x2B on ISO keyboards
  set(SDL_SCANCODE_SEMICOLON, dik::SEMICOLON);
  set(SDL_SCANCODE_APOSTROPHE, dik::APOSTROPHE);
  set(SDL_SCANCODE_GRAVE, dik::GRAVE);
  set(SDL_SCANCODE_COMMA, dik::COMMA);
  set(SDL_SCANCODE_PERIOD, dik::PERIOD);
  set(SDL_SCANCODE_SLASH, dik::SLASH);
  set(SDL_SCANCODE_CAPSLOCK, dik::CAPITAL);
  const Dik f1_10[10] = {dik::F1, dik::F2, dik::F3, dik::F4, dik::F5,
                         dik::F6, dik::F7, dik::F8, dik::F9, dik::F10};
  for (int i = 0; i < 10; ++i) set(static_cast<SDL_Scancode>(SDL_SCANCODE_F1 + i), f1_10[i]);
  set(SDL_SCANCODE_F11, dik::F11);
  set(SDL_SCANCODE_F12, dik::F12);
  set(SDL_SCANCODE_F13, dik::F13);
  set(SDL_SCANCODE_F14, dik::F14);
  set(SDL_SCANCODE_F15, dik::F15);
  set(SDL_SCANCODE_PRINTSCREEN, dik::SYSRQ);
  set(SDL_SCANCODE_SYSREQ, dik::SYSRQ);
  set(SDL_SCANCODE_SCROLLLOCK, dik::SCROLL);
  set(SDL_SCANCODE_PAUSE, dik::PAUSE);
  set(SDL_SCANCODE_INSERT, dik::INSERT);
  set(SDL_SCANCODE_HOME, dik::HOME);
  set(SDL_SCANCODE_PAGEUP, dik::PRIOR);
  set(SDL_SCANCODE_DELETE, dik::DELETE_);
  set(SDL_SCANCODE_END, dik::END);
  set(SDL_SCANCODE_PAGEDOWN, dik::NEXT);
  set(SDL_SCANCODE_RIGHT, dik::RIGHT);
  set(SDL_SCANCODE_LEFT, dik::LEFT);
  set(SDL_SCANCODE_DOWN, dik::DOWN);
  set(SDL_SCANCODE_UP, dik::UP);
  set(SDL_SCANCODE_NUMLOCKCLEAR, dik::NUMLOCK);
  set(SDL_SCANCODE_KP_DIVIDE, dik::DIVIDE);
  set(SDL_SCANCODE_KP_MULTIPLY, dik::MULTIPLY);
  set(SDL_SCANCODE_KP_MINUS, dik::SUBTRACT);
  set(SDL_SCANCODE_KP_PLUS, dik::ADD);
  set(SDL_SCANCODE_KP_ENTER, dik::NUMPADENTER);
  const Dik kp1_9[9] = {dik::NUMPAD1, dik::NUMPAD2, dik::NUMPAD3, dik::NUMPAD4, dik::NUMPAD5,
                        dik::NUMPAD6, dik::NUMPAD7, dik::NUMPAD8, dik::NUMPAD9};
  for (int i = 0; i < 9; ++i) set(static_cast<SDL_Scancode>(SDL_SCANCODE_KP_1 + i), kp1_9[i]);
  set(SDL_SCANCODE_KP_0, dik::NUMPAD0);
  set(SDL_SCANCODE_KP_PERIOD, dik::DECIMAL);
  set(SDL_SCANCODE_KP_EQUALS, dik::NUMPADEQUALS);
  set(SDL_SCANCODE_KP_COMMA, dik::NUMPADCOMMA);
  set(SDL_SCANCODE_NONUSBACKSLASH, dik::OEM_102);
  set(SDL_SCANCODE_APPLICATION, dik::APPS);
  set(SDL_SCANCODE_POWER, dik::POWER);
  set(SDL_SCANCODE_SLEEP, dik::SLEEP);
  set(SDL_SCANCODE_WAKE, dik::WAKE);
  set(SDL_SCANCODE_INTERNATIONAL1, dik::ABNT_C1);   // set-1 0x73 (JIS "Ro" / ABNT "/?")
  set(SDL_SCANCODE_INTERNATIONAL2, dik::KANA);      // set-1 0x70
  set(SDL_SCANCODE_INTERNATIONAL3, dik::YEN);       // set-1 0x7D
  set(SDL_SCANCODE_INTERNATIONAL4, dik::CONVERT);   // set-1 0x79
  set(SDL_SCANCODE_INTERNATIONAL5, dik::NOCONVERT); // set-1 0x7B
  set(SDL_SCANCODE_LCTRL, dik::LCONTROL);
  set(SDL_SCANCODE_LSHIFT, dik::LSHIFT);
  set(SDL_SCANCODE_LALT, dik::LMENU);
  set(SDL_SCANCODE_LGUI, dik::LWIN);
  set(SDL_SCANCODE_RCTRL, dik::RCONTROL);
  set(SDL_SCANCODE_RSHIFT, dik::RSHIFT);
  set(SDL_SCANCODE_RALT, dik::RMENU);
  set(SDL_SCANCODE_RGUI, dik::RWIN);
  set(SDL_SCANCODE_MUTE, dik::MUTE);
  set(SDL_SCANCODE_VOLUMEUP, dik::VOLUMEUP);
  set(SDL_SCANCODE_VOLUMEDOWN, dik::VOLUMEDOWN);
  set(SDL_SCANCODE_MEDIA_NEXT_TRACK, dik::NEXTTRACK);
  set(SDL_SCANCODE_MEDIA_PREVIOUS_TRACK, dik::PREVTRACK);
  set(SDL_SCANCODE_MEDIA_STOP, dik::MEDIASTOP);
  set(SDL_SCANCODE_MEDIA_PLAY_PAUSE, dik::PLAYPAUSE);
  set(SDL_SCANCODE_MEDIA_SELECT, dik::MEDIASELECT);
  set(SDL_SCANCODE_AC_SEARCH, dik::WEBSEARCH);
  set(SDL_SCANCODE_AC_HOME, dik::WEBHOME);
  set(SDL_SCANCODE_AC_BACK, dik::WEBBACK);
  set(SDL_SCANCODE_AC_FORWARD, dik::WEBFORWARD);
  set(SDL_SCANCODE_AC_STOP, dik::WEBSTOP);
  set(SDL_SCANCODE_AC_REFRESH, dik::WEBREFRESH);
  set(SDL_SCANCODE_AC_BOOKMARKS, dik::WEBFAVORITES);
  return t;
}

}  // namespace

std::optional<Dik> dik_from_name(std::string_view name) {
  if (name.size() > 4 && iequals(name.substr(0, 4), "DIK_")) name.remove_prefix(4);
  for (const NamedDik& n : kNames) {
    if (iequals(name, n.name)) return n.code;
  }
  return std::nullopt;
}

std::string dik_name(Dik code) {
  for (const NamedDik& n : kNames) {
    if (n.code == code) return std::string("DIK_") + n.name;
  }
  return std::format("DIK_0x{:02X}", code);
}

Dik sdl_scancode_to_dik(int sdl_scancode) {
  static const std::array<Dik, SDL_SCANCODE_COUNT> table = build_sdl_table();
  if (sdl_scancode < 0 || sdl_scancode >= static_cast<int>(table.size())) return 0;
  return table[static_cast<size_t>(sdl_scancode)];
}

}  // namespace fc::platform
