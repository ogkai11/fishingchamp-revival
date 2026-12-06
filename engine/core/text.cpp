#include "engine/core/text.h"

#include <windows.h>

namespace fc::text {
namespace {

constexpr UINT kCp949 = 949;

std::wstring to_wide(UINT codepage, std::string_view in) {
  if (in.empty()) return {};
  int n = MultiByteToWideChar(codepage, 0, in.data(), static_cast<int>(in.size()), nullptr, 0);
  if (n <= 0) return {};
  std::wstring out(static_cast<size_t>(n), L'\0');
  MultiByteToWideChar(codepage, 0, in.data(), static_cast<int>(in.size()), out.data(), n);
  return out;
}

std::string from_wide(UINT codepage, std::wstring_view in) {
  if (in.empty()) return {};
  // WC_NO_BEST_FIT_CHARS keeps the conversion honest: no silent look-alike substitutions.
  DWORD flags = (codepage == CP_UTF8) ? 0 : WC_NO_BEST_FIT_CHARS;
  int n = WideCharToMultiByte(codepage, flags, in.data(), static_cast<int>(in.size()), nullptr, 0,
                              nullptr, nullptr);
  if (n <= 0) return {};
  std::string out(static_cast<size_t>(n), '\0');
  WideCharToMultiByte(codepage, flags, in.data(), static_cast<int>(in.size()), out.data(), n,
                      nullptr, nullptr);
  return out;
}

}  // namespace

std::string cp949_to_utf8(std::string_view cp949) { return from_wide(CP_UTF8, to_wide(kCp949, cp949)); }

std::string utf8_to_cp949(std::string_view utf8) { return from_wide(kCp949, to_wide(CP_UTF8, utf8)); }

std::wstring utf8_to_wide(std::string_view utf8) { return to_wide(CP_UTF8, utf8); }

std::string wide_to_utf8(std::wstring_view wide) { return from_wide(CP_UTF8, wide); }

}  // namespace fc::text
