#ifndef OBJECT_PROPERTIES_MESH_HPP
#define OBJECT_PROPERTIES_MESH_HPP

#include "../Utils.hpp"

#include <cstddef>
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
    std::string albedoPath;
    std::string normalPath;
    // Occlusion (R), roughness (G), metalness (B), glTF-style ORM.
    std::string ormPath;
    // Absorption/albedo tint and reflection/gloss tint (F0).
    Vec4 baseColor = {1.0, 1.0, 1.0, 1.0};
    Vec4 reflectionColor = {0.04, 0.04, 0.04, 1.0};
    float metallic = 0.0f;
    float roughness = 0.5f;
    float normalScale = 1.0f;
    AlphaMode alphaMode = AlphaMode::Opaque;
    float alphaCutoff = 0.5f;
    bool doubleSided = false;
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
