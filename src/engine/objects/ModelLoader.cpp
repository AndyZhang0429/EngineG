#include "properties/Mesh.hpp"

#include "EgmModel.hpp"

#include <assimp/Importer.hpp>
#include <assimp/GltfMaterial.h>
#include <assimp/material.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

std::filesystem::path resolveModelPath(const std::string& path){
    const std::filesystem::path requested(path);

    if(std::filesystem::is_regular_file(requested)){
        return std::filesystem::absolute(requested).lexically_normal();
    }

    if(requested.is_absolute()){
        throw std::runtime_error("Model file not found: " + requested.string());
    }

    std::filesystem::path directory = std::filesystem::current_path();

    for(int depth = 0; depth < 6; ++depth){
        const std::filesystem::path direct = directory / requested;

        if(std::filesystem::is_regular_file(direct)){
            return std::filesystem::absolute(direct).lexically_normal();
        }

        const std::filesystem::path asset = directory / "assets" / "models" / requested;

        if(std::filesystem::is_regular_file(asset)){
            return std::filesystem::absolute(asset).lexically_normal();
        }

        if(!directory.has_parent_path()){
            break;
        }

        directory = directory.parent_path();
    }

    throw std::runtime_error("Model file not found: " + path);
}

glm::mat4 toGlm(const aiMatrix4x4& matrix){
    glm::mat4 result(1.0f);

    for(int row = 0; row < 4; ++row){
        for(int column = 0; column < 4; ++column){
            result[column][row] = matrix[row][column];
        }
    }

    return result;
}

std::filesystem::path resolveTexturePath(
    const std::filesystem::path& modelDirectory,
    const aiString& texturePath
){
    const std::filesystem::path raw = std::filesystem::u8path(texturePath.C_Str());

    if(raw.is_absolute()){
        if(std::filesystem::is_regular_file(raw)){
            return std::filesystem::absolute(raw).lexically_normal();
        }
    }else{
        const std::filesystem::path candidate = modelDirectory / raw;

        if(std::filesystem::is_regular_file(candidate)){
            return std::filesystem::absolute(candidate).lexically_normal();
        }

        std::string normalized = texturePath.C_Str();

        for(char& character : normalized){
            if(character == '\\'){
                character = '/';
            }
        }

        const std::filesystem::path normalizedCandidate =
            modelDirectory / std::filesystem::u8path(normalized);

        if(std::filesystem::is_regular_file(normalizedCandidate)){
            return std::filesystem::absolute(normalizedCandidate).lexically_normal();
        }
    }

    return {};
}

std::filesystem::path resolveRelativePath(
    const std::filesystem::path& modelDirectory,
    const std::string& value
){
    const std::filesystem::path raw = std::filesystem::u8path(value);
    const std::filesystem::path candidate = raw.is_absolute() ? raw : modelDirectory / raw;

    if(std::filesystem::is_regular_file(candidate)){
        return std::filesystem::absolute(candidate).lexically_normal();
    }

    return {};
}

bool materialPropertyIsColor4(const aiMaterial* material, const char* key){
    for(unsigned index = 0; index < material->mNumProperties; ++index){
        const aiMaterialProperty* property = material->mProperties[index];

        if(property == nullptr){
            continue;
        }

        if(std::strcmp(property->mKey.C_Str(), key) == 0 &&
           property->mSemantic == 0 &&
           property->mIndex == 0){
            return property->mDataLength == sizeof(aiColor4D);
        }
    }

    return false;
}

// Converts a Blinn-Phong style exponent into the perceptual roughness used by
// the engine shader. The shader squares roughness to get the GGX alpha, so
// alpha = sqrt(2 / (n + 2)) becomes roughness = (2 / (n + 2))^(1/4).
float roughnessFromExponent(float exponent){
    const float clamped = std::max(exponent, 0.0f);
    return std::clamp(
        std::pow(2.0f / (clamped + 2.0f), 0.25f),
        0.04f,
        1.0f
    );
}

