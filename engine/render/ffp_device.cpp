#include "engine/render/ffp_device.h"

#include <d3dcompiler.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

namespace fc::render {

using namespace d3d9;

namespace {

// ffp.hlsl, embedded at build time (cmake/embed_text.cmake).
#include "engine/render/ffp_hlsl.inc"

constexpr std::uint32_t kRingVertexBytes = 4u << 20;
constexpr std::uint32_t kRingIndexBytes = 1u << 20;

struct alignas(16) LightCB {
  float diffuse[4], specular[4], ambient[4], position[4], direction[4], atten[4], spot[4];
};

struct alignas(16) VSConstants {
  float world_view[16];
  float proj[16];
  float normal_matrix[16];
  float tex_matrix[2][16];
  float viewport[4];
  float global_ambient[4];
  float mat_diffuse[4], mat_ambient[4], mat_specular[4], mat_emissive[4];
  float misc[4];
  float point[4];
  float point_scale[4];
  std::int32_t flags[4];
  std::int32_t mat_src[4];
  std::int32_t fog[4];
  std::int32_t tex_gen[2][4];
  std::int32_t point_flags[4];
  LightCB lights[kFfpMaxLights];
};

struct alignas(16) PSConstants {
  std::int32_t ops[4];
  std::int32_t carg[2][4];
  std::int32_t aarg[2][4];
  float tfactor[4];
  float fog_color[4];
  float fog_params[4];
  std::int32_t ps_flags[4];
  std::int32_t ps_fog[4];
};

struct alignas(16) ClearConstants {
  float color[4];
  float depth[4];
};

void put(float (&dst)[4], const ColorValue& c) {
  dst[0] = c.r;
  dst[1] = c.g;
  dst[2] = c.b;
  dst[3] = c.a;
}
void put(float (&dst)[4], float a, float b, float c, float d) {
  dst[0] = a;
  dst[1] = b;
  dst[2] = c;
  dst[3] = d;
}
void put(float (&dst)[16], const Matrix& m) { std::memcpy(dst, m.m, sizeof(dst)); }

D3D11_BLEND blend_factor(std::uint32_t b, bool alpha) {
  switch (b) {
    case blend::ZERO: return D3D11_BLEND_ZERO;
    case blend::ONE: return D3D11_BLEND_ONE;
    case blend::SRCCOLOR: return alpha ? D3D11_BLEND_SRC_ALPHA : D3D11_BLEND_SRC_COLOR;
    case blend::INVSRCCOLOR: return alpha ? D3D11_BLEND_INV_SRC_ALPHA : D3D11_BLEND_INV_SRC_COLOR;
    case blend::SRCALPHA: return D3D11_BLEND_SRC_ALPHA;
    case blend::INVSRCALPHA: return D3D11_BLEND_INV_SRC_ALPHA;
    case blend::DESTALPHA: return D3D11_BLEND_DEST_ALPHA;
    case blend::INVDESTALPHA: return D3D11_BLEND_INV_DEST_ALPHA;
    case blend::DESTCOLOR: return alpha ? D3D11_BLEND_DEST_ALPHA : D3D11_BLEND_DEST_COLOR;
    case blend::INVDESTCOLOR: return alpha ? D3D11_BLEND_INV_DEST_ALPHA : D3D11_BLEND_INV_DEST_COLOR;
    case blend::SRCALPHASAT: return D3D11_BLEND_SRC_ALPHA_SAT;
    case blend::BLENDFACTOR: return D3D11_BLEND_BLEND_FACTOR;
    case blend::INVBLENDFACTOR: return D3D11_BLEND_INV_BLEND_FACTOR;
    default: return D3D11_BLEND_ONE;
  }
}

D3D11_BLEND_OP blend_op(std::uint32_t op) {
  switch (op) {
    case blendop::SUBTRACT: return D3D11_BLEND_OP_SUBTRACT;
    case blendop::REVSUBTRACT: return D3D11_BLEND_OP_REV_SUBTRACT;
    case blendop::MIN: return D3D11_BLEND_OP_MIN;
    case blendop::MAX: return D3D11_BLEND_OP_MAX;
    default: return D3D11_BLEND_OP_ADD;
  }
}

D3D11_COMPARISON_FUNC compare_func(std::uint32_t c) {
  // D3DCMPFUNC and D3D11_COMPARISON_FUNC share the values 1..8.
  return (c >= 1 && c <= 8) ? static_cast<D3D11_COMPARISON_FUNC>(c) : D3D11_COMPARISON_ALWAYS;
}

D3D11_TEXTURE_ADDRESS_MODE address_mode(std::uint32_t a) {
  // D3DTEXTUREADDRESS and D3D11_TEXTURE_ADDRESS_MODE share the values 1..5.
  return (a >= 1 && a <= 5) ? static_cast<D3D11_TEXTURE_ADDRESS_MODE>(a) : D3D11_TEXTURE_ADDRESS_WRAP;
}

DXGI_FORMAT element_format(DeclType t) {
  switch (t) {
    case DeclType::Float1: return DXGI_FORMAT_R32_FLOAT;
    case DeclType::Float2: return DXGI_FORMAT_R32G32_FLOAT;
    case DeclType::Float3: return DXGI_FORMAT_R32G32B32_FLOAT;
    case DeclType::Float4: return DXGI_FORMAT_R32G32B32A32_FLOAT;
    case DeclType::D3DColor: return DXGI_FORMAT_B8G8R8A8_UNORM;  // D3DCOLOR = BGRA in memory
  }
  return DXGI_FORMAT_UNKNOWN;
}

const char* element_semantic(DeclUsage u) {
  switch (u) {
    case DeclUsage::Position: return "POSITION";
    case DeclUsage::PositionT: return "POSITIONT";
    case DeclUsage::Normal: return "NORMAL";
    case DeclUsage::PSize: return "PSIZE";
    case DeclUsage::TexCoord: return "TEXCOORD";
    case DeclUsage::Color: return "COLOR";
  }
  return "UNKNOWN";
}

template <class T>
std::uint64_t hash_bytes(const T& v) {
  const auto* p = reinterpret_cast<const unsigned char*>(&v);
  std::uint64_t h = 1469598103934665603ull;
  for (size_t i = 0; i < sizeof(T); ++i) {
    h ^= p[i];
    h *= 1099511628211ull;
  }
  return h;
}

struct BlendKey {
  std::uint32_t enable, src, dst, op, separate, src_a, dst_a, op_a, mask;
};
struct DepthKey {
  std::uint32_t enable, write, func;
};
struct RasterKey {
  std::uint32_t cull, fill;
};
struct SamplerKey {
  std::uint32_t u, v, w, border, mag, min, mip, bias, max_level, aniso;
};

}  // namespace

struct FfpDevice::Impl {
  struct VsEntry {
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3DBlob> blob;
  };
  std::unordered_map<std::uint32_t, VsEntry> vs;
  std::unordered_map<std::uint64_t, ComPtr<ID3D11InputLayout>> input_layouts;
  ComPtr<ID3D11PixelShader> ps;
  ComPtr<ID3D11GeometryShader> gs_point;
  ComPtr<ID3D11VertexShader> vs_clear;
  ComPtr<ID3D11PixelShader> ps_clear;
  ComPtr<ID3D11Buffer> cb_vs, cb_ps, cb_clear;
  VSConstants vs_last{};
  PSConstants ps_last{};
  bool cb_valid = false;
  RingBuffer ring_vb, ring_ib;
  Texture white;
  std::unordered_map<std::uint64_t, ComPtr<ID3D11BlendState>> blend;
  std::unordered_map<std::uint64_t, ComPtr<ID3D11DepthStencilState>> depth;
  std::unordered_map<std::uint64_t, ComPtr<ID3D11RasterizerState>> raster;
  std::unordered_map<std::uint64_t, ComPtr<ID3D11SamplerState>> sampler;
  ComPtr<ID3D11BlendState> clear_blend_all, clear_blend_none;
  ComPtr<ID3D11DepthStencilState> clear_depth_write, clear_depth_off;
  ComPtr<ID3D11RasterizerState> clear_raster;
  std::uint32_t topology_type = 0;  // D3DPRIMITIVETYPE of the current draw

