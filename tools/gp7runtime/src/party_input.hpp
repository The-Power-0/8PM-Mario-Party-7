// SPDX-License-Identifier: GPL-3.0-or-later
// 8PM: host-side seat assignment and GameCube split controller bridge.
// No guest memory layout changes. SDL instance IDs are session-local.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstddef>

namespace gp7::party {
using Device = std::uint32_t;
inline constexpr int kSeats = 8;
inline constexpr int kTeams = 4;
enum class Owner { Split, Left, Right, None };

struct Seats {
  std::array<Device, kSeats> id{};
  std::array<Owner, kTeams> owner{};
  std::array<bool, kSeats> ready{};
  int Find(Device device) const {
    if (!device) return -1;
    const auto it = std::find(id.begin(), id.end(), device);
    return it == id.end() ? -1 : static_cast<int>(it - id.begin());
  }
  bool Assign(int seat, Device device) {
    if (seat < 0 || seat >= kSeats || !device) return false;
    const int previous = Find(device);
    if (previous == seat) return true;
    // Moving an assigned player swaps seats, so nobody is accidentally dropped.
    if (previous >= 0) {
      std::swap(id[previous], id[seat]);
      ready[previous] = false;
    } else {
      if (id[seat]) return false; // do not evict an assigned phone
      id[seat] = device;
    }
    ready[seat] = false;
    return true;
  }
  void Remove(Device device) {
    const int seat = Find(device);
    if (seat >= 0) {
      id[seat] = 0;
      ready[seat] = false;
      if (owner[seat / 2] == (seat % 2 ? Owner::Right : Owner::Left))
        owner[seat / 2] = Owner::Split;
    }
  }
  int Count() const { return static_cast<int>(std::count_if(id.begin(), id.end(), [](Device d){return d != 0;})); }
  int FirstEmpty() const {
    const auto it = std::find(id.begin(), id.end(), Device{});
    return it == id.end() ? -1 : static_cast<int>(it - id.begin());
  }
  int ReadyCount() const {
    int count=0; for (int i=0;i<kSeats;++i) if (id[i] && ready[i]) ++count;
    return count;
  }
  bool AllReady() const { return Count()==kSeats && ReadyCount()==kSeats; }
  void ReadyAll() { for (int i=0;i<kSeats;++i) ready[i]=id[i]!=0; }
  template<class Random> bool Shuffle(Random& random) {
    if (Count()!=kSeats) return false;
    std::shuffle(id.begin(),id.end(),random);
    ready.fill(false);
    return true;
  }
  int NextEmpty(int previous) const {
    for (int i=1;i<=kSeats;++i) {
      const int seat=(previous+i)%kSeats;
      if (!id[seat]) return seat;
    }
    return -1;
  }
  void Clear() { id.fill(0); owner.fill(Owner::Split); ready.fill(false); }
  void ToggleOwner(int seat) {
    if (seat < 0 || seat >= kSeats || !id[seat]) return;
    const Owner wanted = seat % 2 ? Owner::Right : Owner::Left;
    auto &current = owner[seat / 2];
    current = current == wanted ? Owner::Split : wanted;
  }
};

// A/B/X/Y/Z/Start/D-pad belong to the shared physical pad ABI. In split mode
// movement and action triggers remain isolated; both can use the shared face
// buttons (needed by Duct & Cover and shared menus). Each seat's mapped L or R
// trigger is its own action. For standard minigames one seat takes full ownership.
// Generic Pad/bit parameters allow testing without SDL or game binaries.
template<class Pad>
Pad Compose(const Pad &left, const Pad &right, Owner owner,
            std::uint16_t bit_l, std::uint16_t bit_r) {
  if (owner == Owner::Left) return left;
  if (owner == Owner::Right) return right;
  Pad result{};
  result.isConnected = left.isConnected || right.isConnected;
  if (owner == Owner::None) return result;
  const std::uint16_t shared = static_cast<std::uint16_t>(~(bit_l | bit_r));
  if (left.isConnected) {
    result.stickX = left.stickX;
    result.stickY = left.stickY;
    result.triggerLeft = std::max(left.triggerLeft, left.triggerRight);
    result.button |= static_cast<std::uint16_t>(left.button & shared);
    if (left.button & (bit_l | bit_r)) result.button |= bit_l;
    result.analogA = left.analogA;
    result.analogB = left.analogB;
  }
  if (right.isConnected) {
    result.substickX = right.stickX;
    result.substickY = right.stickY;
    result.triggerRight = std::max(right.triggerLeft, right.triggerRight);
    result.button |= static_cast<std::uint16_t>(right.button & shared);
    if (right.button & (bit_l | bit_r)) result.button |= bit_r;
    result.analogA = std::max(result.analogA, right.analogA);
    result.analogB = std::max(result.analogB, right.analogB);
  }
  return result;
}
} // namespace gp7::party