MeshMaterial makeMaterial(const aiMaterial* material, const std::filesystem::path& modelDirectory){
    MeshMaterial result{};

    aiString materialName;

    if(material->Get(AI_MATKEY_NAME, materialName) == AI_SUCCESS){
        result.name = materialName.C_Str();
    }

    // PBR base color (RGBA) takes precedence. Non-PBR formats usually store a
    // 3-component diffuse color and a separate opacity value.
    aiColor4D baseColor(1.0f, 1.0f, 1.0f, 1.0f);
    bool baseColorIncludesAlpha = false;

    if(material->Get(AI_MATKEY_BASE_COLOR, baseColor) == AI_SUCCESS){
        baseColorIncludesAlpha = true;
    }else{
        baseColor = aiColor4D(1.0f, 1.0f, 1.0f, 1.0f);

        if(aiGetMaterialColor(material, AI_MATKEY_COLOR_DIFFUSE, &baseColor) == AI_SUCCESS){
            baseColorIncludesAlpha = materialPropertyIsColor4(material, "$clr.diffuse");
        }
    }

    float opacity = 1.0f;
    const bool hasOpacity = material->Get(AI_MATKEY_OPACITY, opacity) == AI_SUCCESS;

    if(!baseColorIncludesAlpha && hasOpacity){
        baseColor.a *= opacity;
    }

    result.baseColor = {
        static_cast<double>(baseColor.r),
        static_cast<double>(baseColor.g),
        static_cast<double>(baseColor.b),
        static_cast<double>(baseColor.a)
    };

    float metallic = 0.0f;
    const bool hasMetallic = material->Get(AI_MATKEY_METALLIC_FACTOR, metallic) == AI_SUCCESS;
    result.metallic = hasMetallic ? std::clamp(metallic, 0.0f, 1.0f) : 0.0f;

    aiColor4D specularColor(0.04f, 0.04f, 0.04f, 1.0f);
    const bool hasSpecularColor =
        aiGetMaterialColor(material, AI_MATKEY_COLOR_SPECULAR, &specularColor) == AI_SUCCESS;

    if(hasSpecularColor){
        result.reflectionColor = {
            static_cast<double>(std::clamp(static_cast<float>(specularColor.r), 0.0f, 1.0f)),
            static_cast<double>(std::clamp(static_cast<float>(specularColor.g), 0.0f, 1.0f)),
            static_cast<double>(std::clamp(static_cast<float>(specularColor.b), 0.0f, 1.0f)),
            1.0
        };
    }else{
        // PBR metallic workflow: dielectric F0 = 0.04, metal F0 = base color.
        const double dielectric = 0.04;
        result.reflectionColor = {
            dielectric + (result.baseColor.x - dielectric) * result.metallic,
            dielectric + (result.baseColor.y - dielectric) * result.metallic,
            dielectric + (result.baseColor.z - dielectric) * result.metallic,
            1.0
        };
    }

    float roughness = 0.5f;

    if(material->Get(AI_MATKEY_ROUGHNESS_FACTOR, roughness) == AI_SUCCESS){
        result.roughness = std::clamp(roughness, 0.04f, 1.0f);
    }else if(material->Get(AI_MATKEY_GLOSSINESS_FACTOR, roughness) == AI_SUCCESS){
        result.roughness = std::clamp(1.0f - roughness, 0.04f, 1.0f);
    }else if(material->Get(AI_MATKEY_SHININESS, roughness) == AI_SUCCESS){
        result.roughness = roughness > 0.0f ? roughnessFromExponent(roughness) : 1.0f;
    }else{
        float shininessStrength = 0.0f;

        if(material->Get(AI_MATKEY_SHININESS_STRENGTH, shininessStrength) == AI_SUCCESS){
            // MMD/PMX exposes no roughness or exponent: specular strength is
            // the only glossy signal. A black specular color means the surface
            // has no specular response at all, which maps to fully rough.
            const float specularMax = std::max({
                static_cast<float>(specularColor.r),
                static_cast<float>(specularColor.g),
                static_cast<float>(specularColor.b)
            });

            if(hasSpecularColor && specularMax <= 1.0e-4f){
                result.roughness = 1.0f;
            }else if(shininessStrength > 0.0f){
                result.roughness = roughnessFromExponent(shininessStrength);
            }else{
                result.roughness = 1.0f;
            }
        }else{
            result.roughness = 0.5f;
        }
    }

    float normalScale = 1.0f;

    if(material->Get(AI_MATKEY_GLTF_TEXTURE_SCALE(aiTextureType_NORMALS, 0), normalScale) == AI_SUCCESS &&
       std::isfinite(normalScale)){
        result.normalScale = normalScale;
    }

    float ior = 0.0f;

    if(material->Get(AI_MATKEY_REFRACTI, ior) == AI_SUCCESS &&
       std::isfinite(ior) &&
       ior > 0.0f){
        result.ior = ior;
    }

    aiString alphaModeName;
    float alphaCutoff = 0.5f;

    if(material->Get(AI_MATKEY_GLTF_ALPHAMODE, alphaModeName) == AI_SUCCESS){
        const std::string mode = alphaModeName.C_Str();
        const bool hasAlphaCutoff =
            material->Get(AI_MATKEY_GLTF_ALPHACUTOFF, alphaCutoff) == AI_SUCCESS;

        if(mode == "BLEND"){
            result.alphaMode = AlphaMode::Blend;
            result.alphaCutoff = 0.0f;
        }else if(mode == "MASK"){
            result.alphaMode = AlphaMode::Opaque;
            result.alphaCutoff = hasAlphaCutoff
                ? std::clamp(alphaCutoff, 0.0f, 1.0f)
                : 0.5f;
        }else{
            // glTF OPAQUE ignores alpha completely.
            result.alphaMode = AlphaMode::Opaque;
            result.baseColor.w = 1.0;
            result.alphaCutoff = 0.0f;
        }
    }else if(result.baseColor.w < 0.999){
        result.alphaMode = AlphaMode::Blend;
        result.alphaCutoff = 0.0f;
    }

    aiString texturePath;

    if(material->GetTexture(aiTextureType_DIFFUSE, 0, &texturePath) != AI_SUCCESS){
        material->GetTexture(aiTextureType_BASE_COLOR, 0, &texturePath);
    }

    if(texturePath.length > 0){
        const std::filesystem::path resolved = resolveTexturePath(modelDirectory, texturePath);

        if(resolved.empty()){
            std::cerr << "Model texture not found: " << texturePath.C_Str() << '\n';
        }else{
            result.albedoPath = resolved.u8string();
        }
    }

    aiString normalTexturePath;

    if(material->GetTexture(aiTextureType_NORMALS, 0, &normalTexturePath) != AI_SUCCESS){
        material->GetTexture(aiTextureType_HEIGHT, 0, &normalTexturePath);
    }

    if(normalTexturePath.length > 0){
        const std::filesystem::path resolvedNormal = resolveTexturePath(modelDirectory, normalTexturePath);

        if(resolvedNormal.empty()){
            std::cerr << "Model normal texture not found: " << normalTexturePath.C_Str() << '\n';
        }else{
            result.normalPath = resolvedNormal.u8string();
        }
    }

    aiString metallicRoughnessPath;
    bool hasMetallicRoughnessTexture = false;

    if(material->GetTexture(aiTextureType_DIFFUSE_ROUGHNESS, 0, &metallicRoughnessPath) == AI_SUCCESS &&
       metallicRoughnessPath.length > 0){
        hasMetallicRoughnessTexture = true;
    }else if(material->GetTexture(aiTextureType_METALNESS, 0, &metallicRoughnessPath) == AI_SUCCESS &&
             metallicRoughnessPath.length > 0){
        hasMetallicRoughnessTexture = true;
    }

    aiString occlusionPath;

    if(material->GetTexture(aiTextureType_LIGHTMAP, 0, &occlusionPath) == AI_SUCCESS &&
       occlusionPath.length > 0){
        if(!hasMetallicRoughnessTexture){
            metallicRoughnessPath = occlusionPath;
            hasMetallicRoughnessTexture = true;
        }
    }

    if(hasMetallicRoughnessTexture){
        const std::filesystem::path resolvedOrm = resolveTexturePath(modelDirectory, metallicRoughnessPath);

        if(resolvedOrm.empty()){
            std::cerr << "Model metallic/roughness texture not found: "
                      << metallicRoughnessPath.C_Str() << '\n';
        }else{
            result.ormPath = resolvedOrm.u8string();
        }
    }

    bool doubleSided = false;

    if(material->Get(AI_MATKEY_TWOSIDED, doubleSided) == AI_SUCCESS){
        result.doubleSided = doubleSided;
    }

    return result;
}

