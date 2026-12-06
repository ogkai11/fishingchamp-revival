// DirectInput keyboard codes (DIK_*), so ported code keeps the original numbers.
//
// The original reads the keyboard through LeInputDI8 (DirectInput 8,
// c_dfDIKeyboard): a 256-byte state array indexed by DIK code. Ported game code tests
// keys by these codes (e.g. Space 0x39 in the strike check, Alt 0x38 in the
// F4 branch of FLApp::Run, PrintScreen 0xB7). The values below are
// the ones from the Windows SDK <dinput.h>; unit.dik_map checks them against that header.
//
// SDL3 reports keys by USB-HID scancode. sdl_scancode_to_dik() maps them to the DIK
// code DirectInput would report for the same physical key (layout independent, like
// DirectInput itself).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace fc::platform {

using Dik = std::uint8_t;

namespace dik {
inline constexpr Dik ESCAPE = 0x01, K1 = 0x02, K2 = 0x03, K3 = 0x04, K4 = 0x05, K5 = 0x06, K6 = 0x07,
                     K7 = 0x08, K8 = 0x09, K9 = 0x0A, K0 = 0x0B, MINUS = 0x0C, EQUALS = 0x0D, BACK = 0x0E,
                     TAB = 0x0F, Q = 0x10, W = 0x11, E = 0x12, R = 0x13, T = 0x14, Y = 0x15, U = 0x16,
                     I = 0x17, O = 0x18, P = 0x19, LBRACKET = 0x1A, RBRACKET = 0x1B, RETURN = 0x1C,
                     LCONTROL = 0x1D, A = 0x1E, S = 0x1F, D = 0x20, F = 0x21, G = 0x22, H = 0x23, J = 0x24,
                     K = 0x25, L = 0x26, SEMICOLON = 0x27, APOSTROPHE = 0x28, GRAVE = 0x29, LSHIFT = 0x2A,
                     BACKSLASH = 0x2B, Z = 0x2C, X = 0x2D, C = 0x2E, V = 0x2F, B = 0x30, N = 0x31, M = 0x32,
                     COMMA = 0x33, PERIOD = 0x34, SLASH = 0x35, RSHIFT = 0x36, MULTIPLY = 0x37, LMENU = 0x38,
                     SPACE = 0x39, CAPITAL = 0x3A, F1 = 0x3B, F2 = 0x3C, F3 = 0x3D, F4 = 0x3E, F5 = 0x3F,
                     F6 = 0x40, F7 = 0x41, F8 = 0x42, F9 = 0x43, F10 = 0x44, NUMLOCK = 0x45, SCROLL = 0x46,
                     NUMPAD7 = 0x47, NUMPAD8 = 0x48, NUMPAD9 = 0x49, SUBTRACT = 0x4A, NUMPAD4 = 0x4B,
                     NUMPAD5 = 0x4C, NUMPAD6 = 0x4D, ADD = 0x4E, NUMPAD1 = 0x4F, NUMPAD2 = 0x50,
                     NUMPAD3 = 0x51, NUMPAD0 = 0x52, DECIMAL = 0x53, OEM_102 = 0x56, F11 = 0x57, F12 = 0x58,
                     F13 = 0x64, F14 = 0x65, F15 = 0x66, KANA = 0x70, ABNT_C1 = 0x73, CONVERT = 0x79,
                     NOCONVERT = 0x7B, YEN = 0x7D, ABNT_C2 = 0x7E, NUMPADEQUALS = 0x8D, PREVTRACK = 0x90,
                     AT = 0x91, COLON = 0x92, UNDERLINE = 0x93, KANJI = 0x94, STOP = 0x95, AX = 0x96,
                     UNLABELED = 0x97, NEXTTRACK = 0x99, NUMPADENTER = 0x9C, RCONTROL = 0x9D, MUTE = 0xA0,
                     CALCULATOR = 0xA1, PLAYPAUSE = 0xA2, MEDIASTOP = 0xA4, VOLUMEDOWN = 0xAE,
                     VOLUMEUP = 0xB0, WEBHOME = 0xB2, NUMPADCOMMA = 0xB3, DIVIDE = 0xB5, SYSRQ = 0xB7,
                     RMENU = 0xB8, PAUSE = 0xC5, HOME = 0xC7, UP = 0xC8, PRIOR = 0xC9, LEFT = 0xCB,
                     RIGHT = 0xCD, END = 0xCF, DOWN = 0xD0, NEXT = 0xD1, INSERT = 0xD2, DELETE_ = 0xD3,
                     LWIN = 0xDB, RWIN = 0xDC, APPS = 0xDD, POWER = 0xDE, SLEEP = 0xDF, WAKE = 0xE3,
                     WEBSEARCH = 0xE5, WEBFAVORITES = 0xE6, WEBREFRESH = 0xE7, WEBSTOP = 0xE8,
                     WEBFORWARD = 0xE9, WEBBACK = 0xEA, MYCOMPUTER = 0xEB, MAIL = 0xEC, MEDIASELECT = 0xED;
}  // namespace dik

// "DIK_SPACE" (or "SPACE", any letter case, including the <dinput.h> aliases such as
// DIK_LALT, DIK_PGUP, DIK_UPARROW) -> 0x39. nullopt for unknown names.
std::optional<Dik> dik_from_name(std::string_view name);

// 0x39 -> "DIK_SPACE" (the primary <dinput.h> name), or "DIK_0x??" for unnamed codes.
std::string dik_name(Dik code);

// SDL_Scancode (as int, to keep SDL out of this header) -> DIK code; 0 when DirectInput
// has no code for that key.
Dik sdl_scancode_to_dik(int sdl_scancode);

}  // namespace fc::platform
