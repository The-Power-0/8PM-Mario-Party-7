// SPDX-License-Identifier: GPL-3.0-or-later
// Read the existing GW player-configuration ABI; never modify game memory.
#pragma once
#include "party_input.hpp"
#include <optional>
#include <string_view>
namespace gp7::party {
struct PlayerRow {
  int character=-1, port=-1, difficulty=-1, group=-1, type=-1;
  bool operator==(const PlayerRow&) const = default;
};
using Roster=std::array<PlayerRow,kSeats>;
struct Participant {
  int source_team=-1;
  Owner owner=Owner::Left;
  bool operator==(const Participant&) const = default;
};
// Indexed by the guest's destination pad, not the original physical team.
using Selection=std::array<std::optional<Participant>,kTeams>;

inline std::optional<Roster> ReadRoster(const std::uint8_t* ram,std::size_t size,std::uint32_t address) {
  constexpr std::uint32_t base=0x80000000u, end=0x81800000u;
  constexpr std::size_t bytes=kSeats*10;
  if (!ram || address<base || address>end-bytes || address-base>size || bytes>size-(address-base))
    return std::nullopt;
  const auto* p=ram+(address-base);
  Roster result{};
  for(int i=0;i<kSeats;++i) {
    auto word=[&](int n) { const auto* w=p+i*10+n*2; unsigned v=(unsigned(w[0])<<8)|w[1];
      return v>=32768 ? int(v)-65536 : int(v); };
    result[i]={word(0),word(1),word(2),word(3),word(4)};
  }
  return result;
}
// A board roster is usable only if all eight characters are distinct and each
// physical port has precisely two entries. Their original order is preserved.
using Pairs=std::array<std::array<int,2>,kTeams>;
inline std::optional<Pairs> BoardPairs(const Roster& rows) {
  Pairs out{}; std::array<int,kTeams> count{}; std::array<bool,16> seen{};
  for (const auto& row:rows) {
    if (row.character<0 || row.character>=int(seen.size()) || seen[row.character] ||
        row.port<0 || row.port>=kTeams || count[row.port]>=2) return std::nullopt;
    seen[row.character]=true;
    out[row.port][count[row.port]++]=row.character;
  }
  if (std::any_of(count.begin(),count.end(),[](int c){return c!=2;})) return std::nullopt;
  return out;
}
// Standard games describe their participants in the leading four rows. Solo
// and duel events need not populate all four rows, and a selected character
// may be assigned a different guest pad from the original board pad. Resolve
// by character across ALL original pairs, then route to the declared guest pad.
// CPU/unset rows cannot confer ownership; contradictory rows are not guessed.
inline std::optional<Selection> ResolveParticipants(const Pairs& board,const Roster& rows) {
  Selection out{};
  std::array<bool,kTeams> conflict{};
  for (int i=0;i<kTeams;++i) {
    const auto& r=rows[i];
    if (r.type!=0 || r.port<0 || r.port>=kTeams || r.character<0) continue;
    std::optional<Participant> source;
    for (int t=0;t<kTeams;++t) {
      if (r.character==board[t][0]) source=Participant{t,Owner::Left};
      if (r.character==board[t][1]) source=Participant{t,Owner::Right};
    }
    if (!source) continue;
    if (out[r.port] && out[r.port]!=source) conflict[r.port]=true;
    else out[r.port]=source;
  }
  // A physical participant cannot drive multiple guest pads.
  for (int p=0;p<kTeams;++p) for(int q=p+1;q<kTeams;++q)
    if (out[p] && out[p]==out[q]) conflict[p]=conflict[q]=true;
  for (int p=0;p<kTeams;++p) if (conflict[p]) out[p].reset();
  if (std::none_of(out.begin(),out.end(),[](const auto& p){return p.has_value();}))
    return std::nullopt;
  return out;
}
inline bool IsBoard(std::string_view name) {
  return name.size()==6 && name[0]=='w' && name[1]>='0' && name[1]<='9' &&
         name[2]>='0' && name[2]<='9' && name.substr(3)=="dll";
}
} // namespace gp7::party
