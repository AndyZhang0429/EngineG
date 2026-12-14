#include "properties/Mesh.hpp"

#include "EgmModel.hpp"

#include <assimp/Importer.hpp>
#include <assimp/material.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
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

MeshMaterial makeMaterial(const aiMaterial* material, const std::filesystem::path& modelDirectory){
    MeshMaterial result{};

    aiString materialName;

    if(material->Get(AI_MATKEY_NAME, materialName) == AI_SUCCESS){
        result.name = materialName.C_Str();
    }

    aiColor4D diffuse(1.0f, 1.0f, 1.0f, 1.0f);

    if(aiGetMaterialColor(material, AI_MATKEY_COLOR_DIFFUSE, &diffuse) == AI_SUCCESS){
        result.baseColor = {
            static_cast<double>(diffuse.r),
            static_cast<double>(diffuse.g),
            static_cast<double>(diffuse.b),
            static_cast<double>(diffuse.a)
        };
    }

    aiColor4D specular(0.04f, 0.04f, 0.04f, 1.0f);

    if(aiGetMaterialColor(material, AI_MATKEY_COLOR_SPECULAR, &specular) == AI_SUCCESS){
        result.reflectionColor = {
            static_cast<double>(specular.r),
            static_cast<double>(specular.g),
            static_cast<double>(specular.b),
            1.0
        };
    }

    float opacity = 1.0f;

    if(material->Get(AI_MATKEY_OPACITY, opacity) == AI_SUCCESS){
        result.baseColor.w *= static_cast<double>(opacity);
    }

    if(result.baseColor.w < 0.999){
        result.alphaMode = AlphaMode::Blend;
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

void appendNode(
    const aiScene* scene,
    const aiNode* node,
    const glm::mat4& parentTransform,
    Mesh& result,
    size_t materialCount,
    bool& hasNormals,
    bool& hasTexCoords
){
    if(node == nullptr){
        return;
    }

    const glm::mat4 worldTransform = parentTransform * toGlm(node->mTransformation);

    for(unsigned index = 0; index < node->mNumMeshes; ++index){
        const unsigned meshIndex = node->mMeshes[index];

        if(meshIndex < scene->mNumMeshes){
            appendMesh(
                scene->mMeshes[meshIndex],
                worldTransform,
                result,
                materialCount,
                hasNormals,
                hasTexCoords
            );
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
            hasTexCoords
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
        Mesh loaded = egm::loadModel(resolvedPath);
        *this = std::move(loaded);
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

    if(scene->mRootNode != nullptr){
        appendNode(
            scene,
            scene->mRootNode,
            glm::mat4(1.0f),
            result,
            result.materials.size(),
            hasNormals,
            hasTexCoords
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

    vertices = std::move(result.vertices);
    faces = std::move(result.faces);
    normals = std::move(result.normals);
    texCoords = std::move(result.texCoords);
    subMeshes = std::move(result.subMeshes);
    materials = std::move(result.materials);
}
