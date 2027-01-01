#include "window_sdl.hpp"
#include "party_input.hpp"
#include "party_validation.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <utility>
#include <map>
#include <random>
#include <string>

namespace gp7 {
namespace {

class SdlWindow final : public Window {
public:
  ~SdlWindow() override {
    ClosePartyDevices();
    for (auto id:m_validation_ids) if (id) SDL_DetachVirtualJoystick(id);
    if (m_watch_installed)
      SDL_RemoveEventWatch(WindowActivityWatch, this);
    for (SDL_Gamepad *pad : m_pads) {
      if (!pad)
        continue;
      SDL_RumbleGamepad(pad, 0, 0, 0);
      SDL_CloseGamepad(pad);
    }
#if defined(__APPLE__)
    if (m_metal_view)
      SDL_Metal_DestroyView(m_metal_view);
#endif
    if (m_window)
      SDL_DestroyWindow(m_window);
    SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD);
  }

  bool Start(const std::string &title, int width, int height, bool fullscreen,
             const ControlBindings &controls, bool party_mode, bool party_lobby, DisplayOutput display_output, const std::string& validation_target) {
    m_controls = controls;
    m_base_title = title;
    m_party_mode = party_mode;
    m_display_output = display_output;
    m_validation_target=validation_target;
    if (!m_validation_target.empty()) {
      m_controls=DefaultControlBindings();
      m_party_mode=true;
    }
    // QR phones (including browser tabs) must keep working when another
    // application has focus. Do not override an explicit environment preference.
    SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1",SDL_HINT_DEFAULT);
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
      std::fprintf(stderr, "[window] SDL: %s\n", SDL_GetError());
      return false;
    }
    if (!m_validation_target.empty()) {
      for (int seat=0;seat<party::kSeats;++seat) {
        if (!AttachValidationPad(seat)) return false;
      }
      SDL_UpdateJoysticks();
    }
    if (m_party_mode && party_lobby) {
      // Selection uses a separate window before the renderer starts. Keep SDL
      // and the opened devices alive so instance IDs cannot be reordered.
      if (!RunPartyLobby(fullscreen)) return false;
    } else if (m_party_mode) {
      ScanPartyDevices();
      AutoAssignParty();
    }
    m_window = SDL_CreateWindow(title.c_str(), width, height,
                              SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!m_window) {
      std::fprintf(stderr, "[window] %s\n", SDL_GetError());
      return false;
    }
    if (fullscreen) SetFullscreen(true);
#if !defined(__APPLE__)
    const SDL_PropertiesID props = SDL_GetWindowProperties(m_window);
#endif
#if defined(_WIN32)
    m_kind = "win32";
    m_handle = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
#elif defined(__APPLE__)
    m_kind = "cocoa";
    // The renderer draws to a CAMetalLayer. SDL makes it here, on the main thread, and keeps
    // its size in step with the window.
    m_metal_view = SDL_Metal_CreateView(m_window);
    m_handle = m_metal_view ? SDL_Metal_GetLayer(m_metal_view) : nullptr;
#else
    if (void *surface = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr)) {
      m_kind = "wayland";
      m_handle = surface;
      m_display = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr);
    } else {
      m_kind = "x11";
      m_handle = reinterpret_cast<void *>(static_cast<std::uintptr_t>(
          SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0)));
      m_display = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
    }
