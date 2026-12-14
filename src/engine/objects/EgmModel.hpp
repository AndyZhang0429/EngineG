#ifndef OBJECT_EGMMODEL_HPP
#define OBJECT_EGMMODEL_HPP

#include "properties/Mesh.hpp"

#include <filesystem>

// Loader for the EngineG Model container (.egm).
//
// The container keeps geometry (SoA, optionally quantized), indices, materials,
// textures and the node hierarchy in one self-contained file. Everything is
// validated before use: magic/version, chunk table bounds, per chunk CRC32,
// decompressed sizes, META counts and every index or chunk reference.
//
// Node transforms are applied while flattening, because the engine currently
// renders exactly one Mesh per object; the hierarchy itself stays in the file.
namespace egm {

// Reads a .egm file and returns the flattened geometry. Throws
// std::runtime_error with a descriptive message when the file is invalid.
Mesh loadModel(const std::filesystem::path& path);

} // namespace egm

#endif
