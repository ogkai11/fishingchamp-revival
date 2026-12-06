// What a table loader reports: the original Log.txt lines it would have written, and errors.
//
// Loaders never write to the log themselves (fc_dump prints JSON on stdout, tests run without a
// log file). The caller forwards `lines` to fc::log in the original order, e.g. the startup
// sequence "CHARACTER DATA READ OK!!", "FISH DATA READ OK!!", ... (original Log.txt).
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace fc::data {

struct LoadLog {
  std::vector<std::string> lines;   // Log.txt texts the original prints (success and failure)
  std::vector<std::string> errors;  // failures only, with the source location of the original

  void line(std::string text) { lines.push_back(std::move(text)); }
  // A failure. `where` names the original source location ("FLItemManager.cpp:0xF5", the
  // PrintErrTag arguments) or the address. When the original also prints a message, the
  // loader adds it with line() as well.
  void error(std::string where, std::string text) { errors.push_back(where + ": " + text); }
  bool ok() const { return errors.empty(); }
};

}  // namespace fc::data
