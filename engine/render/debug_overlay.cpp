#include "engine/render/debug_overlay.h"

#pragma warning(push, 0)
#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_sdl3.h>
#pragma warning(pop)

#include "engine/render/ffp_device.h"

namespace fc::render {

DebugOverlay::~DebugOverlay() { shutdown(); }

bool DebugOverlay::init(SDL_Window* window, ID3D11Device* device, ID3D11DeviceContext* context,
                        int width, int height, std::string& error) {
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;  // no imgui.ini next to the exe
  io.LogFilename = nullptr;
  ImGui::StyleColorsDark();
  width_ = width;
  height_ = height;
  has_window_ = window != nullptr;
  if (has_window_ && !ImGui_ImplSDL3_InitForD3D(window)) {
    error = "ImGui_ImplSDL3_InitForD3D failed";
    ImGui::DestroyContext();
    return false;
  }
  if (!ImGui_ImplDX11_Init(device, context)) {
    error = "ImGui_ImplDX11_Init failed";
    if (has_window_) ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    return false;
  }
  initialized_ = true;
  return true;
}

void DebugOverlay::shutdown() {
  if (!initialized_) return;
  ImGui_ImplDX11_Shutdown();
  if (has_window_) ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();
  initialized_ = false;
}

bool DebugOverlay::process_event(const SDL_Event& event) {
  if (!initialized_ || !has_window_) return false;
  ImGui_ImplSDL3_ProcessEvent(&event);
  const ImGuiIO& io = ImGui::GetIO();
  return io.WantCaptureMouse || io.WantCaptureKeyboard;
}

void DebugOverlay::render(ID3D11DeviceContext* context, ID3D11RenderTargetView* rtv,
                          const OverlayInfo& info, const FfpDevice* ffp) {
  if (!initialized_) return;
  ImGui_ImplDX11_NewFrame();
  if (has_window_) {
    ImGui_ImplSDL3_NewFrame();
  } else {
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(width_), static_cast<float>(height_));
    io.DeltaTime = 1.0f / 60.0f;
  }
  ImGui::NewFrame();
  ImGui::SetNextWindowPos(ImVec2(8, 8), ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowBgAlpha(0.85f);
  if (ImGui::Begin("FishingChamp debug", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::Text("frame %llu  %.2f ms", static_cast<unsigned long long>(info.frame), info.frame_ms);
    ImGui::Text("%s (%s)", info.adapter.c_str(), info.warp ? "WARP" : "hardware");
    if (info.game_state) ImGui::Text("game state %d", info.game_state);
    if (ffp) {
      const FfpStats& s = ffp->stats();
      ImGui::Separator();
      ImGui::Text("FFP draws %u  primitives %u  clears %u", s.draws, s.primitives, s.clears);
      ImGui::Text("shader variants %u  state objects %u", s.shader_variants, s.state_objects);
      const auto& r = ffp->state().render;
      using namespace d3d9;
      ImGui::Text("lighting %u  fog %u  alpha blend %u  alpha test %u  z %u", r[rs::LIGHTING],
                  r[rs::FOGENABLE], r[rs::ALPHABLENDENABLE], r[rs::ALPHATESTENABLE], r[rs::ZENABLE]);
      if (!ffp->unsupported().empty() && ImGui::TreeNode("unsupported", "unsupported states (%zu)",
                                                         ffp->unsupported().size())) {
        for (const auto& u : ffp->unsupported()) ImGui::BulletText("%s", u.c_str());
        ImGui::TreePop();
      }
      if (!ffp->last_error().empty()) ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", ffp->last_error().c_str());
    }
  }
  ImGui::End();
  ImGui::Render();
  context->OMSetRenderTargets(1, &rtv, nullptr);
  D3D11_VIEWPORT vp{0, 0, ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y, 0, 1};
  context->RSSetViewports(1, &vp);
  ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}

}  // namespace fc::render
