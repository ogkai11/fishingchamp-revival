// Base class of the per-state "procedure" objects (FL_MAIN\Procedure\*.cpp).
//
// FLApp's state begin callback news the proc and +4 (Init); the state
// update callback (Update, with the frame time); the state end callback
// (Release) and deletes it (0, scalar deleting dtor).
// Proc: GameStart, ServerChoice, MapChoice
// CharChoice, Aquarium, Tutorial, MainGame.
// Vtable +8 is the proc's 3D/2D drawing (called by FLApp's render between the
// background page and the UI, G2); are device lost/restore (D3D11: not needed).
#pragma once

namespace fc::render {
class FfpDevice;
}

namespace fc {

class Proc {
 public:
  virtual ~Proc() = default;
  // Returns false when initialisation fails (the original then usually
  // requests state 8, e.g. MainGame init when LoadMap fails).
  virtual bool init() { return true; }
  // called every frame with the frame time in seconds.
  virtual void update(float dt) { (void)dt; }
  virtual void release() {}
  // +8 (proc +8): draws after the background page, before the UI.
  virtual void render(render::FfpDevice& device) { (void)device; }
  // (G3): the window procedure passes the mouse messages the UI did not
  // take: 1 move, 2 wheel (z = delta), 3 left down, 4 left up (also the double click), 5 right
  // double click, 6 right down, 7 right up; x/y = cursor (FLApp).
  virtual void mouse_message(int type, int x, int y, int z) { (void)type, (void)x, (void)y, (void)z; }
  // Name for logs and tests.
  virtual const char* name() const = 0;
};

}  // namespace fc
