#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_scancode.h>

#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>  // constants only (no dinput8.lib needed)

#include <utility>

#include "engine/platform/dik.h"

using fc::platform::dik_from_name;
using fc::platform::dik_name;
using fc::platform::sdl_scancode_to_dik;
namespace dik = fc::platform::dik;

// The acceptance check of PLAN §3 G1: SDL keys reach ported code with the DirectInput codes.
TEST_CASE("unit.dik_map", "[unit]") {
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_SPACE) == 0x39);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_LEFT) == 0xCB);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_RIGHT) == 0xCD);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_F4) == 0x3E);

  // Same through the constants and the names the scenario language uses.
  REQUIRE(dik::SPACE == DIK_SPACE);
  REQUIRE(dik::LEFT == DIK_LEFT);
  REQUIRE(dik::RIGHT == DIK_RIGHT);
  REQUIRE(dik::F4 == DIK_F4);
  REQUIRE(dik_from_name("DIK_SPACE") == 0x39);
  REQUIRE(dik_from_name("dik_left") == 0xCB);
  REQUIRE(dik_from_name("RIGHT") == 0xCD);
  REQUIRE(dik_from_name("DIK_F4") == 0x3E);
  REQUIRE(dik_name(0x39) == "DIK_SPACE");
  REQUIRE(dik_name(0x3E) == "DIK_F4");
}

// Keys the original code tests by number (R02, G5 hotkeys, strike, F4 branch, PrintScreen).
TEST_CASE("unit.dik_map.original_keys", "[unit]") {
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_LALT) == 0x38);         // IsDown(0x38)
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_PRINTSCREEN) == 0xB7);  // Pressed(0xb7)
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_T) == 0x14);            // MainGame hotkeys
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_U) == 0x16);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_P) == 0x19);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_H) == 0x23);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_L) == 0x26);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_C) == 0x2E);
}

// Every name/value in our table equals <dinput.h>.
TEST_CASE("unit.dik_map.matches_dinput_h", "[unit]") {
#define D(n) std::pair<const char*, int>{#n, DIK_##n}
  const std::pair<const char*, int> all[] = {
      D(ESCAPE), D(1), D(2), D(3), D(4), D(5), D(6), D(7), D(8), D(9), D(0), D(MINUS), D(EQUALS),
      D(BACK), D(TAB), D(Q), D(W), D(E), D(R), D(T), D(Y), D(U), D(I), D(O), D(P), D(LBRACKET),
      D(RBRACKET), D(RETURN), D(LCONTROL), D(A), D(S), D(D), D(F), D(G), D(H), D(J), D(K), D(L),
      D(SEMICOLON), D(APOSTROPHE), D(GRAVE), D(LSHIFT), D(BACKSLASH), D(Z), D(X), D(C), D(V),
      D(B), D(N), D(M), D(COMMA), D(PERIOD), D(SLASH), D(RSHIFT), D(MULTIPLY), D(LMENU),
      D(SPACE), D(CAPITAL), D(F1), D(F2), D(F3), D(F4), D(F5), D(F6), D(F7), D(F8), D(F9),
      D(F10), D(NUMLOCK), D(SCROLL), D(NUMPAD7), D(NUMPAD8), D(NUMPAD9), D(SUBTRACT),
      D(NUMPAD4), D(NUMPAD5), D(NUMPAD6), D(ADD), D(NUMPAD1), D(NUMPAD2), D(NUMPAD3),
      D(NUMPAD0), D(DECIMAL), D(OEM_102), D(F11), D(F12), D(F13), D(F14), D(F15), D(KANA),
      D(ABNT_C1), D(CONVERT), D(NOCONVERT), D(YEN), D(ABNT_C2), D(NUMPADEQUALS), D(PREVTRACK),
      D(AT), D(COLON), D(UNDERLINE), D(KANJI), D(STOP), D(AX), D(UNLABELED), D(NEXTTRACK),
      D(NUMPADENTER), D(RCONTROL), D(MUTE), D(CALCULATOR), D(PLAYPAUSE), D(MEDIASTOP),
      D(VOLUMEDOWN), D(VOLUMEUP), D(WEBHOME), D(NUMPADCOMMA), D(DIVIDE), D(SYSRQ), D(RMENU),
      D(PAUSE), D(HOME), D(UP), D(PRIOR), D(LEFT), D(RIGHT), D(END), D(DOWN), D(NEXT),
      D(INSERT), D(DELETE), D(LWIN), D(RWIN), D(APPS), D(POWER), D(SLEEP), D(WAKE),
      D(WEBSEARCH), D(WEBFAVORITES), D(WEBREFRESH), D(WEBSTOP), D(WEBFORWARD), D(WEBBACK),
      D(MYCOMPUTER), D(MAIL), D(MEDIASELECT),
      // aliases
      D(BACKSPACE), D(NUMPADSTAR), D(LALT), D(CAPSLOCK), D(NUMPADMINUS), D(NUMPADPLUS),
      D(NUMPADPERIOD), D(NUMPADSLASH), D(RALT), D(UPARROW), D(PGUP), D(LEFTARROW),
      D(RIGHTARROW), D(DOWNARROW), D(PGDN), D(CIRCUMFLEX),
  };
#undef D
  for (const auto& [name, value] : all) {
    INFO(name);
    auto got = dik_from_name(std::string("DIK_") + name);
    REQUIRE(got.has_value());
    REQUIRE(*got == value);
  }
  REQUIRE_FALSE(dik_from_name("DIK_NOT_A_KEY").has_value());
  REQUIRE(dik_name(0x00) == "DIK_0x00");
}

