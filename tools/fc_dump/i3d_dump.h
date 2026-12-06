// fc_dump i3d: JSON views of I3D models (phase A3).
#pragma once

#include <filesystem>
#include <string>

namespace fc_dump {

// One model (an existing file path, or a VFS path: loose "Models/..." or "<Archive>.IGD/<NAME>")
// as indented JSON. --keys adds every animation key, --verts every vertex array.
int i3d_model(const std::filesystem::path& game, const std::string& arg, bool keys, bool verts);

// Every .i3d below `folder`: one JSON line per file (sorted by relative path), then a totals line.
// Exit 1 when a file fails to parse, an index is out of range, a skin weight sum is off by more
// than 1e-4 or an embedded texture fails to decode.
int i3d_scan(const std::string& folder);

}  // namespace fc_dump
