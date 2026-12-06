// Textures (the D3D9 A8R8G8B8 / X8R8G8B8 textures of the original) and render targets.
//
// The original loads its images with D3DXCreateTextureFromFileInMemoryEx
// format 0x15 = D3DFMT_A8R8G8B8, MANAGED pool. A8R8G8B8 is BGRA byte order in memory, which is
// DXGI B8G8R8A8_UNORM: decoded TGA/BMP pixels are uploaded unchanged. Formats are UNORM (not
// sRGB) on purpose, like the D3D9 originals.
#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <cstdint>
#include <string>
#include <vector>

#include "engine/render/image.h"

namespace fc::render {

using Microsoft::WRL::ComPtr;

enum class TextureFormat : std::uint8_t {
  A8R8G8B8,  // DXGI B8G8R8A8_UNORM
  X8R8G8B8,  // DXGI B8G8R8X8_UNORM: alpha reads as 1
};

struct TextureDesc {
  int width = 0;
  int height = 0;
  TextureFormat format = TextureFormat::A8R8G8B8;
  // Mip levels: 1 = none (default), 0 = full chain built with a 2x2 box filter.
  int mip_levels = 1;
};

class Texture {
 public:
  Texture() = default;

  // `bgra` points to width*height pixels in B,G,R,A byte order, `pitch` bytes per row
  // (0 = width*4). Rows top to bottom.
  bool create(ID3D11Device* device, const TextureDesc& desc, const std::uint8_t* bgra, int pitch,
              std::string& error);
  // Convenience: from an RGBA Image (swizzled to BGRA on upload).
  bool create_from_rgba(ID3D11Device* device, const Image& rgba, TextureFormat format,
                        int mip_levels, std::string& error);
  // Replaces the pixels of mip 0 (and rebuilds the chain). Same size order as create.
  void update(ID3D11DeviceContext* context, const std::uint8_t* bgra, int pitch);

  bool valid() const { return srv_ != nullptr; }
  int width() const { return desc_.width; }
  int height() const { return desc_.height; }
  int mip_levels() const { return levels_; }
  TextureFormat format() const { return desc_.format; }
  ID3D11ShaderResourceView* srv() const { return srv_.Get(); }
  ID3D11Texture2D* texture() const { return texture_.Get(); }

 protected:
  TextureDesc desc_;
  int levels_ = 1;
  ComPtr<ID3D11Texture2D> texture_;
  ComPtr<ID3D11ShaderResourceView> srv_;
};

// An offscreen colour target with an optional D24S8 depth buffer that can also be sampled as a
// texture (D3D9 CreateTexture(D3DUSAGE_RENDERTARGET) + CreateDepthStencilSurface; the client
// renders to texture).
class RenderTarget : public Texture {
 public:
  bool create(ID3D11Device* device, int width, int height, bool with_depth, std::string& error);
  ID3D11RenderTargetView* rtv() const { return rtv_.Get(); }
  ID3D11DepthStencilView* dsv() const { return dsv_.Get(); }

 private:
  ComPtr<ID3D11RenderTargetView> rtv_;
  ComPtr<ID3D11Texture2D> depth_;
  ComPtr<ID3D11DepthStencilView> dsv_;
};

// Number of mip levels of a full chain for a width x height texture.
int full_mip_count(int width, int height);

// Next mip level of a BGRA8 image with a 2x2 box filter (D3DX_FILTER_BOX; odd sizes clamp).
std::vector<std::uint8_t> box_downsample_bgra(const std::uint8_t* src, int width, int height,
                                              int& out_width, int& out_height);

}  // namespace fc::render
