#include "engine/assets/image.h"

#include <array>
#include <bit>
#include <climits>
#include <cstring>
#include <algorithm>
#include <format>

namespace fc::assets {
namespace {

std::uint16_t le16(const std::uint8_t* p) {
  return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}
std::uint32_t le32(const std::uint8_t* p) {
  return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
         (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

struct Bgra {
  std::uint8_t b = 0, g = 0, r = 0, a = 255;
};

// Expands an n-bit channel value to 8 bits with rounding: v * 255 / (2^n - 1).
std::uint8_t expand_bits(std::uint32_t v, int bits) {
  if (bits <= 0) return 0;
  if (bits >= 8) return static_cast<std::uint8_t>(v >> (bits - 8));
  const std::uint32_t max = (1u << bits) - 1;
  return static_cast<std::uint8_t>((v * 255 + max / 2) / max);
}

// 15/16-bit A1R5G5B5 (TGA and BMP 555 share it). Alpha only when the format declares it.
Bgra from_555(std::uint16_t v, bool use_alpha) {
  Bgra c;
  c.b = expand_bits(v & 31u, 5);
  c.g = expand_bits((v >> 5) & 31u, 5);
  c.r = expand_bits((v >> 10) & 31u, 5);
  c.a = use_alpha ? ((v & 0x8000u) ? 255 : 0) : 255;
  return c;
}

bool check_dims(long long w, long long h, std::string& error) {
  if (w <= 0 || h <= 0 || w > kMaxImageDimension || h > kMaxImageDimension) {
    error = std::format("unsupported image size {}x{}", w, h);
    return false;
  }
  return true;
}

void put(Image& img, int x, int y, Bgra c) {
  std::uint8_t* p = img.pixel(x, y);
  p[0] = c.b;
  p[1] = c.g;
  p[2] = c.r;
  p[3] = c.a;
}

// ------------------------------------------------------------------ TGA

struct TgaReader {
  std::span<const std::uint8_t> d;
  std::size_t pos = 0;
  bool take(std::size_t n, const std::uint8_t*& p) {
    if (n > d.size() - pos) return false;
    p = d.data() + pos;
    pos += n;
    return true;
  }
};

}  // namespace

std::uint32_t Image::argb(int x, int y) const {
  const std::uint8_t* p = pixel(x, y);
  return (static_cast<std::uint32_t>(p[3]) << 24) | (static_cast<std::uint32_t>(p[2]) << 16) |
         (static_cast<std::uint32_t>(p[1]) << 8) | p[0];
}

bool decode_tga(std::span<const std::uint8_t> data, Image& out, std::string& error) {
  if (data.size() < 18) {
    error = "TGA: file shorter than the 18-byte header";
    return false;
  }
  const std::uint8_t* h = data.data();
  const int id_length = h[0];
  const int cmap_type = h[1];
  const int type = h[2];
  const int cmap_first = le16(h + 3);
  const int cmap_length = le16(h + 5);
  const int cmap_bits = h[7];
  const int width = le16(h + 12);
  const int height = le16(h + 14);
  const int bpp = h[16];
  const int desc = h[17];
  const int alpha_bits = desc & 0x0F;
  const bool right_to_left = (desc & 0x10) != 0;
  const bool top_down = (desc & 0x20) != 0;

  if (type != 1 && type != 2 && type != 3 && type != 9 && type != 10 && type != 11) {
    error = std::format("TGA: unsupported image type {}", type);
    return false;
  }
  if (!check_dims(width, height, error)) return false;
  const bool rle = type >= 9;
  const int base = type & 7;  // 1 colour-mapped, 2 true colour, 3 grey
  if (cmap_type != 0 && cmap_type != 1) {
    error = std::format("TGA: bad colour map type {}", cmap_type);
    return false;
  }
  if (base == 1 && cmap_type != 1) {
    error = "TGA: colour-mapped image without a colour map";
    return false;
  }

  TgaReader rd{data, 18};
  const std::uint8_t* p = nullptr;
  if (!rd.take(static_cast<std::size_t>(id_length), p)) {
    error = "TGA: truncated image id";
    return false;
  }

  // Colour map (present even for true-colour images when cmap_type == 1; then just skipped).
  std::vector<Bgra> palette;
  if (cmap_type == 1) {
    if (cmap_bits != 15 && cmap_bits != 16 && cmap_bits != 24 && cmap_bits != 32) {
      error = std::format("TGA: unsupported colour map entry size {}", cmap_bits);
      return false;
    }
    const std::size_t eb = static_cast<std::size_t>((cmap_bits + 7) / 8);
    if (!rd.take(eb * cmap_length, p)) {
      error = "TGA: truncated colour map";
      return false;
    }
    palette.resize(static_cast<std::size_t>(cmap_length));
    for (int i = 0; i < cmap_length; ++i, p += eb) {
      Bgra c;
      if (eb == 2) {
        c = from_555(le16(p), alpha_bits > 0);
      } else {
        c.b = p[0];
        c.g = p[1];
        c.r = p[2];
        c.a = (eb == 4 && alpha_bits > 0) ? p[3] : 255;
      }
      palette[static_cast<std::size_t>(i)] = c;
    }
  }

  // Validate the pixel depth for the image kind.
  bool depth_ok = false;
  bool has_alpha = false;
  switch (base) {
    case 1:
      depth_ok = bpp == 8 || bpp == 16;
      has_alpha = alpha_bits > 0 && (cmap_bits == 32 || cmap_bits == 16);
      break;
    case 2:
      depth_ok = bpp == 15 || bpp == 16 || bpp == 24 || bpp == 32;
      has_alpha = alpha_bits > 0 && (bpp == 16 || bpp == 32);
      break;
    case 3:
      depth_ok = bpp == 8 || bpp == 16;
      has_alpha = alpha_bits > 0 && bpp == 16;
      break;
  }
  if (!depth_ok) {
    error = std::format("TGA: {} bpp is not valid for image type {}", bpp, type);
    return false;
  }
  const std::size_t pb = static_cast<std::size_t>((bpp + 7) / 8);

  auto convert = [&](const std::uint8_t* s, Bgra& c) -> bool {
    switch (base) {
      case 1: {
        int index = (pb == 1 ? s[0] : le16(s)) - cmap_first;
        if (index < 0 || index >= static_cast<int>(palette.size())) {
          error = std::format("TGA: colour index {} outside the colour map", index + cmap_first);
          return false;
        }
        c = palette[static_cast<std::size_t>(index)];
        return true;
      }
      case 2:
        if (pb == 2) {
          c = from_555(le16(s), has_alpha);
        } else {
          c.b = s[0];
          c.g = s[1];
          c.r = s[2];
          c.a = (pb == 4 && has_alpha) ? s[3] : 255;
        }
        return true;
      default:  // grey, optionally with alpha
        c.b = c.g = c.r = s[0];
        c.a = (pb == 2 && has_alpha) ? s[1] : 255;
        return true;
    }
  };

  // Decode in file order into a linear pixel list, then place rows by the origin bits.
  const std::size_t count = static_cast<std::size_t>(width) * height;
  std::vector<Bgra> linear(count);
  if (!rle) {
    if (!rd.take(pb * count, p)) {
      error = "TGA: truncated pixel data";
      return false;
    }
    for (std::size_t i = 0; i < count; ++i, p += pb) {
      if (!convert(p, linear[i])) return false;
    }
  } else {
    // Packets may cross scanlines (the 1.0 spec forbids it, real writers do it anyway).
    std::size_t i = 0;
    while (i < count) {
      if (!rd.take(1, p)) {
        error = "TGA: truncated RLE packet header";
        return false;
      }
      const std::uint8_t packet = *p;
      std::size_t n = static_cast<std::size_t>(packet & 0x7F) + 1;
      if (n > count - i) n = count - i;  // tolerate a last packet that overruns the image
      if (packet & 0x80) {
        Bgra c;
        if (!rd.take(pb, p)) {
          error = "TGA: truncated RLE run";
          return false;
        }
        if (!convert(p, c)) return false;
        for (std::size_t k = 0; k < n; ++k) linear[i++] = c;
      } else {
        if (!rd.take(pb * n, p)) {
          error = "TGA: truncated RLE raw packet";
          return false;
        }
        for (std::size_t k = 0; k < n; ++k, p += pb) {
          if (!convert(p, linear[i++])) return false;
        }
      }
    }
  }

  Image img;
  img.width = width;
  img.height = height;
  img.bgra.resize(count * 4);
  img.source_format = ImageFormat::Tga;
  img.source_bpp = bpp;
  img.source_alpha = has_alpha;
  img.source_rle = rle;
  img.source_top_down = top_down;
  for (int row = 0; row < height; ++row) {
    const int y = top_down ? row : height - 1 - row;
    for (int col = 0; col < width; ++col) {
      const int x = right_to_left ? width - 1 - col : col;
      put(img, x, y, linear[static_cast<std::size_t>(row) * width + col]);
    }
  }
  out = std::move(img);
  return true;
}

// ------------------------------------------------------------------ BMP

namespace {

struct Mask {
  std::uint32_t mask = 0;
  int shift = 0;
  int bits = 0;
  explicit Mask(std::uint32_t m = 0) : mask(m) {
    if (m) {
      shift = std::countr_zero(m);
      bits = std::popcount(m);
    }
  }
  std::uint8_t get(std::uint32_t v) const {
    return expand_bits((v & mask) >> shift, bits);
  }
};

bool contiguous(std::uint32_t m) {
  if (!m) return true;
  const std::uint32_t s = m >> std::countr_zero(m);
  return (s & (s + 1)) == 0;
}

}  // namespace

bool decode_bmp(std::span<const std::uint8_t> data, Image& out, std::string& error) {
  const std::size_t size = data.size();
  const std::uint8_t* d = data.data();
  if (size < 26 || d[0] != 'B' || d[1] != 'M') {
    error = "BMP: missing BM signature or header";
    return false;
  }
  const std::uint32_t pixel_offset = le32(d + 10);
  const std::uint32_t header_size = le32(d + 14);
  long long width = 0, height = 0;
  int bpp = 0;
  std::uint32_t compression = 0;
  std::uint32_t colors_used = 0;
  std::size_t palette_entry = 4;
  std::uint32_t masks[4] = {0, 0, 0, 0};
  std::size_t palette_pos = 14 + static_cast<std::size_t>(header_size);

  if (header_size == 12) {  // BITMAPCOREHEADER
    width = le16(d + 18);
    height = static_cast<std::int16_t>(le16(d + 20));
    bpp = le16(d + 24);
    palette_entry = 3;
  } else if (header_size >= 40 && header_size <= 124) {
    if (size < 14 + static_cast<std::size_t>(header_size)) {
      error = "BMP: truncated info header";
      return false;
    }
    width = static_cast<std::int32_t>(le32(d + 18));
    height = static_cast<std::int32_t>(le32(d + 22));
    bpp = le16(d + 28);
    compression = le32(d + 30);
    colors_used = le32(d + 46);
    if (compression == 3 || compression == 6) {
      if (header_size >= 52) {
        masks[0] = le32(d + 54);
        masks[1] = le32(d + 58);
        masks[2] = le32(d + 62);
        if (header_size >= 56) masks[3] = le32(d + 66);
      } else {
        // A 40-byte header is followed by 3 (BI_BITFIELDS) or 4 (BI_ALPHABITFIELDS) masks.
        const std::size_t n = compression == 6 ? 4 : 3;
        if (size < 54 + 4 * n) {
          error = "BMP: truncated bit field masks";
          return false;
        }
        for (std::size_t i = 0; i < n; ++i) masks[i] = le32(d + 54 + 4 * i);
        palette_pos += 4 * n;
      }
    } else if (header_size >= 56) {
      masks[3] = le32(d + 66);  // V4/V5 alpha mask is only honoured with bit fields (below)
    }
  } else {
    error = std::format("BMP: unsupported info header size {}", header_size);
    return false;
  }
  if (height == LLONG_MIN) height = 0;
  const bool top_down = height < 0;
  if (top_down) height = -height;
  if (!check_dims(width, height, error)) return false;
  const int w = static_cast<int>(width);
  const int h = static_cast<int>(height);

  const bool rle8 = compression == 1;
  const bool rle4 = compression == 2;
  if (rle8 && bpp != 8) {
    error = "BMP: RLE8 needs 8 bpp";
    return false;
  }
  if (rle4 && bpp != 4) {
    error = "BMP: RLE4 needs 4 bpp";
    return false;
  }
  if ((rle8 || rle4) && top_down) {
    error = "BMP: RLE bitmaps cannot be top-down";
    return false;
  }
  if (compression > 3 && compression != 6) {
    error = std::format("BMP: unsupported compression {}", compression);
    return false;
  }
  if ((compression == 3 || compression == 6) && bpp != 16 && bpp != 32) {
    error = std::format("BMP: bit fields with {} bpp", bpp);
    return false;
  }
  if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32) {
    error = std::format("BMP: unsupported {} bpp", bpp);
    return false;
  }

  // Palette (1/4/8 bpp).
  std::vector<Bgra> palette;
  if (bpp <= 8) {
    std::size_t n = colors_used ? colors_used : (1u << bpp);
    if (n > 256) n = 256;
    // A palette never overlaps the pixels: files that store fewer entries than the header
    // implies (common with core headers) get the ones that fit before the pixel offset.
    if (pixel_offset > palette_pos) {
      n = std::min<std::size_t>(n, (pixel_offset - palette_pos) / palette_entry);
    }
    if (palette_pos > size || n * palette_entry > size - palette_pos) {
      error = "BMP: truncated palette";
      return false;
    }
    palette.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
      const std::uint8_t* q = d + palette_pos + i * palette_entry;
      palette[i] = Bgra{q[0], q[1], q[2], 255};
    }
  }