void appendMesh(
    const aiMesh* mesh,
    const glm::mat4& transform,
    Mesh& result,
    size_t materialCount,
    bool& hasNormals,
    bool& hasTexCoords
){
    if(mesh == nullptr || mesh->mNumVertices == 0){
        return;
    }

    const uint32_t baseVertex = static_cast<uint32_t>(result.vertices.size());
    const glm::mat3 normalMatrix = glm::mat3(glm::transpose(glm::inverse(transform)));

    if(result.normals.has_value()){
        result.normals->reserve(result.normals->size() + mesh->mNumVertices);
    }

    if(result.texCoords.has_value()){
        result.texCoords->reserve(result.texCoords->size() + mesh->mNumVertices);
    }

    for(unsigned index = 0; index < mesh->mNumVertices; ++index){
        const aiVector3D& position = mesh->mVertices[index];
        const glm::vec4 worldPosition = transform * glm::vec4(position.x, position.y, position.z, 1.0f);

        result.vertices.push_back({
            static_cast<double>(worldPosition.x),
            static_cast<double>(worldPosition.y),
            static_cast<double>(worldPosition.z)
        });

        if(mesh->mNormals != nullptr){
            const aiVector3D& normal = mesh->mNormals[index];
            const glm::vec3 worldNormal = normalMatrix * glm::vec3(normal.x, normal.y, normal.z);

            result.normals->push_back({
                static_cast<double>(worldNormal.x),
                static_cast<double>(worldNormal.y),
                static_cast<double>(worldNormal.z)
            });
        }else{
            hasNormals = false;
            result.normals->push_back({0.0, 0.0, 0.0});
        }

        if(mesh->mTextureCoords[0] != nullptr){
            const aiVector3D& uv = mesh->mTextureCoords[0][index];

            result.texCoords->push_back({
                static_cast<double>(uv.x),
                static_cast<double>(uv.y)
            });
        }else{
            hasTexCoords = false;
            result.texCoords->push_back({0.0, 0.0});
        }
    }

    const size_t firstFace = result.faces.size();

    for(unsigned faceIndex = 0; faceIndex < mesh->mNumFaces; ++faceIndex){
        const aiFace& face = mesh->mFaces[faceIndex];

        if(face.mNumIndices < 3){
            continue;
        }

        for(unsigned index = 1; index + 1 < face.mNumIndices; ++index){
            result.faces.push_back({
                static_cast<size_t>(baseVertex) + face.mIndices[0],
                static_cast<size_t>(baseVertex) + face.mIndices[index],
                static_cast<size_t>(baseVertex) + face.mIndices[index + 1]
            });
        }
    }

    const size_t faceCount = result.faces.size() - firstFace;

    if(faceCount == 0){
        return;
    }

    SubMesh subMesh{};
    subMesh.firstFace = firstFace;
    subMesh.faceCount = faceCount;
    subMesh.materialIndex = materialCount == 0 ? 0 : std::min<size_t>(mesh->mMaterialIndex, materialCount - 1);
    result.subMeshes.push_back(subMesh);
}

