#include "Mesh.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

std::filesystem::path resolveObjPath(const std::string& path){
    const std::filesystem::path requested(path);

    if(std::filesystem::is_regular_file(requested)){
        return requested;
    }

    if(requested.is_absolute()){
        throw std::runtime_error("OBJ file not found: " + requested.string());
    }

    std::filesystem::path directory = std::filesystem::current_path();

    for(int depth = 0; depth < 6; ++depth){
        const std::filesystem::path direct = directory / requested;

        if(std::filesystem::is_regular_file(direct)){
            return direct;
        }

        const std::filesystem::path asset = directory / "assets" / "models" / requested.filename();

        if(std::filesystem::is_regular_file(asset)){
            return asset;
        }

        if(!directory.has_parent_path()){
            break;
        }

        directory = directory.parent_path();
    }

    throw std::runtime_error("OBJ file not found: " + path);
}

void failObj(const std::string& path, size_t line, const std::string& message){
    throw std::runtime_error(
        "Invalid OBJ " + path + ":" + std::to_string(line) + ": " + message
    );
}

size_t parseObjIndex(const std::string& token, size_t vertexCount, size_t lineNumber, const std::string& path){
    const size_t separator = token.find('/');
    const std::string value = separator == std::string::npos ? token : token.substr(0, separator);

    if(value.empty()){
        failObj(path, lineNumber, "empty face index");
    }

    long long index = 0;
    size_t parsed = 0;

    try{
        index = std::stoll(value, &parsed);
    }catch(const std::exception&){
        failObj(path, lineNumber, "invalid face index '" + value + "'");
    }

    if(parsed != value.size() || index == 0){
        failObj(path, lineNumber, "invalid face index '" + value + "'");
    }

    long long resolved = 0;

    if(index > 0){
        resolved = index - 1;
    }else{
        resolved = static_cast<long long>(vertexCount) + index;
    }

    if(resolved < 0 || static_cast<size_t>(resolved) >= vertexCount){
        failObj(path, lineNumber, "face index '" + value + "' is out of range");
    }

    return static_cast<size_t>(resolved);
}

} // namespace

void Mesh::loadObj(const std::string& path){
    const std::filesystem::path resolvedPath = resolveObjPath(path);
    std::ifstream file(resolvedPath);

    if(!file){
        throw std::runtime_error("Failed to open OBJ file: " + resolvedPath.string());
    }

    std::vector<Vec3> loadedVertices;
    std::vector<Face> loadedFaces;

    std::string line;
    size_t lineNumber = 0;

    while(std::getline(file, line)){
        ++lineNumber;

        const size_t comment = line.find('#');

        if(comment != std::string::npos){
            line.resize(comment);
        }

        std::istringstream stream(line);
        std::string keyword;

        if(!(stream >> keyword)){
            continue;
        }

        if(keyword == "v"){
            double x = 0.0;
            double y = 0.0;
            double z = 0.0;

            if(!(stream >> x >> y >> z)){
                failObj(resolvedPath.string(), lineNumber, "invalid vertex");
            }

            loadedVertices.push_back({x, y, z});
        }else if(keyword == "f"){
            std::vector<size_t> indices;
            std::string token;

            while(stream >> token){
                indices.push_back(parseObjIndex(token, loadedVertices.size(), lineNumber, resolvedPath.string()));
            }

            if(indices.size() < 3){
                failObj(resolvedPath.string(), lineNumber, "face has fewer than three vertices");
            }

            for(size_t index = 1; index + 1 < indices.size(); ++index){
                loadedFaces.push_back({indices[0], indices[index], indices[index + 1]});
            }
        }
    }

    if(loadedVertices.empty()){
        throw std::runtime_error("OBJ file contains no vertices: " + resolvedPath.string());
    }

    if(loadedFaces.empty()){
        throw std::runtime_error("OBJ file contains no faces: " + resolvedPath.string());
    }

    vertices = std::move(loadedVertices);
    faces = std::move(loadedFaces);
    skeleton.reset();
    clips.clear();
    influenceOffsets.clear();
    influences.clear();
    ++revision;
}
