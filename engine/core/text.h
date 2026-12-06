// Text encodings. The original game stores all text (FOB/TXT tables, MPD strings,
// chat) as Korean code page 949 (Unified Hangul Code, a superset of EUC-KR).
// Inside the rewrite every string is UTF-8; convert at the asset/protocol edge.
#pragma once

#include <string>
#include <string_view>

namespace fc::text {

// cp949 bytes -> UTF-8. Invalid bytes become U+FFFD (Windows' default behaviour).
std::string cp949_to_utf8(std::string_view cp949);

// UTF-8 -> cp949 bytes. Characters cp949 cannot represent become '?'.
std::string utf8_to_cp949(std::string_view utf8);

// UTF-8 <-> UTF-16 (for Win32 wide APIs and std::filesystem::path).
std::wstring utf8_to_wide(std::string_view utf8);
std::string wide_to_utf8(std::wstring_view wide);

// cp949 bytes are ASCII-compatible; 0x81..0xFE starts a two-byte character.
constexpr bool cp949_is_lead_byte(unsigned char b) { return b >= 0x81 && b <= 0xFE; }

}  // namespace fc::text
