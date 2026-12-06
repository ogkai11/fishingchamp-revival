// Tests that read the REAL original install. Label "assets": these FAIL (never skip) when the
// game folder is missing, so a broken environment cannot pass silently.
#include <catch2/catch_test_macros.hpp>

#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"

TEST_CASE("assets.game_dir_found", "[assets]") {
  const auto game = fc::config::resolve_game_dir(std::nullopt, fc::paths::exe_dir());
  INFO("game folder: " << fc::text::wide_to_utf8(game.path.wstring()) << " via "
                       << fc::config::to_string(game.source));
  const auto ngr = game.path / L"Models" / L"NGR.IGD";
  REQUIRE(std::filesystem::is_regular_file(ngr));
  REQUIRE(game.looks_valid);
  // NGR.IGD holds every *.FOB data table; size of the installed 2007 build.
  REQUIRE(std::filesystem::file_size(ngr) == 1670132u);
}