struct SkeletonBuild {
    bool active = false;
    std::vector<Bone> bones;
    std::unordered_map<std::string, uint32_t> boneByName;
    int32_t restBone = -1;
    bool warnedUnknownBoneName = false;
    bool warnedCubicInterpolation = false;
    bool warnedMixedInterpolation = false;
    bool warnedIgnoredChannel = false;
    bool warnedDuplicateChannel = false;
};

std::array<float, 16> flattenMatrix(const glm::mat4& matrix){
    std::array<float, 16> result{};

    for(int column = 0; column < 4; ++column){
        for(int row = 0; row < 4; ++row){
            result[static_cast<size_t>(column) * 4 + static_cast<size_t>(row)] =
                matrix[column][row];
        }
    }

    return result;
}

std::array<float, 16> identityBindMatrix(){
    return flattenMatrix(glm::mat4(1.0f));
}

Transform decomposeNodeTransform(const aiMatrix4x4& matrix){
    aiVector3D scaling;
    aiVector3D position;
    aiQuaternion rotation;
    matrix.Decompose(scaling, rotation, position);

    Transform result{};
    result.translate = {
        static_cast<double>(position.x),
        static_cast<double>(position.y),
        static_cast<double>(position.z)
    };

    const double length = std::sqrt(
        static_cast<double>(rotation.x) * static_cast<double>(rotation.x) +
        static_cast<double>(rotation.y) * static_cast<double>(rotation.y) +
        static_cast<double>(rotation.z) * static_cast<double>(rotation.z) +
        static_cast<double>(rotation.w) * static_cast<double>(rotation.w)
    );

    if(length > 1.0e-12 && std::isfinite(length)){
        result.rotate = {
            static_cast<double>(rotation.x) / length,
            static_cast<double>(rotation.y) / length,
            static_cast<double>(rotation.z) / length,
            static_cast<double>(rotation.w) / length
        };
    }else{
        result.rotate = {0.0, 0.0, 0.0, 1.0};
    }

    result.scale = {
        static_cast<double>(scaling.x),
        static_cast<double>(scaling.y),
        static_cast<double>(scaling.z)
    };
    return result;
}

// Builds the bone forest from all skinned meshes in the scene. Joint nodes and
// all of their ancestors (armature/root nodes) become bones; the order is the
// scene's DFS order, so every parent precedes its children.
bool buildSkeletonForest(const aiScene* scene, SkeletonBuild& build){
    if(scene == nullptr || scene->mRootNode == nullptr || scene->mNumMeshes == 0){
        return false;
    }

    std::unordered_map<const aiNode*, const aiNode*> parentOf;
    std::unordered_map<std::string, const aiNode*> nodeByName;
    std::function<void(const aiNode*, const aiNode*)> indexNodes =
        [&](const aiNode* node, const aiNode* parent){
            if(node == nullptr){
                return;
            }

            parentOf[node] = parent;
            const std::string name = node->mName.C_Str();

            if(!name.empty()){
                nodeByName.emplace(name, node);
            }

            for(unsigned index = 0; index < node->mNumChildren; ++index){
                indexNodes(node->mChildren[index], node);
            }
        };
    indexNodes(scene->mRootNode, nullptr);

    std::unordered_set<const aiNode*> joints;
    std::unordered_map<std::string, glm::mat4> jointOffsets;

    for(unsigned meshIndex = 0; meshIndex < scene->mNumMeshes; ++meshIndex){
        const aiMesh* mesh = scene->mMeshes[meshIndex];

        if(mesh == nullptr || mesh->mNumBones == 0){
            continue;
        }

        for(unsigned boneIndex = 0; boneIndex < mesh->mNumBones; ++boneIndex){
            const aiBone* bone = mesh->mBones[boneIndex];

            if(bone == nullptr){
                continue;
            }

            const std::string name = bone->mName.C_Str();
            const auto found = nodeByName.find(name);

            if(found == nodeByName.end()){
                continue;
            }

            joints.insert(found->second);
            jointOffsets.emplace(name, toGlm(bone->mOffsetMatrix));
        }
    }

    if(joints.empty()){
        return false;
    }

    std::unordered_set<const aiNode*> included;

    for(const aiNode* joint : joints){
        for(const aiNode* current = joint; current != nullptr; current = parentOf[current]){
            included.insert(current);
        }
    }

    if(!included.count(scene->mRootNode)){
        return false;
    }

    std::function<void(const aiNode*, int32_t, const glm::mat4&)> visit =
        [&](const aiNode* node, int32_t parentIndex, const glm::mat4& parentWorld){
            if(node == nullptr || !included.count(node)){
                return;
            }

            const uint32_t boneIndex = static_cast<uint32_t>(build.bones.size());
            const glm::mat4 localMatrix = toGlm(node->mTransformation);
            const glm::mat4 worldMatrix = parentWorld * localMatrix;

            Bone bone{};
            bone.name = node->mName.C_Str();
            bone.parent = parentIndex;
            bone.bindPose = decomposeNodeTransform(node->mTransformation);

            const auto offset = jointOffsets.find(bone.name);

            if(offset != jointOffsets.end()){
                bone.inverseBind = flattenMatrix(offset->second);
            }else{
                bone.inverseBind = flattenMatrix(glm::inverse(worldMatrix));
            }

            build.bones.push_back(bone);

            if(!bone.name.empty()){
                build.boneByName.emplace(bone.name, boneIndex);
            }

            for(unsigned index = 0; index < node->mNumChildren; ++index){
                visit(node->mChildren[index], static_cast<int32_t>(boneIndex), worldMatrix);
            }
        };
    visit(scene->mRootNode, -1, glm::mat4(1.0f));
    build.active = !build.bones.empty();
    return build.active;
}

