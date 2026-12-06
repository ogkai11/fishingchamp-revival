#include "engine/render/buffers.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace fc::render {

bool GpuBuffer::create_buffer(ID3D11Device* device, UINT bind, std::uint32_t size,
                              const void* initial, std::string& error) {
  if (size == 0) {
    error = "buffer size 0";
    return false;
  }
  data_.assign(size, 0);
  if (initial) std::memcpy(data_.data(), initial, size);
  D3D11_BUFFER_DESC bd{};
  bd.ByteWidth = (size + 15u) & ~15u;
  bd.Usage = D3D11_USAGE_DEFAULT;
  bd.BindFlags = bind;
  std::vector<std::uint8_t> padded(bd.ByteWidth, 0);
  std::memcpy(padded.data(), data_.data(), size);
  D3D11_SUBRESOURCE_DATA init{padded.data(), 0, 0};
  const HRESULT hr = device->CreateBuffer(&bd, &init, buffer_.ReleaseAndGetAddressOf());
  if (FAILED(hr)) {
    error = std::format("CreateBuffer({} bytes) failed (HRESULT 0x{:08X})", size, static_cast<unsigned>(hr));
    return false;
  }
  return true;
}

void* GpuBuffer::lock(std::uint32_t offset, std::uint32_t size) {
  if (offset > data_.size()) return nullptr;
  if (size == 0) size = static_cast<std::uint32_t>(data_.size()) - offset;
  if (static_cast<size_t>(offset) + size > data_.size()) return nullptr;
  if (locked_) {
    lock_begin_ = std::min(lock_begin_, offset);
    lock_end_ = std::max(lock_end_, offset + size);
  } else {
    lock_begin_ = offset;
    lock_end_ = offset + size;
  }
  locked_ = true;
  return data_.data() + offset;
}

void GpuBuffer::unlock(ID3D11DeviceContext* context) {
  if (!locked_ || !buffer_) return;
  locked_ = false;
  if (lock_end_ <= lock_begin_) return;
  D3D11_BOX box{lock_begin_, 0, 0, lock_end_, 1, 1};
  context->UpdateSubresource(buffer_.Get(), 0, &box, data_.data() + lock_begin_, 0, 0);
}

void GpuBuffer::write(ID3D11DeviceContext* context, std::uint32_t offset, const void* data,
                      std::uint32_t size) {
  if (void* p = lock(offset, size)) {
    std::memcpy(p, data, size);
    unlock(context);
  }
}

bool IndexBuffer::create(ID3D11Device* device, std::uint32_t size, std::uint32_t index_format,
                         const void* initial, std::string& error) {
  if (index_format != 101 && index_format != 102) {
    error = std::format("unsupported index format {}", index_format);
    return false;
  }
  format_ = index_format;
  return create_buffer(device, D3D11_BIND_INDEX_BUFFER, size, initial, error);
}

bool RingBuffer::create(ID3D11Device* device, UINT bind, std::uint32_t size, std::string& error) {
  D3D11_BUFFER_DESC bd{};
  bd.ByteWidth = size;
  bd.Usage = D3D11_USAGE_DYNAMIC;
  bd.BindFlags = bind;
  bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
  const HRESULT hr = device->CreateBuffer(&bd, nullptr, buffer_.ReleaseAndGetAddressOf());
  if (FAILED(hr)) {
    error = std::format("CreateBuffer(dynamic {} bytes) failed (HRESULT 0x{:08X})", size,
                        static_cast<unsigned>(hr));
    return false;
  }
  capacity_ = size;
  head_ = size;  // first push discards
  return true;
}

std::uint32_t RingBuffer::push(ID3D11DeviceContext* context, const void* data, std::uint32_t size,
                               std::uint32_t align) {
  if (size > capacity_) return UINT32_MAX;
  std::uint32_t offset = (head_ + align - 1) / align * align;
  D3D11_MAP mode = D3D11_MAP_WRITE_NO_OVERWRITE;
  if (offset + size > capacity_) {
    offset = 0;
    mode = D3D11_MAP_WRITE_DISCARD;
  }
  D3D11_MAPPED_SUBRESOURCE m{};
  if (FAILED(context->Map(buffer_.Get(), 0, mode, 0, &m))) return UINT32_MAX;
  std::memcpy(static_cast<std::uint8_t*>(m.pData) + offset, data, size);
  context->Unmap(buffer_.Get(), 0);
  head_ = offset + size;
  return offset;
}

}  // namespace fc::render