  // Channel masks for 16/32 bpp.
  bool has_alpha = false;
  Mask mr, mg, mb, ma;
  if (bpp == 16 || bpp == 32) {
    if (compression == 3 || compression == 6) {
      for (std::uint32_t m : masks) {
        if (!contiguous(m)) {
          error = "BMP: non-contiguous bit field mask";
          return false;
        }
      }
      mr = Mask(masks[0]);
      mg = Mask(masks[1]);
      mb = Mask(masks[2]);
      ma = Mask(masks[3]);
      has_alpha = masks[3] != 0;
    } else if (bpp == 16) {
      mr = Mask(0x7C00);
      mg = Mask(0x03E0);
      mb = Mask(0x001F);
    } else {
      mr = Mask(0x00FF0000);
      mg = Mask(0x0000FF00);
      mb = Mask(0x000000FF);
    }
  }

  if (pixel_offset >= size) {
    error = "BMP: pixel data offset past the end of the file";
    return false;
  }
  const std::uint8_t* px = d + pixel_offset;
  const std::size_t avail = size - pixel_offset;

  Image img;
  img.width = w;
  img.height = h;
  img.bgra.assign(static_cast<std::size_t>(w) * h * 4, 0);
  img.source_format = ImageFormat::Bmp;
  img.source_bpp = bpp;
  img.source_alpha = has_alpha;
  img.source_rle = rle8 || rle4;
  img.source_top_down = top_down;

