#include <catch2/catch_test_macros.hpp>

#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "test_support.h"

using fc::config::Source;

TEST_CASE("unit.config.game_dir_resolution_order", "[unit]") {
  fc::test::TempDir tmp;
  const auto exe_dir = tmp.path / L"exe";
  const auto from_json = tmp.path / L"json_game";
  const auto from_env = tmp.path / L"env_game";
  const auto from_cli = tmp.path / L"cli_game";
  fc::test::write_file(exe_dir / L"fishingchamp.json",
                       "{ // comments are allowed\n \"game_dir\": \"" +
                           from_json.generic_string() + "\" }");
  // Make the CLI folder look like a real install.
  fc::test::write_file(from_cli / L"Models" / L"NGR.IGD", "x");

  SECTION("command line wins over everything") {
    fc::test::ScopedEnv env(L"FC_GAME_DIR", from_env.c_str());
    auto r = fc::config::resolve_game_dir(from_cli, exe_dir);
    REQUIRE(r.source == Source::CommandLine);
    REQUIRE(r.path == from_cli);
    REQUIRE(r.looks_valid);
  }
  SECTION("environment wins over the json file") {
    fc::test::ScopedEnv env(L"FC_GAME_DIR", from_env.c_str());
    auto r = fc::config::resolve_game_dir(std::nullopt, exe_dir);
    REQUIRE(r.source == Source::Environment);
    REQUIRE(r.path == from_env);
    REQUIRE_FALSE(r.looks_valid);
  }
  SECTION("json file next to the exe") {
    fc::test::ScopedEnv env(L"FC_GAME_DIR", nullptr);
    auto r = fc::config::resolve_game_dir(std::nullopt, exe_dir);
    REQUIRE(r.source == Source::ConfigFile);
    REQUIRE(std::filesystem::path(r.path).lexically_normal() == from_json.lexically_normal());
  }
  SECTION("default install path last") {
    fc::test::ScopedEnv env(L"FC_GAME_DIR", nullptr);
    auto r = fc::config::resolve_game_dir(std::nullopt, tmp.path / L"no_json_here");
    REQUIRE(r.source == Source::Default);
    REQUIRE(r.path == std::filesystem::path(fc::paths::kDefaultGameDir));
  }
}

TEST_CASE("unit.config.bad_json_is_ignored", "[unit]") {
  fc::test::TempDir tmp;
  fc::test::write_file(tmp.path / L"fishingchamp.json", "{ not json");
  REQUIRE_FALSE(fc::config::read_game_dir_from_json(tmp.path / L"fishingchamp.json"));
  fc::test::write_file(tmp.path / L"fishingchamp.json", "{\"game_dir\": 5}");
  REQUIRE_FALSE(fc::config::read_game_dir_from_json(tmp.path / L"fishingchamp.json"));
}

TEST_CASE("unit.config.profile_dir_resolution", "[unit]") {
  fc::test::TempDir tmp;
  {
    fc::test::ScopedEnv env(L"FC_PROFILE_DIR", (tmp.path / L"env").c_str());
    REQUIRE(fc::config::resolve_profile_dir(tmp.path / L"cli") == tmp.path / L"cli");
    REQUIRE(fc::config::resolve_profile_dir(std::nullopt) == tmp.path / L"env");
  }
  fc::test::ScopedEnv env(L"FC_PROFILE_DIR", nullptr);
  REQUIRE(fc::config::resolve_profile_dir(std::nullopt) == fc::paths::default_profile_dir());
  REQUIRE(fc::paths::default_profile_dir().filename() == L"FishingChampRewrite");
}