  bool compile(const char* entry, const char* target, const D3D_SHADER_MACRO* macros,
               ComPtr<ID3DBlob>& out, std::string& error) {
    ComPtr<ID3DBlob> errors;
    const HRESULT hr = D3DCompile(kFfpHlsl, std::strlen(kFfpHlsl), "ffp.hlsl", macros, nullptr,
                                  entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &out, &errors);
    if (FAILED(hr)) {
      error = std::format("ffp.hlsl {} ({}) compile failed: {}", entry, target,
                          errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no log");
      return false;
    }
    return true;
  }
};

FfpDevice::FfpDevice() : impl_(std::make_unique<Impl>()) {}
FfpDevice::~FfpDevice() = default;

std::uint32_t vertex_count_for(std::uint32_t type, std::uint32_t n) {
  switch (type) {
    case pt::POINTLIST: return n;
    case pt::LINELIST: return n * 2;
    case pt::LINESTRIP: return n + 1;
    case pt::TRIANGLELIST: return n * 3;
    case pt::TRIANGLESTRIP:
    case pt::TRIANGLEFAN: return n + 2;
    default: return 0;
  }
}

bool FfpDevice::create(ID3D11Device* device, ID3D11DeviceContext* context, std::string& error) {
  device_ = device;
  context_ = context;
  Impl& m = *impl_;
  ComPtr<ID3DBlob> blob;
  if (!m.compile("ps_main", "ps_4_0", nullptr, blob, error)) return false;
  if (FAILED(device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &m.ps))) {
    error = "CreatePixelShader(ps_main) failed";
    return false;
  }
  // The point geometry shader only reads VSOut, which is the same for every permutation.
  if (!m.compile("gs_point", "gs_4_0", nullptr, blob, error)) return false;
  if (FAILED(device->CreateGeometryShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr,
                                          &m.gs_point))) {
    error = "CreateGeometryShader(gs_point) failed";
    return false;
  }
  if (!m.compile("vs_clear", "vs_4_0", nullptr, blob, error)) return false;
  if (FAILED(device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &m.vs_clear))) {
    error = "CreateVertexShader(vs_clear) failed";
    return false;
  }
  if (!m.compile("ps_clear", "ps_4_0", nullptr, blob, error)) return false;
  if (FAILED(device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &m.ps_clear))) {
    error = "CreatePixelShader(ps_clear) failed";
    return false;
  }

  auto make_cb = [&](UINT size, ComPtr<ID3D11Buffer>& out) {
    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = (size + 15u) & ~15u;
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    return SUCCEEDED(device->CreateBuffer(&bd, nullptr, &out));
  };
  if (!make_cb(sizeof(VSConstants), m.cb_vs) || !make_cb(sizeof(PSConstants), m.cb_ps) ||
      !make_cb(sizeof(ClearConstants), m.cb_clear)) {
    error = "constant buffer creation failed";
    return false;
  }
  if (!m.ring_vb.create(device, D3D11_BIND_VERTEX_BUFFER, kRingVertexBytes, error) ||
      !m.ring_ib.create(device, D3D11_BIND_INDEX_BUFFER, kRingIndexBytes, error))
    return false;
  const std::uint8_t white[4] = {255, 255, 255, 255};
  if (!m.white.create(device, TextureDesc{1, 1, TextureFormat::A8R8G8B8, 1}, white, 4, error)) return false;

  // Fixed states of the viewport clear.
  D3D11_BLEND_DESC bd{};
  bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
  device->CreateBlendState(&bd, &m.clear_blend_all);
  bd.RenderTarget[0].RenderTargetWriteMask = 0;
  device->CreateBlendState(&bd, &m.clear_blend_none);
  D3D11_DEPTH_STENCIL_DESC dd{};
  dd.DepthEnable = TRUE;
  dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
  dd.DepthFunc = D3D11_COMPARISON_ALWAYS;
  device->CreateDepthStencilState(&dd, &m.clear_depth_write);
  dd.DepthEnable = FALSE;
  dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
  device->CreateDepthStencilState(&dd, &m.clear_depth_off);
  D3D11_RASTERIZER_DESC rd{};
  rd.FillMode = D3D11_FILL_SOLID;
  rd.CullMode = D3D11_CULL_NONE;
  rd.DepthClipEnable = FALSE;
  device->CreateRasterizerState(&rd, &m.clear_raster);
  return true;
}

