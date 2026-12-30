// SPDX-License-Identifier: GPL-3.0-or-later
#include "party_input.hpp"
#include "party_scene.hpp"
#include <random>
#include <vector>
#include <cstring>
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
  seats.ReadyAll(); CHECK(seats.AllReady());
  CHECK(!seats.Assign(0,999) && seats.AllReady());
  CHECK(seats.Assign(1,103) && seats.ReadyCount()==6);
  std::mt19937 random(42);
  auto before=seats.id;
  CHECK(seats.Shuffle(random) && seats.ReadyCount()==0);
  std::sort(before.begin(),before.end());
  auto after=seats.id;
  std::sort(after.begin(),after.end());
  CHECK(before==after);
  seats.ReadyAll();
  seats.Remove(seats.id[1]); seats.Remove(seats.id[5]);
  CHECK(seats.ReadyCount()==6 && seats.NextEmpty(-1)==1 && seats.NextEmpty(1)==5 && seats.NextEmpty(5)==1);
  CHECK(!seats.Shuffle(random));
  for (int n : {707,777,778,779,780,781,782,783,784,789,790,791})
    CHECK(ClassifyOverlay("m"+std::to_string(n)+"dll")==SceneMode::Split);
  CHECK(ClassifyOverlay("m701dll")==SceneMode::Standard);
  CHECK(ClassifyOverlay("m785dll")==SceneMode::Split);
  CHECK(ClassifyOverlay("m786dll")==SceneMode::Split);
  CHECK(ClassifyOverlay("bootdll")==SceneMode::Menu);
  CHECK(ClassifyOverlay("boarddll")==SceneMode::Split);
  CHECK(ClassifyOverlay("")==SceneMode::Unknown);
  std::vector<std::uint8_t> ram(0x6000);
  GuestAddresses addresses{0x80004000,0x80003200};
  auto write=[&](std::uint32_t addr,std::uint32_t value) {
    for(int i=0;i<4;++i) ram[addr-0x80000000u+i]=static_cast<std::uint8_t>(value>>(24-8*i));
  };
  write(0x800030C8,0x80003210);
  write(addresses.current_overlay,3);
  write(addresses.overlay_table+3*8,0x80004F00);
  std::strcpy(reinterpret_cast<char*>(ram.data()+0x4F00),"DLL/M707DLL.rel");
  const auto split=ReadScene(ram.data(),ram.size(),addresses);
  CHECK(split.overlay==3 && split.mode==SceneMode::Split && split.name=="m707dll");
  std::strcpy(reinterpret_cast<char*>(ram.data()+0x4F00),"DLL/M701DLL.rel");
  const auto standard=ReadScene(ram.data(),ram.size(),addresses);
  CHECK(standard.mode==SceneMode::Standard);
  write(addresses.current_overlay,129);
  CHECK(ReadScene(ram.data(),ram.size(),addresses).mode==SceneMode::Unknown);
  write(addresses.current_overlay,3);
  write(addresses.overlay_table+3*8,0x817FFFFF);
  CHECK(ReadScene(ram.data(),ram.size(),addresses).mode==SceneMode::Unknown);
  CHECK(ReadScene(nullptr,0,addresses).mode==SceneMode::Unknown);
  Routing routing;
  CHECK(!routing.Observe(standard) && !routing.Observe(standard));
  CHECK(routing.Observe(standard));
  for(int t=0;t<4;++t) {
    CHECK(routing.Effective(t,true,true)==Owner::Left);
    CHECK(routing.Effective(t,false,true)==Owner::Right);
    routing.Toggle(t*2+1);
    CHECK(routing.Effective(t,true,true)==Owner::Right);
    routing.Toggle(t*2+1);
    CHECK(routing.Effective(t,true,true)==Owner::Left);
  }
  routing.ForceSplit();
  CHECK(routing.Effective(0,true,true)==Owner::Split);
  routing.Auto();
  CHECK(routing.Effective(0,true,true)==Owner::Left);
  routing.Toggle(1);
  CHECK(!routing.Observe(split) && routing.Effective(0,true,true)==Owner::Right);
  CHECK(!routing.Observe(split) && routing.Observe(split));
  CHECK(routing.Effective(0,true,true)==Owner::Split);
  const Scene menu{0,SceneMode::Menu,"bootdll"};
  CHECK(!routing.Observe(menu) && !routing.Observe(menu) && routing.Observe(menu));
  CHECK(routing.SharedNavigation(0));
  Pad lp{},rp{};
  lp.isConnected=rp.isConnected=true;
  rp.stickX=220; rp.stickY=20;
  CHECK(ComposeMenu(lp,rp,L,R).stickX==220);
  lp.stickX=10;
  CHECK(ComposeMenu(lp,rp,L,R).stickX==10 && ComposeMenu(lp,rp,L,R).substickX==220);
  seats.Clear(); CHECK(seats.Count()==0 && seats.owner[1]==Owner::Split);
  std::puts("PASS: eight seats, ready states, shuffle, isolation, scene detection, automatic routing and recovery");
}