// The SDL table follows the physical key layout DirectInput reports (set-1 scan codes).
TEST_CASE("unit.dik_map.sdl_layout", "[unit]") {
  const char* letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
  for (int i = 0; i < 26; ++i) {
    INFO(letters[i]);
    REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_A + i) == *dik_from_name(std::string(1, letters[i])));
  }
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_1) == DIK_1);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_0) == DIK_0);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_F1) == DIK_F1);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_F10) == DIK_F10);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_F12) == DIK_F12);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_RETURN) == DIK_RETURN);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_KP_ENTER) == DIK_NUMPADENTER);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_KP_0) == DIK_NUMPAD0);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_KP_9) == DIK_NUMPAD9);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_UP) == DIK_UP);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_DOWN) == DIK_DOWN);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_PAGEUP) == DIK_PRIOR);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_RCTRL) == DIK_RCONTROL);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_RALT) == DIK_RMENU);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_ESCAPE) == DIK_ESCAPE);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_UNKNOWN) == 0);
  REQUIRE(sdl_scancode_to_dik(-1) == 0);
  REQUIRE(sdl_scancode_to_dik(SDL_SCANCODE_COUNT) == 0);

  // Win32 cross-check: the set-1 scan code Windows reports for each virtual key equals the
  // DIK code (low byte, for E0-extended keys), for keys whose VK is unambiguous
  // (arrows/Home/Delete are not: MapVirtualKey returns their numpad twins without E0).
  struct VkCase {
    int sdl;
    UINT vk;
  };
  const VkCase cases[] = {
      {SDL_SCANCODE_SPACE, VK_SPACE},   {SDL_SCANCODE_F4, VK_F4},       {SDL_SCANCODE_F10, VK_F10},
      {SDL_SCANCODE_LSHIFT, VK_LSHIFT}, {SDL_SCANCODE_TAB, VK_TAB},     {SDL_SCANCODE_ESCAPE, VK_ESCAPE},
      {SDL_SCANCODE_RCTRL, VK_RCONTROL}, {SDL_SCANCODE_RALT, VK_RMENU}, {SDL_SCANCODE_LALT, VK_LMENU},
  };
  for (const VkCase& c : cases) {
    const UINT sc = MapVirtualKeyW(c.vk, MAPVK_VK_TO_VSC_EX);
    const int expect = static_cast<int>((sc & 0xFF) | ((sc & 0xFF00) == 0xE000 ? 0x80 : 0));
    INFO("vk " << c.vk << " scan " << sc);
    REQUIRE(sdl_scancode_to_dik(c.sdl) == expect);
  }
}
