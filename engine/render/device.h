// Minimum Direct3D 11 device: hardware or WARP, a swap chain on the SDL window,
// clear, present and back-buffer readback (screenshots).
//
// Replaces the D3D9 device the original creates in MRenderDX9
// called from FLApp::Create. The back buffer is B8G8R8A8_UNORM (not
// sRGB) so colours match the original X8R8G8B8 back buffer (PLAN §1.3).
#pragma once

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <cstdint>
#include <string>

#include "engine/render/image.h"

struct HWND__;

namespace fc::render {

using Microsoft::WRL::ComPtr;

struct Color {
  float r = 0, g = 0, b = 0, a = 1;

  // From a D3DCOLOR (0xAARRGGBB), as passed to IDirect3DDevice9::Clear.
  static constexpr Color from_argb(std::uint32_t argb) {
    return Color{static_cast<float>((argb >> 16) & 0xFF) / 255.0f,
                 static_cast<float>((argb >> 8) & 0xFF) / 255.0f,
                 static_cast<float>(argb & 0xFF) / 255.0f,
                 static_cast<float>((argb >> 24) & 0xFF) / 255.0f};
  }
};

// IDirect3DDevice9::Clear(0, NULL, TARGET|ZBUFFER, 0xFF000000, 1.0f, 0)
// Opaque black is the original's frame clear colour.
inline constexpr std::uint32_t kOriginalClearArgb = 0xFF000000u;

struct DeviceDesc {
  bool warp = false;         // --warp: WARP software rasterizer (deterministic, no GPU needed)
  bool debug_layer = false;  // --d3d-debug: D3D11 debug layer (needs Graphics Tools installed)
};

// Creates a D3D11 device without a window (tests, tools).
bool create_device(const DeviceDesc& desc, ComPtr<ID3D11Device>& device,
                   ComPtr<ID3D11DeviceContext>& context, std::string& error);

// Copies a 2D texture (B8G8R8A8 or R8G8B8A8 UNORM) into an RGBA image through a staging texture.
bool read_texture_rgba(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Texture2D* texture,
                       Image& out, std::string& error);

// Human-readable adapter name of a device ("Microsoft Basic Render Driver" for WARP).
std::string adapter_name(ID3D11Device* device);

class Device {
 public:
  Device() = default;
  ~Device() = default;
  Device(const Device&) = delete;
  Device& operator=(const Device&) = delete;

  bool create(HWND__* hwnd, int width, int height, const DeviceDesc& desc, std::string& error);

  // Clear(TARGET|ZBUFFER, color, 1.0f, 0) - colour and the depth buffer.
  void clear(const Color& color);
  // Reads the current back buffer. Call after drawing and BEFORE present(): with the flip
  // model the back buffer content is undefined after Present.
  bool capture_back_buffer(Image& out, std::string& error);
  // Returns false if the device was removed.
  bool present(unsigned sync_interval, std::string& error);

  bool warp() const { return warp_; }
  const std::string& adapter() const { return adapter_; }
  ID3D11Device* d3d() const { return device_.Get(); }
  ID3D11DeviceContext* context() const { return context_.Get(); }
  ID3D11RenderTargetView* back_buffer_rtv() const { return back_buffer_rtv_.Get(); }
  // The automatic depth buffer (D24S8, like the original's AutoDepthStencil).
  ID3D11DepthStencilView* depth_dsv() const { return depth_dsv_.Get(); }
  int width() const { return width_; }
  int height() const { return height_; }

 private:
  ComPtr<ID3D11Device> device_;
  ComPtr<ID3D11DeviceContext> context_;
  ComPtr<IDXGISwapChain1> swap_chain_;
  ComPtr<ID3D11Texture2D> back_buffer_;
  ComPtr<ID3D11RenderTargetView> back_buffer_rtv_;
  ComPtr<ID3D11Texture2D> depth_;
  ComPtr<ID3D11DepthStencilView> depth_dsv_;
  int width_ = 0;
  int height_ = 0;
  bool warp_ = false;
  std::string adapter_;
};

}  // namespace fc::render
