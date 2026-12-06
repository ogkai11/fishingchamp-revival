#include "engine/render/vertex_layout.h"

#include <algorithm>
#include <format>

#include "engine/render/d3d9_enums.h"

namespace fc::render {

using namespace d3d9;

std::uint32_t VertexFeatures::key() const {
  return (rhw ? 1u : 0u) | (normal ? 2u : 0u) | (psize ? 4u : 0u) | (diffuse ? 8u : 0u) |
         (specular ? 16u : 0u) | (static_cast<std::uint32_t>(tex_count) << 5);
}

namespace {

std::uint32_t decl_size(DeclType t) {
  switch (t) {
    case DeclType::Float1: return 4;
    case DeclType::Float2: return 8;
    case DeclType::Float3: return 12;
    case DeclType::Float4: return 16;
    case DeclType::D3DColor: return 4;
  }
  return 0;
}

}  // namespace

std::uint32_t fvf_vertex_size(std::uint32_t f) {
  std::uint32_t size = 0;
  if ((f & fvf::POSITION_MASK) == fvf::XYZ) size += 12;
  if ((f & fvf::POSITION_MASK) == fvf::XYZRHW) size += 16;
  if (f & fvf::NORMAL) size += 12;
  if (f & fvf::PSIZE) size += 4;
  if (f & fvf::DIFFUSE) size += 4;
  if (f & fvf::SPECULAR) size += 4;
  size += ((f & fvf::TEXCOUNT_MASK) >> fvf::TEXCOUNT_SHIFT) * 8;
  return size;
}

bool VertexLayout::from_fvf(std::uint32_t f, VertexLayout& out, std::string& error) {
  const std::uint32_t known = fvf::POSITION_MASK | fvf::NORMAL | fvf::PSIZE | fvf::DIFFUSE |
                              fvf::SPECULAR | fvf::TEXCOUNT_MASK;
  const std::uint32_t pos = f & fvf::POSITION_MASK;
  const std::uint32_t tex = (f & fvf::TEXCOUNT_MASK) >> fvf::TEXCOUNT_SHIFT;
  if ((f & ~known) != 0 || (pos != 0 && pos != fvf::XYZ && pos != fvf::XYZRHW) || tex > 2) {
    error = std::format("unsupported FVF 0x{:X} (supported: XYZ or XYZRHW, NORMAL, PSIZE, "
                        "DIFFUSE, SPECULAR, TEX0..TEX2 with 2D coordinates)", f);
    return false;
  }
  std::vector<VertexElement> e;
  std::uint16_t off = 0;
  auto add = [&](DeclType t, DeclUsage u, std::uint8_t idx) {
    e.push_back(VertexElement{0, off, t, u, idx});
    off = static_cast<std::uint16_t>(off + decl_size(t));
  };
  if (pos == fvf::XYZ) add(DeclType::Float3, DeclUsage::Position, 0);
  if (pos == fvf::XYZRHW) add(DeclType::Float4, DeclUsage::PositionT, 0);
  if (f & fvf::NORMAL) add(DeclType::Float3, DeclUsage::Normal, 0);
  if (f & fvf::PSIZE) add(DeclType::Float1, DeclUsage::PSize, 0);
  if (f & fvf::DIFFUSE) add(DeclType::D3DColor, DeclUsage::Color, 0);
  if (f & fvf::SPECULAR) add(DeclType::D3DColor, DeclUsage::Color, 1);
  for (std::uint32_t i = 0; i < tex; ++i)
    add(DeclType::Float2, DeclUsage::TexCoord, static_cast<std::uint8_t>(i));
  out = VertexLayout{};
  out.elements_ = std::move(e);
  out.fvf_ = f;
  return out.finish(error);
}

bool VertexLayout::from_elements(std::vector<VertexElement> elements, VertexLayout& out,
                                 std::string& error) {
  out = VertexLayout{};
  out.elements_ = std::move(elements);
  return out.finish(error);
}

bool VertexLayout::finish(std::string& error) {
  VertexFeatures f;
  bool has_pos = false;
  for (const auto& e : elements_) {
    switch (e.usage) {
      case DeclUsage::Position:
        if (e.type != DeclType::Float3 || e.usage_index != 0) goto bad;
        has_pos = true;
        break;
      case DeclUsage::PositionT:
        if (e.type != DeclType::Float4 || e.usage_index != 0) goto bad;
        has_pos = true;
        f.rhw = true;
        break;
      case DeclUsage::Normal:
        if (e.type != DeclType::Float3) goto bad;
        f.normal = true;
        break;
      case DeclUsage::PSize:
        if (e.type != DeclType::Float1) goto bad;
        f.psize = true;
        break;
      case DeclUsage::Color:
        if (e.type != DeclType::D3DColor || e.usage_index > 1) goto bad;
        (e.usage_index == 0 ? f.diffuse : f.specular) = true;
        break;
      case DeclUsage::TexCoord:
        if (e.type != DeclType::Float2 || e.usage_index > 1) goto bad;
        if (e.usage_index + 1 > f.tex_count) f.tex_count = e.usage_index + 1;
        break;
    }
    continue;
  bad:
    error = std::format("unsupported vertex element (usage {}, index {}, type {})",
                        static_cast<int>(e.usage), e.usage_index, static_cast<int>(e.type));
    return false;
  }
  if (!has_pos) {
    error = "vertex layout has no POSITION/POSITIONT element";
    return false;
  }
  // A set texcoord 1 without set 0 still needs both shader inputs; require contiguous sets.
  int sets = 0;
  for (const auto& e : elements_)
    if (e.usage == DeclUsage::TexCoord) sets |= 1 << e.usage_index;
  if (f.tex_count == 2 && sets != 3) {
    error = "TEXCOORD1 without TEXCOORD0 is not supported";
    return false;
  }
  features_ = f;
  // FNV-1a over the elements.
  std::uint64_t h = 1469598103934665603ull;
  for (const auto& e : elements_) {
    const std::uint64_t v = (std::uint64_t{e.stream} << 48) | (std::uint64_t{e.offset} << 32) |
                            (std::uint64_t{static_cast<std::uint8_t>(e.type)} << 16) |
                            (std::uint64_t{static_cast<std::uint8_t>(e.usage)} << 8) | e.usage_index;
    for (int i = 0; i < 8; ++i) {
      h ^= (v >> (i * 8)) & 0xFF;
      h *= 1099511628211ull;
    }
  }
  id_ = h;
  return true;
}

std::uint32_t VertexLayout::stream_stride(std::uint16_t stream) const {
  std::uint32_t end = 0;
  for (const auto& e : elements_)
    if (e.stream == stream) end = std::max<std::uint32_t>(end, e.offset + decl_size(e.type));
  return end;
}

std::string VertexLayout::describe() const {
  if (fvf_) return std::format("FVF 0x{:X}", fvf_);
  return std::format("declaration ({} elements)", elements_.size());
}

}  // namespace fc::render