void FfpDevice::set_default_target(ID3D11RenderTargetView* rtv, ID3D11DepthStencilView* dsv,
                                   int width, int height) {
  default_rtv_ = rtv;
  default_dsv_ = dsv;
  default_w_ = width;
  default_h_ = height;
  set_render_target(nullptr);
}

void FfpDevice::set_render_target(const RenderTarget* target) {
  // Unbind textures first: the new target may be one of them.
  ID3D11ShaderResourceView* none[kFfpStages] = {};
  context_->PSSetShaderResources(0, kFfpStages, none);
  if (target) {
    rtv_ = target->rtv();
    dsv_ = target->dsv();
    target_w_ = target->width();
    target_h_ = target->height();
  } else {
    rtv_ = default_rtv_;
    dsv_ = default_dsv_;
    target_w_ = default_w_;
    target_h_ = default_h_;
  }
  context_->OMSetRenderTargets(1, &rtv_, dsv_);
  viewport_ = Viewport{0, 0, static_cast<std::uint32_t>(target_w_), static_cast<std::uint32_t>(target_h_), 0.0f, 1.0f};
}

void FfpDevice::report_unsupported(const std::string& what) {
  if (unsupported_seen_.insert(what).second) unsupported_.push_back(what);
}

void FfpDevice::set_render_state(std::uint32_t s, std::uint32_t value) {
  if (s >= rs::kCount) {
    report_unsupported(std::format("RS_{}={}", s, value));
    return;
  }
  state_.render[s] = value;
  if (render_state_support(s) == Support::DefaultOnly && value != FfpState::defaults().render[s])
    report_unsupported(std::format("{}={}", render_state_name(s), value));
  if (s == rs::SHADEMODE && value != shade::GOURAUD) report_unsupported("SHADEMODE=FLAT");
}

std::uint32_t FfpDevice::get_render_state(std::uint32_t s) const {
  return s < rs::kCount ? state_.render[s] : 0;
}

void FfpDevice::set_texture_stage_state(std::uint32_t stage, std::uint32_t type, std::uint32_t value) {
  if (stage >= kFfpStages || type >= tss::kCount) {
    report_unsupported(std::format("TSS stage {} type {}={}", stage, type, value));
    return;
  }
  state_.stage[stage][type] = value;
  if (stage_state_support(type) == Support::DefaultOnly && value != FfpState::defaults().stage[stage][type])
    report_unsupported(std::format("TSS {}:{}={}", stage, type, value));
  if (type == tss::COLOROP || type == tss::ALPHAOP) {
    const bool known = (value >= top::DISABLE && value <= top::BLENDCURRENTALPHA) ||
                       value == top::MODULATEALPHA_ADDCOLOR || value == top::MODULATECOLOR_ADDALPHA ||
                       value == top::MULTIPLYADD || value == top::LERP;
    if (!known) report_unsupported(std::format("TSS {}:{} op {}", stage, type, value));
  }
}

void FfpDevice::set_sampler_state(std::uint32_t sampler, std::uint32_t type, std::uint32_t value) {
  if (sampler >= kFfpStages || type >= samp::kCount) {
    report_unsupported(std::format("SAMP {} type {}={}", sampler, type, value));
    return;
  }
  state_.sampler[sampler][type] = value;
  if (sampler_state_support(type) == Support::DefaultOnly && value != FfpState::defaults().sampler[sampler][type])
    report_unsupported(std::format("SAMP {}:{}={}", sampler, type, value));
}

void FfpDevice::set_transform(std::uint32_t which, const Matrix& m) {
  switch (which) {
    case ts::WORLD: state_.world = m; break;
    case ts::VIEW: state_.view = m; break;
    case ts::PROJECTION: state_.projection = m; break;
    case ts::TEXTURE0: state_.texture_transform[0] = m; break;
    case ts::TEXTURE1: state_.texture_transform[1] = m; break;
    default: report_unsupported(std::format("SetTransform({})", which)); break;
  }
}

const Matrix& FfpDevice::get_transform(std::uint32_t which) const {
  switch (which) {
    case ts::VIEW: return state_.view;
    case ts::PROJECTION: return state_.projection;
    case ts::TEXTURE0: return state_.texture_transform[0];
    case ts::TEXTURE1: return state_.texture_transform[1];
    default: return state_.world;
  }
}

void FfpDevice::set_material(const Material& m) { state_.material = m; }

void FfpDevice::set_light(std::uint32_t index, const Light& l) {
  if (index >= kFfpLightSlots) {
    report_unsupported(std::format("SetLight index {}", index));
    return;
  }
  state_.lights[index] = l;
}

void FfpDevice::light_enable(std::uint32_t index, bool enable) {
  if (index >= kFfpLightSlots) {
    report_unsupported(std::format("LightEnable index {}", index));
    return;
  }
  state_.light_enabled[index] = enable;
}

void FfpDevice::set_texture(std::uint32_t stage, const Texture* texture) {
  if (stage < kFfpStages) textures_[stage] = texture;
  else if (texture) report_unsupported(std::format("SetTexture stage {}", stage));
}

void FfpDevice::set_viewport(const Viewport& vp) { viewport_ = vp; }

bool FfpDevice::set_fvf(std::uint32_t fvf) {
  if (layout_ == &fvf_layout_ && fvf_layout_.fvf() == fvf) return true;
  std::string err;
  if (!VertexLayout::from_fvf(fvf, fvf_layout_, err)) {
    last_error_ = err;
    report_unsupported(err);
    layout_ = nullptr;
    return false;
  }
  layout_ = &fvf_layout_;
  return true;
}

