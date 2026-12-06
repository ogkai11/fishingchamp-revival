#include "engine/render/texture.h"

#include <algorithm>
#include <format>

namespace fc::render {

int full_mip_count(int width, int height) {
  int n = 1;
  while (width > 1 || height > 1) {
    width = std::max(1, width / 2);
    height = std::max(1, height / 2);
    ++n;
  }
  return n;
}

std::vector<std::uint8_t> box_downsample_bgra(const std::uint8_t* src, int width, int height,
                                              int& out_width, int& out_height) {
  out_width = std::max(1, width / 2);
  out_height = std::max(1, height / 2);
  std::vector<std::uint8_t> out(static_cast<size_t>(out_width) * out_height * 4);
  for (int y = 0; y < out_height; ++y) {
    const int y0 = std::min(y * 2, height - 1), y1 = std::min(y * 2 + 1, height - 1);
    for (int x = 0; x < out_width; ++x) {
      const int x0 = std::min(x * 2, width - 1), x1 = std::min(x * 2 + 1, width - 1);
      for (int c = 0; c < 4; ++c) {
        const int s = src[(static_cast<size_t>(y0) * width + x0) * 4 + c] +
                      src[(static_cast<size_t>(y0) * width + x1) * 4 + c] +
                      src[(static_cast<size_t>(y1) * width + x0) * 4 + c] +
                      src[(static_cast<size_t>(y1) * width + x1) * 4 + c];
        out[(static_cast<size_t>(y) * out_width + x) * 4 + c] = static_cast<std::uint8_t>((s + 2) / 4);
      }
    }
  }
  return out;
}

namespace {

DXGI_FORMAT dxgi_format(TextureFormat f) {
  return f == TextureFormat::X8R8G8B8 ? DXGI_FORMAT_B8G8R8X8_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM;
}

// Tightly packed copy of mip 0 plus every further level.
std::vector<std::vector<std::uint8_t>> build_chain(const std::uint8_t* bgra, int pitch, int w,
                                                   int h, int levels) {
  std::vector<std::vector<std::uint8_t>> chain;
  std::vector<std::uint8_t> level0(static_cast<size_t>(w) * h * 4);
  for (int y = 0; y < h; ++y)
    std::copy_n(bgra + static_cast<size_t>(y) * pitch, static_cast<size_t>(w) * 4,
                level0.data() + static_cast<size_t>(y) * w * 4);
  chain.push_back(std::move(level0));
  int cw = w, ch = h;
  for (int i = 1; i < levels; ++i) {
    int nw = 0, nh = 0;
    chain.push_back(box_downsample_bgra(chain.back().data(), cw, ch, nw, nh));
    cw = nw;
    ch = nh;
  }
  return chain;
}

}  // namespace

bool Texture::create(ID3D11Device* device, const TextureDesc& desc, const std::uint8_t* bgra,
                     int pitch, std::string& error) {
  if (desc.width <= 0 || desc.height <= 0 || !bgra) {
    error = "Texture::create: empty image";
    return false;
  }
  desc_ = desc;
  if (pitch == 0) pitch = desc.width * 4;
  levels_ = desc.mip_levels == 0 ? full_mip_count(desc.width, desc.height)
                                 : std::min(desc.mip_levels, full_mip_count(desc.width, desc.height));
  const auto chain = build_chain(bgra, pitch, desc.width, desc.height, levels_);

  D3D11_TEXTURE2D_DESC td{};
  td.Width = static_cast<UINT>(desc.width);
  td.Height = static_cast<UINT>(desc.height);
  td.MipLevels = static_cast<UINT>(levels_);
  td.ArraySize = 1;
  td.Format = dxgi_format(desc.format);
  td.SampleDesc.Count = 1;
  td.Usage = D3D11_USAGE_DEFAULT;
  td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  std::vector<D3D11_SUBRESOURCE_DATA> init(chain.size());
  int w = desc.width;
  for (size_t i = 0; i < chain.size(); ++i) {
    init[i].pSysMem = chain[i].data();
    init[i].SysMemPitch = static_cast<UINT>(w * 4);
    w = std::max(1, w / 2);
  }
  HRESULT hr = device->CreateTexture2D(&td, init.data(), texture_.ReleaseAndGetAddressOf());
  if (SUCCEEDED(hr)) hr = device->CreateShaderResourceView(texture_.Get(), nullptr, srv_.ReleaseAndGetAddressOf());
  if (FAILED(hr)) {
    error = std::format("CreateTexture2D {}x{} failed (HRESULT 0x{:08X})", desc.width, desc.height,
                        static_cast<unsigned>(hr));
    return false;
  }
  return true;
}

bool Texture::create_from_rgba(ID3D11Device* device, const Image& rgba, TextureFormat format,
                               int mip_levels, std::string& error) {
  std::vector<std::uint8_t> bgra(rgba.rgba.size());
  for (size_t i = 0; i + 3 < rgba.rgba.size(); i += 4) {
    bgra[i + 0] = rgba.rgba[i + 2];
    bgra[i + 1] = rgba.rgba[i + 1];
    bgra[i + 2] = rgba.rgba[i + 0];
    bgra[i + 3] = rgba.rgba[i + 3];
  }
  TextureDesc d;
  d.width = rgba.width;
  d.height = rgba.height;
  d.format = format;
  d.mip_levels = mip_levels;
  return create(device, d, bgra.data(), 0, error);
}

void Texture::update(ID3D11DeviceContext* context, const std::uint8_t* bgra, int pitch) {
  if (!texture_) return;
  if (pitch == 0) pitch = desc_.width * 4;
  const auto chain = build_chain(bgra, pitch, desc_.width, desc_.height, levels_);
  int w = desc_.width;
  for (size_t i = 0; i < chain.size(); ++i) {
    context->UpdateSubresource(texture_.Get(), static_cast<UINT>(i), nullptr, chain[i].data(),
                               static_cast<UINT>(w * 4), 0);
    w = std::max(1, w / 2);
  }
}

bool RenderTarget::create(ID3D11Device* device, int width, int height, bool with_depth,
                          std::string& error) {
  desc_ = TextureDesc{width, height, TextureFormat::A8R8G8B8, 1};
  levels_ = 1;
  D3D11_TEXTURE2D_DESC td{};
  td.Width = static_cast<UINT>(width);
  td.Height = static_cast<UINT>(height);
  td.MipLevels = 1;
  td.ArraySize = 1;
  td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  td.SampleDesc.Count = 1;
  td.Usage = D3D11_USAGE_DEFAULT;
  td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
  HRESULT hr = device->CreateTexture2D(&td, nullptr, texture_.ReleaseAndGetAddressOf());
  if (SUCCEEDED(hr)) hr = device->CreateShaderResourceView(texture_.Get(), nullptr, srv_.ReleaseAndGetAddressOf());
  if (SUCCEEDED(hr)) hr = device->CreateRenderTargetView(texture_.Get(), nullptr, rtv_.ReleaseAndGetAddressOf());
  if (SUCCEEDED(hr) && with_depth) {
    D3D11_TEXTURE2D_DESC dd = td;
    dd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    dd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    hr = device->CreateTexture2D(&dd, nullptr, depth_.ReleaseAndGetAddressOf());
    if (SUCCEEDED(hr)) hr = device->CreateDepthStencilView(depth_.Get(), nullptr, dsv_.ReleaseAndGetAddressOf());
  }
  if (FAILED(hr)) {
    error = std::format("RenderTarget {}x{} failed (HRESULT 0x{:08X})", width, height,
                        static_cast<unsigned>(hr));
    return false;
  }
  return true;
}

}  // namespace fc::render
