// What the MainGame proc (state 7) calls for the in-game UI (phase HUD). G3 keeps these calls when
// it replaces MainGameProc's body:
//   begin from Init: UI state 7 (creates FLGameInControl)
//   per_frame from the per-frame input: the UI hotkeys (GameInControl::hotkeys)
//   end from Release: the in-game UI goes away (UI state change)
#pragma once

namespace fc {

class MainGameHud {
 public:
  virtual ~MainGameHud() = default;
  virtual void begin() = 0;
  virtual void per_frame() = 0;
  virtual void end() = 0;
};

}  // namespace fc