void FfpDevice::set_vertex_declaration(const VertexLayout* layout) { layout_ = layout; }

void FfpDevice::set_stream_source(std::uint32_t stream, const VertexBuffer* vb,
                                  std::uint32_t offset, std::uint32_t stride) {
  if (stream >= streams_.size()) {
    report_unsupported(std::format("SetStreamSource stream {}", stream));
    return;
  }
  streams_[stream] = Stream{vb, offset, stride};
}

void FfpDevice::set_indices(const IndexBuffer* ib) { indices_ = ib; }

void FfpDevice::set_state(const FfpState& s) { state_ = s; }

void FfpDevice::reset_frame_stats() {
  const auto variants = stats_.shader_variants;
  const auto objects = stats_.state_objects;
  stats_ = FfpStats{};
  stats_.shader_variants = variants;
  stats_.state_objects = objects;
}

void FfpDevice::clear(std::uint32_t flags, std::uint32_t argb, float z, std::uint32_t stencil) {
  Impl& m = *impl_;
  ++stats_.clears;
  const ColorValue c = color_from_argb(argb);
  const float rgba[4] = {c.r, c.g, c.b, c.a};
  const bool full = viewport_.x == 0 && viewport_.y == 0 &&
                    viewport_.width >= static_cast<std::uint32_t>(target_w_) &&
                    viewport_.height >= static_cast<std::uint32_t>(target_h_);
  if (full) {
    if ((flags & clear::TARGET) && rtv_) context_->ClearRenderTargetView(rtv_, rgba);
    if ((flags & (clear::ZBUFFER | clear::STENCIL)) && dsv_) {
      UINT f = 0;
      if (flags & clear::ZBUFFER) f |= D3D11_CLEAR_DEPTH;
      if (flags & clear::STENCIL) f |= D3D11_CLEAR_STENCIL;
      context_->ClearDepthStencilView(dsv_, f, z, static_cast<UINT8>(stencil));
    }
    return;
  }
  // Partial clear: a quad over the viewport rectangle.
  ClearConstants cc{};
  std::memcpy(cc.color, rgba, sizeof(rgba));
  cc.depth[0] = z;
  context_->UpdateSubresource(m.cb_clear.Get(), 0, nullptr, &cc, 0, 0);
  D3D11_VIEWPORT vp{static_cast<float>(viewport_.x), static_cast<float>(viewport_.y),
                    static_cast<float>(viewport_.width), static_cast<float>(viewport_.height), 0.0f, 1.0f};
  context_->RSSetViewports(1, &vp);
  context_->OMSetRenderTargets(1, &rtv_, dsv_);
  const float factor[4] = {0, 0, 0, 0};
  context_->OMSetBlendState((flags & clear::TARGET) ? m.clear_blend_all.Get() : m.clear_blend_none.Get(),
                            factor, 0xFFFFFFFF);
  context_->OMSetDepthStencilState((flags & clear::ZBUFFER) && dsv_ ? m.clear_depth_write.Get()
                                                                    : m.clear_depth_off.Get(), 0);
  context_->RSSetState(m.clear_raster.Get());
  context_->IASetInputLayout(nullptr);
  context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
  context_->VSSetShader(m.vs_clear.Get(), nullptr, 0);
  context_->GSSetShader(nullptr, nullptr, 0);
  context_->PSSetShader(m.ps_clear.Get(), nullptr, 0);
  ID3D11Buffer* cb = m.cb_clear.Get();
  context_->VSSetConstantBuffers(2, 1, &cb);
  context_->PSSetConstantBuffers(2, 1, &cb);
  context_->Draw(4, 0);
}

