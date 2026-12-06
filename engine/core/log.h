// Log.txt writer with the original client's line texts and header layout.
//
// The original (FishingChamp.exe) truncates Log.txt at startup and writes:
//
//   Copyright(c) 2007 Beto Interactive Co.,Ltd.
//   Logging Started.
//   <blank>
//   Sunday, May 17, 2026        <- "%A, %B %d, %Y", day of month not padded
//   10:51:1                     <- "H:M:S", none of the fields padded
//   <blank>
//   Application Start!
//   ...
//
// and on close a footer: two blank lines, "H:M:S", "Logging Finished.", two blank lines.
// CRLF line ends. Evidence: the original client's Log.txt under
// %LOCALAPPDATA%\VirtualStore\Program Files (x86)\Gamescampus\FishingChamp, and
// LeCommon.dll LeCLogger::PrintHeader / PrintFooter
// PrintTime (sprintf "%d:%d:%d" of GetLocalTime)
// Our file is UTF-8 (the original wrote cp949); all original lines are ASCII.
#pragma once

#include <ctime>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>

namespace fc::log {

// Opens (truncates) the log file, creating parent folders, and writes the header.
// Returns false if the file cannot be opened; logging then goes to stdout only.
bool open(const std::filesystem::path& file);
// Writes the footer and closes the file.
void close();

// Path of the open log file (empty when none).
const std::filesystem::path& path();

// Also copy every line to stdout (on by default; handy for test runs).
void set_echo(bool echo);

// Writes one line (CRLF appended) and flushes.
void line(std::string_view text);

template <class... Args>
void linef(std::format_string<Args...> fmt, Args&&... args) {
  line(std::format(fmt, std::forward<Args>(args)...));
}

// The header block exactly as the original writes it, for a given local time.
std::string format_header(const std::tm& local_time);
// The footer block exactly as the original writes it.
std::string format_footer(const std::tm& local_time);

}  // namespace fc::log
