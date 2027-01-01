// SPDX-License-Identifier: GPL-3.0-or-later
// Read-only, region-aware overlay identification. No changes to guest RAM or timing.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include "party_input.hpp"
#include "party_participants.hpp"

namespace gp7::party {
enum class SceneMode { Unknown, Menu, Split, Standard };
struct Scene {
  int overlay = -1;
  SceneMode mode = SceneMode::Unknown;
  std::string name;
  bool operator==(const Scene&) const = default;
};

inline SceneMode ClassifyOverlay(std::string_view name) {
  // Native eight-player minigame overlay numbers, cross-checked against the
  // public debug menu and the retail list of 12 eight-player games.
  constexpr std::array<int, 12> eight = {707,777,778,779,780,781,782,783,784,789,790,791};
  if (name.size() == 7 && name[0] == 'm' && name.substr(4) == "dll" &&
      name[1] >= '0' && name[1] <= '9' && name[2] >= '0' && name[2] <= '9' &&
      name[3] >= '0' && name[3] <= '9') {
    const int id = (name[1]-'0')*100 + (name[2]-'0')*10 + name[3]-'0';
    if (std::find(eight.begin(), eight.end(), id) != eight.end())
      return SceneMode::Split;
    // Only numbered retail minigames (not the unused, extra test or board-space
    // overlays) switch to a single full pad. Anything uncertain retains split.
    if (id >= 701 && id <= 791 && id != 718 && id != 785 && id != 786 && id != 787)
      return SceneMode::Standard;
  }
  constexpr std::array<std::string_view, 8> front_end = {
      "bootdll", "bootmp7dll", "fileseldll", "selmenudll", "mdsel7dll",
      "bdresultdll", "resultdll", "resultsdll"};
  if (std::find(front_end.begin(), front_end.end(), name) != front_end.end())
    return SceneMode::Menu;
  // Board, instructions and other control-sensitive overlays retain the original
  // split ABI so a pair can independently choose characters and ready up.
  return name.empty() ? SceneMode::Unknown : SceneMode::Split;
}

inline const char* SceneModeName(SceneMode mode) {
  switch (mode) {
  case SceneMode::Menu: return "MENU";
  case SceneMode::Split: return "SPLIT";
  case SceneMode::Standard: return "4P";
  default: return "WAIT";
  }
}

struct GuestAddresses {
  std::uint32_t overlay_table;
  std::uint32_t current_overlay;
};
inline Scene ReadScene(const std::uint8_t* ram, std::size_t size, GuestAddresses addresses) {
  constexpr std::uint32_t base = 0x80000000u;
  constexpr std::uint32_t end = 0x81800000u;
  auto at = [&](std::uint32_t address, std::size_t count) -> const std::uint8_t* {
    if (!ram || address < base || address >= end || count > end-address) return nullptr;
    const auto offset = static_cast<std::size_t>(address-base);
    return offset <= size && count <= size-offset ? ram+offset : nullptr;
  };
  auto read32 = [&](std::uint32_t address) -> std::optional<std::uint32_t> {
    const auto *p = at(address,4);
    if (!p) return std::nullopt;
    return (std::uint32_t(p[0])<<24)|(std::uint32_t(p[1])<<16)|(std::uint32_t(p[2])<<8)|p[3];
  };
  const auto module = read32(0x800030C8u);
  const auto current = read32(addresses.current_overlay);
  if (!module || !*module || !current || *current >= 129 ||
      addresses.overlay_table < base || addresses.overlay_table >= end-129*8) return {};
  const auto nameptr = read32(addresses.overlay_table+*current*8);
  if (!nameptr) return {};
  std::string name;
  bool terminated = false;
  for (std::uint32_t i=0;i<48;++i) {
    const auto *p=at(*nameptr+i,1);
    if (!p) return {};
    if (!*p) { terminated=true; break; }
    if (*p<32 || *p>126) return {};
    const char ch=static_cast<char>(*p);
    name += ch>='A' && ch<='Z' ? static_cast<char>(ch-'A'+'a') : ch;
  }
  if (!terminated) return {};
  const auto slash=name.find_last_of("/\\");
  if (slash!=std::string::npos) name.erase(0,slash+1);
  if (!name.ends_with(".rel")) return {};
  name.resize(name.size()-4);
  if (name.empty()) return {};
  return {static_cast<int>(*current), ClassifyOverlay(name), name};
}

// Stable scene observation, per-team explicit overrides, and automatic restoration.
// Unknown/unloaded scenes retain split rather than guessing a game phase.
struct Routing {
  Scene current{};
  Scene candidate{};
  int stable_fields=0;
  std::array<std::optional<Owner>, kTeams> forced{};
  bool split_override=false;
  std::optional<Pairs> board_pairs;
  std::optional<Roster> roster_candidate;
  int roster_fields=0;
  Selection selected{};
  // Keep scene and roster stability independent: participant changes must not
  // clear the user's manual handoff or cause the overlay debounce to restart.
  bool ObserveRoster(const std::optional<Roster>& sample) {
    if (candidate!=current) return false;
    if (sample!=roster_candidate) { roster_candidate=sample; roster_fields=1; }
    else if (roster_fields<4) ++roster_fields;
    if (!sample || roster_fields!=3) return false;
    if (IsBoard(current.name)) {
      if (const auto pairs=BoardPairs(*sample); pairs && !board_pairs) {
        board_pairs=pairs;
        return true;
      }
      // Reordering rows for a minigame must never flip the original seats.
      // Once latched, the mapping stays fixed for this board session.
      return false;
    }
    if (current.mode!=SceneMode::Standard || !board_pairs) return false;
    const auto resolved=ResolveParticipants(*board_pairs,*sample);
    // A completely unresolved/loading roster keeps the last reliable selection.
    // A valid partial roster is intentional for solo/duel games.
    if (!resolved || *resolved==selected) return false;
    selected=*resolved;
    return true;
  }
  bool Observe(const Scene& sample) {
    if (sample != candidate) { candidate=sample; stable_fields=1; }
    else if (stable_fields < 3) ++stable_fields;
    if (stable_fields < 3 || candidate == current) return false;
    // A stable scene transition, including an unloaded scene, restores auto.
    // Short observations never discard a host's manual choice.
    current=candidate;
    forced.fill(std::nullopt);
    split_override=false;
    selected.fill(std::nullopt);
    roster_candidate.reset(); roster_fields=0;
    // Main-menu/file selection ends a board session; results do not.
    if (current.name=="bootdll" || current.name=="bootmp7dll" || current.name=="fileseldll" ||
        current.name=="selmenudll" || current.name=="mdsel7dll" || current.name=="mdparty7dll") board_pairs.reset();
    return true;
  }
  bool HasSelection() const {
    return std::any_of(selected.begin(),selected.end(),[](const auto& p){return p.has_value();});
  }
  int SourceTeam(int port) const {
    if (port<0 || port>=kTeams) return -1;
    if (current.mode==SceneMode::Standard && selected[port] && !split_override)
      return selected[port]->source_team;
    return port;
  }
  Owner Effective(int port, bool left, bool right) const {
    const int team=SourceTeam(port);
    if (team<0) return Owner::None;
    if (split_override) return Owner::Split;
    const auto active_ports=std::count_if(selected.begin(),selected.end(),[&](const auto& p){
      return p && p->source_team==team;
    });
    const bool team_used_elsewhere = current.mode==SceneMode::Standard &&
      active_ports!=0 && !selected[port];
    if (!team_used_elsewhere && active_ports<2 && forced[team]) {
      const auto wanted=*forced[team];
      if (wanted==Owner::Left && !left && right) return Owner::Right;
      if (wanted==Owner::Right && !right && left) return Owner::Left;
      return wanted;
    }
    if (current.mode == SceneMode::Standard) {
      // With explicit participant evidence, unmapped ports stay neutral instead
      // of giving a non-participant control. Manual handoff remains available.
      if (HasSelection() && !selected[port]) return Owner::None;
      const auto wanted=selected[port] ? selected[port]->owner : Owner::Left;
      // When both teammates own separate guest ports, disconnection must not
      // let the other teammate drive both ports.
      if (active_ports<2 && wanted==Owner::Left && !left && right) return Owner::Right;
      if (active_ports<2 && wanted==Owner::Right && !right && left) return Owner::Left;
      return wanted;
    }
    return Owner::Split;
  }
  bool SharedNavigation(int team) const {
    return team>=0 && team<kTeams && current.mode == SceneMode::Menu && !split_override && !forced[team];
  }
  void Toggle(int seat) {
    if (seat<0 || seat>=kSeats) return;
    split_override=false;
    auto& value=forced[seat/2];
    const auto wanted=seat%2 ? Owner::Right : Owner::Left;
    if (value && *value==wanted) value.reset();
    else value=wanted;
  }
  void ForceSplit() { forced.fill(std::nullopt); split_override=true; }
  void Auto() { forced.fill(std::nullopt); split_override=false; }
};

template<class Pad>
Pad ComposeMenu(const Pad& left,const Pad& right,std::uint16_t bit_l,std::uint16_t bit_r) {
  // In known menu overlays, either partner can navigate the main stick. Preserve
  // the C stick and shared face buttons; prefer a moving left stick if both move.
  Pad out=Compose(left,right,Owner::Split,bit_l,bit_r);
  const auto neutral=[](const Pad& p) {
    return !p.isConnected ||
      (p.stickX>=116 && p.stickX<=140 && p.stickY>=116 && p.stickY<=140);
  };
  if (neutral(left) && right.isConnected) {
    out.stickX=right.stickX;
    out.stickY=right.stickY;
  }
  return out;
}
} // namespace gp7::party