void sanitizeVertexInfluences(std::vector<VertexInfluence>& list, size_t boneCount){
    std::vector<VertexInfluence> valid;
    valid.reserve(list.size());

    for(const VertexInfluence& influence : list){
        if(influence.bone < boneCount &&
           std::isfinite(influence.weight) &&
           influence.weight > 0.0f){
            valid.push_back(influence);
        }
    }

    if(valid.empty()){
        list.clear();
        return;
    }

    std::sort(valid.begin(), valid.end(), [](const VertexInfluence& left, const VertexInfluence& right){
        if(left.bone != right.bone){
            return left.bone < right.bone;
        }

        return left.weight > right.weight;
    });

    std::vector<VertexInfluence> merged;
    merged.reserve(valid.size());

    for(const VertexInfluence& influence : valid){
        if(!merged.empty() && merged.back().bone == influence.bone){
            merged.back().weight += influence.weight;
        }else{
            merged.push_back(influence);
        }
    }

    std::sort(merged.begin(), merged.end(), [](const VertexInfluence& left, const VertexInfluence& right){
        if(left.weight != right.weight){
            return left.weight > right.weight;
        }

        return left.bone < right.bone;
    });

    double total = 0.0;

    for(const VertexInfluence& influence : merged){
        total += static_cast<double>(influence.weight);
    }

    if(!(total > 0.0) || !std::isfinite(total)){
        list.clear();
        return;
    }

    for(VertexInfluence& influence : merged){
        influence.weight = static_cast<float>(static_cast<double>(influence.weight) / total);
    }

    list = std::move(merged);
}

struct RawAnimationKey {
    double time = 0.0;
    Vec4 value = {0.0, 0.0, 0.0, 1.0};
    aiAnimInterpolation interpolation = aiAnimInterpolation_Linear;
};

Vec4 rotationValue(const aiQuaternion& rotation){
    const double length = std::sqrt(
        static_cast<double>(rotation.x) * static_cast<double>(rotation.x) +
        static_cast<double>(rotation.y) * static_cast<double>(rotation.y) +
        static_cast<double>(rotation.z) * static_cast<double>(rotation.z) +
        static_cast<double>(rotation.w) * static_cast<double>(rotation.w)
    );

    if(!(length > 1.0e-12) || !std::isfinite(length)){
        return {0.0, 0.0, 0.0, 1.0};
    }

    return {
        static_cast<double>(rotation.x) / length,
        static_cast<double>(rotation.y) / length,
        static_cast<double>(rotation.z) / length,
        static_cast<double>(rotation.w) / length
    };
}

bool hasChannel(
    const std::vector<AnimationChannel>& channels,
    uint32_t bone,
    AnimationPath path
){
    for(const AnimationChannel& channel : channels){
        if(channel.bone == bone && channel.path == path){
            return true;
        }
    }

    return false;
}

void appendAnimationChannel(
    std::vector<AnimationChannel>& channels,
    SkeletonBuild& build,
    uint32_t bone,
    AnimationPath path,
    std::vector<RawAnimationKey> keys
){
    if(keys.empty()){
        return;
    }

    if(hasChannel(channels, bone, path)){
        if(!build.warnedDuplicateChannel){
            std::cerr << "Model animation contains duplicate channels for one bone/path; keeping the first\n";
            build.warnedDuplicateChannel = true;
        }

        return;
    }

    std::stable_sort(keys.begin(), keys.end(), [](const RawAnimationKey& left, const RawAnimationKey& right){
        return left.time < right.time;
    });

    AnimationChannel channel{};
    channel.bone = bone;
    channel.path = path;
    bool anyStep = false;
    bool anyNonStep = false;
    bool anyCubic = false;

    for(const RawAnimationKey& key : keys){
        if(!(key.time >= 0.0) || !std::isfinite(key.time)){
            continue;
        }

        const float time = static_cast<float>(key.time);

        if(!channel.times.empty() && std::fabs(key.time - channel.times.back()) <= 1.0e-7){
            channel.times.back() = time;
            channel.values.back() = key.value;
        }else{
            channel.times.push_back(time);
            channel.values.push_back(key.value);
        }

        if(key.interpolation == aiAnimInterpolation_Step){
            anyStep = true;
        }else{
            anyNonStep = true;
        }

        if(key.interpolation == aiAnimInterpolation_Cubic_Spline){
            anyCubic = true;
        }
    }

    if(channel.times.empty()){
        return;
    }

    channel.interpolation = (!anyNonStep && anyStep)
        ? AnimationInterpolation::Step
        : AnimationInterpolation::Linear;

    if(anyCubic && !build.warnedCubicInterpolation){
        std::cerr << "Model animation uses cubic-spline keys; Assimp drops the tangents, so linear interpolation is used\n";
        build.warnedCubicInterpolation = true;
    }

    if(anyStep && anyNonStep && !build.warnedMixedInterpolation){
        std::cerr << "Model animation mixes step and interpolated keys in one channel; linear interpolation is used\n";
        build.warnedMixedInterpolation = true;
    }

    channels.push_back(std::move(channel));
}

