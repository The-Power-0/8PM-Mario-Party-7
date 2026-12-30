// The game window's pads, with SDL's virtual controllers in place of real ones: ports,
// disconnects, sticks and buttons, rumble, and the F10/F11/F12 keys.
#include <SDL3/SDL.h>

#include <cstdio>

#include "window_sdl.hpp"

namespace {
int s_failed = 0;
#define CHECK(condition)                                                    \
  do {                                                                      \
    if (!(condition)) {                                                     \
      std::printf("FAILED line %d: %s\n", __LINE__, #condition);            \
      ++s_failed;                                                           \
    }                                                                       \
  } while (0)

struct Motor {
  int low = 0, high = 0;
};

bool SDLCALL OnRumble(void *user, Uint16 low, Uint16 high) {
  *static_cast<Motor *>(user) = {low, high};
  return true;
}

SDL_JoystickID Attach(Motor *motor) {
  SDL_VirtualJoystickDesc desc;
  SDL_INIT_INTERFACE(&desc);
  desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
  desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
  desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
  desc.name = "MP7 test pad";
  desc.userdata = motor;
  desc.Rumble = OnRumble;
  return SDL_AttachVirtualJoystick(&desc);
}

void Press(SDL_JoystickID id, SDL_GamepadButton button, bool down) {
  SDL_Joystick *joystick = SDL_OpenJoystick(id);
  SDL_SetJoystickVirtualButton(joystick, button, down);
  SDL_CloseJoystick(joystick);
}

void Stick(SDL_JoystickID id, SDL_GamepadAxis axis, Sint16 value) {
  SDL_Joystick *joystick = SDL_OpenJoystick(id);
  SDL_SetJoystickVirtualAxis(joystick, axis, value);
  SDL_CloseJoystick(joystick);
}

void PumpAll(gp7::Window &window) {
  for (int i = 0; i < 5; ++i) {
    SDL_UpdateJoysticks();
    window.Pump();
  }
}

void Key(SDL_Scancode code) {
  SDL_Event event{};
  event.type = SDL_EVENT_KEY_DOWN;
  event.key.scancode = code;
  event.key.down = true;
  SDL_PushEvent(&event);
}
} // namespace

int main(int argc, char **) {
  // The window may not get the focus; real pads on this PC are left out.
  for (const char *hint : {SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_XINPUT_ENABLED, SDL_HINT_JOYSTICK_RAWINPUT,
                           SDL_HINT_JOYSTICK_WGI, SDL_HINT_JOYSTICK_DIRECTINPUT, SDL_HINT_JOYSTICK_GAMEINPUT})
    SDL_SetHint(hint, "0");
  auto window = gp7::Window::Open("MP7 pad test", 320, 240, false, gp7::DefaultControlBindings());
  if (!window) {
    std::printf("no window\n");
    return 2;
  }
  PumpAll(*window);
  CHECK(window->Pad(0).isConnected);   // the keyboard
  CHECK(!window->Pad(1).isConnected);

  Motor motors[4];
  SDL_JoystickID ids[4];
  for (int i = 0; i < 3; ++i) {
    ids[i] = Attach(&motors[i]);
    CHECK(ids[i] != 0);
    PumpAll(*window);
  }
  CHECK(window->Pad(0).isConnected && window->Pad(1).isConnected && window->Pad(2).isConnected);
  CHECK(!window->Pad(3).isConnected);

  Press(ids[1], SDL_GAMEPAD_BUTTON_SOUTH, true);
  Stick(ids[2], SDL_GAMEPAD_AXIS_LEFTX, 32767);
  PumpAll(*window);
  CHECK(window->Pad(0).button == 0);
  CHECK(window->Pad(1).button == PAD_BUTTON_A);
  CHECK(window->Pad(2).stickX == 255 && window->Pad(1).stickX == 128);

  // Pad 1 goes away: players 2 and 3 keep their ports.
  SDL_DetachVirtualJoystick(ids[0]);
  PumpAll(*window);
  CHECK(window->Pad(1).button == PAD_BUTTON_A);
  CHECK(window->Pad(2).stickX == 255);
  CHECK(window->Pad(0).button == 0);
  window->Rumble(3, true);  // no pad there
  // Pad 2 as well; then a pad comes back: the first free port.
  SDL_DetachVirtualJoystick(ids[1]);
  PumpAll(*window);
  CHECK(!window->Pad(1).isConnected && window->Pad(2).stickX == 255);
  window->Rumble(1, true);
  ids[0] = Attach(&motors[0]);
  PumpAll(*window);
  Press(ids[0], SDL_GAMEPAD_BUTTON_START, true);
  PumpAll(*window);
  CHECK(window->Pad(0).button == PAD_BUTTON_START);
  CHECK(!window->Pad(1).isConnected);

  // Talk button: Back on any pad.
  CHECK(!window->MicButton());
  Press(ids[2], SDL_GAMEPAD_BUTTON_BACK, true);
  PumpAll(*window);
  CHECK(window->MicButton());

  // Rumble reaches the pad at that port only, and stops. It needs the window focus.
  // Any argument (--raise) takes the focus for a moment.
  if (argc > 1) {
    int count = 0;
    if (SDL_Window **windows = SDL_GetWindows(&count); windows && count)
      SDL_MinimizeWindow(windows[0]), SDL_RestoreWindow(windows[0]), SDL_RaiseWindow(windows[0]);
    SDL_Delay(300);
    PumpAll(*window);
  }
  if (SDL_GetKeyboardFocus()) {
    window->Rumble(2, true);
    CHECK(motors[2].low == 0xFFFF && motors[2].high == 0xFFFF && motors[0].low == 0);
    window->Rumble(2, false);
    CHECK(motors[2].low == 0 && motors[2].high == 0);
    std::printf("rumble checked\n");
  } else {
    window->Rumble(2, true);
    CHECK(motors[2].low == 0);
    std::printf("no focus: only checked that rumble stays off\n");
  }

  CHECK(!window->TakeOverlayToggle() && !window->TakeScreenshotRequest());
  Key(SDL_SCANCODE_F10);
  Key(SDL_SCANCODE_F12);
  PumpAll(*window);
  CHECK(window->TakeOverlayToggle() && !window->TakeOverlayToggle());
  CHECK(window->TakeScreenshotRequest());

  SDL_Event close{};
  close.type = SDL_EVENT_QUIT;
  SDL_PushEvent(&close);
  CHECK(!window->Pump());
  SDL_DetachVirtualJoystick(ids[0]);
  SDL_DetachVirtualJoystick(ids[2]);
  window.reset();

  // 8PM: eight virtual phones, one left stick per human, two per GC port.
  CHECK(SDL_InitSubSystem(SDL_INIT_GAMEPAD));
  Motor party_motors[8];
  SDL_JoystickID phones[8];
  for (int i=0;i<8;++i) {
    phones[i]=Attach(&party_motors[i]);
    CHECK(phones[i]!=0);
  }
  window=gp7::Window::Open("8PM virtual phones",320,240,false,gp7::DefaultControlBindings(),true,false);
  if (!window) { std::printf("no 8PM window\n"); return 2; }
  CHECK(SDL_GetHintBoolean(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,false));
  PumpAll(*window);
  for (int i=0;i<8;++i) {
    Stick(phones[i],SDL_GAMEPAD_AXIS_LEFTX,i%2 ? -32768 : 32767);
  }
  PumpAll(*window);
  for (int t=0;t<4;++t) {
    CHECK(window->Pad(t).isConnected);
    CHECK(window->Pad(t).stickX==255);
    CHECK(window->Pad(t).substickX==1);  // mapper is centered at 128, +/-127
  }
  for (int i=0;i<8;++i) Stick(phones[i],SDL_GAMEPAD_AXIS_LEFTX,0);
  PumpAll(*window);
  for (int i=0;i<8;++i) {
    Stick(phones[i],SDL_GAMEPAD_AXIS_LEFTX,32767);
    PumpAll(*window);
    for (int t=0;t<4;++t) {
      CHECK(window->Pad(t).stickX==(i==2*t ? 255:128));
      CHECK(window->Pad(t).substickX==(i==2*t+1 ? 255:128));
    }
    Stick(phones[i],SDL_GAMEPAD_AXIS_LEFTX,0);
    PumpAll(*window);
  }
  // Test that the runtime, not merely the pure routing model, applies transitions.
  for (int i=0;i<3;++i) window->ObservePartyScene({1,gp7::party::SceneMode::Standard,"m701dll"});
  Stick(phones[1],SDL_GAMEPAD_AXIS_LEFTX,32767);
  PumpAll(*window);
  CHECK(window->Pad(0).stickX==128 && window->Pad(0).substickX==128);
  Stick(phones[0],SDL_GAMEPAD_AXIS_LEFTX,32767);
  PumpAll(*window);
  CHECK(window->Pad(0).stickX==255 && window->Pad(0).substickX==128);
  Stick(phones[0],SDL_GAMEPAD_AXIS_LEFTX,0);
  PumpAll(*window);
  // A recorded board pair can select the right partner for a standard game.
  gp7::party::Roster board{};
  for (int i=0;i<8;++i) board[i]={i,i%4,0,i%4,0};
  for (int i=0;i<3;++i) window->ObservePartyScene({4,gp7::party::SceneMode::Split,"w01dll"});
  for (int i=0;i<3;++i) window->ObservePartyRoster(board);
  for (int i=0;i<3;++i) window->ObservePartyScene({1,gp7::party::SceneMode::Standard,"m701dll"});
  auto active=board; active[0]=board[4];
  for (int i=0;i<3;++i) window->ObservePartyRoster(active);
  PumpAll(*window);
  CHECK(window->Pad(0).stickX==255 && window->Pad(0).substickX==128);
  for (int i=0;i<3;++i) window->ObservePartyScene({2,gp7::party::SceneMode::Menu,"bootdll"});
  CHECK(window->Pad(0).stickX==255 && window->Pad(0).substickX==255);
  for (int i=0;i<3;++i) window->ObservePartyScene({3,gp7::party::SceneMode::Split,"m707dll"});
  CHECK(window->Pad(0).stickX==128 && window->Pad(0).substickX==255);
  Press(phones[1],SDL_GAMEPAD_BUTTON_BACK,true);
  Stick(phones[1],SDL_GAMEPAD_AXIS_LEFTX,32767);
  PumpAll(*window);
  CHECK(window->Pad(0).stickX==255);
  CHECK(window->Pad(0).substickX==128);
  Key(SDL_SCANCODE_F9);
  PumpAll(*window);
  CHECK(window->Pad(0).stickX==128 && window->Pad(0).substickX==255);
  SDL_DetachVirtualJoystick(phones[0]);
  PumpAll(*window);
  CHECK(window->Pad(0).stickX==128 && window->Pad(0).substickX==255);
  phones[0]=Attach(&party_motors[0]);
  PumpAll(*window);
  Press(phones[0],SDL_GAMEPAD_BUTTON_SOUTH,true);
  Stick(phones[0],SDL_GAMEPAD_AXIS_LEFTX,32767);
  PumpAll(*window);
  CHECK(window->Pad(0).stickX==255 && window->Pad(0).substickX==255);
  for (auto id:phones) SDL_DetachVirtualJoystick(id);
  window.reset();
  // Exercise the automated validator using a fixture overlay. No retail
  // game is required in CI; the installed host must prove the live overlay.
  window=gp7::Window::Open("8PM validation fixture",320,240,false,
      gp7::DefaultControlBindings(),true,true,gp7::DisplayOutput::Desktop,"m707dll");
  if (!window) { std::printf("validator preflight failed\n"); return 2; }
  for (int i=0;i<3;++i) window->ObservePartyScene({3,gp7::party::SceneMode::Split,"m707dll"});
  bool complete=false;
  for (unsigned field=1;field<=350;++field) {
    if (window->ValidationTick(field)) { complete=true; break; }
    PumpAll(*window);
    for (int port=0;port<4;++port) window->ValidationGuestPad(port,window->Pad(port));
  }
  CHECK(complete && window->ValidationReport());
  window.reset();
  SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
  std::printf(s_failed ? "%d checks failed\n" : "PASS\n", s_failed);
  return s_failed != 0;
}

