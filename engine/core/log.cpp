#include "engine/core/log.h"

#include <cstdio>
#include <mutex>

namespace fc::log {
namespace {

std::mutex g_mutex;
std::FILE* g_file = nullptr;
std::filesystem::path g_path;
bool g_echo = true;

constexpr const char* kDays[] = {"Sunday",   "Monday", "Tuesday", "Wednesday",
                                 "Thursday", "Friday", "Saturday"};
constexpr const char* kMonths[] = {"January", "February", "March",     "April",
                                   "May",     "June",     "July",      "August",
                                   "September", "October", "November", "December"};

void write_raw(std::string_view text) {
  if (g_file) {
    std::fwrite(text.data(), 1, text.size(), g_file);
    std::fflush(g_file);
  }
  if (g_echo) {
    // stdout is in text mode (it turns \n into CRLF itself), so drop the CRs.
    std::string plain;
    plain.reserve(text.size());
    for (char c : text)
      if (c != '\r') plain.push_back(c);
    std::fwrite(plain.data(), 1, plain.size(), stdout);
    std::fflush(stdout);
  }
}

}  // namespace

std::string format_header(const std::tm& t) {
  const char* day = (t.tm_wday >= 0 && t.tm_wday < 7) ? kDays[t.tm_wday] : "?";
  const char* month = (t.tm_mon >= 0 && t.tm_mon < 12) ? kMonths[t.tm_mon] : "?";
  return std::format(
      "Copyright(c) 2007 Beto Interactive Co.,Ltd.\r\n"
      "Logging Started.\r\n"
      "\r\n"
      "{}, {} {}, {}\r\n"
      "{}:{}:{}\r\n"
      "\r\n",
      day, month, t.tm_mday, t.tm_year + 1900, t.tm_hour, t.tm_min, t.tm_sec);
}

std::string format_footer(const std::tm& t) {
  return std::format("\r\n\r\n{}:{}:{}\r\nLogging Finished.\r\n\r\n\r\n", t.tm_hour, t.tm_min,
                     t.tm_sec);
}

namespace {
std::tm local_now() {
  std::time_t now = std::time(nullptr);
  std::tm local{};
  localtime_s(&local, &now);
  return local;
}
}  // namespace

bool open(const std::filesystem::path& file) {
  std::lock_guard lock(g_mutex);
  if (g_file) {
    std::fclose(g_file);
    g_file = nullptr;
  }
  std::error_code ec;
  if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
  g_file = _wfopen(file.c_str(), L"wb");
  g_path = g_file ? file : std::filesystem::path{};

  write_raw(format_header(local_now()));
  return g_file != nullptr;
}

void close() {
  std::lock_guard lock(g_mutex);
  if (g_file) {
    write_raw(format_footer(local_now()));
    std::fclose(g_file);
    g_file = nullptr;
  }
  g_path.clear();
}

const std::filesystem::path& path() { return g_path; }

void set_echo(bool echo) {
  std::lock_guard lock(g_mutex);
  g_echo = echo;
}

void line(std::string_view text) {
  std::lock_guard lock(g_mutex);
  std::string out;
  out.reserve(text.size() + 2);
  out.append(text);
  out.append("\r\n");
  write_raw(out);
}

}  // namespace fc::log
