#include "engine/render/device.h"

#include <dxgi1_2.h>

#include <format>

#include "engine/core/text.h"

namespace fc::render {
namespace {

std::string hr_text(const char* what, HRESULT hr) {
  return std::format("{} failed (HRESULT 0x{:08X})", what, static_cast<unsigned>(hr));
}

}  // namespace

bool create_device(const DeviceDesc& desc, ComPtr<ID3D11Device>& device,
                   ComPtr<ID3D11DeviceContext>& context, std::string& error) {
  const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
                                      D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
  UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
  if (desc.debug_layer) flags |= D3D11_CREATE_DEVICE_DEBUG;
  const D3D_DRIVER_TYPE type = desc.warp ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE;

  HRESULT hr = D3D11CreateDevice(nullptr, type, nullptr, flags, levels,
                                 static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION,
                                 device.ReleaseAndGetAddressOf(), nullptr,
                                 context.ReleaseAndGetAddressOf());
  if (FAILED(hr) && desc.debug_layer) {
    // The debug layer is an optional Windows feature; retry without it.
    flags &= ~static_cast<UINT>(D3D11_CREATE_DEVICE_DEBUG);
    hr = D3D11CreateDevice(nullptr, type, nullptr, flags, levels,
                           static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION,
                           device.ReleaseAndGetAddressOf(), nullptr,
                           context.ReleaseAndGetAddressOf());
  }
  if (FAILED(hr)) {
    error = hr_text(desc.warp ? "D3D11CreateDevice(WARP)" : "D3D11CreateDevice(HARDWARE)", hr);
    return false;
  }
  return true;
}

std::string adapter_name(ID3D11Device* device) {
  ComPtr<IDXGIDevice> dxgi_device;
  ComPtr<IDXGIAdapter> adapter;
  DXGI_ADAPTER_DESC desc{};
  if (FAILED(device->QueryInterface(IID_PPV_ARGS(&dxgi_device))) ||
      FAILED(dxgi_device->GetAdapter(&adapter)) || FAILED(adapter->GetDesc(&desc))) {
    return "unknown adapter";
  }
  return text::wide_to_utf8(desc.Description);
}

bool read_texture_rgba(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Texture2D* texture,
                       Image& out, std::string& error) {
  D3D11_TEXTURE2D_DESC desc{};
  texture->GetDesc(&desc);
  const bool bgra = desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM;
  const bool rgba = desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM;
  if (!bgra && !rgba) {
    error = std::format("read_texture_rgba: unsupported format {}", static_cast<int>(desc.Format));
    return false;
  }
  if (desc.SampleDesc.Count != 1) {
    error = "read_texture_rgba: multisampled textures need a resolve first";
    return false;
  }

  D3D11_TEXTURE2D_DESC staging_desc = desc;
  staging_desc.MipLevels = 1;
  staging_desc.ArraySize = 1;
  staging_desc.Usage = D3D11_USAGE_STAGING;
  staging_desc.BindFlags = 0;
  staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  staging_desc.MiscFlags = 0;
  ComPtr<ID3D11Texture2D> staging;
  HRESULT hr = device->CreateTexture2D(&staging_desc, nullptr, &staging);
  if (FAILED(hr)) {
    error = hr_text("CreateTexture2D(staging)", hr);
    return false;
  }
  context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texture, 0, nullptr);

  D3D11_MAPPED_SUBRESOURCE mapped{};
  hr = context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  if (FAILED(hr)) {
    error = hr_text("Map(staging)", hr);
    return false;
  }
  out.width = static_cast<int>(desc.Width);
  out.height = static_cast<int>(desc.Height);
  out.rgba.resize(static_cast<size_t>(out.width) * out.height * 4);
  for (int y = 0; y < out.height; ++y) {
    const auto* src = static_cast<const std::uint8_t*>(mapped.pData) +
                      static_cast<size_t>(y) * mapped.RowPitch;
    std::uint8_t* dst = out.pixel(0, y);
    for (int x = 0; x < out.width; ++x, src += 4, dst += 4) {
      dst[0] = bgra ? src[2] : src[0];
      dst[1] = src[1];
      dst[2] = bgra ? src[0] : src[2];
      dst[3] = src[3];
    }
  }
  context->Unmap(staging.Get(), 0);
  return true;
}

