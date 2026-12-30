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
using Selection=std::array<std::optional<Owner>,kTeams>;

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
// Standard four-port minigames may present the selected four characters in
// the first four configuration rows. Require exactly one matching character
// per physical port. Never infer a side from the minigame's row order.
inline std::optional<Selection> ResolveParticipants(const Pairs& board,const Roster& rows) {
  Selection out{};
  for (int i=0;i<kTeams;++i) {
    const auto& r=rows[i];
    if (r.port<0 || r.port>=kTeams || out[r.port]) return std::nullopt;
    if (r.character==board[r.port][0]) out[r.port]=Owner::Left;
    else if (r.character==board[r.port][1]) out[r.port]=Owner::Right;
    else return std::nullopt;
  }
  return out;
}
inline bool IsBoard(std::string_view name) {
  return name.size()==6 && name[0]=='w' && name[1]>='0' && name[1]<='9' &&
         name[2]>='0' && name[2]<='9' && name.substr(3)=="dll";
}
} // namespace gp7::party
