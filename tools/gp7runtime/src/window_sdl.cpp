#include "window_sdl.hpp"
#include "party_input.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <utility>
#include <map>
#include <string>

namespace gp7 {
namespace {

class SdlWindow final : public Window {
public:
  ~SdlWindow() override {
    ClosePartyDevices();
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
             const ControlBindings &controls, bool party_mode, bool party_lobby, DisplayOutput display_output) {
    m_controls = controls;
    m_party_mode = party_mode;
    m_display_output = display_output;
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
      std::fprintf(stderr, "[window] SDL: %s\n", SDL_GetError());
      return false;
    }
    if (m_party_mode && party_lobby) {
      // Selection uses a separate window before the renderer starts. Keep SDL
      // and the opened devices alive so instance IDs cannot be reordered.
      if (!RunPartyLobby()) return false;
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
    m_watch_installed = SDL_AddEventWatch(WindowActivityWatch, this);
    if (!m_party_mode) {
      int count = 0;
      if (auto *ids = SDL_GetGamepads(&count)) {
        for (int i = 0; i < count; ++i) AddStandardPad(ids[i]);
        SDL_free(ids);
      }
    }
    return true;
  }

  void *NativeHandle() override { return m_handle; }
  void *DisplayConnection() override { return m_display; }
  std::string Kind() override { return m_kind; }

