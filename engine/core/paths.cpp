#include "engine/core/paths.h"

#include <windows.h>

#include <string>

namespace fc::paths {

std::filesystem::path exe_dir() {
  std::wstring buf(MAX_PATH, L'\0');
  for (;;) {
    DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    if (n == 0) return std::filesystem::current_path();
    if (n < buf.size()) {
      buf.resize(n);
      break;
    }
    buf.resize(buf.size() * 2);
  }
  return std::filesystem::path(buf).parent_path();
}

std::filesystem::path local_app_data() {
  wchar_t buf[32768];
  DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, static_cast<DWORD>(std::size(buf)));
  if (n > 0 && n < std::size(buf)) return std::filesystem::path(buf);
  return std::filesystem::temp_directory_path();
}

std::filesystem::path default_profile_dir() { return local_app_data() / L"FishingChampRewrite"; }

}  // namespace fc::paths
