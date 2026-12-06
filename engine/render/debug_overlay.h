// Dear ImGui debug overlay (--debug-ui). Not part of the original game: a developer window with
// frame and renderer statistics, drawn on top of the frame before the screenshot/present.
#pragma once

#include <d3d11.h>

#include <cstdint>
#include <string>

struct SDL_Window;
union SDL_Event;

namespace fc::render {

class FfpDevice;

struct OverlayInfo {
  std::uint64_t frame = 0;
  double frame_ms = 0.0;
  std::string adapter;
  bool warp = false;
  int game_state = 0;  // FLApp state once G1 lands; 0 = none yet
};

class DebugOverlay {
 public:
  DebugOverlay() = default;
  ~DebugOverlay();
  DebugOverlay(const DebugOverlay&) = delete;
  DebugOverlay& operator=(const DebugOverlay&) = delete;

  // window may be null (tests): then the display size is width x height and no input is read.
  bool init(SDL_Window* window, ID3D11Device* device, ID3D11DeviceContext* context, int width,
            int height, std::string& error);
  void shutdown();
  // Feed SDL events (keyboard/mouse for the overlay). Returns true when ImGui wants the input.
  bool process_event(const SDL_Event& event);
  // Builds and renders the overlay into `rtv`.
  void render(ID3D11DeviceContext* context, ID3D11RenderTargetView* rtv, const OverlayInfo& info,
              const FfpDevice* ffp);
  bool initialized() const { return initialized_; }

 private:
  bool initialized_ = false;
  bool has_window_ = false;
  int width_ = 0, height_ = 0;
};

}  // namespace fc::render