bool Device::create(HWND__* hwnd, int width, int height, const DeviceDesc& desc, std::string& error) {
  if (!create_device(desc, device_, context_, error)) return false;
  warp_ = desc.warp;
  width_ = width;
  height_ = height;
  adapter_ = adapter_name(device_.Get());

  ComPtr<IDXGIDevice> dxgi_device;
  ComPtr<IDXGIAdapter> adapter;
  ComPtr<IDXGIFactory2> factory;
  HRESULT hr = device_.As(&dxgi_device);
  if (SUCCEEDED(hr)) hr = dxgi_device->GetAdapter(&adapter);
  if (SUCCEEDED(hr)) hr = adapter->GetParent(IID_PPV_ARGS(&factory));
  if (FAILED(hr)) {
    error = hr_text("IDXGIFactory2 lookup", hr);
    return false;
  }

  DXGI_SWAP_CHAIN_DESC1 sc{};
  sc.Width = static_cast<UINT>(width);
  sc.Height = static_cast<UINT>(height);
  sc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;  // like D3DFMT_X8R8G8B8; not sRGB on purpose
  sc.SampleDesc.Count = 1;
  sc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  sc.BufferCount = 2;
  sc.Scaling = DXGI_SCALING_STRETCH;
  sc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
  sc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
  hr = factory->CreateSwapChainForHwnd(device_.Get(), hwnd, &sc, nullptr, nullptr, &swap_chain_);
  if (FAILED(hr)) {
    error = hr_text("CreateSwapChainForHwnd", hr);
    return false;
  }
  // The game handles Alt+Enter itself (later phases); keep DXGI out of it.
  factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);

  hr = swap_chain_->GetBuffer(0, IID_PPV_ARGS(&back_buffer_));
  if (SUCCEEDED(hr)) hr = device_->CreateRenderTargetView(back_buffer_.Get(), nullptr, &back_buffer_rtv_);
  if (FAILED(hr)) {
    error = hr_text("back buffer render target view", hr);
    return false;
  }
  D3D11_TEXTURE2D_DESC dd{};
  dd.Width = static_cast<UINT>(width);
  dd.Height = static_cast<UINT>(height);
  dd.MipLevels = 1;
  dd.ArraySize = 1;
  dd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
  dd.SampleDesc.Count = 1;
  dd.Usage = D3D11_USAGE_DEFAULT;
  dd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
  hr = device_->CreateTexture2D(&dd, nullptr, &depth_);
  if (SUCCEEDED(hr)) hr = device_->CreateDepthStencilView(depth_.Get(), nullptr, &depth_dsv_);
  if (FAILED(hr)) {
    error = hr_text("depth buffer", hr);
    return false;
  }
  return true;
}

void Device::clear(const Color& color) {
  const float rgba[4] = {color.r, color.g, color.b, color.a};
  ID3D11RenderTargetView* rtv = back_buffer_rtv_.Get();
  context_->OMSetRenderTargets(1, &rtv, depth_dsv_.Get());
  context_->ClearRenderTargetView(rtv, rgba);
  if (depth_dsv_) context_->ClearDepthStencilView(depth_dsv_.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
}

bool Device::capture_back_buffer(Image& out, std::string& error) {
  return read_texture_rgba(device_.Get(), context_.Get(), back_buffer_.Get(), out, error);
}

bool Device::present(unsigned sync_interval, std::string& error) {
  HRESULT hr = swap_chain_->Present(sync_interval, 0);
  if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
    error = hr_text("Present (device removed)", device_->GetDeviceRemovedReason());
    return false;
  }
  if (FAILED(hr) && hr != DXGI_STATUS_OCCLUDED) {
    error = hr_text("Present", hr);
    return false;
  }
  return true;
}

}  // namespace fc::render
