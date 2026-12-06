// WARP render tests: deterministic, no GPU or window needed.
#include <catch2/catch_test_macros.hpp>

#include "engine/render/device.h"
#include "../unit/test_support.h"

#pragma warning(push, 0)
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include <stb_image.h>
#pragma warning(pop)

using fc::render::ComPtr;

TEST_CASE("render.color_from_argb", "[render]") {
  constexpr auto c = fc::render::Color::from_argb(0x80FF3300u);
  STATIC_REQUIRE(c.r == 1.0f);
  STATIC_REQUIRE(c.g == 0x33 / 255.0f);
  STATIC_REQUIRE(c.b == 0.0f);
  STATIC_REQUIRE(c.a == 0x80 / 255.0f);
  STATIC_REQUIRE(fc::render::kOriginalClearArgb == 0xFF000000u);
}

TEST_CASE("render.warp_clear_readback_png", "[render]") {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> ctx;
  std::string err;
  fc::render::DeviceDesc desc;
  desc.warp = true;
  REQUIRE(fc::render::create_device(desc, device, ctx, err));
  INFO("adapter: " << fc::render::adapter_name(device.Get()));

  D3D11_TEXTURE2D_DESC td{};
  td.Width = 64;
  td.Height = 32;
  td.MipLevels = 1;
  td.ArraySize = 1;
  td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  td.SampleDesc.Count = 1;
  td.Usage = D3D11_USAGE_DEFAULT;
  td.BindFlags = D3D11_BIND_RENDER_TARGET;
  ComPtr<ID3D11Texture2D> tex;
  ComPtr<ID3D11RenderTargetView> rtv;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&td, nullptr, &tex)));
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(tex.Get(), nullptr, &rtv)));

  const auto color = fc::render::Color::from_argb(0xFF3366CCu);
  const float rgba[4] = {color.r, color.g, color.b, color.a};
  ctx->ClearRenderTargetView(rtv.Get(), rgba);

  fc::render::Image img;
  REQUIRE(fc::render::read_texture_rgba(device.Get(), ctx.Get(), tex.Get(), img, err));
  REQUIRE(img.width == 64);
  REQUIRE(img.height == 32);
  for (int y = 0; y < img.height; ++y)
    for (int x = 0; x < img.width; ++x) {
      const auto* p = img.pixel(x, y);
      if (p[0] != 0x33 || p[1] != 0x66 || p[2] != 0xCC || p[3] != 0xFF)
        FAIL("pixel " << x << "," << y << " = " << int(p[0]) << "," << int(p[1]) << "," << int(p[2]));
    }

  // PNG round trip (RGB, alpha dropped).
  fc::test::TempDir tmp;
  const auto png = tmp.path / L"clear.png";
  REQUIRE(fc::render::write_png_rgb(png, img, err));
  const std::string bytes = fc::test::read_file(png);
  int w = 0, h = 0, n = 0;
  unsigned char* data = stbi_load_from_memory(reinterpret_cast<const unsigned char*>(bytes.data()),
                                              static_cast<int>(bytes.size()), &w, &h, &n, 0);
  REQUIRE(data != nullptr);
  CHECK(w == 64);
  CHECK(h == 32);
  CHECK(n == 3);
  CHECK(data[0] == 0x33);
  CHECK(data[1] == 0x66);
  CHECK(data[2] == 0xCC);
  stbi_image_free(data);
}