void buildAnimationClips(const aiScene* scene, SkeletonBuild& build, std::vector<AnimationClip>& clips){
    if(scene == nullptr){
        return;
    }

    std::unordered_set<std::string> usedNames;

    for(unsigned animationIndex = 0; animationIndex < scene->mNumAnimations; ++animationIndex){
        const aiAnimation* animation = scene->mAnimations[animationIndex];

        if(animation == nullptr){
            continue;
        }

        const double ticksPerSecond =
            animation->mTicksPerSecond > 0.0 && std::isfinite(animation->mTicksPerSecond)
                ? animation->mTicksPerSecond
                : 1.0;
        AnimationClip clip{};

        for(unsigned channelIndex = 0; channelIndex < animation->mNumChannels; ++channelIndex){
            const aiNodeAnim* nodeAnim = animation->mChannels[channelIndex];

            if(nodeAnim == nullptr){
                continue;
            }

            const auto boneFound = build.boneByName.find(nodeAnim->mNodeName.C_Str());

            if(boneFound == build.boneByName.end()){
                if(!build.warnedIgnoredChannel){
                    std::cerr << "Model animation targets nodes outside the skeleton; those channels are ignored\n";
                    build.warnedIgnoredChannel = true;
                }

                continue;
            }

            const uint32_t bone = boneFound->second;
            std::vector<RawAnimationKey> keys;
            keys.reserve(nodeAnim->mNumPositionKeys);

            for(unsigned keyIndex = 0; keyIndex < nodeAnim->mNumPositionKeys; ++keyIndex){
                const aiVectorKey& key = nodeAnim->mPositionKeys[keyIndex];
                keys.push_back({
                    key.mTime / ticksPerSecond,
                    {key.mValue.x, key.mValue.y, key.mValue.z, 1.0},
                    key.mInterpolation
                });
            }

            appendAnimationChannel(clip.channels, build, bone, AnimationPath::Translation, std::move(keys));
            keys.clear();
            keys.reserve(nodeAnim->mNumRotationKeys);

            for(unsigned keyIndex = 0; keyIndex < nodeAnim->mNumRotationKeys; ++keyIndex){
                const aiQuatKey& key = nodeAnim->mRotationKeys[keyIndex];
                keys.push_back({
                    key.mTime / ticksPerSecond,
                    rotationValue(key.mValue),
                    key.mInterpolation
                });
            }

            appendAnimationChannel(clip.channels, build, bone, AnimationPath::Rotation, std::move(keys));
            keys.clear();
            keys.reserve(nodeAnim->mNumScalingKeys);

            for(unsigned keyIndex = 0; keyIndex < nodeAnim->mNumScalingKeys; ++keyIndex){
                const aiVectorKey& key = nodeAnim->mScalingKeys[keyIndex];
                keys.push_back({
                    key.mTime / ticksPerSecond,
                    {key.mValue.x, key.mValue.y, key.mValue.z, 1.0},
                    key.mInterpolation
                });
            }

            appendAnimationChannel(clip.channels, build, bone, AnimationPath::Scale, std::move(keys));
        }

        if(clip.channels.empty()){
            continue;
        }

        float duration = 0.0f;

        for(const AnimationChannel& channel : clip.channels){
            duration = std::max(duration, channel.times.back());
        }

        const std::string baseName = animation->mName.length > 0
            ? animation->mName.C_Str()
            : "Clip" + std::to_string(animationIndex);
        std::string name = baseName;
        size_t suffix = 2;

        while(!usedNames.insert(name).second){
            name = baseName + "#" + std::to_string(suffix);
            ++suffix;
        }

        clip.name = name;
        clip.duration = duration;
        clips.push_back(std::move(clip));
    }
}