bool FfpDevice::prepare_draw(std::uint32_t type) {
  Impl& m = *impl_;
  if (!layout_) {
    last_error_ = "draw without a vertex format (set_fvf / set_vertex_declaration)";
    return false;
  }
  if (!rtv_) {
    last_error_ = "draw without a render target";
    return false;
  }
  const FfpState& s = state_;
  const auto& r = s.render;
  const VertexFeatures& feat = layout_->features();

  // ---- vertex shader permutation
  const std::uint32_t vkey = feat.key();
  auto it = m.vs.find(vkey);
  if (it == m.vs.end()) {
    const std::string tex = std::to_string(feat.tex_count);
    const D3D_SHADER_MACRO macros[] = {{"HAS_RHW", feat.rhw ? "1" : "0"},
                                       {"HAS_NORMAL", feat.normal ? "1" : "0"},
                                       {"HAS_PSIZE", feat.psize ? "1" : "0"},
                                       {"HAS_DIFFUSE", feat.diffuse ? "1" : "0"},
                                       {"HAS_SPECULAR", feat.specular ? "1" : "0"},
                                       {"TEX_COUNT", tex.c_str()},
                                       {nullptr, nullptr}};
    Impl::VsEntry e;
    std::string err;
    if (!m.compile("vs_main", "vs_4_0", macros, e.blob, err)) {
      last_error_ = err;
      return false;
    }
    if (FAILED(device_->CreateVertexShader(e.blob->GetBufferPointer(), e.blob->GetBufferSize(), nullptr, &e.vs))) {
      last_error_ = "CreateVertexShader(vs_main) failed";
      return false;
    }
    it = m.vs.emplace(vkey, std::move(e)).first;
    stats_.shader_variants = static_cast<std::uint32_t>(m.vs.size());
  }
  const std::uint64_t lkey = layout_->id() ^ (static_cast<std::uint64_t>(vkey) << 56);
  auto il = m.input_layouts.find(lkey);
  if (il == m.input_layouts.end()) {
    std::vector<D3D11_INPUT_ELEMENT_DESC> descs;
    for (const auto& e : layout_->elements())
      descs.push_back(D3D11_INPUT_ELEMENT_DESC{element_semantic(e.usage), e.usage_index, element_format(e.type),
                                               e.stream, e.offset, D3D11_INPUT_PER_VERTEX_DATA, 0});
    ComPtr<ID3D11InputLayout> layout;
    const HRESULT hr = device_->CreateInputLayout(descs.data(), static_cast<UINT>(descs.size()),
                                                  it->second.blob->GetBufferPointer(),
                                                  it->second.blob->GetBufferSize(), &layout);
    if (FAILED(hr)) {
      last_error_ = std::format("CreateInputLayout({}) failed (HRESULT 0x{:08X})", layout_->describe(),
                                static_cast<unsigned>(hr));
      return false;
    }
    il = m.input_layouts.emplace(lkey, layout).first;
  }

  // ---- vertex constants
  VSConstants vc{};
  const Matrix wv = s.world * s.view;
  put(vc.world_view, wv);
  put(vc.proj, s.projection);
  Matrix inv;
  if (!invert(wv, inv)) inv = Matrix::identity();
  put(vc.normal_matrix, transpose(inv));
  put(vc.tex_matrix[0], s.texture_transform[0]);
  put(vc.tex_matrix[1], s.texture_transform[1]);
  put(vc.viewport, static_cast<float>(viewport_.x), static_cast<float>(viewport_.y),
      static_cast<float>(std::max<std::uint32_t>(1, viewport_.width)),
      static_cast<float>(std::max<std::uint32_t>(1, viewport_.height)));
  put(vc.global_ambient, color_from_argb(r[rs::AMBIENT]));
  put(vc.mat_diffuse, s.material.diffuse);
  put(vc.mat_ambient, s.material.ambient);
  put(vc.mat_specular, s.material.specular);
  put(vc.mat_emissive, s.material.emissive);
  put(vc.misc, s.material.power, bits_float(r[rs::FOGSTART]), bits_float(r[rs::FOGEND]),
      bits_float(r[rs::FOGDENSITY]));
  put(vc.point, bits_float(r[rs::POINTSIZE]), bits_float(r[rs::POINTSIZE_MIN]),
      bits_float(r[rs::POINTSIZE_MAX]), 0.0f);
  put(vc.point_scale, bits_float(r[rs::POINTSCALE_A]), bits_float(r[rs::POINTSCALE_B]),
      bits_float(r[rs::POINTSCALE_C]), 0.0f);
  vc.flags[0] = r[rs::LIGHTING] != 0;
  vc.flags[1] = r[rs::COLORVERTEX] != 0;
  vc.flags[2] = r[rs::NORMALIZENORMALS] != 0;
  vc.flags[3] = r[rs::LOCALVIEWER] != 0;
  vc.mat_src[0] = static_cast<std::int32_t>(r[rs::DIFFUSEMATERIALSOURCE]);
  vc.mat_src[1] = static_cast<std::int32_t>(r[rs::AMBIENTMATERIALSOURCE]);
  vc.mat_src[2] = static_cast<std::int32_t>(r[rs::SPECULARMATERIALSOURCE]);
  vc.mat_src[3] = static_cast<std::int32_t>(r[rs::EMISSIVEMATERIALSOURCE]);
  const bool fog_on = r[rs::FOGENABLE] != 0;
  const bool table_fog = fog_on && r[rs::FOGTABLEMODE] != fog::NONE;
  vc.fog[0] = (fog_on && !table_fog) ? static_cast<std::int32_t>(r[rs::FOGVERTEXMODE]) : 0;
  vc.fog[1] = r[rs::RANGEFOGENABLE] != 0;
  vc.fog[2] = fog_on && !table_fog && r[rs::FOGVERTEXMODE] == fog::NONE;
  for (int st = 0; st < kFfpStages; ++st) {
    const std::uint32_t tci = s.stage[st][tss::TEXCOORDINDEX];
    const std::uint32_t ttf = s.stage[st][tss::TEXTURETRANSFORMFLAGS];
    vc.tex_gen[st][0] = static_cast<std::int32_t>(tci >> 16);
    vc.tex_gen[st][1] = static_cast<std::int32_t>(std::min<std::uint32_t>(tci & 0xFFFF, 1));
    vc.tex_gen[st][2] = static_cast<std::int32_t>(ttf & 0xFF);
    vc.tex_gen[st][3] = (ttf & ttff::PROJECTED) != 0;
    if ((tci >> 16) > 3) report_unsupported(std::format("TEXCOORDINDEX 0x{:X}", tci));
  }
  vc.point_flags[0] = r[rs::POINTSPRITEENABLE] != 0;
  vc.point_flags[1] = r[rs::POINTSCALEENABLE] != 0;
  vc.point_flags[2] = r[rs::SPECULARENABLE] != 0;
  int lights = 0;
  if (r[rs::LIGHTING]) {
    for (int i = 0; i < kFfpLightSlots && lights < kFfpMaxLights; ++i) {
      if (!s.light_enabled[i]) continue;
      const Light& l = s.lights[i];
      LightCB& o = vc.lights[lights++];
      put(o.diffuse, l.diffuse);
      put(o.specular, l.specular);
      put(o.ambient, l.ambient);
      const auto& v = s.view.m;
      const float px = l.position[0], py = l.position[1], pz = l.position[2];
      put(o.position, px * v[0][0] + py * v[1][0] + pz * v[2][0] + v[3][0],
          px * v[0][1] + py * v[1][1] + pz * v[2][1] + v[3][1],
          px * v[0][2] + py * v[1][2] + pz * v[2][2] + v[3][2], static_cast<float>(l.type));
      float dx = l.direction[0] * v[0][0] + l.direction[1] * v[1][0] + l.direction[2] * v[2][0];
      float dy = l.direction[0] * v[0][1] + l.direction[1] * v[1][1] + l.direction[2] * v[2][1];
      float dz = l.direction[0] * v[0][2] + l.direction[1] * v[1][2] + l.direction[2] * v[2][2];
      const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
      if (len > 0) {
        dx /= len;
        dy /= len;
        dz /= len;
      }
      put(o.direction, dx, dy, dz, l.type == light::DIRECTIONAL ? 3.0e38f : l.range);
      put(o.atten, l.attenuation0, l.attenuation1, l.attenuation2, l.falloff);
      put(o.spot, std::cos(l.theta * 0.5f), std::cos(l.phi * 0.5f), 0.0f, 0.0f);
    }
  }
  vc.point_flags[3] = lights;

  // ---- pixel constants
  PSConstants pc{};
  for (int st = 0; st < kFfpStages; ++st) {
    const auto& t = s.stage[st];
    pc.ops[st * 2 + 0] = static_cast<std::int32_t>(t[tss::COLOROP]);
    pc.ops[st * 2 + 1] = static_cast<std::int32_t>(t[tss::ALPHAOP]);
    pc.carg[st][0] = static_cast<std::int32_t>(t[tss::COLORARG1]);
    pc.carg[st][1] = static_cast<std::int32_t>(t[tss::COLORARG2]);
    pc.carg[st][2] = static_cast<std::int32_t>(t[tss::COLORARG0]);
    pc.aarg[st][0] = static_cast<std::int32_t>(t[tss::ALPHAARG1]);
    pc.aarg[st][1] = static_cast<std::int32_t>(t[tss::ALPHAARG2]);
    pc.aarg[st][2] = static_cast<std::int32_t>(t[tss::ALPHAARG0]);
  }
  put(pc.tfactor, color_from_argb(r[rs::TEXTUREFACTOR]));
  put(pc.fog_color, color_from_argb(r[rs::FOGCOLOR] | 0xFF000000u));
  put(pc.fog_params, bits_float(r[rs::FOGSTART]), bits_float(r[rs::FOGEND]),
      bits_float(r[rs::FOGDENSITY]), 0.0f);
  pc.ps_flags[0] = r[rs::ALPHATESTENABLE] != 0;
  pc.ps_flags[1] = static_cast<std::int32_t>(r[rs::ALPHAFUNC]);
  pc.ps_flags[2] = static_cast<std::int32_t>(r[rs::ALPHAREF] & 0xFF);
  pc.ps_flags[3] = r[rs::SPECULARENABLE] != 0;
  pc.ps_fog[0] = fog_on;
  pc.ps_fog[1] = table_fog ? static_cast<std::int32_t>(r[rs::FOGTABLEMODE]) : 0;

  if (!m.cb_valid || std::memcmp(&vc, &m.vs_last, sizeof(vc)) != 0) {
    context_->UpdateSubresource(m.cb_vs.Get(), 0, nullptr, &vc, 0, 0);
    m.vs_last = vc;
  }
  if (!m.cb_valid || std::memcmp(&pc, &m.ps_last, sizeof(pc)) != 0) {
    context_->UpdateSubresource(m.cb_ps.Get(), 0, nullptr, &pc, 0, 0);
    m.ps_last = pc;
  }
  m.cb_valid = true;

  // ---- fixed-function pipeline state objects
  const bool points = type == pt::POINTLIST;
  BlendKey bk{r[rs::ALPHABLENDENABLE] != 0, r[rs::SRCBLEND], r[rs::DESTBLEND], r[rs::BLENDOP],
              r[rs::SEPARATEALPHABLENDENABLE] != 0, r[rs::SRCBLENDALPHA], r[rs::DESTBLENDALPHA],
              r[rs::BLENDOPALPHA], r[rs::COLORWRITEENABLE] & 0xF};
  auto& bs = m.blend[hash_bytes(bk)];
  if (!bs) {
    D3D11_BLEND_DESC d{};
    auto& t = d.RenderTarget[0];
    t.BlendEnable = bk.enable;
    std::uint32_t src = bk.src, dst = bk.dst;
    if (src == blend::BOTHSRCALPHA) { src = blend::SRCALPHA; dst = blend::INVSRCALPHA; }
    if (src == blend::BOTHINVSRCALPHA) { src = blend::INVSRCALPHA; dst = blend::SRCALPHA; }
    t.SrcBlend = blend_factor(src, false);
    t.DestBlend = blend_factor(dst, false);
    t.BlendOp = blend_op(bk.op);
    if (bk.separate) {
      t.SrcBlendAlpha = blend_factor(bk.src_a, true);
      t.DestBlendAlpha = blend_factor(bk.dst_a, true);
      t.BlendOpAlpha = blend_op(bk.op_a);
    } else {
      t.SrcBlendAlpha = blend_factor(src, true);
      t.DestBlendAlpha = blend_factor(dst, true);
      t.BlendOpAlpha = t.BlendOp;
    }
    // D3DCOLORWRITEENABLE_RED=1, GREEN=2, BLUE=4, ALPHA=8: same bits as D3D11.
    t.RenderTargetWriteMask = static_cast<UINT8>(bk.mask);
    device_->CreateBlendState(&d, &bs);
    ++stats_.state_objects;
  }
  DepthKey dk{dsv_ != nullptr && r[rs::ZENABLE] != 0, r[rs::ZWRITEENABLE] != 0, r[rs::ZFUNC]};
  auto& ds = m.depth[hash_bytes(dk)];
  if (!ds) {
    D3D11_DEPTH_STENCIL_DESC d{};
    d.DepthEnable = dk.enable;
    d.DepthWriteMask = dk.write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
    d.DepthFunc = compare_func(dk.func);
    device_->CreateDepthStencilState(&d, &ds);
    ++stats_.state_objects;
  }
  // D3D9: CULL_CCW (default) removes counter-clockwise triangles, CW removes clockwise ones;
  // front faces are clockwise. Points are never culled.
  RasterKey rk{points ? cull::NONE : r[rs::CULLMODE], r[rs::FILLMODE]};
  auto& rsobj = m.raster[hash_bytes(rk)];
  if (!rsobj) {
    D3D11_RASTERIZER_DESC d{};
    d.FillMode = rk.fill == fill::WIREFRAME ? D3D11_FILL_WIREFRAME : D3D11_FILL_SOLID;
    d.CullMode = rk.cull == cull::NONE ? D3D11_CULL_NONE
                                       : (rk.cull == cull::CW ? D3D11_CULL_FRONT : D3D11_CULL_BACK);
    d.FrontCounterClockwise = FALSE;
    d.DepthClipEnable = TRUE;
    device_->CreateRasterizerState(&d, &rsobj);
    ++stats_.state_objects;
  }
  ID3D11SamplerState* samplers[kFfpStages] = {};
  ID3D11ShaderResourceView* srvs[kFfpStages] = {};
  for (int st = 0; st < kFfpStages; ++st) {
    const auto& sm = s.sampler[st];
    SamplerKey sk{sm[samp::ADDRESSU], sm[samp::ADDRESSV], sm[samp::ADDRESSW], sm[samp::BORDERCOLOR],
                  sm[samp::MAGFILTER], sm[samp::MINFILTER], sm[samp::MIPFILTER], sm[samp::MIPMAPLODBIAS],
                  sm[samp::MAXMIPLEVEL], sm[samp::MAXANISOTROPY]};
    auto& so = m.sampler[hash_bytes(sk)];
    if (!so) {
      D3D11_SAMPLER_DESC d{};
      const bool aniso = sk.min == texf::ANISOTROPIC || sk.mag == texf::ANISOTROPIC;
      if (aniso) {
        d.Filter = D3D11_FILTER_ANISOTROPIC;
      } else {
        const bool min_lin = sk.min == texf::LINEAR, mag_lin = sk.mag == texf::LINEAR;
        const bool mip_lin = sk.mip == texf::LINEAR;
        d.Filter = static_cast<D3D11_FILTER>((min_lin ? 0x10 : 0) | (mag_lin ? 0x4 : 0) | (mip_lin ? 0x1 : 0));
      }
      d.AddressU = address_mode(sk.u);
      d.AddressV = address_mode(sk.v);
      d.AddressW = address_mode(sk.w);
      d.MipLODBias = bits_float(sk.bias);
      d.MaxAnisotropy = std::clamp<UINT>(sk.aniso, 1, 16);
      d.ComparisonFunc = D3D11_COMPARISON_NEVER;
      const ColorValue bc = color_from_argb(sk.border);
      d.BorderColor[0] = bc.r;
      d.BorderColor[1] = bc.g;
      d.BorderColor[2] = bc.b;
      d.BorderColor[3] = bc.a;
      d.MinLOD = static_cast<float>(sk.max_level);
      // MIPFILTER NONE: only the top level (D3D9 samples level MAXMIPLEVEL).
      d.MaxLOD = sk.mip == texf::NONE ? static_cast<float>(sk.max_level) : D3D11_FLOAT32_MAX;
      device_->CreateSamplerState(&d, &so);
      ++stats_.state_objects;
    }
    samplers[st] = so.Get();
    // A stage without a texture reads TEXTURE as opaque white.
    srvs[st] = textures_[st] && textures_[st]->valid() ? textures_[st]->srv() : m.white.srv();
  }

  // ---- bind
  const float factor[4] = {1, 1, 1, 1};
  context_->OMSetRenderTargets(1, &rtv_, dsv_);
  context_->OMSetBlendState(bs.Get(), factor, 0xFFFFFFFF);
  context_->OMSetDepthStencilState(ds.Get(), 0);
  context_->RSSetState(rsobj.Get());
  D3D11_VIEWPORT vp{static_cast<float>(viewport_.x), static_cast<float>(viewport_.y),
                    static_cast<float>(viewport_.width), static_cast<float>(viewport_.height),
                    viewport_.min_z, viewport_.max_z};
  context_->RSSetViewports(1, &vp);
  context_->IASetInputLayout(il->second.Get());
  context_->VSSetShader(it->second.vs.Get(), nullptr, 0);
  context_->GSSetShader(points ? m.gs_point.Get() : nullptr, nullptr, 0);
  context_->PSSetShader(m.ps.Get(), nullptr, 0);
  ID3D11Buffer* cbs[2] = {m.cb_vs.Get(), m.cb_ps.Get()};
  context_->VSSetConstantBuffers(0, 2, cbs);
  if (points) context_->GSSetConstantBuffers(0, 1, cbs);
  context_->PSSetConstantBuffers(0, 2, cbs);
  context_->PSSetSamplers(0, kFfpStages, samplers);
  context_->PSSetShaderResources(0, kFfpStages, srvs);

  D3D11_PRIMITIVE_TOPOLOGY topo = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
  switch (type) {
    case pt::POINTLIST: topo = D3D11_PRIMITIVE_TOPOLOGY_POINTLIST; break;
    case pt::LINELIST: topo = D3D11_PRIMITIVE_TOPOLOGY_LINELIST; break;
    case pt::LINESTRIP: topo = D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP; break;
    case pt::TRIANGLESTRIP: topo = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP; break;
    default: topo = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST; break;  // lists and rewritten fans
  }
  context_->IASetPrimitiveTopology(topo);
  m.topology_type = type;
  return true;
}

