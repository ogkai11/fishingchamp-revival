// Texture creation for the world scene (R3): the D3DXCreateTextureFromFileInMemory(Ex) calls of
// the terrain, sky and street-lamp code, on top of render::Texture.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "engine/assets/vfs.h"
#include "engine/render/texture.h"

namespace fc::objects {

// How the original creates the texture.
enum class TexLoad {
  // D3DXCreateTextureFromFileInMemory: size rounded up to a power of two, full
  // mip chain (box-filtered here; D3DX's default is a triangle filter: ASSUMPTION A-R3-04).
  FullChain,
  // D3DXCreateTextureFromFileInMemoryEx with MipLevels 1 (LeTexture):
  // the terrain tiles and water frames.
  OneLevel,
};

// Decodes a TGA/BMP file in memory and creates the texture. `name` is used in error messages.
bool create_texture_from_file(ID3D11Device* device, std::span<const std::uint8_t> file,
                              std::string_view name, TexLoad mode, render::Texture& out,
                              std::string& error);

// Reads `name` from an IGD archive and creates the texture.
bool load_archive_texture(ID3D11Device* device, const assets::Vfs& vfs, assets::ArchiveId archive,
                          std::string_view name, TexLoad mode, render::Texture& out,
                          std::string& error);

}  // namespace fc::objects
