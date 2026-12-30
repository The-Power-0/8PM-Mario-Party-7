// SPDX-License-Identifier: GPL-3.0-or-later
#include "display_output.hpp"
#include "settings_config.hpp"
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "Failed: %s\n", #condition); return 1; } } while (false)
int main() {
  using namespace gp7;
  namespace fs = std::filesystem;
  DisplayOutput mode = DisplayOutput::Desktop;
  CHECK(ParseDisplayOutput("4k120", mode));
  CHECK(mode == DisplayOutput::UHD120);
  CHECK(IsRequestedMode(mode, 3840, 2160, 120.f));
  CHECK(IsRequestedMode(mode, 3840, 2160, 119.88f));
  CHECK(!IsRequestedMode(mode, 3840, 2160, 60.f));
  CHECK(!IsRequestedMode(mode, 1920, 1080, 120.f));
  CHECK(!IsRequestedMode(mode, 3840, 2160, std::numeric_limits<float>::quiet_NaN()));
  CHECK(!ParseDisplayOutput("4k240", mode));
  CHECK(ParseDisplayOutput("4k60", mode));
  CHECK(IsRequestedMode(mode, 3840, 2160, 59.94f));
  CHECK(!IsRequestedMode(mode, 3840, 2160, 120.f));
  CHECK(ParseDisplayOutput("desktop", mode));
  CHECK(!IsRequestedMode(mode, 3840, 2160, 120.f));
  const auto root = fs::temp_directory_path() /
      ("8pm-display-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  struct Cleanup { fs::path root; ~Cleanup() { std::error_code ec; fs::remove_all(root, ec); } } cleanup{root};
  fs::create_directories(root / "original");
  auto settings = LoadSettingsFromUserDir(root / "original");
  CHECK(settings.display_output == "desktop" && !settings.hd_textures && !settings.prefetch_hd_textures);
  settings.display_output = "4k120";
  settings.hd_textures = true;
  settings.prefetch_hd_textures = true;
  std::string error;
  CHECK(SaveSettingsToUserDir(root / "original", settings, &error));
  fs::rename(root / "original", root / "relocated");
  settings = LoadSettingsFromUserDir(root / "relocated");
  CHECK(settings.display_output == "4k120" && settings.hd_textures && settings.prefetch_hd_textures);
  { std::ofstream file(root / "relocated" / "config.ini"); file << "[Video]\ndisplay_output=bad\nhd_textures=false\n"; }
  settings = LoadSettingsFromUserDir(root / "relocated");
  CHECK(settings.display_output == "desktop" && !settings.hd_textures && !settings.prefetch_hd_textures);
  std::puts("4K output, fallback validation, HD texture preferences and relocation passed.");
  return 0;
}