  auto pal = [&](std::size_t index) {
    // Out-of-range indices read as black (the palette is shorter than the index range).
    return index < palette.size() ? palette[index] : Bgra{0, 0, 0, 255};
  };

  if (rle8 || rle4) {
    // Decode to an index buffer (rows bottom to top as stored), then map through the palette.
    // Pixels skipped by end-of-line / delta codes keep index 0.
    std::vector<std::uint8_t> idx(static_cast<std::size_t>(w) * h, 0);
    std::size_t i = 0;
    int x = 0, row = 0;  // row 0 = bottom row
    auto set = [&](std::uint8_t v) {
      if (x < w && row < h) idx[static_cast<std::size_t>(row) * w + x] = v;
      ++x;
    };
    bool done = false;
    while (!done) {
      if (avail - i < 2) {
        // Missing end-of-bitmap marker: accept what was decoded (Windows does the same).
        break;
      }
      const std::uint8_t n = px[i], v = px[i + 1];
      i += 2;
      if (n > 0) {
        for (int k = 0; k < n; ++k) set(rle8 ? v : ((k & 1) ? (v & 0x0F) : (v >> 4)));
      } else if (v == 0) {
        x = 0;
        ++row;
      } else if (v == 1) {
        done = true;
      } else if (v == 2) {
        if (avail - i < 2) {
          error = "BMP: truncated RLE delta";
          return false;
        }
        x += px[i];
        row += px[i + 1];
        i += 2;
      } else {
        const std::size_t bytes = rle8 ? v : (static_cast<std::size_t>(v) + 1) / 2;
        const std::size_t padded = (bytes + 1) & ~static_cast<std::size_t>(1);
        if (avail - i < padded) {
          error = "BMP: truncated RLE absolute run";
          return false;
        }
        for (int k = 0; k < v; ++k) {
          const std::uint8_t b = px[i + (rle8 ? k : k / 2)];
          set(rle8 ? b : ((k & 1) ? (b & 0x0F) : (b >> 4)));
        }
        i += padded;
      }
      if (row >= h) done = true;
    }
    for (int r = 0; r < h; ++r) {
      for (int c = 0; c < w; ++c) put(img, c, h - 1 - r, pal(idx[static_cast<std::size_t>(r) * w + c]));
    }
    out = std::move(img);
    return true;
  }

