// SPDX-License-Identifier: GPL-3.0-or-later
// Diagnostic-only expectations, independent of SDL and game binaries.
#pragma once
#include "party_scene.hpp"
#include <cstdint>
#include <string>
namespace gp7::party {
struct Probe {
  int seat=-1;
  bool button=false, trigger=false;
};
inline Probe ScheduledProbe(std::uint64_t age, bool menu) {
  // Leave time for scene and roster debounce, then repeat eight distinct pulses.
  if (age<30) return {};
  const auto step=(age-30)%96;
  if (step%12>=8) return {};
  return {static_cast<int>(step/12),!menu,!menu};
}
template<class Pad>
bool MatchesProbe(const Pad& pad, int port, Probe probe, Owner owner, bool menu,
                  std::uint16_t a, std::uint16_t l, std::uint16_t r) {
  int main=128,sub=128;
  unsigned tl=0,tr=0;
  std::uint16_t bits=0;
  if (probe.seat>=0 && probe.seat/2==port) {
    const bool right=probe.seat%2!=0;
    const bool receives=owner==Owner::Split || owner==(right?Owner::Right:Owner::Left);
    if (receives) {
      if (owner!=Owner::Split || !right || menu) main=255;
      if (owner==Owner::Split && right) sub=255;
      if (probe.button) bits|=a;
      if (probe.trigger) {
        // The synthetic phone presses its left trigger, mapped to its half.
        if (owner==Owner::Split && right) { tr=255; bits|=r; }
        else { tl=255; bits|=l; }
      }
    }
  }
  return pad.isConnected && pad.stickX==main && pad.substickX==sub &&
      pad.stickY==128 && pad.substickY==128 && pad.button==bits &&
      pad.triggerLeft==tl && pad.triggerRight==tr;
}
inline bool ValidTarget(std::string_view target) {
  if (target=="menu") return true;
  if (IsBoard(target)) return true;
  if (target.size()!=7 || target[0]!='m' || target.substr(4)!="dll") return false;
  for (int i=1;i<4;++i) if (target[i]<'0' || target[i]>'9') return false;
  return true;
}
} // namespace gp7::party