#endif
    if (!m_handle) {
      std::fprintf(stderr, "[window] no native handle for the renderer\n");
      return false;
    }
    m_window_id = SDL_GetWindowID(m_window);
    if (m_party_mode) UpdatePartyTitle();
    m_watch_installed = SDL_AddEventWatch(WindowActivityWatch, this);
    if (!m_party_mode) {
      int count = 0;
      if (auto *ids = SDL_GetGamepads(&count)) {
        for (int i = 0; i < count; ++i) AddStandardPad(ids[i]);
        SDL_free(ids);
      }
    }
    if (!m_validation_target.empty() && !RunValidationPreflight()) return false;
    return true;
  }

  void *NativeHandle() override { return m_handle; }
  void *DisplayConnection() override { return m_display; }
  std::string Kind() override { return m_kind; }

  bool IsPartyMode() const override { return m_party_mode; }
  void ObservePartyScene(const party::Scene& scene) override {
    if (!m_party_mode || !m_route.Observe(scene)) return;
    StopRumble();
    std::printf("[8pm] scene %s (%d): auto %s\n",
                scene.name.empty() ? "unknown" : scene.name.c_str(),
                scene.overlay, party::SceneModeName(scene.mode));
    UpdatePartyTitle();
  }

  void ObservePartyRoster(const std::optional<party::Roster>& rows) override {
    if (!m_party_mode) return;
    const bool changed=m_route.ObserveRoster(rows);
    if (rows && m_route.roster_fields==3 && m_route.current.mode==party::SceneMode::Standard) {
      std::printf("[8pm] standard roster (character:port:type):");
      for (const auto& row:*rows) std::printf(" %d:%d:%d",row.character,row.port,row.type);
      std::printf("\n");
    }
    if (!changed) return;
    if (m_route.current.mode == party::SceneMode::Standard) {
      StopRumble();
      std::printf("[8pm] guest participant routing:");
      for (int p=0;p<party::kTeams;++p)
        std::printf(" pad%d=T%d:%s",p+1,m_route.SourceTeam(p)+1,OwnerName(EffectiveOwner(p)));
      std::printf("\n");
    } else {
      std::printf("[8pm] captured eight-character board roster\n");
    }
    UpdatePartyTitle();
  }

  bool Pump() override {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      switch (event.type) {
      case SDL_EVENT_QUIT:
      case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        if (event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID!=m_window_id) break;
        m_open = false;
        break;
      case SDL_EVENT_KEY_DOWN:
        if (!m_validation_target.empty()) break;
        if (!event.key.repeat && event.key.scancode == SDL_SCANCODE_F11) {
          SetFullscreen(!(SDL_GetWindowFlags(m_window) & SDL_WINDOW_FULLSCREEN));
          m_resized = true;
        } else if (!event.key.repeat && event.key.scancode == SDL_SCANCODE_F12) {
          m_screenshot = true;
        } else if (!event.key.repeat && event.key.scancode == SDL_SCANCODE_F10) {
          m_overlay_toggle = true;
        } else if (!event.key.repeat && m_party_mode && event.key.scancode == SDL_SCANCODE_F8 &&
                   (event.key.mod & SDL_KMOD_CTRL)) {
          m_party_trace_toggle=true;
        } else if (!event.key.repeat && event.key.scancode == SDL_SCANCODE_F9 && m_party_mode) {
          if (event.key.mod & SDL_KMOD_SHIFT) {
            m_route.Auto();
            std::printf("[8pm] automatic input routing restored\n");
          } else {
            m_route.ForceSplit();
            std::printf("[8pm] split controls forced for this scene (Shift+F9 returns to auto)\n");
          }
          StopRumble();
          UpdatePartyTitle();
        } else if (!event.key.repeat && event.key.scancode == SDL_SCANCODE_F2 &&
                   m_party_mode && m_party.Count() < party::kSeats) {
          m_reclaim_seat = m_party.NextEmpty(m_reclaim_seat);
          std::printf("[8pm] recovery seat P%d: press Cross/A on the replacement phone\n", m_reclaim_seat+1);
          UpdatePartyTitle();
        } else if (!event.key.repeat && event.key.scancode == SDL_SCANCODE_ESCAPE) {
          m_escape = true;
        } else if (!event.key.repeat && event.key.scancode >= SDL_SCANCODE_F1 &&
                   event.key.scancode <= SDL_SCANCODE_F8) {
          m_state_slot.slot = static_cast<int>(event.key.scancode - SDL_SCANCODE_F1) + 1;
          m_state_slot.save = (event.key.mod & SDL_KMOD_SHIFT) != 0;
        }
        break;
      case SDL_EVENT_WINDOW_FOCUS_LOST:
        StopRumble();
        break;
      case SDL_EVENT_WINDOW_RESIZED:
      case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
      case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
      case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
        m_resized = true;
        break;
      case SDL_EVENT_GAMEPAD_ADDED:
        if (m_party_mode) AddPartyDevice(event.gdevice.which);
        else AddStandardPad(event.gdevice.which);
        break;
      case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (m_party_mode) {
          const auto id = event.gbutton.which;
          const int seat = m_party.Find(id);
          if (seat >= 0 && event.gbutton.button == SDL_GAMEPAD_BUTTON_BACK) {
            m_route.Toggle(seat);
            StopRumble();
            std::printf("[8pm] manual handoff requested by seat %d (team %d)\n", seat+1, seat/2+1);
            UpdatePartyTitle();
          } else if (seat < 0 && event.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH &&
                     m_party_devices.contains(id)) {
            int target = m_party.Count() == 7 ? m_party.FirstEmpty() : m_reclaim_seat;
            if (target >= 0 && target < party::kSeats && !m_party.id[target] &&
                m_party.Assign(target,id)) {
              m_party.ready[target]=true;
              m_reclaim_seat=-1;
              std::printf("[8pm] P%d reclaimed\n",target+1);
              UpdatePartyTitle();
            }
          }
        }
        break;
      case SDL_EVENT_GAMEPAD_REMOVED:
        if (m_party_mode) {
          const int lost=m_party.Find(event.gdevice.which);
          RemovePartyDevice(event.gdevice.which);
          if (lost>=0) {
            m_reclaim_seat=-1;
            std::fprintf(stderr,"[8pm] P%d disconnected. %s\n",lost+1,
                m_party.Count()==7 ? "Press Cross/A on a replacement." :
                "Press F2 to select a vacant seat, then Cross/A on its replacement.");
          }
          UpdatePartyTitle();
          break;
        }
        // The other pads keep their ports, so nobody ends up playing another player.
        for (std::size_t i = 0; i < m_pads.size(); ++i) {
          SDL_Gamepad *&pad = m_pads[i];
          if (!pad || SDL_GetGamepadID(pad) != event.gdevice.which)
            continue;
          const char *name = SDL_GetGamepadName(pad);
          std::printf("[input] controller disconnected: port %d, %s\n", static_cast<int>(i + 1),
                      (name && *name) ? name : "unknown");
          SDL_CloseGamepad(pad);
          pad = nullptr;
        }
        break;
      default:
        break;
      }
    }
    return m_open;
  }

  void Rumble(int port, bool on) override {
    if (m_party_mode) {
      if (port < 0 || port >= party::kTeams) return;
      if (on && !(SDL_GetWindowFlags(m_window) & SDL_WINDOW_INPUT_FOCUS)) on = false;
      const auto team=m_route.SourceTeam(port);
      const auto owner = EffectiveOwner(port);
      if (owner==party::Owner::None) return;
      for (int seat = team * 2; seat < team * 2 + 2; ++seat) {
        const bool active = owner == party::Owner::Split ||
            owner == (seat % 2 ? party::Owner::Right : party::Owner::Left);
        if (!active) continue;
        if (auto *pad = PartyDevice(m_party.id[seat]))
          SDL_RumbleGamepad(pad, on ? 0xFFFF : 0, on ? 0xFFFF : 0,on ? 2000 : 0);
      }
      return;
    }
    if (port < 0 || port >= static_cast<int>(m_pads.size()) || !m_pads[port])
      return;
    if (on && !(SDL_GetWindowFlags(m_window) & SDL_WINDOW_INPUT_FOCUS))
      on = false;  // as with input: nothing while another window has focus
    // A long duration, renewed while the game keeps the motor on; off stops it.
    SDL_RumbleGamepad(m_pads[port], on ? 0xFFFF : 0, on ? 0xFFFF : 0, on ? 2000 : 0);
  }

  bool MicButton() override {
    if (m_party_mode) return false; // Back is reserved for ownership in 8PM.
    for (SDL_Gamepad *pad : m_pads)
      if (pad && GamepadMicPressed(m_controls, ReadGamepad(pad)))
        return true;
    return (SDL_GetWindowFlags(m_window) & SDL_WINDOW_INPUT_FOCUS) &&
           KeyboardMicPressed(m_controls, SDL_GetKeyboardState(nullptr));
  }

  void SetTitle(const std::string &title) override {
    m_base_title = title;
    if (m_party_mode) UpdatePartyTitle();
    else SDL_SetWindowTitle(m_window, title.c_str());
  }
  bool TakeScreenshotRequest() override { return std::exchange(m_screenshot, false); }
  bool TakeOverlayToggle() override { return std::exchange(m_overlay_toggle, false); }
  bool TakePartyTraceToggle() override { return std::exchange(m_party_trace_toggle,false); }
  bool TakeResized() override { return std::exchange(m_resized, false); }
  bool TakeEscapePressed() override { return std::exchange(m_escape, false); }
  bool IsMinimized() const override {
    return m_window && (SDL_GetWindowFlags(m_window) & SDL_WINDOW_MINIMIZED) != 0;
  }
  bool IsWatchdogSuppressed() const override {
    if (IsMinimized())
      return true;
    const std::uint64_t last = m_last_window_activity_ms.load(std::memory_order_relaxed);
    if (last == 0)
      return false;
    const std::uint64_t now = SDL_GetTicks();
    return now >= last && (now - last) < 2000;
  }
  void ShowErrorMessage(const std::string &title, const std::string &message) override {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), message.c_str(), m_window);
  }
  StateSlotRequest TakeStateSlotRequest() override {
    return std::exchange(m_state_slot, StateSlotRequest{});
  }

  GCPadStatus Pad(int port) override {
    if (m_party_mode) {
      GCPadStatus neutral{};
      neutral.isConnected = false;
      if (port < 0 || port >= party::kTeams) return neutral;
      auto read = [&](int seat) {
        auto *pad = PartyDevice(m_party.id[seat]);
        if (!pad || !SDL_GamepadConnected(pad)) return neutral;
        return PadFromGamepad(m_controls, ReadGamepad(pad));
      };
      const int team=m_route.SourceTeam(port);
      const auto left=read(2*team), right=read(2*team+1);
      if (m_route.SharedNavigation(port))
        return party::ComposeMenu(left,right,PAD_TRIGGER_L,PAD_TRIGGER_R);
      return party::Compose(left,right,m_route.Effective(port,left.isConnected,right.isConnected),
                            PAD_TRIGGER_L,PAD_TRIGGER_R);
    }
    GCPadStatus status{};
    if (port >= 0 && port < static_cast<int>(m_pads.size()) && m_pads[port])
      return PadFromGamepad(m_controls, ReadGamepad(m_pads[port]));
    if (port == 0) {
      if (!(SDL_GetWindowFlags(m_window) & SDL_WINDOW_INPUT_FOCUS))
        return status;
      return PadFromKeyboard(m_controls, SDL_GetKeyboardState(nullptr));
    }
    status.isConnected = false;
    return status;
  }

  // OnField drives these only after observing the real guest overlay and roster.
  // No synthetic observations are delivered after the preflight.
  bool ValidationTick(std::uint64_t) override {
    if (m_validation_target.empty()) return false;
    if (!m_validation_ok || m_validation_complete) return true;
    const bool menu=m_validation_target=="menu";
    const bool target=menu ? m_route.current.name=="selmenudll" :
                             m_route.current.name==m_validation_target;
    m_validation_live=false;
    if (target) {
      if (!m_validation_reached) {
        m_validation_reached=true;
        std::printf("[validation] LIVE target %s reached\n",m_route.current.name.c_str());
      }
      ++m_validation_age;
      m_validation_menu=menu;
      m_validation_probe=party::ScheduledProbe(m_validation_age,menu);
      for (int port=0;port<party::kTeams;++port) {
        m_validation_owners[port]=EffectiveOwner(port);
        m_validation_sources[port]=m_route.SourceTeam(port);
      }
      m_validation_live=m_validation_probe.seat>=0;
      SetValidationProbe(m_validation_probe);
      for (int i=0;i<party::kSeats;++i) ValidationButton(i,SDL_GAMEPAD_BUTTON_START,false);
      SDL_UpdateJoysticks();
      const bool all=std::all_of(m_validation_seen.begin(),m_validation_seen.end(),
                                [](unsigned mask){return mask==15;});
      // An actual target overlay must stay loaded long enough for all eight
      // pulses to be observed at the guest PADRead boundary. Merely selecting
      // a minigame in the debug menu never counts as a pass.
      if (m_validation_age>=300 && all) {
        m_validation_complete=true;
        SetValidationProbe({});
        SDL_UpdateJoysticks();
        return true;
      }
    } else {
      if (m_validation_age) {
        // Require a continuous observation, not multiple short visits.
        m_validation_age=0;
        m_validation_seen.fill(0);
      }
      SetValidationProbe({});
      const bool instruction=m_route.current.name=="instdll";
      if (instruction) ++m_instruction_age;
      else m_instruction_age=0;
      const auto phase=m_instruction_age%120;
      // Eight real virtual pads are connected; send START on the instructions
      // screen, then A as a fallback. No input is sent during normal boot.
      for (int i=0;i<party::kSeats;++i) {
        ValidationButton(i,SDL_GAMEPAD_BUTTON_START,instruction && phase>=15 && phase<23);
        ValidationButton(i,SDL_GAMEPAD_BUTTON_SOUTH,instruction && phase>=75 && phase<83);
      }
      SDL_UpdateJoysticks();
    }
    return !m_validation_ok;
  }
  void ValidationGuestPad(int port, const GCPadStatus& pad) override {
    if (!m_validation_live || m_validation_complete || port<0 || port>=party::kTeams) return;
    if (!party::MatchesProbe(pad,m_validation_sources[port],m_validation_probe,m_validation_owners[port],
                             m_validation_menu,PAD_BUTTON_A,PAD_TRIGGER_L,PAD_TRIGGER_R)) {
      if (m_validation_ok)
        std::fprintf(stderr,"[validation] FAIL guest routing seat=%d port=%d button=%04x stick=%u,%u C=%u,%u triggers=%u,%u\n",
            m_validation_probe.seat+1,port+1,unsigned(pad.button),unsigned(pad.stickX),
            unsigned(pad.stickY),unsigned(pad.substickX),unsigned(pad.substickY),
            unsigned(pad.triggerLeft),unsigned(pad.triggerRight));
      m_validation_ok=false;
      return;
    }
    auto& seen=m_validation_seen[m_validation_probe.seat];
    seen|=1u<<port;
  }
  bool ValidationReport() override {
    if (m_validation_target.empty()) return false;
    int seats=0;
    for (unsigned mask:m_validation_seen) if (mask==15) ++seats;
    const bool pass=m_validation_ok && m_validation_complete;
    std::printf("[validation] RESULT %s target=%s reached=%d fields=%llu seats=%d/8 background=%s natural_handoff=NOT_TESTED\n",
      pass?"PASS":"FAIL",m_validation_target.c_str(),int(m_validation_reached),
      static_cast<unsigned long long>(m_validation_age),seats,
      m_validation_focus_tested?"SDL_VIRTUAL_PASS":"NOT_TESTED");
    std::fflush(stdout);
    return pass;
  }