  const std::size_t stride = ((static_cast<std::size_t>(w) * bpp + 31) / 32) * 4;
  if (stride * h > avail) {
    error = std::format("BMP: truncated pixel data ({} of {} bytes)", avail, stride * h);
    return false;
  }
  for (int r = 0; r < h; ++r) {
    const std::uint8_t* s = px + stride * r;
    const int y = top_down ? r : h - 1 - r;
    for (int c = 0; c < w; ++c) {
      Bgra col;
      switch (bpp) {
        case 1: col = pal((s[c >> 3] >> (7 - (c & 7))) & 1u); break;
        case 4: col = pal((c & 1) ? (s[c >> 1] & 0x0F) : (s[c >> 1] >> 4)); break;
        case 8: col = pal(s[c]); break;
        case 24: col = Bgra{s[c * 3], s[c * 3 + 1], s[c * 3 + 2], 255}; break;
        default: {
          const std::uint32_t v = bpp == 16 ? le16(s + c * 2) : le32(s + c * 4);
          col.r = mr.get(v);
          col.g = mg.get(v);
          col.b = mb.get(v);
          col.a = has_alpha ? ma.get(v) : 255;
          break;
        }
      }
      put(img, c, y, col);
    }
  }
  out = std::move(img);
  return true;
}

bool decode_image(std::span<const std::uint8_t> data, Image& out, std::string& error,
                  std::string_view name_hint) {
  const bool ok = (data.size() >= 2 && data[0] == 'B' && data[1] == 'M')
                      ? decode_bmp(data, out, error)
                      : decode_tga(data, out, error);
  if (!ok && !name_hint.empty()) error = std::format("{}: {}", name_hint, error);
  return ok;
}

std::size_t apply_color_key(Image& image, std::uint32_t key_argb) {
  std::size_t changed = 0;
  const std::uint8_t kb = static_cast<std::uint8_t>(key_argb);
  const std::uint8_t kg = static_cast<std::uint8_t>(key_argb >> 8);
  const std::uint8_t kr = static_cast<std::uint8_t>(key_argb >> 16);
  const std::uint8_t ka = static_cast<std::uint8_t>(key_argb >> 24);
  for (std::size_t i = 0; i + 3 < image.bgra.size(); i += 4) {
    std::uint8_t* p = &image.bgra[i];
    if (p[0] == kb && p[1] == kg && p[2] == kr && p[3] == ka) {
      std::memset(p, 0, 4);
      ++changed;
    }
  }
  return changed;
}

std::uint64_t fnv1a64(std::span<const std::uint8_t> bytes) {
  std::uint64_t hash = 0xcbf29ce484222325ull;
  for (std::uint8_t b : bytes) {
    hash ^= b;
    hash *= 0x100000001b3ull;
  }
  return hash;
}

}  // namespace fc::assets
