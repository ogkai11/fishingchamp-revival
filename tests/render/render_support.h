// Helpers for the WARP render tests: an offscreen FfpDevice rig, PNG output for inspection,
// image comparison, and a PRIVATE minimal reader for one TGA inside an .IGD archive.
//
// The IGD/TGA reader exists only so render.blit_exact can run before phase A1 lands (the real
// archive and image code lives in engine/assets). It reads the installed game read-only and
// never writes extracted content anywhere.
#pragma once

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "engine/render/device.h"
#include "engine/render/ffp_device.h"
#include "engine/render/image.h"
#include "engine/render/texture.h"

#pragma warning(push, 0)
#include <stb_image.h>
#pragma warning(pop)

namespace fc::test {

// Output folder for screenshots written by the render tests (build/win64/test_out/render).
inline std::filesystem::path render_out_dir() {
  return std::filesystem::path(FC_TEST_OUT_DIR) / L"render";
}

struct WarpRig {
  render::ComPtr<ID3D11Device> device;
  render::ComPtr<ID3D11DeviceContext> context;
  render::RenderTarget target;
  render::FfpDevice ffp;

  // FC_D3D_DEBUG=1: create the device with the D3D11 debug layer; read() then fails the test on
  // any debug-layer error or warning.
  bool debug = false;

  void init(int w, int h) {
    std::string err;
    render::DeviceDesc desc;
    desc.warp = true;
    char env[8] = {};
    debug = GetEnvironmentVariableA("FC_D3D_DEBUG", env, sizeof(env)) > 0 && env[0] == '1';
    desc.debug_layer = debug;
    REQUIRE(render::create_device(desc, device, context, err));
    INFO(err);
    REQUIRE(target.create(device.Get(), w, h, true, err));
    REQUIRE(ffp.create(device.Get(), context.Get(), err));
    ffp.set_default_target(target.rtv(), target.dsv(), w, h);
  }

  render::Image read() {
    render::Image img;
    std::string err;
    REQUIRE(render::read_texture_rgba(device.Get(), context.Get(), target.texture(), img, err));
    check_debug_layer();
    return img;
  }