namespace {

// Triangle fan -> triangle list indices (D3D9 fan triangle i = v0, v(i+1), v(i+2)).
template <class Get>
std::vector<std::uint32_t> fan_to_list(std::uint32_t prim_count, Get get) {
  std::vector<std::uint32_t> out;
  out.reserve(static_cast<size_t>(prim_count) * 3);
  for (std::uint32_t i = 0; i < prim_count; ++i) {
    out.push_back(get(0));
    out.push_back(get(i + 1));
    out.push_back(get(i + 2));
  }
  return out;
}

}  // namespace

void FfpDevice::draw_primitive(std::uint32_t type, std::uint32_t start_vertex, std::uint32_t prim_count) {
  if (prim_count == 0 || !prepare_draw(type)) return;
  Impl& m = *impl_;
  for (std::uint16_t i = 0; i < streams_.size(); ++i) {
    ID3D11Buffer* b = streams_[i].vb ? streams_[i].vb->buffer() : nullptr;
    const UINT stride = streams_[i].stride, offset = streams_[i].offset;
    context_->IASetVertexBuffers(i, 1, &b, &stride, &offset);
  }
  if (type == pt::TRIANGLEFAN) {
    const auto idx = fan_to_list(prim_count, [&](std::uint32_t k) { return start_vertex + k; });
    const std::uint32_t off = m.ring_ib.push(context_.Get(), idx.data(),
                                             static_cast<std::uint32_t>(idx.size() * 4), 4);
    if (off == UINT32_MAX) return;
    context_->IASetIndexBuffer(m.ring_ib.buffer(), DXGI_FORMAT_R32_UINT, off);
    context_->DrawIndexed(static_cast<UINT>(idx.size()), 0, 0);
  } else {
    context_->Draw(vertex_count_for(type, prim_count), start_vertex);
  }
  ++stats_.draws;
  stats_.primitives += prim_count;
}

