// SPDX-License-Identifier: GPL-3.0-or-later
#include "party_input.hpp"
#include <cstdio>
#include <cstdlib>
#include <array>
using namespace gp7::party;
struct Pad {
  std::uint16_t button=0;
  std::uint8_t stickX=128, stickY=128, substickX=128, substickY=128;
  std::uint8_t triggerLeft=0, triggerRight=0, analogA=0, analogB=0;
  bool isConnected=false;
};
constexpr std::uint16_t L=0x40, R=0x20, A=0x100, B=0x200;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
int main() {
  Seats seats;
  CHECK(seats.Count()==0 && seats.FirstEmpty()==0);
  for(int i=0;i<8;++i) CHECK(seats.Assign(i, 100+i));
  CHECK(seats.Count()==8 && seats.FirstEmpty()==-1);
  CHECK(seats.Assign(3, 100) && seats.id[0]==103 && seats.id[3]==100);
  CHECK(seats.Assign(0, 103) && !seats.Assign(8,300) && !seats.Assign(0,0));
  seats.ToggleOwner(3); CHECK(seats.owner[1]==Owner::Right);
  seats.ToggleOwner(2); CHECK(seats.owner[1]==Owner::Left);
  seats.ToggleOwner(2); CHECK(seats.owner[1]==Owner::Split);
  seats.ToggleOwner(3); seats.Remove(100);
  CHECK(seats.id[3]==0 && seats.owner[1]==Owner::Split && seats.id[2]==102);
  CHECK(seats.Assign(3,400) && seats.Count()==8);
  std::array<Pad,8> pads{};
  for(int i=0;i<8;++i) { pads[i].isConnected=true; pads[i].stickX=10+i; pads[i].stickY=200+i; }
  for(int t=0;t<4;++t) {
    const auto out=Compose(pads[2*t], pads[2*t+1], Owner::Split,L,R);
    CHECK(out.stickX==10+2*t && out.substickX==11+2*t);
    CHECK(out.stickY==200+2*t && out.substickY==201+2*t);
    CHECK(out.isConnected);
  }
  Pad left=pads[0],right=pads[1];
  left.button=R|A;left.triggerRight=255;left.analogA=255;
  auto out=Compose(left,right,Owner::Split,L,R);
  CHECK(out.button==(L|A) && out.triggerLeft==255 && out.triggerRight==0);
  right.button=L|B;right.triggerLeft=200;right.analogB=99;
  out=Compose(left,right,Owner::Split,L,R);
  CHECK(out.button==(L|R|A|B) && out.triggerLeft==255 && out.triggerRight==200);
  CHECK(out.analogA==255 && out.analogB==99);
  CHECK(Compose(left,right,Owner::Left,L,R).stickX==left.stickX);
  CHECK(Compose(left,right,Owner::Right,L,R).stickX==right.stickX);
  left.isConnected=false;
  out=Compose(left,right,Owner::Split,L,R);
  CHECK(out.stickX==128 && out.substickX==right.stickX && out.button==(R|B));
  right.isConnected=false;
  out=Compose(left,right,Owner::Split,L,R);
  CHECK(!out.isConnected && out.button==0 && out.stickX==128 && out.substickX==128);
  seats.Clear(); CHECK(seats.Count()==0 && seats.owner[1]==Owner::Split);
  std::puts("PASS: 8-seat swaps, isolation, triggers, handoff, disconnect neutrality");
}
