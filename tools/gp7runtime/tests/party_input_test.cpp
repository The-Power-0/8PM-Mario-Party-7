// SPDX-License-Identifier: GPL-3.0-or-later
#include "party_input.hpp"
#include "party_scene.hpp"
#include "party_validation.hpp"
#include "../../mp7_update_policy.hpp"
#include <chrono>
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
  CHECK(ValidTarget("menu") && ValidTarget("m707dll") && ValidTarget("w01dll"));
  CHECK(!ValidTarget("m701") && !ValidTarget("../menu") && !ValidTarget("mA01dll"));
  CHECK(ScheduledProbe(29,false).seat==-1 && ScheduledProbe(30,false).seat==0);
  CHECK(ScheduledProbe(38,false).seat==-1 && ScheduledProbe(42,false).seat==1);
  CHECK(ScheduledProbe(114,false).seat==7 && ScheduledProbe(126,false).seat==0);
  CHECK(!ScheduledProbe(30,true).button);
  for (auto owner:{Owner::Split,Owner::Left,Owner::Right,Owner::None}) {
    for (bool menu:{false,true}) {
      if (menu && owner!=Owner::Split) continue;
      for(int seat=0;seat<8;++seat) for(int port=0;port<4;++port) {
        Pad l{},r{}; l.isConnected=r.isConnected=true;
        if(seat/2==port) {
          auto& active=seat%2?r:l;
          active.stickX=255; active.button=A|L; active.triggerLeft=255;
        }
        auto composed=menu?ComposeMenu(l,r,L,R):Compose(l,r,owner,L,R);
        CHECK(MatchesProbe(composed,port,{seat,true,true},owner,menu,A,L,R));
        composed.stickY=0;
        CHECK(!MatchesProbe(composed,port,{seat,true,true},owner,menu,A,L,R));
      }
    }
  }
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
  // Synthetic guest memory: eight unique characters, two per physical port.
  Roster board{};
  for(int i=0;i<8;++i) board[i]={i,i%4,0,i%4,0};
  const auto pairs=BoardPairs(board);
  CHECK(pairs && (*pairs)[2][0]==2 && (*pairs)[2][1]==6);
  constexpr auto roster_addr=0x80001000u;
  for(int i=0;i<8;++i) {
    const int values[]={board[i].character,board[i].port,board[i].difficulty,board[i].group,board[i].type};
    for(int j=0;j<5;++j) {
      ram[0x1000+i*10+j*2]=static_cast<std::uint8_t>(values[j]>>8);
      ram[0x1001+i*10+j*2]=static_cast<std::uint8_t>(values[j]);
    }
  }
  CHECK(ReadRoster(ram.data(),ram.size(),roster_addr)==board);
  CHECK(!ReadRoster(ram.data(),0x1030,roster_addr));
  auto bad=board; bad[7].character=0; CHECK(!BoardPairs(bad));
  Routing match;
  const Scene board_scene{40,SceneMode::Split,"w01dll"};
  CHECK(!match.Observe(board_scene) && !match.Observe(board_scene) && match.Observe(board_scene));
  CHECK(!match.ObserveRoster(board) && !match.ObserveRoster(board) && match.ObserveRoster(board));
  CHECK(match.board_pairs==pairs);
  CHECK(!match.Observe(standard) && !match.Observe(standard) && match.Observe(standard));
  Roster active=board;
  active[0]=board[5]; active[1]=board[6]; active[2]=board[0]; active[3]=board[7];
  CHECK(!match.ObserveRoster(active) && !match.ObserveRoster(active) && match.ObserveRoster(active));
  CHECK(match.Effective(0,true,true)==Owner::Left);
  for(int t=1;t<4;++t) CHECK(match.Effective(t,true,true)==Owner::Right);
  CHECK(match.Effective(1,true,false)==Owner::Left);
  match.Toggle(2); CHECK(match.Effective(1,true,true)==Owner::Left);
  match.Toggle(2); CHECK(match.Effective(1,true,true)==Owner::Right);
  CHECK(!match.Observe(split) && !match.Observe(split) && match.Observe(split));
  CHECK(match.Effective(1,true,true)==Owner::Split);
  CHECK(!match.Observe(standard) && !match.Observe(standard) && match.Observe(standard));
  active[0]=active[1];
  // A contradictory/duplicate participant on one port must not invalidate
  // unrelated ports. The duplicate identical row is harmless.
  CHECK(ResolveParticipants(*pairs,active));
  CHECK(!match.ObserveRoster(active) && !match.ObserveRoster(active) && match.ObserveRoster(active));
  CHECK(match.Effective(1,true,true)==Owner::None);
  // Solo DK/Bowser and teammate-choice events: all eight physical seats must
  // reach any declared guest destination, including remapped port zero.
  for (int seat=0;seat<kSeats;++seat) for (int port=0;port<kTeams;++port) {
    Routing solo;
    for(int i=0;i<3;++i) solo.Observe(board_scene);
    for(int i=0;i<3;++i) solo.ObserveRoster(board);
    for(int i=0;i<3;++i) solo.Observe(standard);
    Roster only{};
    only[0]={(*pairs)[seat/2][seat%2],port,0,0,0};
    // A CPU row, plus invalid/unset rows, must not drive a pad.
    only[1]={(*pairs)[(seat/2+1)%4][0],(port+1)%4,0,0,1};
    for(int i=0;i<3;++i) solo.ObserveRoster(only);
    CHECK(solo.HasSelection() && solo.SourceTeam(port)==seat/2);
    for(int p=0;p<kTeams;++p) {
      const auto owner=solo.Effective(p,true,true);
      CHECK(owner==(p==port ? (seat%2?Owner::Right:Owner::Left) : Owner::None));
      const int team=solo.SourceTeam(p);
      const auto routed=Compose(pads[team*2],pads[team*2+1],owner,L,R);
      CHECK(routed.stickX==(p==port ? pads[seat].stickX : 128));
    }
    // Invalid/loading observations keep the last stable routing.
    for(int i=0;i<3;++i) solo.ObserveRoster(Roster{});
    CHECK(solo.SourceTeam(port)==seat/2);
    solo.ForceSplit();
    for(int p=0;p<kTeams;++p) CHECK(solo.SourceTeam(p)==p && solo.Effective(p,true,true)==Owner::Split);
    solo.Auto();
    CHECK(solo.SourceTeam(port)==seat/2);
    for(int i=0;i<3;++i) solo.Observe(board_scene);
    for(int p=0;p<kTeams;++p) CHECK(solo.SourceTeam(p)==p && solo.Effective(p,true,true)==Owner::Split);
  }
  // Two different selected teammates in one duel may be on two different
  // guest ports. Ambiguous participants on a third port are never guessed.
  Roster duel{};
  duel[0]={(*pairs)[3][1],0,0,0,0};
  duel[1]={(*pairs)[3][0],1,0,0,0};
  duel[2]={(*pairs)[0][0],2,0,0,0};
  duel[3]={(*pairs)[1][0],2,0,0,0};
  const auto duel_routes=ResolveParticipants(*pairs,duel);
  CHECK(duel_routes && (*duel_routes)[0]->source_team==3 && (*duel_routes)[0]->owner==Owner::Right);
  CHECK((*duel_routes)[1]->source_team==3 && (*duel_routes)[1]->owner==Owner::Left && !(*duel_routes)[2]);
  // Setup updates must neither overwrite local data nor rewrite equal binaries.
  namespace fs=std::filesystem;
  namespace update=mp7::update;
  const auto root=fs::temp_directory_path()/("mp7-update-test-"+std::to_string(
      std::chrono::steady_clock::now().time_since_epoch().count()));
  const auto from=root/"release", to=root/"installed", user=to/"user";
  fs::create_directories(from/"user"); fs::create_directories(user/"Game"/"sys");
  fs::create_directories(from/"sdk"); fs::create_directories(to/"sdk");
  auto put=[](const fs::path& name,const char* value){std::ofstream(name,std::ios::binary)<<value;};
  put(from/"user"/"save","bad"); put(user/"save","keep");
  put(from/"Play.bat","new"); put(to/"Play.bat","old");
  put(from/"sdk"/"same","same"); put(to/"sdk"/"same","same");
  put(from/"sdk"/"changed","new"); put(to/"sdk"/"changed","old");
  put(from/"new.exe","new");
  const auto unchanged_time=fs::last_write_time(to/"sdk"/"same");
  update::CopyReport report; std::error_code ec;
  CHECK(update::CopyRelease(from,to,report,ec) && !ec);
  CHECK(report.copied==2 && report.reused==1);
  CHECK(fs::last_write_time(to/"sdk"/"same")==unchanged_time);
  CHECK(update::SameFile(from/"sdk"/"changed",to/"sdk"/"changed"));
  CHECK(!update::SameFile(from/"user"/"save",user/"save"));
  CHECK(!update::SameFile(from/"Play.bat",to/"Play.bat"));
  CHECK(!update::HasExtractedGame(user));
  put(user/"Game"/"sys"/"boot.bin","boot"); put(user/"Game"/"sys"/"main.dol","dol");
  CHECK(update::HasExtractedGame(user));
  const auto cache=user/"Cache"/"Shaders";
  fs::create_directories(cache); put(cache/"gp7-shaders.txt","stamp");
  CHECK(!update::HasShaderCache(user)); put(cache/"pipeline.cache","cache");
  CHECK(update::HasShaderCache(user));
  CHECK(update::ReuseShaders("a","a",true) && !update::ReuseShaders("a","b",true));
  CHECK(!update::ReuseShaders("","",true) && !update::ReuseShaders("a","a",false));
  fs::remove_all(root);
  seats.Clear(); CHECK(seats.Count()==0 && seats.owner[1]==Owner::Split);
  std::puts("PASS: eight seats, ready states, shuffle, isolation, scene detection, automatic routing and recovery");
}
