// Small helpers shared by the unit tests.
#pragma once

#include <windows.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <sstream>
#include <string>

namespace fc::test {

// A fresh folder under %TEMP%, deleted when the object goes away.
struct TempDir {
  std::filesystem::path path;
  TempDir() {
    std::random_device rd;
    path = std::filesystem::temp_directory_path() /
           (L"fc_test_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(rd()));
    std::filesystem::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
  }
};

// Sets an environment variable for the lifetime of the object, then restores it.
struct ScopedEnv {
  std::wstring name;
  std::optional<std::wstring> old;
  ScopedEnv(const wchar_t* n, const wchar_t* value) : name(n) {
    wchar_t buf[32768];
    DWORD len = GetEnvironmentVariableW(n, buf, 32768);
    if (len > 0 && len < 32768) old = std::wstring(buf, len);
    SetEnvironmentVariableW(n, value);
  }
  ~ScopedEnv() { SetEnvironmentVariableW(name.c_str(), old ? old->c_str() : nullptr); }
};

inline std::string read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

inline void write_file(const std::filesystem::path& p, const std::string& data) {
  std::filesystem::create_directories(p.parent_path());
  std::ofstream out(p, std::ios::binary);
  out << data;
}

}  // namespace fc::test