private:
  bool AttachValidationPad(int seat) {
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type=SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes=SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;
    desc.name="8PM validation virtual phone";
    const auto id=SDL_AttachVirtualJoystick(&desc);
    if (!id) {
      std::fprintf(stderr,"[validation] FAIL virtual attach: %s\n",SDL_GetError());
      return false;
    }
    m_validation_ids[seat]=id;
    AddPartyDevice(id);
    if (!PartyDevice(id)) return false;
    return ValidationAxis(seat,SDL_GAMEPAD_AXIS_LEFT_TRIGGER,-32768) &&
           ValidationAxis(seat,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,-32768);
  }
  bool ValidationButton(int seat, SDL_GamepadButton button, bool down) {
    auto* pad=PartyDevice(m_validation_ids[seat]);
    const bool ok=pad && SDL_SetJoystickVirtualButton(SDL_GetGamepadJoystick(pad),button,down);
    if (!ok) m_validation_ok=false;
    return ok;
  }
  bool ValidationAxis(int seat, SDL_GamepadAxis axis, Sint16 value) {
    auto* pad=PartyDevice(m_validation_ids[seat]);
    const bool ok=pad && SDL_SetJoystickVirtualAxis(SDL_GetGamepadJoystick(pad),axis,value);
    if (!ok) m_validation_ok=false;
    return ok;
  }
  void SetValidationProbe(party::Probe probe) {
    for (int seat=0;seat<party::kSeats;++seat) {
      const bool active=seat==probe.seat;
      ValidationAxis(seat,SDL_GAMEPAD_AXIS_LEFTX,active?32767:0);
      ValidationAxis(seat,SDL_GAMEPAD_AXIS_LEFT_TRIGGER,active && probe.trigger?32767:-32768);
      ValidationButton(seat,SDL_GAMEPAD_BUTTON_SOUTH,active && probe.button);
    }
  }
  void FlushValidationEvents() {
    for (int i=0;i<4;++i) { SDL_UpdateJoysticks(); Pump(); }
  }
  bool ValidationCheck(bool ok, const char* name) {
    std::printf("[validation] %s preflight %s\n",ok?"PASS":"FAIL",name);
    m_validation_ok&=ok;
    return ok;
  }
  bool ValidationSweep(party::Owner owner, bool menu=false) {
    bool ok=true;
    for (int seat=0;seat<party::kSeats;++seat) {
      const party::Probe probe{seat,true,true};
      SetValidationProbe(probe);
      FlushValidationEvents();
      for (int port=0;port<party::kTeams;++port)
        ok&=party::MatchesProbe(Pad(port),port,probe,owner,menu,PAD_BUTTON_A,PAD_TRIGGER_L,PAD_TRIGGER_R);
    }
    SetValidationProbe({});
    FlushValidationEvents();
    return ok;
  }
  bool RunValidationPreflight() {
    if (!ValidationCheck(m_party.AllReady() && m_party.id==m_validation_ids, "seat identity and readiness"))
      return false;
    std::printf("[validation] synthetic observations begin (not guest gameplay)\n");
    auto observe=[&](party::Scene scene) { for (int i=0;i<3;++i) ObservePartyScene(scene); };
    auto roster=[&](const party::Roster& rows) { for (int i=0;i<3;++i) ObservePartyRoster(rows); };
    party::Roster board{};
    for (int i=0;i<8;++i) board[i]={i,i%4,0,i%4,0};
    observe({40,party::SceneMode::Split,"w01dll"});
    roster(board);
    ValidationCheck(ValidationSweep(party::Owner::Split),"eight individual sticks/triggers/shared face buttons");
    observe({1,party::SceneMode::Standard,"m701dll"});
    auto selected=board;
    for (int i=0;i<4;++i) selected[i]=board[i+4];
    roster(selected);
    ValidationCheck(ValidationSweep(party::Owner::Right),"synthetic roster selects all right teammates");
    for (int seat=0;seat<8;seat+=2) ValidationButton(seat,SDL_GAMEPAD_BUTTON_BACK,true);
    FlushValidationEvents();
    for (int seat=0;seat<8;seat+=2) ValidationButton(seat,SDL_GAMEPAD_BUTTON_BACK,false);
    FlushValidationEvents();
    ValidationCheck(ValidationSweep(party::Owner::Left),"manual Back handoff");
    observe({2,party::SceneMode::Menu,"bootdll"});
    ValidationCheck(ValidationSweep(party::Owner::Split,true),"either teammate navigates menu");
    observe({40,party::SceneMode::Split,"w01dll"});
    roster(board);
    observe({1,party::SceneMode::Standard,"m701dll"});
    roster(selected);
    // Reclaim a real SDL instance, not a synthetic replacement ID.
    const auto old=m_validation_ids[1];
    const auto previous=m_party.id;
    const bool detached=SDL_DetachVirtualJoystick(old);
    if (!detached) return ValidationCheck(false,"virtual detach");
    FlushValidationEvents();
    bool recovery=detached && m_party.Count()==7 && m_party.id[1]==0 &&
                  EffectiveOwner(0)==party::Owner::Left;
    m_validation_ids[1]=0;
    if (!AttachValidationPad(1)) return false;
    FlushValidationEvents();
    ValidationButton(1,SDL_GAMEPAD_BUTTON_SOUTH,true);
    FlushValidationEvents();
    ValidationButton(1,SDL_GAMEPAD_BUTTON_SOUTH,false);
    FlushValidationEvents();
    recovery&=m_party.AllReady() && m_party.id[1]==m_validation_ids[1] && m_validation_ids[1]!=old;
    for (int seat=0;seat<8;++seat) if (seat!=1) recovery&=m_party.id[seat]==previous[seat];
    ValidationCheck(recovery && EffectiveOwner(0)==party::Owner::Right,"disconnect fallback and same-seat reclaim");
    observe({3,party::SceneMode::Split,"m707dll"});
    ValidationCheck(ValidationSweep(party::Owner::Split),"scene restores split controls");
    // Exercise actual SDL virtual pads with each selected seat compacted to
    // guest port zero. All seven other controllers must be neutral there.
    observe({40,party::SceneMode::Split,"w01dll"});
    roster(board);
    observe({1,party::SceneMode::Standard,"m701dll"});
    bool solo_ok=true;
    for (int selected_seat=0;selected_seat<party::kSeats;++selected_seat) {
      party::Roster solo{};
      solo[0]={board[selected_seat/2+(selected_seat%2)*4].character,0,0,0,0};
      roster(solo);
      const auto side=selected_seat%2?party::Owner::Right:party::Owner::Left;
      for (int probe_seat=0;probe_seat<party::kSeats;++probe_seat) {
        const party::Probe probe{probe_seat,true,true};
        SetValidationProbe(probe);
        FlushValidationEvents();
        for (int port=0;port<party::kTeams;++port)
          solo_ok &= party::MatchesProbe(Pad(port),port==0?selected_seat/2:port,
            probe,port==0?side:party::Owner::None,false,PAD_BUTTON_A,PAD_TRIGGER_L,PAD_TRIGGER_R);
      }
    }
    SetValidationProbe({});
    FlushValidationEvents();
    ValidationCheck(solo_ok,"all eight SDL seats isolated in solo guest-port-zero routing");
    observe({3,party::SceneMode::Split,"m707dll"});
    ValidationCheck(ValidationSweep(party::Owner::Split),"solo exit restores split controls");
    // Actual loss of window focus is optional, depending on host desktop policy.
    if (auto* other=SDL_CreateWindow("8PM validation focus probe",240,100,0)) {
      SDL_RaiseWindow(other);
      for (int i=0;i<10 && SDL_GetKeyboardFocus()!=other;++i) { SDL_PumpEvents(); SDL_Delay(10); }
      if (SDL_GetKeyboardFocus()==other) {
        m_validation_focus_tested=true;
        ValidationCheck(ValidationSweep(party::Owner::Split) && SDL_GetKeyboardFocus()==other,
                        "SDL virtual inputs while another window is focused");
      } else std::printf("[validation] SKIP background focus could not be acquired\n");
      SDL_DestroyWindow(other);
      SDL_RaiseWindow(m_window);
    }
    SetValidationProbe({});
    FlushValidationEvents();
    // Never let fixture state influence the real game.
    m_route=party::Routing{};
    m_reclaim_seat=-1;
    UpdatePartyTitle();
    std::printf("[validation] synthetic observations end\n");
    return m_validation_ok && m_open;
  }

  void SetFullscreen(bool enabled) {
    if (!enabled) {
      SDL_SetWindowFullscreen(m_window, false);
      SDL_SyncWindow(m_window);
      return;
    }
    const SDL_DisplayID display = SDL_GetDisplayForWindow(m_window);
    SDL_DisplayMode mode{};
    const bool requested = m_display_output != DisplayOutput::Desktop;
    bool applied = false;
    if (requested && display &&
        SDL_GetClosestFullscreenDisplayMode(display, 3840, 2160,
                                            TargetRefresh(m_display_output), true, &mode) &&
        IsRequestedMode(m_display_output, mode.w, mode.h, mode.refresh_rate)) {
      applied = SDL_SetWindowFullscreenMode(m_window, &mode) &&
                SDL_SetWindowFullscreen(m_window, true) && SDL_SyncWindow(m_window);
      if (applied) {
        const SDL_DisplayMode* actual = SDL_GetCurrentDisplayMode(display);
        applied = actual && IsRequestedMode(m_display_output, actual->w, actual->h, actual->refresh_rate);
      }
    }
    if (!applied) {
      if (requested) {
        std::fprintf(stderr, "[8pm] %s not available on this display; using desktop fullscreen\n",
                     DisplayOutputName(m_display_output));
        SDL_SetWindowFullscreen(m_window, false);
        SDL_SyncWindow(m_window);
      }
      SDL_SetWindowFullscreenMode(m_window, nullptr);
      if (!SDL_SetWindowFullscreen(m_window, true))
        std::fprintf(stderr, "[8pm] fullscreen failed: %s\n", SDL_GetError());
      SDL_SyncWindow(m_window);
    }
    if (const auto* actual = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(m_window)))
      std::printf("[8pm] output: %dx%d @ %.3f Hz (%s), guest remains native rate\n",
                  actual->w, actual->h, actual->refresh_rate,
                  applied ? "requested mode" : "desktop");
    int w=0,h=0;
    if (SDL_GetWindowSizeInPixels(m_window,&w,&h))
      std::printf("[8pm] window surface: %dx%d pixels\n",w,h);
  }

  void StopRumble() {
    for (auto &[id, pad] : m_party_devices) SDL_RumbleGamepad(pad, 0, 0, 0);
    for (SDL_Gamepad *pad : m_pads)
      if (pad)
        SDL_RumbleGamepad(pad, 0, 0, 0);
  }

  void AddStandardPad(SDL_JoystickID id) {
    for (auto *pad : m_pads) if (pad && SDL_GetGamepadID(pad) == id) return;
    const auto free = std::find(m_pads.begin(), m_pads.end(), nullptr);
    if (free == m_pads.end()) return;
    *free = SDL_OpenGamepad(id);
    if (*free) {
      const char *name = SDL_GetGamepadName(*free);
      std::printf("[input] controller connected: port %d, %s\n",
                  static_cast<int>(free - m_pads.begin()) + 1, name ? name : "unknown");
    }
  }
  SDL_Gamepad *PartyDevice(party::Device id) const {
    const auto it = m_party_devices.find(id);
    return it == m_party_devices.end() ? nullptr : it->second;
  }
  void AddPartyDevice(SDL_JoystickID id) {
    if (!m_validation_target.empty() &&
        std::find(m_validation_ids.begin(),m_validation_ids.end(),id)==m_validation_ids.end()) return;
    if (m_party_devices.contains(id)) return;
    if (auto *pad = SDL_OpenGamepad(id)) m_party_devices.emplace(id, pad);
  }
  void RemovePartyDevice(SDL_JoystickID id) {
    m_party.Remove(id);
    const auto it = m_party_devices.find(id);
    if (it != m_party_devices.end()) {
      SDL_CloseGamepad(it->second);
      m_party_devices.erase(it);
    }
  }
  void ClosePartyDevices() {
    for (auto &[id,pad] : m_party_devices) {
      SDL_RumbleGamepad(pad, 0, 0, 0);
      SDL_CloseGamepad(pad);
    }
    m_party_devices.clear();
    m_party.Clear();
  }
  void ScanPartyDevices() {
    int count = 0;
    if (auto *ids = SDL_GetGamepads(&count)) {
      for (int i=0; i<count; ++i) AddPartyDevice(ids[i]);
      SDL_free(ids);
    }
  }
  void AutoAssignParty() {
    for (const auto &[id,pad] : m_party_devices)
      if (m_party.Find(id) < 0 && m_party.FirstEmpty() >= 0)
        m_party.Assign(m_party.FirstEmpty(), id);
  }
  party::Owner EffectiveOwner(int port) const {
    const auto connected=[&](int seat) {
      auto* pad=PartyDevice(m_party.id[seat]);
      return pad && SDL_GamepadConnected(pad);
    };
    const int team=m_route.SourceTeam(port);
    if (team<0) return party::Owner::None;
    return m_route.Effective(port,connected(team*2),connected(team*2+1));
  }
  static const char *OwnerName(party::Owner owner) {
    switch (owner) {
      case party::Owner::Left: return "LEFT";
      case party::Owner::Right: return "RIGHT";
      case party::Owner::None: return "IDLE";
      default: return "SPLIT";
    }
  }
  void UpdatePartyTitle() {
    if (!m_window) return;
    std::string title = m_base_title.empty() ? "8PM Mario Party 7" : m_base_title;
    title += " | 8PM " + std::to_string(m_party.Count()) + "/8 AUTO:" +
             party::SceneModeName(m_route.current.mode);
    for (int t=0;t<party::kTeams;++t)
      title += " P" + std::to_string(t+1) + ":T" +
               std::to_string(m_route.SourceTeam(t)+1) + "/" + OwnerName(EffectiveOwner(t));
    if (m_route.current.mode==party::SceneMode::Standard)
      title += m_route.HasSelection() ? " | GUEST SELECTION" : " | DEFAULT / HANDOFF";
    if (m_party.Count()<party::kSeats) {
      if (m_reclaim_seat>=0)
        title += " | Reclaim P" + std::to_string(m_reclaim_seat+1) + ": Cross/A";
      else title += m_party.Count()==7 ? " | Replacement: Cross/A" : " | F2: select missing seat";
    }
    SDL_SetWindowTitle(m_window, title.c_str());
  }

  // Every seat is confirmed separately. Auto-fill does not silently mark a
  // device ready; the host may explicitly Ready all when testing virtual pads.
  bool RunPartyLobby(bool fullscreen) {
    SDL_Window *lobby = SDL_CreateWindow("8PM Mario Party 7 - Party Lobby",1280,720,
                                        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!lobby) return false;
    if (fullscreen) SDL_SetWindowFullscreen(lobby,true);
    SDL_Renderer *renderer = SDL_CreateRenderer(lobby,nullptr);
    if (!renderer) { SDL_DestroyWindow(lobby); return false; }
    SDL_SetRenderLogicalPresentation(renderer,640,360,SDL_LOGICAL_PRESENTATION_LETTERBOX);
    ScanPartyDevices();
    int selected=0;
    bool explicit_selection=false;
    bool running=true, accepted=false;
    std::string notice="Connect 8 phones. Press Cross/A to claim a seat and ready up.";
    std::mt19937 random(static_cast<unsigned>(SDL_GetTicks()));
    auto select = [&](int seat) { selected=std::clamp(seat,0,7); explicit_selection=true; };
    auto next_free = [&] {
      const auto slot=m_party.FirstEmpty();
      if (slot>=0) selected=slot;
      explicit_selection=false;
    };
    auto claim = [&](SDL_JoystickID id) {
      if (!PartyDevice(id)) return;
      const int old=m_party.Find(id);
      if (old>=0 && !explicit_selection) {
        m_party.ready[old]=!m_party.ready[old];
        notice="P"+std::to_string(old+1)+(m_party.ready[old]?" is ready.":" is not ready.");
        return;
      }
      if (old<0 && m_party.id[selected]) {
        const int empty=m_party.FirstEmpty();
        if(empty<0) { notice="All seats are occupied."; return; }
        selected=empty;
      }
      if (!m_party.Assign(selected,id)) return;
      m_party.ready[selected]=true;
      notice="P"+std::to_string(selected+1)+" is ready.";
      if (old>=0 && old!=selected) notice+=" Swapped seat must reconfirm.";
      next_free();
    };
    auto auto_fill=[&] {
      AutoAssignParty(); next_free();
      notice="Auto assigned. Confirm on each phone, or use READY ALL.";
    };
    auto shuffle=[&] {
      if (m_party.Shuffle(random)) {
        explicit_selection=false;
        notice="Teams shuffled. Press Cross/A on each phone to reconfirm.";
      } else notice="Connect all 8 players before shuffling.";
    };
    auto play=[&] {
      if(m_party.AllReady()) { accepted=true; running=false; }
      else notice="All eight players must be assigned and ready.";
    };
    auto click = [&](float x,float y) {
      for (int team=0;team<4;++team) {
        const float tx=16.f+(team%2)*310.f,ty=55.f+(team/2)*112.f;
        if (x>=tx+7 && x<tx+295)
          for (int side=0;side<2;++side)
            if (y>=ty+24.f+side*35 && y<ty+56.f+side*35) select(team*2+side);
      }
      if (y>=294 && y<322) {
        if(x>=16 && x<111) auto_fill();
        else if(x>=119 && x<214) shuffle();
        else if(x>=222 && x<290) { m_party.Clear(); selected=0; explicit_selection=false; notice="Seats cleared."; }
        else if(x>=298 && x<396) { m_party.ReadyAll(); explicit_selection=false; notice="Assigned devices marked ready."; }
        else if(x>=404 && x<510) { accepted=true; running=false; m_party_mode=false; }
        else if(x>=518 && x<624) play();
      }
    };
    int validation_claim=0;
    bool validation_pressed=false;
    const auto validation_deadline=SDL_GetTicks()+15000;
    while (running) {
      if (!m_validation_target.empty()) {
        if (SDL_GetTicks()>validation_deadline) {
          std::fprintf(stderr,"[validation] FAIL lobby timed out\n"); break;
        }
        // One actual button press/release per seat, then Start through SDL.
        if (validation_claim<party::kSeats) {
          if (!ValidationButton(validation_claim,SDL_GAMEPAD_BUTTON_SOUTH,!validation_pressed)) break;
          if (validation_pressed) ++validation_claim;
          validation_pressed=!validation_pressed;
        } else if (m_party.AllReady()) {
          if (!ValidationButton(0,SDL_GAMEPAD_BUTTON_START,true)) break;
        }
        SDL_UpdateJoysticks();
      }
      SDL_Event e;
      while (SDL_PollEvent(&e)) {
        if (e.type==SDL_EVENT_QUIT ||
            (e.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED && e.window.windowID==SDL_GetWindowID(lobby))) {
          running=false;
        } else if (e.type==SDL_EVENT_GAMEPAD_ADDED) AddPartyDevice(e.gdevice.which);
        else if (e.type==SDL_EVENT_GAMEPAD_REMOVED) {
          const int seat=m_party.Find(e.gdevice.which);
          RemovePartyDevice(e.gdevice.which);
          if(seat>=0) { notice="P"+std::to_string(seat+1)+" disconnected."; next_free(); }
        } else if (e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
          if (e.gbutton.button==SDL_GAMEPAD_BUTTON_SOUTH) claim(e.gbutton.which);
          else if(e.gbutton.button==SDL_GAMEPAD_BUTTON_START && m_party.Find(e.gbutton.which)>=0 && m_party.AllReady()) play();
        } else if (m_validation_target.empty() && e.type==SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button==SDL_BUTTON_LEFT &&
                   e.button.windowID==SDL_GetWindowID(lobby)) {
          SDL_ConvertEventToRenderCoordinates(renderer,&e);
          click(e.button.x,e.button.y);
        } else if (m_validation_target.empty() && e.type==SDL_EVENT_KEY_DOWN && !e.key.repeat) {
          switch(e.key.scancode) {
            case SDL_SCANCODE_ESCAPE: running=false; break;
            case SDL_SCANCODE_UP: case SDL_SCANCODE_LEFT: select(selected-1); break;
            case SDL_SCANCODE_DOWN: case SDL_SCANCODE_RIGHT: select(selected+1); break;
            case SDL_SCANCODE_F2: auto_fill(); break;
            case SDL_SCANCODE_F3: shuffle(); break;
            case SDL_SCANCODE_F4: m_party.ReadyAll(); explicit_selection=false; notice="Assigned devices marked ready."; break;
            case SDL_SCANCODE_RETURN: play(); break;
            default: break;
          }
        }
      }
      if (!running) break;
      auto color=[&](Uint8 r,Uint8 g,Uint8 b){SDL_SetRenderDrawColor(renderer,r,g,b,255);};
      auto rect=[&](float x,float y,float w,float h){SDL_FRect q{x,y,w,h}; SDL_RenderFillRect(renderer,&q);};
      auto border=[&](float x,float y,float w,float h){SDL_FRect q{x,y,w,h}; SDL_RenderRect(renderer,&q);};
      auto label=[&](float x,float y,const std::string &v){SDL_RenderDebugText(renderer,x,y,v.c_str());};
      constexpr Uint8 accents[4][3]={{235,86,91},{86,155,255},{60,209,152},{238,189,66}};
      constexpr const char* teams[4]={"RED TEAM","BLUE TEAM","GREEN TEAM","GOLD TEAM"};
      color(13,16,24); SDL_RenderClear(renderer);
      color(235,65,75); rect(16,14,4,28);
      color(246,248,253); label(28,14,"8PM  /  PARTY LOBBY");
      color(149,160,180); label(28,29,"MARIO PARTY 7   |   4 TEAMS OF 2");
      color(29,37,50); rect(440,14,184,28);
      color(m_party.AllReady()?100:215,m_party.AllReady()?230:224,m_party.AllReady()?159:240);
      label(450,19,std::to_string(m_party.ReadyCount())+"/8 READY   "+std::to_string(m_party.Count())+"/8 IN");
      color(56,67,80); rect(450,32,164,3);
      color(74,216,153); rect(450,32,164.f*m_party.ReadyCount()/8.f,3);
      for(int team=0;team<4;++team) {
        const float tx=16.f+(team%2)*310.f,ty=55.f+(team/2)*112.f;
        const auto& rgb=accents[team];
        color(27,33,45); rect(tx,ty,298,106);
        color(rgb[0],rgb[1],rgb[2]); rect(tx,ty,298,3);
        label(tx+8,ty+10,teams[team]);
        color(148,159,180); label(tx+226,ty+10,"PORT "+std::to_string(team+1));
        for(int side=0;side<2;++side) {
          int seat=team*2+side;
          float x=tx+7,y=ty+24.f+side*35;
          color(38,47,62); rect(x,y,284,32);
          if (selected==seat) { color(rgb[0],rgb[1],rgb[2]); border(x,y,284,32); }
          color(rgb[0],rgb[1],rgb[2]); rect(x+4,y+4,24,24);
          color(12,17,25); label(x+8,y+12,"P"+std::to_string(seat+1));
          auto* pad=PartyDevice(m_party.id[seat]);
          std::string name=pad && SDL_GetGamepadName(pad) ? SDL_GetGamepadName(pad) : "Waiting for phone";
          if(name.size()>21) name.resize(21);
          color(231,237,247); label(x+35,y+5,name);
          color(151,165,186); label(x+35,y+18,side?"RIGHT / C + R":"LEFT / STICK + L");
          if(pad) {
            const auto state=ReadGamepad(pad);
            const bool pressed=std::any_of(state.buttons.begin(),state.buttons.end(),[](bool v){return v;});
            float movement=std::max(std::abs(static_cast<int>(state.axes[0])),std::abs(static_cast<int>(state.axes[1])))/32768.f;
            color(65,77,96); rect(x+213,y+22,61,3);
            color(pressed?245:111,pressed?193:225,pressed?81:163);
            rect(x+213,y+22,61.f*(pressed?1.f:movement),3);
          }
          color(m_party.ready[seat]?99:175,m_party.ready[seat]?231:185,m_party.ready[seat]?161:200);
          label(x+215,y+6,m_party.ready[seat]?"READY":pad?"CONFIRM":"OPEN");
        }
      }
      color(162,174,192); label(16,280,notice.substr(0,75));
      const auto button=[&](float x,float w,const char *name,bool enabled,bool primary=false) {
        if (!enabled) color(32,37,45);
        else if(primary) color(192,49,61);
        else color(48,60,77);
        rect(x,294,w,28); color(enabled?242:112,enabled?245:125,enabled?249:145);
        label(x+5,304,name);
      };
      button(16,95,"AUTO  F2",true); button(119,95,"SHUFFLE F3",m_party.Count()==8);
      button(222,68,"CLEAR",true); button(298,98,"READY ALL",m_party.Count()>0);
      button(404,106,"STANDARD 4P",true); button(518,106,"START PARTY",m_party.AllReady(),true);
      color(148,159,180); label(16,334,"Click seat + Cross/A to swap | Cross/A ready | Start/Enter play");
      label(16,347,"Auto scene routing | Back/Select handoff | F9 split | Shift+F9 auto");
      SDL_RenderPresent(renderer);
      SDL_Delay(16);
    }
    SDL_DestroyRenderer(renderer); SDL_DestroyWindow(lobby);
    if (!m_validation_target.empty()) {
      accepted=accepted && m_party.AllReady() && m_party.id==m_validation_ids;
      ValidationButton(0,SDL_GAMEPAD_BUTTON_START,false);
      SDL_UpdateJoysticks();
      std::printf("[validation] %s lobby: eight SDL claims, ready, Start\n",accepted?"PASS":"FAIL");
    }
    if (!m_party_mode) ClosePartyDevices();
    return accepted;
  }

  static GamepadState ReadGamepad(SDL_Gamepad *pad) {
    GamepadState state;
    for (int i = 0; i < GamepadState::kButtons && i < SDL_GAMEPAD_BUTTON_COUNT; ++i)
      state.buttons[static_cast<std::size_t>(i)] = SDL_GetGamepadButton(pad, static_cast<SDL_GamepadButton>(i));
    for (int i = 0; i < GamepadState::kAxes && i < SDL_GAMEPAD_AXIS_COUNT; ++i)
      state.axes[static_cast<std::size_t>(i)] = SDL_GetGamepadAxis(pad, static_cast<SDL_GamepadAxis>(i));
    return state;
  }

  static bool SDLCALL WindowActivityWatch(void *userdata, SDL_Event *event) {
    auto *self = static_cast<SdlWindow *>(userdata);
    if (!event)
      return true;
    switch (event->type) {
    case SDL_EVENT_WINDOW_MOVED:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_EXPOSED:
      if (self->m_window_id == 0 || event->window.windowID == self->m_window_id)
        self->m_last_window_activity_ms.store(SDL_GetTicks(), std::memory_order_relaxed);
      break;
    default:
      break;
    }
    return true;
  }

  SDL_Window *m_window = nullptr;
  SDL_WindowID m_window_id = 0;
  bool m_watch_installed = false;
  std::atomic<std::uint64_t> m_last_window_activity_ms{0};
  void *m_handle = nullptr;