void appendNode(
    const aiScene* scene,
    const aiNode* node,
    const glm::mat4& parentTransform,
    Mesh& result,
    size_t materialCount,
    bool& hasNormals,
    bool& hasTexCoords,
    SkeletonBuild* skeleton,
    std::vector<std::vector<VertexInfluence>>* vertexInfluences
){
    if(node == nullptr){
        return;
    }

    const glm::mat4 worldTransform = parentTransform * toGlm(node->mTransformation);
    const bool skeletonActive = skeleton != nullptr && skeleton->active;

    for(unsigned index = 0; index < node->mNumMeshes; ++index){
        const unsigned meshIndex = node->mMeshes[index];

        if(meshIndex >= scene->mNumMeshes){
            continue;
        }

        const aiMesh* mesh = scene->mMeshes[meshIndex];

        if(mesh == nullptr || mesh->mNumVertices == 0){
            continue;
        }

        const bool skinned = skeletonActive && mesh->mNumBones > 0;

        if(skinned && skeleton != nullptr && vertexInfluences != nullptr){
            std::vector<std::vector<VertexInfluence>> perVertex(mesh->mNumVertices);

            for(unsigned boneIndex = 0; boneIndex < mesh->mNumBones; ++boneIndex){
                const aiBone* bone = mesh->mBones[boneIndex];

                if(bone == nullptr){
                    continue;
                }

                const auto found = skeleton->boneByName.find(bone->mName.C_Str());

                if(found == skeleton->boneByName.end() || found->second >= skeleton->bones.size()){
                    if(!skeleton->warnedUnknownBoneName){
                        std::cerr << "Model refers to a bone that is missing from the node hierarchy; its weights are ignored\n";
                        skeleton->warnedUnknownBoneName = true;
                    }

                    continue;
                }

                for(unsigned weightIndex = 0; weightIndex < bone->mNumWeights; ++weightIndex){
                    const aiVertexWeight& weight = bone->mWeights[weightIndex];

                    if(weight.mVertexId >= perVertex.size() || !(weight.mWeight > 0.0f) || !std::isfinite(weight.mWeight)){
                        continue;
                    }

                    perVertex[weight.mVertexId].push_back({found->second, weight.mWeight});
                }
            }

            const size_t baseVertex = result.vertices.size();
            appendMesh(
                mesh,
                glm::mat4(1.0f),
                result,
                materialCount,
                hasNormals,
                hasTexCoords
            );
            const size_t appendedVertices = result.vertices.size() - baseVertex;
            vertexInfluences->resize(result.vertices.size());
            const size_t copyCount = std::min<size_t>(appendedVertices, perVertex.size());

            for(size_t vertexIndex = 0; vertexIndex < copyCount; ++vertexIndex){
                (*vertexInfluences)[baseVertex + vertexIndex] = std::move(perVertex[vertexIndex]);
            }
        }else{
            appendMesh(
                mesh,
                skinned ? glm::mat4(1.0f) : worldTransform,
                result,
                materialCount,
                hasNormals,
                hasTexCoords
            );

            if(vertexInfluences != nullptr){
                vertexInfluences->resize(result.vertices.size());
            }
        }
    }

    for(unsigned index = 0; index < node->mNumChildren; ++index){
        appendNode(
            scene,
            node->mChildren[index],
            worldTransform,
            result,
            materialCount,
            hasNormals,
            hasTexCoords,
            skeleton,
            vertexInfluences
        );
    }
}

void applyPbrSidecar(Mesh& mesh, const std::filesystem::path& modelPath){
    std::filesystem::path sidecarPath = modelPath;
    sidecarPath.replace_extension(".pbr");

    if(!std::filesystem::is_regular_file(sidecarPath)){
        return;
    }

    std::ifstream file(sidecarPath);

    if(!file){
        return;
    }

    const std::filesystem::path modelDirectory = modelPath.parent_path();
    std::string line;

    while(std::getline(file, line)){
        std::istringstream stream(line);
        std::string materialName;

        if(!(stream >> materialName) || materialName.empty() || materialName[0] == '#'){
            continue;
        }

        MeshMaterial* material = nullptr;

        for(MeshMaterial& candidate : mesh.materials){
            if(candidate.name == materialName){
                material = &candidate;
                break;
            }
        }

        if(material == nullptr){
            std::cerr << "PBR sidecar material not found: " << materialName << '\n';
            continue;
        }

        std::string assignment;

        while(stream >> assignment){
            const size_t separator = assignment.find('=');

            if(separator == std::string::npos){
                continue;
            }

            const std::string key = assignment.substr(0, separator);
            const std::string value = assignment.substr(separator + 1);

            if(key == "albedo"){
                const auto resolved = resolveRelativePath(modelDirectory, value);

                if(!resolved.empty()){
                    material->albedoPath = resolved.u8string();
                }
            }else if(key == "normal"){
                const auto resolved = resolveRelativePath(modelDirectory, value);

                if(!resolved.empty()){
                    material->normalPath = resolved.u8string();
                }
            }else if(key == "orm"){
                const auto resolved = resolveRelativePath(modelDirectory, value);

                if(!resolved.empty()){
                    material->ormPath = resolved.u8string();
                }
            }else if(key == "metallic"){
                try{
                    material->metallic = std::stof(value);
                }catch(const std::exception&){
                }
            }else if(key == "roughness"){
                try{
                    material->roughness = std::stof(value);
                }catch(const std::exception&){
                }
            }else if(key == "normalScale"){
                try{
                    material->normalScale = std::stof(value);
                }catch(const std::exception&){
                }
            }else if(key == "alpha"){
                try{
                    const float alpha = std::stof(value);
                    material->baseColor.w = static_cast<double>(alpha);
                    material->alphaMode = alpha < 0.999f
                        ? AlphaMode::Blend
                        : AlphaMode::Opaque;
                }catch(const std::exception&){
                }
            }else if(key == "reflection"){
                std::istringstream colorStream(value);
                std::string component;
                double components[3] = {0.04, 0.04, 0.04};
                int componentIndex = 0;

                while(std::getline(colorStream, component, ',') && componentIndex < 3){
                    try{
                        components[componentIndex] = std::stof(component);
                    }catch(const std::exception&){
                    }
                    ++componentIndex;
                }

                if(componentIndex == 3){
                    material->reflectionColor = {
                        components[0],
                        components[1],
                        components[2],
                        1.0
                    };
                }
            }else if(key == "ior"){
                try{
                    material->ior = std::stof(value);
                }catch(const std::exception&){
                }
            }
        }
    }
}

} // namespace

