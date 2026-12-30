// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>
#include <string_view>
namespace gp7 {
// Host display mode only. Never changes guest retrace timing.
enum class DisplayOutput { Desktop, UHD60, UHD120 };
inline bool ParseDisplayOutput(std::string_view s, DisplayOutput& output) {
  if (s=="desktop") output=DisplayOutput::Desktop;
  else if (s=="4k60") output=DisplayOutput::UHD60;
  else if (s=="4k120") output=DisplayOutput::UHD120;
  else return false;
  return true;
}
inline const char* DisplayOutputName(DisplayOutput output) {
  switch (output) {
  case DisplayOutput::UHD60: return "4k60";
  case DisplayOutput::UHD120: return "4k120";
  default: return "desktop";
  }
}
inline float TargetRefresh(DisplayOutput output) {
  return output==DisplayOutput::UHD120 ? 120.f : output==DisplayOutput::UHD60 ? 60.f : 0.f;
}
inline bool IsRequestedMode(DisplayOutput output, int width, int height, float hz) {
  return output!=DisplayOutput::Desktop && width==3840 && height==2160 &&
         std::isfinite(hz) && std::abs(hz-TargetRefresh(output))<=0.25f;
}
} // namespace gp7