#if defined(__APPLE__)
  SDL_MetalView m_metal_view = nullptr;
#endif
  void *m_display = nullptr;
  std::string m_kind;
  bool m_open = true;
  bool m_screenshot = false;
  bool m_overlay_toggle = false;
  bool m_party_trace_toggle=false;
  bool m_resized = false;
  bool m_escape = false;
  StateSlotRequest m_state_slot{};
  std::array<SDL_Gamepad *, 4> m_pads{};  // by GameCube port; null: no pad there
  ControlBindings m_controls;
  DisplayOutput m_display_output = DisplayOutput::Desktop;
  bool m_party_mode=false;
  std::string m_validation_target;
  std::array<SDL_JoystickID,party::kSeats> m_validation_ids{};
  bool m_validation_ok=true, m_validation_complete=false, m_validation_reached=false;
  bool m_validation_focus_tested=false;
  std::uint64_t m_validation_age=0;
  std::array<unsigned,party::kSeats> m_validation_seen{};
  party::Probe m_validation_probe{};
  bool m_validation_live=false;
  bool m_validation_menu=false;
  std::array<party::Owner,party::kTeams> m_validation_owners{};
  std::array<int,party::kTeams> m_validation_sources{};
  std::uint64_t m_instruction_age=0;
  party::Seats m_party;
  party::Routing m_route;
  int m_reclaim_seat=-1;
  std::map<SDL_JoystickID,SDL_Gamepad*> m_party_devices;
  std::string m_base_title;
};

} // namespace

std::unique_ptr<Window> Window::Open(const std::string &title, int width, int height,
                                       bool fullscreen, const ControlBindings &controls, bool party_mode, bool party_lobby, DisplayOutput display_output,
                                       const std::string& validation_target) {
  auto window = std::make_unique<SdlWindow>();
  if (!window->Start(title, width, height, fullscreen, controls, party_mode, party_lobby, display_output, validation_target))
    return nullptr;
  return window;
}

} // namespace gp7