void FfpDevice::draw_indexed_primitive(std::uint32_t type, int base_vertex, std::uint32_t /*min_index*/,
                                       std::uint32_t /*num_vertices*/, std::uint32_t start_index,
                                       std::uint32_t prim_count) {
  if (prim_count == 0 || !indices_ || !prepare_draw(type)) return;
  Impl& m = *impl_;
  for (std::uint16_t i = 0; i < streams_.size(); ++i) {
    ID3D11Buffer* b = streams_[i].vb ? streams_[i].vb->buffer() : nullptr;
    const UINT stride = streams_[i].stride, offset = streams_[i].offset;
    context_->IASetVertexBuffers(i, 1, &b, &stride, &offset);
  }
  const DXGI_FORMAT fmt = indices_->index_size() == 4 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT;
  if (type == pt::TRIANGLEFAN) {
    const std::uint8_t* src = indices_->cpu_data();
    const std::uint32_t isz = indices_->index_size();
    const auto idx = fan_to_list(prim_count, [&](std::uint32_t k) -> std::uint32_t {
      const size_t at = (static_cast<size_t>(start_index) + k) * isz;
      if (isz == 4) {
        std::uint32_t v;
        std::memcpy(&v, src + at, 4);
        return v;
      }
      std::uint16_t v;
      std::memcpy(&v, src + at, 2);
      return v;
    });
    const std::uint32_t off = m.ring_ib.push(context_.Get(), idx.data(),
                                             static_cast<std::uint32_t>(idx.size() * 4), 4);
    if (off == UINT32_MAX) return;
    context_->IASetIndexBuffer(m.ring_ib.buffer(), DXGI_FORMAT_R32_UINT, off);
    context_->DrawIndexed(static_cast<UINT>(idx.size()), 0, base_vertex);
  } else {
    context_->IASetIndexBuffer(indices_->buffer(), fmt, 0);
    context_->DrawIndexed(vertex_count_for(type, prim_count), start_index, base_vertex);
  }
  ++stats_.draws;
  stats_.primitives += prim_count;
}

