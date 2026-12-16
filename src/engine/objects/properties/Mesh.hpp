#ifndef OBJECT_PROPERTIES_MESH_HPP
#define OBJECT_PROPERTIES_MESH_HPP

#include "../Utils.hpp"
#include "Skeleton.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct Face {
    size_t v1, v2, v3;
};

enum class AlphaMode {
    Opaque,
    Blend
};

struct MeshMaterial {
    std::string name;
    // Texture paths relative to the model file. Empty means untextured.
    // Used by file based models (OBJ/glTF/...).
    std::string albedoPath;
    std::string normalPath;
    // Occlusion (R), roughness (G), metalness (B), glTF-style ORM.
    std::string ormPath;
    // Texture indices into Mesh::textures for self-contained models (.egm).
    // -1 means the material is untextured through that slot.
    int albedoTexture = -1;
    int normalTexture = -1;
    int ormTexture = -1;
    // Absorption/albedo tint and reflection/gloss tint (F0).
    Vec4 baseColor = {1.0, 1.0, 1.0, 1.0};
    Vec4 reflectionColor = {0.04, 0.04, 0.04, 1.0};
    float metallic = 0.0f;
    float roughness = 0.5f;
    float normalScale = 1.0f;
    // Intrinsic refractive index of the material (0 = unspecified).
    float ior = 0.0f;
    AlphaMode alphaMode = AlphaMode::Opaque;
    float alphaCutoff = 0.5f;
    bool doubleSided = false;
};

// An image stored inside a self-contained model file. The bytes are still
// encoded (PNG today); the engine decodes them through stb_image.
struct MeshTexture {
    std::string name;
    std::string container;
    std::string colorSpace;
    std::string role;
    std::string hash;
    int width = 0;
    int height = 0;
    // Dedup key used by the engine's texture caches.
    std::string key;
    // Shared so copying a Mesh does not copy the image payloads.
    std::shared_ptr<const std::vector<uint8_t>> encoded;
};

struct SubMesh {
    // Contiguous range in Mesh::faces.
    size_t firstFace = 0;
    size_t faceCount = 0;
    size_t materialIndex = 0;
};

class Mesh {
    public:
        std::vector<Vec3> vertices;
        std::vector<Face> faces;

        // Optional per-vertex attributes, parallel to vertices.
        std::optional<std::vector<Vec3>> normals;
        std::optional<std::vector<Vec2>> texCoords;

        // Empty subMeshes means one implicit submesh covering all faces.
        std::vector<SubMesh> subMeshes;
        std::vector<MeshMaterial> materials;

        // Images embedded in a self-contained model file (.egm); empty for
        // file based models, which reference external textures by path.
        std::vector<MeshTexture> textures;

        // Path the geometry was loaded from, empty for procedural meshes.
        std::string sourcePath;

        // Optional skeletal data. When skeleton exists, influenceOffsets has
        // vertices.size() + 1 entries and vertex v uses
        // influences[influenceOffsets[v] .. influenceOffsets[v + 1]).
        std::optional<Skeleton> skeleton;
        std::vector<AnimationClip> clips;
        std::vector<uint32_t> influenceOffsets;
        std::vector<VertexInfluence> influences;

        // Incremented whenever loadModel/loadObj replaces geometry or
        // animation data. Animators use it to detect a rebind.
        uint64_t revision = 0;

        // Base color in linear RGB, used for an implicit untextured submesh.
        Vec3 color = {0.85, 0.52, 0.28};

        // Replaces the current geometry with a Wavefront OBJ file.
        // Only positions and faces are imported for now; normals, UVs and
        // materials are ignored. Throws std::runtime_error on failure.
        void loadObj(const std::string& path);

        // Loads a model through Assimp. Supports the formats enabled in the
        // Assimp build, including OBJ, glTF/GLB, FBX and PMX/PMD.
        void loadModel(const std::string& path);
};

class MeshProp {
    public:
        Mesh mesh;
};

#endif