void Mesh::loadModel(const std::string& path){
    const std::filesystem::path resolvedPath = resolveModelPath(path);

    std::string modelExtension = resolvedPath.extension().u8string();

    for(char& character : modelExtension){
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }

    // Self-contained container: format, validation and texture decoding live in
    // EgmModel.cpp; Assimp is not involved.
    if(modelExtension == ".egm"){
        const uint64_t nextRevision = revision + 1;
        Mesh loaded = egm::loadModel(resolvedPath);
        *this = std::move(loaded);
        revision = nextRevision;
        return;
    }

    std::ifstream file(resolvedPath, std::ios::binary);

    if(!file){
        throw std::runtime_error("Failed to open model file: " + resolvedPath.string());
    }

    const std::vector<char> data{
        std::istreambuf_iterator<char>(file),
        std::istreambuf_iterator<char>()
    };

    if(data.empty()){
        throw std::runtime_error("Model file is empty: " + resolvedPath.string());
    }

    constexpr unsigned int flags =
        aiProcess_Triangulate |
        aiProcess_GenSmoothNormals |
        aiProcess_ValidateDataStructure;

    Assimp::Importer importer;
    std::string extension = resolvedPath.extension().u8string();

    if(!extension.empty() && extension.front() == '.'){
        extension.erase(extension.begin());
    }

    const aiScene* scene = importer.ReadFileFromMemory(
        data.data(),
        data.size(),
        flags,
        extension.c_str()
    );

    if(scene == nullptr || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) != 0){
        throw std::runtime_error(
            "Assimp failed to load " + resolvedPath.string() + ": " + importer.GetErrorString()
        );
    }

    Mesh result{};
    result.materials.reserve(scene->mNumMaterials);

    for(unsigned index = 0; index < scene->mNumMaterials; ++index){
        result.materials.push_back(makeMaterial(scene->mMaterials[index], resolvedPath.parent_path()));
    }

    if(result.materials.empty()){
        result.materials.push_back(MeshMaterial{});
    }

    applyPbrSidecar(result, resolvedPath);

    result.normals.emplace();
    result.texCoords.emplace();

    bool hasNormals = true;
    bool hasTexCoords = true;
    SkeletonBuild skeletonBuild;
    std::vector<std::vector<VertexInfluence>> vertexInfluences;
    bool skeletonActive = buildSkeletonForest(scene, skeletonBuild);

    if(scene->mRootNode != nullptr){
        appendNode(
            scene,
            scene->mRootNode,
            glm::mat4(1.0f),
            result,
            result.materials.size(),
            hasNormals,
            hasTexCoords,
            skeletonActive ? &skeletonBuild : nullptr,
            skeletonActive ? &vertexInfluences : nullptr
        );
    }else{
        for(unsigned index = 0; index < scene->mNumMeshes; ++index){
            appendMesh(
                scene->mMeshes[index],
                glm::mat4(1.0f),
                result,
                result.materials.size(),
                hasNormals,
                hasTexCoords
            );
        }
    }

    if(result.vertices.empty() || result.faces.empty()){
        throw std::runtime_error("Model contains no renderable mesh: " + resolvedPath.string());
    }

    if(!hasNormals){
        result.normals.reset();
    }

    if(!hasTexCoords){
        result.texCoords.reset();
    }

    if(result.subMeshes.empty()){
        SubMesh subMesh{};
        subMesh.faceCount = result.faces.size();
        result.subMeshes.push_back(subMesh);
    }

    if(skeletonActive && vertexInfluences.size() == result.vertices.size()){
        bool needsRestBone = false;

        for(std::vector<VertexInfluence>& list : vertexInfluences){
            sanitizeVertexInfluences(list, skeletonBuild.bones.size());

            if(list.empty()){
                needsRestBone = true;
            }
        }

        if(needsRestBone){
            Bone rest{};
            rest.name = "$rest";
            rest.parent = -1;
            rest.bindPose = Transform{};
            rest.inverseBind = identityBindMatrix();
            skeletonBuild.restBone = static_cast<int32_t>(skeletonBuild.bones.size());
            skeletonBuild.bones.push_back(rest);
            const uint32_t restIndex = static_cast<uint32_t>(skeletonBuild.restBone);

            for(std::vector<VertexInfluence>& list : vertexInfluences){
                if(list.empty()){
                    list.push_back({restIndex, 1.0f});
                }
            }
        }

        buildAnimationClips(scene, skeletonBuild, result.clips);
        Skeleton skeleton{};
        skeleton.bones = std::move(skeletonBuild.bones);
        skeleton.restBone = skeletonBuild.restBone;
        result.skeleton = std::move(skeleton);
        result.influenceOffsets.reserve(vertexInfluences.size() + 1);
        result.influenceOffsets.push_back(0);

        for(const std::vector<VertexInfluence>& list : vertexInfluences){
            result.influences.insert(result.influences.end(), list.begin(), list.end());
            result.influenceOffsets.push_back(static_cast<uint32_t>(result.influences.size()));
        }
    }

    vertices = std::move(result.vertices);
    faces = std::move(result.faces);
    normals = std::move(result.normals);
    texCoords = std::move(result.texCoords);
    subMeshes = std::move(result.subMeshes);
    materials = std::move(result.materials);
    skeleton = std::move(result.skeleton);
    clips = std::move(result.clips);
    influenceOffsets = std::move(result.influenceOffsets);
    influences = std::move(result.influences);
    sourcePath = resolvedPath.u8string();
    ++revision;
}
