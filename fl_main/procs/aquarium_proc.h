// State 5 procedure: the aquarium (FL_MAIN\Procedure\FLAquariumProc.cpp).
//
// ctor (0x8808 bytes), +4 Init, +8 Render
// Update; per-frame is called by the state update before Update.
// The proc's sub-state machine (set, read) follows the
// aquarium screens: 1 the select page, 2 the shop (its preview window draws the picked tank),
// 4 the public room, 6 the tank view (AquaMain.mpd over the 3D room).
//
// Without an AquariumHost (headless W2/L1b runs, --no-ui) the proc is the G1 skeleton: the
// session's handlers still run, nothing is drawn. With one (fl_main/procs/aquarium_proc_host,
// phase L1c) Init asks for UI state 5 (FLAquaControl) and the frame/draw go to the host.
#pragma once

#include "fl_main/procs/proc.h"

namespace fc {

class AquariumHost;

class AquariumProc final : public Proc {
 public:
  AquariumProc() = default;
  explicit AquariumProc(AquariumHost* host) : host_(host) {}
  ~AquariumProc() override;

  bool init() override;
  void update(float dt) override;
  void release() override;
  void render(render::FfpDevice& device) override;
  // called by the state update before Update(dt). Nothing to do: its two calls
  // are the sub-state update (the AVI recorder) and the PrintScreen key.
  void per_frame() {}

  const char* name() const override { return "AquariumProc"; }

  void set_mode(int mode);
  int mode() const { return mode_; }

 private:
  AquariumHost* host_ = nullptr;
  int mode_ = 1;  // (the ctor sets 1)
};

}  // namespace fc