void FfpDevice::draw_vertices_up(std::uint32_t /*type*/, std::uint32_t vertex_count, const void* vertices,
                                 std::uint32_t stride, const void* indices, std::uint32_t index_count,
                                 std::uint32_t index_size) {
  Impl& m = *impl_;
  const std::uint32_t voff = m.ring_vb.push(context_.Get(), vertices, vertex_count * stride, stride);
  if (voff == UINT32_MAX) {
    last_error_ = "DrawPrimitiveUP data larger than the dynamic vertex buffer";
    return;
  }
  ID3D11Buffer* b = m.ring_vb.buffer();
  const UINT st = stride, zero = 0;
  context_->IASetVertexBuffers(0, 1, &b, &st, &zero);
  const UINT first_vertex = voff / stride;
  if (indices) {
    const std::uint32_t ioff = m.ring_ib.push(context_.Get(), indices, index_count * index_size, 4);
    if (ioff == UINT32_MAX) return;
    context_->IASetIndexBuffer(m.ring_ib.buffer(), index_size == 4 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT, ioff);
    context_->DrawIndexed(index_count, 0, static_cast<INT>(first_vertex));
  } else {
    context_->Draw(vertex_count, first_vertex);
  }
}

void FfpDevice::draw_primitive_up(std::uint32_t type, std::uint32_t prim_count, const void* vertices,
                                  std::uint32_t stride) {
  if (prim_count == 0 || stride == 0 || !prepare_draw(type)) return;
  if (layout_->stream_stride(0) > stride) {
    last_error_ = std::format("DrawPrimitiveUP stride {} smaller than {}", stride, layout_->describe());
    return;
  }
  const std::uint32_t n = vertex_count_for(type, prim_count);
  if (type == pt::TRIANGLEFAN) {
    const auto idx = fan_to_list(prim_count, [](std::uint32_t k) { return k; });
    draw_vertices_up(type, n, vertices, stride, idx.data(), static_cast<std::uint32_t>(idx.size()), 4);
  } else {
    draw_vertices_up(type, n, vertices, stride, nullptr, 0, 0);
  }
  ++stats_.draws;
  stats_.primitives += prim_count;
}

void FfpDevice::draw_indexed_primitive_up(std::uint32_t type, std::uint32_t min_index,
                                          std::uint32_t num_vertices, std::uint32_t prim_count,
                                          const void* indices, std::uint32_t index_format,
                                          const void* vertices, std::uint32_t stride) {
  if (prim_count == 0 || stride == 0 || !prepare_draw(type)) return;
  const std::uint32_t isz = index_format == fmt::INDEX32 ? 4u : 2u;
  // Upload vertices 0 .. min_index + num_vertices so the indices can stay as given.
  const std::uint32_t vcount = min_index + num_vertices;
  const std::uint32_t icount = vertex_count_for(type, prim_count);
  if (type == pt::TRIANGLEFAN) {
    const auto* src = static_cast<const std::uint8_t*>(indices);
    const auto idx = fan_to_list(prim_count, [&](std::uint32_t k) -> std::uint32_t {
      if (isz == 4) {
        std::uint32_t v;
        std::memcpy(&v, src + k * 4, 4);
        return v;
      }
      std::uint16_t v;
      std::memcpy(&v, src + k * 2, 2);
      return v;
    });
    draw_vertices_up(type, vcount, vertices, stride, idx.data(), static_cast<std::uint32_t>(idx.size()), 4);
  } else {
    draw_vertices_up(type, vcount, vertices, stride, indices, icount, isz);
  }
  ++stats_.draws;
  stats_.primitives += prim_count;
}

}  // namespace fc::render