  bool Pump() override {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      switch (event.type) {
      case SDL_EVENT_QUIT:
      case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        m_open = false;
        break;
      case SDL_EVENT_KEY_DOWN:
        if (!event.key.repeat && event.key.scancode == SDL_SCANCODE_F11) {
          SetFullscreen(!(SDL_GetWindowFlags(m_window) & SDL_WINDOW_FULLSCREEN));
          m_resized = true;
        } else if (!event.key.repeat && event.key.scancode == SDL_SCANCODE_F12) {
          m_screenshot = true;
        } else if (!event.key.repeat && event.key.scancode == SDL_SCANCODE_F10) {
          m_overlay_toggle = true;
        } else if (!event.key.repeat && event.key.scancode == SDL_SCANCODE_F9 && m_party_mode) {
          m_party.owner.fill(party::Owner::Split);
          std::printf("[8pm] all teams restored to split controls\n");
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
            m_party.ToggleOwner(seat);
            std::printf("[8pm] team %d: %s\n", seat / 2 + 1, OwnerName(m_party.owner[seat / 2]));
            UpdatePartyTitle();
          } else if (seat < 0 && event.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH &&
                     m_party.Count() == 7 && m_party_devices.contains(id)) {
            // Never guess when multiple seats are empty. A single replacement
            // must explicitly press its confirm button to reclaim the seat.
            m_party.Assign(m_party.FirstEmpty(), id);
            UpdatePartyTitle();
          }
        }
        break;
      case SDL_EVENT_GAMEPAD_REMOVED:
        if (m_party_mode) {
          RemovePartyDevice(event.gdevice.which);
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
      for (int seat = port * 2; seat < port * 2 + 2; ++seat) {
        const auto owner = m_party.owner[port];
        const bool active = owner == party::Owner::Split ||
            owner == (seat % 2 ? party::Owner::Right : party::Owner::Left);
        if (auto *pad = PartyDevice(m_party.id[seat]))
          SDL_RumbleGamepad(pad, on && active ? 0xFFFF : 0, on && active ? 0xFFFF : 0,
                            on && active ? 2000 : 0);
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
      return party::Compose(read(2*port), read(2*port+1), m_party.owner[port], PAD_TRIGGER_L, PAD_TRIGGER_R);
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

private:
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
  static const char *OwnerName(party::Owner owner) {
    switch (owner) {
      case party::Owner::Left: return "LEFT";
      case party::Owner::Right: return "RIGHT";
      default: return "SPLIT";
    }
  }
  void UpdatePartyTitle() {
    if (!m_window) return;
    std::string title = m_base_title.empty() ? "8PM Mario Party 7" : m_base_title;
    title += " | 8PM " + std::to_string(m_party.Count()) + "/8";
    for (int t=0;t<party::kTeams;++t)
      title += " T" + std::to_string(t+1) + ":" + OwnerName(m_party.owner[t]);
    SDL_SetWindowTitle(m_window, title.c_str());
  }
  // Minimal original team-assignment screen: no game assets and no guest
  // calls. A selected slot is claimed by the phone's confirm button;
  // claiming from another slot swaps the two people.
  bool RunPartyLobby() {
    SDL_Window *lobby = SDL_CreateWindow("8PM Mario Party 7 - Team assignment",960,640,0);
    if (!lobby) return false;
    SDL_Renderer *renderer = SDL_CreateRenderer(lobby,nullptr);
    if (!renderer) { SDL_DestroyWindow(lobby); return false; }
    SDL_SetRenderLogicalPresentation(renderer,480,320,SDL_LOGICAL_PRESENTATION_LETTERBOX);
    ScanPartyDevices();
    int selected=0;
    bool running=true, accepted=false;
    auto select = [&](int seat) { selected=std::clamp(seat,0,7); };
    auto claim = [&](SDL_JoystickID id) {
      if (!PartyDevice(id)) return;
      m_party.Assign(selected,id);
      if (m_party.FirstEmpty()>=0) selected=m_party.FirstEmpty();
    };
    auto click = [&](float x,float y) {
      if (y>=42 && y<234) {
        const int team=static_cast<int>((y-42)/48);
        if (team>=0 && team<4) {
          if (x>=14 && x<234) select(team*2);
          else if (x>=246 && x<466) select(team*2+1);
        }
      } else if (y>=250 && y<278) {
        if (x>=14 && x<118) AutoAssignParty();
        else if (x>=126 && x<212) { m_party.Clear(); selected=0; }
        else if (x>=220 && x<332) { accepted=true; running=false; m_party_mode=false; }
        else if (x>=340 && x<466 && m_party.Count()==8) { accepted=true; running=false; }
      }
    };
    while (running) {
      SDL_Event e;
      while (SDL_PollEvent(&e)) {
        if (e.type==SDL_EVENT_QUIT ||
            (e.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED && e.window.windowID==SDL_GetWindowID(lobby))) {
          running=false;
        } else if (e.type==SDL_EVENT_GAMEPAD_ADDED) AddPartyDevice(e.gdevice.which);
        else if (e.type==SDL_EVENT_GAMEPAD_REMOVED) RemovePartyDevice(e.gdevice.which);
        else if (e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button==SDL_GAMEPAD_BUTTON_SOUTH)
          claim(e.gbutton.which);
        else if (e.type==SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button==SDL_BUTTON_LEFT) {
          SDL_ConvertEventToRenderCoordinates(renderer,&e);
          click(e.button.x,e.button.y);
        } else if (e.type==SDL_EVENT_KEY_DOWN && !e.key.repeat) {
          switch(e.key.scancode) {
            case SDL_SCANCODE_ESCAPE: running=false; break;
            case SDL_SCANCODE_UP: select(selected-2); break;
            case SDL_SCANCODE_DOWN: select(selected+2); break;
            case SDL_SCANCODE_LEFT: select(selected-(selected%2)); break;
            case SDL_SCANCODE_RIGHT: select(selected+(1-selected%2)); break;
            case SDL_SCANCODE_F2: AutoAssignParty(); break;
            case SDL_SCANCODE_RETURN:
              if (m_party.Count()==8) { accepted=true; running=false; }
              break;
            default: break;
          }
        }
      }
      if (!running) break;
      auto color=[&](Uint8 r,Uint8 g,Uint8 b){SDL_SetRenderDrawColor(renderer,r,g,b,255);};
      auto rect=[&](float x,float y,float w,float h){SDL_FRect q{x,y,w,h}; SDL_RenderFillRect(renderer,&q);};
      auto label=[&](float x,float y,const std::string &v){SDL_RenderDebugText(renderer,x,y,v.c_str());};
      color(17,19,29); SDL_RenderClear(renderer);
      color(247,81,91); label(14,10,"8PM MARIO PARTY 7");
      color(210,216,229);
      label(14,26,"Select a seat, then press Cross/A on that phone.");
      for (int team=0;team<4;++team) {
        for (int side=0;side<2;++side) {
          const int seat=2*team+side;
          const float x=side?246.0f:14.0f, y=42.0f+48.0f*team;
          if (selected==seat) color(143,49,55);
          else color(36,41,56);
          rect(x,y,220,43);
          color(236,240,249);
          label(x+6,y+6,"TEAM "+std::to_string(team+1)+(side?" / RIGHT":" / LEFT"));
          auto *pad=PartyDevice(m_party.id[seat]);
          std::string name=pad&&SDL_GetGamepadName(pad)?SDL_GetGamepadName(pad):"Unassigned";
          if(name.size()>25) name.resize(25);
          color(pad?117:200,pad?226:199,pad?154:209);
          label(x+6,y+23,name);
        }
      }
      color(205,210,225);
      label(14,236,std::to_string(m_party.Count())+"/8 assigned  |  "+std::to_string(m_party_devices.size())+" detected");
      const auto button=[&](float x,float w,const char *name,bool enabled) {
        if(enabled) color(89,48,55); else color(48,48,55);
        rect(x,250,w,28); color(242,242,245); label(x+6,260,name);
      };
      button(14,104,"Auto (F2)",true); button(126,86,"Clear",true);
      button(220,112,"Standard 4P",true); button(340,126,"Play (Enter)",m_party.Count()==8);
      color(180,188,206); label(14,286,"Back/Select: hand off full pad. F9: restore split.");
      label(14,301,"Choose 4-Team Battle or Deluxe Cruise in game.");
      SDL_RenderPresent(renderer);
      SDL_Delay(16);
    }
    SDL_DestroyRenderer(renderer); SDL_DestroyWindow(lobby);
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
  bool m_resized = false;
  bool m_escape = false;
  StateSlotRequest m_state_slot{};
  std::array<SDL_Gamepad *, 4> m_pads{};  // by GameCube port; null: no pad there
  ControlBindings m_controls;
  DisplayOutput m_display_output = DisplayOutput::Desktop;
  bool m_party_mode=false;
  party::Seats m_party;
  std::map<SDL_JoystickID,SDL_Gamepad*> m_party_devices;
  std::string m_base_title;
};

} // namespace

std::unique_ptr<Window> Window::Open(const std::string &title, int width, int height,
                                       bool fullscreen, const ControlBindings &controls, bool party_mode, bool party_lobby, DisplayOutput display_output) {
  auto window = std::make_unique<SdlWindow>();
  if (!window->Start(title, width, height, fullscreen, controls, party_mode, party_lobby, display_output))
    return nullptr;
  return window;
}

} // namespace gp7

