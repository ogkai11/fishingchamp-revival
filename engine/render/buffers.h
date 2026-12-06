// Vertex and index buffers with D3D9-style Lock/Unlock, plus the dynamic ring buffer behind the
// DrawPrimitiveUP-style calls.
//
// The original creates its buffers with CreateVertexBuffer/CreateIndexBuffer in the default pool
// (census: usages 0, WRITEONLY 0x8, WRITEONLY|DYNAMIC 0x208, +POINTS 0x248) and fills them with
// Lock/Unlock. Here every buffer keeps a CPU copy: lock() returns a pointer into it and unlock()
// uploads the changed range. The CPU copy also lets the device rewrite triangle fans (D3D11 has
// no fan topology) from indexed draws.
#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <cstdint>
#include <string>
#include <vector>

namespace fc::render {

using Microsoft::WRL::ComPtr;

class GpuBuffer {
 public:
  bool valid() const { return buffer_ != nullptr; }
  std::uint32_t size() const { return static_cast<std::uint32_t>(data_.size()); }
  ID3D11Buffer* buffer() const { return buffer_.Get(); }
  const std::uint8_t* cpu_data() const { return data_.data(); }

  // D3D9 Lock(offset, size, ...): size 0 = to the end. Returns nullptr when out of range.
  void* lock(std::uint32_t offset = 0, std::uint32_t size = 0);
  // Uploads the bytes touched since lock().
  void unlock(ID3D11DeviceContext* context);
  // Lock + copy + unlock in one call.
  void write(ID3D11DeviceContext* context, std::uint32_t offset, const void* data, std::uint32_t size);

 protected:
  bool create_buffer(ID3D11Device* device, UINT bind, std::uint32_t size, const void* initial,
                     std::string& error);

  std::vector<std::uint8_t> data_;
  ComPtr<ID3D11Buffer> buffer_;
  std::uint32_t lock_begin_ = 0, lock_end_ = 0;
  bool locked_ = false;
};

class VertexBuffer : public GpuBuffer {
 public:
  bool create(ID3D11Device* device, std::uint32_t size, const void* initial, std::string& error) {
    return create_buffer(device, D3D11_BIND_VERTEX_BUFFER, size, initial, error);
  }
};

class IndexBuffer : public GpuBuffer {
 public:
  // index_format: d3d9::fmt::INDEX16 (101) or INDEX32 (102).
  bool create(ID3D11Device* device, std::uint32_t size, std::uint32_t index_format,
              const void* initial, std::string& error);
  std::uint32_t index_format() const { return format_; }
  std::uint32_t index_size() const { return format_ == 102 ? 4u : 2u; }

 private:
  std::uint32_t format_ = 101;
};

// A dynamic buffer written front to back with MAP_WRITE_NO_OVERWRITE and restarted with
// MAP_WRITE_DISCARD when full: the usual way to feed DrawPrimitiveUP data to D3D11.
class RingBuffer {
 public:
  bool create(ID3D11Device* device, UINT bind, std::uint32_t size, std::string& error);
  // Copies `size` bytes; returns the byte offset in the buffer (aligned to `align`), or
  // UINT32_MAX when the data is larger than the whole buffer.
  std::uint32_t push(ID3D11DeviceContext* context, const void* data, std::uint32_t size,
                     std::uint32_t align);
  ID3D11Buffer* buffer() const { return buffer_.Get(); }
  std::uint32_t capacity() const { return capacity_; }

 private:
  ComPtr<ID3D11Buffer> buffer_;
  std::uint32_t capacity_ = 0;
  std::uint32_t head_ = 0;
};

}  // namespace fc::render