  void check_debug_layer() {
    if (!debug) return;
    render::ComPtr<ID3D11InfoQueue> q;
    if (FAILED(device.As(&q))) {
      WARN("FC_D3D_DEBUG=1 but the debug layer is not installed");
      return;
    }
    std::string problems;
    for (UINT64 i = 0, n = q->GetNumStoredMessages(); i < n; ++i) {
      SIZE_T len = 0;
      q->GetMessage(i, nullptr, &len);
      std::vector<char> buf(len);
      auto* m = reinterpret_cast<D3D11_MESSAGE*>(buf.data());
      if (FAILED(q->GetMessage(i, m, &len))) continue;
      if (m->Severity <= D3D11_MESSAGE_SEVERITY_WARNING)
        problems += std::string(m->pDescription, m->DescriptionByteLength) + "\n";
    }
    q->ClearStoredMessages();
    INFO(problems);
    CHECK(problems.empty());
  }
};

inline void save_png(const render::Image& img, const std::string& name) {
  std::string err;
  const auto file = render_out_dir() / (name + ".png");
  if (!render::write_png_rgb(file, img, err)) WARN("could not write " << file.string() << ": " << err);
}

inline render::Image load_png(const std::filesystem::path& file) {
  render::Image img;
  std::ifstream in(file, std::ios::binary);
  const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  int w = 0, h = 0, n = 0;
  unsigned char* data = stbi_load_from_memory(reinterpret_cast<const unsigned char*>(bytes.data()),
                                              static_cast<int>(bytes.size()), &w, &h, &n, 4);
  if (!data) return img;
  img.width = w;
  img.height = h;
  img.rgba.assign(data, data + static_cast<size_t>(w) * h * 4);
  stbi_image_free(data);
  return img;
}

// RMSE over R, G, B (0..255 scale), as tools/imgdiff.py computes it.
inline double rmse_rgb(const render::Image& a, const render::Image& b, int* max_diff = nullptr) {
  double sum = 0;
  int mx = 0;
  const size_t n = static_cast<size_t>(a.width) * a.height;
  for (size_t i = 0; i < n; ++i)
    for (int c = 0; c < 3; ++c) {
      const int d = static_cast<int>(a.rgba[i * 4 + c]) - static_cast<int>(b.rgba[i * 4 + c]);
      sum += static_cast<double>(d) * d;
      mx = std::max(mx, std::abs(d));
    }
  if (max_diff) *max_diff = mx;
  return std::sqrt(sum / (static_cast<double>(n) * 3));
}

// ---- private IGD entry + TGA decode (see the header comment)

// Returns the bytes of `name` (case-insensitive) inside an IGD archive; empty when missing.
// Layout (SH/tools/igd.py): magic AA FF AA FF, u32 timestamp, u32 version, u32 count at 4..15,
// header 0x8C bytes; then `count` entries of 0x94 bytes: name[0x78], u32 ts, u32 size, u32 offset.
inline std::string igd_read(const std::filesystem::path& archive, const std::string& name) {
  std::ifstream f(archive, std::ios::binary);
  char hdr[0x8C];
  if (!f.read(hdr, sizeof(hdr)) || std::memcmp(hdr, "\xAA\xFF\xAA\xFF", 4) != 0) return {};
  std::uint32_t count = 0;
  std::memcpy(&count, hdr + 12, 4);
  auto upper = [](std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
  };
  const std::string want = upper(name);
  for (std::uint32_t i = 0; i < count; ++i) {
    char e[0x94];
    if (!f.read(e, sizeof(e))) return {};
    const std::string entry(e, strnlen(e, 0x78));
    if (upper(entry) != want) continue;
    std::uint32_t size = 0, offset = 0;
    std::memcpy(&size, e + 0x78 + 4, 4);
    std::memcpy(&offset, e + 0x78 + 8, 4);
    std::string data(size, '\0');
    f.seekg(offset);
    if (!f.read(data.data(), size)) return {};
    return data;
  }
  return {};
}

struct BgraImage {
  int width = 0, height = 0;
  std::vector<std::uint8_t> bgra;  // rows top to bottom
};

// Uncompressed (type 2) or RLE (type 10) true-colour TGA, 24 or 32 bits.
inline bool tga_decode(const std::string& file, BgraImage& out) {
  if (file.size() < 18) return false;
  const auto* d = reinterpret_cast<const std::uint8_t*>(file.data());
  const int id_len = d[0], type = d[2];
  const int w = d[12] | (d[13] << 8), h = d[14] | (d[15] << 8), bpp = d[16], desc = d[17];
  if ((type != 2 && type != 10) || (bpp != 24 && bpp != 32) || w <= 0 || h <= 0) return false;
  const int bytes = bpp / 8;
  std::vector<std::uint8_t> px(static_cast<size_t>(w) * h * 4);
  size_t pos = 18 + id_len + (d[1] ? (d[5] | (d[6] << 8)) * ((d[7] + 7) / 8) : 0);
  size_t n = 0;
  const size_t total = static_cast<size_t>(w) * h;
  auto put = [&](const std::uint8_t* p) {
    px[n * 4 + 0] = p[0];
    px[n * 4 + 1] = p[1];
    px[n * 4 + 2] = p[2];
    px[n * 4 + 3] = bytes == 4 ? p[3] : 255;
    ++n;
  };
  while (n < total) {
    if (type == 2) {
      if (pos + bytes > file.size()) return false;
      put(d + pos);
      pos += bytes;
    } else {
      if (pos >= file.size()) return false;
      const int head = d[pos++];
      const int cnt = (head & 0x7F) + 1;
      if (head & 0x80) {
        if (pos + bytes > file.size()) return false;
        for (int k = 0; k < cnt && n < total; ++k) put(d + pos);
        pos += bytes;
      } else {
        for (int k = 0; k < cnt && n < total; ++k) {
          if (pos + bytes > file.size()) return false;
          put(d + pos);
          pos += bytes;
        }
      }
    }
  }
  out.width = w;
  out.height = h;
  out.bgra.resize(px.size());
  const bool top_down = (desc & 0x20) != 0;
  for (int y = 0; y < h; ++y) {
    const int src_row = top_down ? y : h - 1 - y;
    std::memcpy(&out.bgra[static_cast<size_t>(y) * w * 4], &px[static_cast<size_t>(src_row) * w * 4],
                static_cast<size_t>(w) * 4);
  }
  return true;
}

}  // namespace fc::test
