#include "EgmModel.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <zlib.h>

#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

// ------------------------------------------------------------------ container

constexpr uint32_t makeFourCC(const char (&text)[5]){
    return static_cast<uint32_t>(static_cast<unsigned char>(text[0]))
        | (static_cast<uint32_t>(static_cast<unsigned char>(text[1])) << 8)
        | (static_cast<uint32_t>(static_cast<unsigned char>(text[2])) << 16)
        | (static_cast<uint32_t>(static_cast<unsigned char>(text[3])) << 24);
}

constexpr uint16_t kMajorVersion = 1;
constexpr uint16_t kHeaderSize = 64;
constexpr uint64_t kChunkEntrySize = 40;

constexpr uint32_t kChunkMeta = makeFourCC("META");
constexpr uint32_t kChunkGeom = makeFourCC("GEOM");
constexpr uint32_t kChunkIndx = makeFourCC("INDX");
constexpr uint32_t kChunkText = makeFourCC("TEXT");

constexpr uint32_t kCodecRaw = 0;
constexpr uint32_t kCodecZstd = 1;
constexpr uint32_t kCodecZlib = 2;

constexpr uint64_t kMaxFileBytes = 512ull << 20;
constexpr uint64_t kMaxChunks = 4096;
constexpr uint64_t kMaxVertices = 1ull << 24;
constexpr uint64_t kMaxIndices = 1ull << 26;
constexpr uint64_t kMaxNodes = 1ull << 20;
constexpr int kMaxTextureDimension = 16384;
constexpr int kMaxJsonDepth = 64;

void requireRange(uint64_t size, uint64_t offset, uint64_t length, const char* what){
    if(offset > size || length > size - offset){
        throw std::runtime_error(std::string("egm: ") + what + " exceeds the available data");
    }
}

uint16_t readU16(const uint8_t* data, uint64_t size, uint64_t offset, const char* what){
    requireRange(size, offset, 2, what);
    return static_cast<uint16_t>(data[offset]) | static_cast<uint16_t>(data[offset + 1] << 8);
}

uint32_t readU32(const uint8_t* data, uint64_t size, uint64_t offset, const char* what){
    requireRange(size, offset, 4, what);
    return static_cast<uint32_t>(data[offset])
        | (static_cast<uint32_t>(data[offset + 1]) << 8)
        | (static_cast<uint32_t>(data[offset + 2]) << 16)
        | (static_cast<uint32_t>(data[offset + 3]) << 24);
}

uint64_t readU64(const uint8_t* data, uint64_t size, uint64_t offset, const char* what){
    const uint64_t low = readU32(data, size, offset, what);
    const uint64_t high = readU32(data, size, offset + 4, what);
    return low | (high << 32);
}

float readF32(const uint8_t* data, uint64_t size, uint64_t offset, const char* what){
    const uint32_t bits = readU32(data, size, offset, what);
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

int16_t readI16(const uint8_t* data, uint64_t size, uint64_t offset, const char* what){
    return static_cast<int16_t>(readU16(data, size, offset, what));
}

uint32_t crcOf(const uint8_t* data, size_t size){
    uLong value = crc32(0L, Z_NULL, 0);
    value = crc32(value, data, static_cast<uInt>(size));
    return static_cast<uint32_t>(value);
}

std::vector<uint8_t> inflateChunk(
    uint32_t codec,
    const uint8_t* data,
    uint64_t stored,
    uint64_t raw,
    const std::string& name
){
    if(raw > kMaxFileBytes){
        throw std::runtime_error("egm: chunk " + name + " claims an implausible size");
    }

    if(codec == kCodecRaw){
        if(stored != raw){
            throw std::runtime_error("egm: raw chunk " + name + " has inconsistent sizes");
        }

        return std::vector<uint8_t>(data, data + static_cast<size_t>(stored));
    }

    if(codec == kCodecZlib){
        if(raw == 0){
            return {};
        }

        std::vector<uint8_t> out(static_cast<size_t>(raw));
        uLongf outSize = static_cast<uLongf>(raw);
        const int result = uncompress(
            out.data(),
            &outSize,
            data,
            static_cast<uLong>(stored)
        );

        if(result != Z_OK){
            throw std::runtime_error("egm: failed to inflate chunk " + name);
        }

        if(outSize != raw){
            throw std::runtime_error("egm: chunk " + name + " inflated to an unexpected size");
        }

        return out;
    }

    if(codec == kCodecZstd){
        throw std::runtime_error(
            "egm: chunk " + name + " is zstd compressed, which this build does not decode"
        );
    }

    throw std::runtime_error(
        "egm: chunk " + name + " uses unknown codec " + std::to_string(codec)
    );
}

struct ChunkEntry {
    uint32_t type = 0;
    uint32_t codec = 0;
    uint64_t offset = 0;
    uint64_t stored = 0;
    uint64_t raw = 0;
    uint32_t crc = 0;
};

std::string chunkName(uint32_t type){
    char text[5] = {
        static_cast<char>(type & 0xFF),
        static_cast<char>((type >> 8) & 0xFF),
        static_cast<char>((type >> 16) & 0xFF),
        static_cast<char>((type >> 24) & 0xFF),
        '\0'
    };

    for(int index = 0; index < 4; ++index){
        if(text[index] < 32 || text[index] > 126){
            return std::to_string(type);
        }
    }

    return std::string(text);
}

struct Container {
    std::vector<uint8_t> bytes;
    uint16_t major = 0;
    uint16_t minor = 0;
    uint16_t flags = 0;
    uint64_t contentHash = 0;
    std::vector<ChunkEntry> chunks;

    const ChunkEntry* find(uint32_t type) const{
        for(const ChunkEntry& chunk : chunks){
            if(chunk.type == type){
                return &chunk;
            }
        }

        return nullptr;
    }

    std::vector<uint8_t> payload(const ChunkEntry& chunk) const{
        requireRange(bytes.size(), chunk.offset, chunk.stored, "chunk payload");

        const uint8_t* data = bytes.data() + chunk.offset;

        if(crcOf(data, static_cast<size_t>(chunk.stored)) != chunk.crc){
            throw std::runtime_error(
                "egm: CRC mismatch in chunk " + chunkName(chunk.type)
            );
        }

        return inflateChunk(chunk.codec, data, chunk.stored, chunk.raw, chunkName(chunk.type));
    }
};

Container parseContainer(const std::filesystem::path& path){
    std::ifstream file(path, std::ios::binary);

    if(!file){
        throw std::runtime_error("egm: failed to open " + path.u8string());
    }

    Container container;
    container.bytes.assign(
        std::istreambuf_iterator<char>(file),
        std::istreambuf_iterator<char>()
    );

    const uint64_t size = container.bytes.size();

    if(size < kHeaderSize){
        throw std::runtime_error("egm: file is smaller than its header: " + path.u8string());
    }

    const uint8_t* data = container.bytes.data();

    if(std::memcmp(data, "EGM1", 4) != 0){
        throw std::runtime_error("egm: bad magic in " + path.u8string());
    }

    container.major = readU16(data, size, 4, "header");
    container.minor = readU16(data, size, 6, "header");
    const uint16_t headerSize = readU16(data, size, 8, "header");
    container.flags = readU16(data, size, 10, "header");
    const uint32_t chunkCount = readU32(data, size, 12, "header");
    const uint64_t fileSize = readU64(data, size, 16, "header");
    container.contentHash = readU64(data, size, 32, "header");

    if(container.major != kMajorVersion){
        throw std::runtime_error(
            "egm: unsupported major version " + std::to_string(container.major)
        );
    }

    if(headerSize < kHeaderSize){
        throw std::runtime_error("egm: header size is smaller than the format minimum");
    }

    if(fileSize != size){
        throw std::runtime_error(
            "egm: header file size " + std::to_string(fileSize)
            + " does not match the actual size " + std::to_string(size)
        );
    }

    if(chunkCount > kMaxChunks){
        throw std::runtime_error("egm: too many chunks");
    }

    const uint64_t tableBytes = static_cast<uint64_t>(chunkCount) * kChunkEntrySize;

    if(headerSize > size || tableBytes > size - headerSize){
        throw std::runtime_error("egm: chunk table exceeds the file size");
    }

    container.chunks.reserve(chunkCount);

    for(uint32_t index = 0; index < chunkCount; ++index){
        const uint64_t position = headerSize + index * kChunkEntrySize;

        ChunkEntry chunk;
        chunk.type = readU32(data, size, position, "chunk table");
        chunk.codec = readU32(data, size, position + 4, "chunk table");
        chunk.offset = readU64(data, size, position + 8, "chunk table");
        chunk.stored = readU64(data, size, position + 16, "chunk table");
        chunk.raw = readU64(data, size, position + 24, "chunk table");
        chunk.crc = readU32(data, size, position + 32, "chunk table");

        if(chunk.offset < headerSize + tableBytes){
            throw std::runtime_error(
                "egm: chunk " + chunkName(chunk.type) + " overlaps the chunk table"
            );
        }

        requireRange(size, chunk.offset, chunk.stored, "chunk payload");

        container.chunks.push_back(chunk);
    }

    return container;
}

// ------------------------------------------------------------------ JSON

struct Json {
    enum class Type {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object
    };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string text;
    std::vector<Json> items;
    std::vector<std::pair<std::string, Json>> members;

    const Json* find(const std::string& key) const{
        if(type != Type::Object){
            return nullptr;
        }

        for(const auto& member : members){
            if(member.first == key){
                return &member.second;
            }
        }

        return nullptr;
    }
};

void appendUtf8(std::string& out, uint32_t code){
    if(code < 0x80){
        out.push_back(static_cast<char>(code));
    }else if(code < 0x800){
        out.push_back(static_cast<char>(0xC0 | (code >> 6)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    }else if(code < 0x10000){
        out.push_back(static_cast<char>(0xE0 | (code >> 12)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    }else{
        out.push_back(static_cast<char>(0xF0 | (code >> 18)));
        out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    }
}

class JsonParser {
    public:
        explicit JsonParser(const std::string& text) : text_(text){}

        Json parse(){
            Json value = parseValue(0);
            skipSpace();

            if(position_ != text_.size()){
                fail("trailing characters");
            }

            return value;
        }

    private:
        [[noreturn]] void fail(const std::string& message) const{
            throw std::runtime_error(
                "egm: META JSON error at byte " + std::to_string(position_) + ": " + message
            );
        }

        void skipSpace(){
            while(position_ < text_.size()){
                const char character = text_[position_];

                if(character != ' ' && character != '\t' && character != '\n' && character != '\r'){
                    break;
                }

                ++position_;
            }
        }

        bool consume(const char* literal){
            const size_t length = std::strlen(literal);

            if(text_.compare(position_, length, literal) != 0){
                return false;
            }

            position_ += length;
            return true;
        }

        uint32_t readHex4(){
            if(position_ + 4 > text_.size()){
                fail("truncated \\u escape");
            }

            uint32_t value = 0;

            for(int index = 0; index < 4; ++index){
                const char character = text_[position_ + static_cast<size_t>(index)];
                value <<= 4;

                if(character >= '0' && character <= '9'){
                    value |= static_cast<uint32_t>(character - '0');
                }else if(character >= 'a' && character <= 'f'){
                    value |= static_cast<uint32_t>(character - 'a' + 10);
                }else if(character >= 'A' && character <= 'F'){
                    value |= static_cast<uint32_t>(character - 'A' + 10);
                }else{
                    fail("invalid \\u escape");
                }
            }

            position_ += 4;
            return value;
        }

        std::string parseString(){
            if(position_ >= text_.size() || text_[position_] != '"'){
                fail("expected a string");
            }

            ++position_;
            std::string out;

            while(true){
                if(position_ >= text_.size()){
                    fail("unterminated string");
                }

                const char character = text_[position_++];

                if(character == '"'){
                    return out;
                }

                if(character != '\\'){
                    out.push_back(character);
                    continue;
                }

                if(position_ >= text_.size()){
                    fail("unterminated escape");
                }

                const char escape = text_[position_++];

                switch(escape){
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        uint32_t code = readHex4();

                        if(code >= 0xD800 && code <= 0xDBFF
                           && position_ + 1 < text_.size()
                           && text_[position_] == '\\'
                           && text_[position_ + 1] == 'u'){
                            position_ += 2;
                            const uint32_t low = readHex4();

                            if(low >= 0xDC00 && low <= 0xDFFF){
                                code = 0x10000
                                    + ((code - 0xD800) << 10)
                                    + (low - 0xDC00);
                            }
                        }

                        appendUtf8(out, code);
                        break;
                    }
                    default:
                        fail("invalid escape sequence");
                }
            }
        }

        Json parseNumber(){
            const size_t start = position_;

            while(position_ < text_.size()){
                const char character = text_[position_];

                if(std::isdigit(static_cast<unsigned char>(character))
                   || character == '-' || character == '+' || character == '.'
                   || character == 'e' || character == 'E'){
                    ++position_;
                }else{
                    break;
                }
            }

            if(start == position_){
                fail("expected a number");
            }

            const std::string token = text_.substr(start, position_ - start);
            char* end = nullptr;
            const double value = std::strtod(token.c_str(), &end);

            if(end == token.c_str() || end == nullptr || *end != '\0'){
                fail("invalid number");
            }

            Json json;
            json.type = Json::Type::Number;
            json.number = value;
            return json;
        }

        Json parseArray(int depth){
            ++position_;
            Json json;
            json.type = Json::Type::Array;
            skipSpace();

            if(position_ < text_.size() && text_[position_] == ']'){
                ++position_;
                return json;
            }

            while(true){
                skipSpace();
                json.items.push_back(parseValue(depth + 1));
                skipSpace();

                if(position_ >= text_.size()){
                    fail("unterminated array");
                }

                const char character = text_[position_++];

                if(character == ']'){
                    return json;
                }

                if(character != ','){
                    fail("expected ',' or ']' in an array");
                }
            }
        }

        Json parseObject(int depth){
            ++position_;
            Json json;
            json.type = Json::Type::Object;
            skipSpace();

            if(position_ < text_.size() && text_[position_] == '}'){
                ++position_;
                return json;
            }

            while(true){
                skipSpace();
                std::string key = parseString();
                skipSpace();

                if(position_ >= text_.size() || text_[position_] != ':'){
                    fail("expected ':' after an object key");
                }

                ++position_;
                skipSpace();
                Json value = parseValue(depth + 1);
                json.members.emplace_back(std::move(key), std::move(value));
                skipSpace();

                if(position_ >= text_.size()){
                    fail("unterminated object");
                }

                const char character = text_[position_++];

                if(character == '}'){
                    return json;
                }

                if(character != ','){
                    fail("expected ',' or '}' in an object");
                }
            }
        }

        Json parseValue(int depth){
            if(depth > kMaxJsonDepth){
                fail("nesting is too deep");
            }

            skipSpace();

            if(position_ >= text_.size()){
                fail("unexpected end of input");
            }

            const char character = text_[position_];

            if(character == '{'){
                return parseObject(depth);
            }

            if(character == '['){
                return parseArray(depth);
            }

            if(character == '"'){
                Json json;
                json.type = Json::Type::String;
                json.text = parseString();
                return json;
            }

            if(consume("true")){
                Json json;
                json.type = Json::Type::Bool;
                json.boolean = true;
                return json;
            }

            if(consume("false")){
                Json json;
                json.type = Json::Type::Bool;
                json.boolean = false;
                return json;
            }

            if(consume("null")){
                return Json{};
            }

            return parseNumber();
        }

        const std::string& text_;
        size_t position_ = 0;
};

// ------------------------------------------------------------------ META access

[[noreturn]] void metaError(const std::string& message){
    throw std::runtime_error("egm: invalid META: " + message);
}

const Json& requireMember(const Json& object, const char* key, const char* context){
    const Json* member = object.find(key);

    if(member == nullptr){
        metaError(std::string(context) + " has no '" + key + "' field");
    }

    return *member;
}

double numberMember(const Json& object, const char* key, const char* context){
    const Json& member = requireMember(object, key, context);

    if(member.type != Json::Type::Number){
        metaError(std::string(context) + " field '" + key + "' must be a number");
    }

    return member.number;
}

double numberOr(const Json& object, const char* key, double fallback){
    const Json* member = object.find(key);

    if(member == nullptr || member->type != Json::Type::Number){
        return fallback;
    }

    return member->number;
}

std::string stringOr(const Json& object, const char* key, const std::string& fallback){
    const Json* member = object.find(key);

    if(member == nullptr || member->type != Json::Type::String){
        return fallback;
    }

    return member->text;
}

bool boolOr(const Json& object, const char* key, bool fallback){
    const Json* member = object.find(key);

    if(member == nullptr || member->type != Json::Type::Bool){
        return fallback;
    }

    return member->boolean;
}

void readFloats(const Json& object, const char* key, double* out, size_t count, const char* context){
    const Json* member = object.find(key);

    if(member == nullptr){
        return;
    }

    if(member->type != Json::Type::Array || member->items.size() != count){
        metaError(std::string(context) + " field '" + key + "' must have " + std::to_string(count) + " components");
    }

    for(size_t index = 0; index < count; ++index){
        if(member->items[index].type != Json::Type::Number){
            metaError(std::string(context) + " field '" + key + "' must contain numbers");
        }

        out[index] = member->items[index].number;
    }
}

// ------------------------------------------------------------------ decode helpers

float halfToFloat(uint16_t value){
    const uint32_t sign = (value >> 15) & 0x1;
    const uint32_t exponent = (value >> 10) & 0x1F;
    const uint32_t mantissa = value & 0x3FF;
    uint32_t bits = 0;

    if(exponent == 0){
        if(mantissa == 0){
            bits = sign << 31;
        }else{
            uint32_t normalizedExponent = 127 - 15 + 1;
            uint32_t normalizedMantissa = mantissa;

            while((normalizedMantissa & 0x400) == 0){
                normalizedMantissa <<= 1;
                --normalizedExponent;
            }

            normalizedMantissa &= 0x3FF;
            bits = (sign << 31) | (normalizedExponent << 23) | (normalizedMantissa << 13);
        }
    }else if(exponent == 0x1F){
        bits = (sign << 31) | 0x7F800000 | (mantissa << 13);
    }else{
        bits = (sign << 31) | ((exponent + 127 - 15) << 23) | (mantissa << 13);
    }

    float result = 0.0f;
    std::memcpy(&result, &bits, sizeof(result));
    return result;
}

void octahedralDecode(int16_t xValue, int16_t yValue, double out[3]){
    double x = static_cast<double>(xValue) / 32767.0;
    double y = static_cast<double>(yValue) / 32767.0;
    double z = 1.0 - std::fabs(x) - std::fabs(y);

    if(z < 0.0){
        const double signX = x >= 0.0 ? 1.0 : -1.0;
        const double signY = y >= 0.0 ? 1.0 : -1.0;
        const double unwrappedX = (1.0 - std::fabs(y)) * signX;
        const double unwrappedY = (1.0 - std::fabs(x)) * signY;
        x = unwrappedX;
        y = unwrappedY;
    }

    const double length = std::sqrt(x * x + y * y + z * z);

    if(length <= 1.0e-20){
        out[0] = 0.0;
        out[1] = 0.0;
        out[2] = 1.0;
        return;
    }

    out[0] = x / length;
    out[1] = y / length;
    out[2] = z / length;
}

struct AttributeLayout {
    std::string semantic;
    std::string format;
    uint64_t offset = 0;
    uint64_t count = 0;
    double scale[3] = {0.0, 0.0, 0.0};
    double bias[3] = {0.0, 0.0, 0.0};
};

struct MeshLayout {
    std::string name;
    uint32_t geomChunk = 0;
    uint32_t indexChunk = 0;
    uint64_t vertexCount = 0;
    uint64_t indexCount = 0;
    bool wideIndices = false;
    std::vector<AttributeLayout> attributes;
    std::vector<SubMesh> subMeshes;
};

struct NodeLayout {
    std::string name;
    int mesh = -1;
    int parent = -1;
    double translation[3] = {0.0, 0.0, 0.0};
    double rotation[4] = {0.0, 0.0, 0.0, 1.0};
    double scale[3] = {1.0, 1.0, 1.0};
    std::vector<int> children;
};

struct DecodedMesh {
    std::vector<glm::dvec3> positions;
    std::vector<glm::dvec3> normals;
    std::vector<glm::dvec2> uvs;
    bool hasNormals = false;
    bool hasUvs = false;
    std::vector<uint32_t> indices;
    std::vector<SubMesh> subMeshes;
};

const AttributeLayout* findAttribute(const MeshLayout& layout, const char* semantic){
    for(const AttributeLayout& attribute : layout.attributes){
        if(attribute.semantic == semantic){
            return &attribute;
        }
    }

    return nullptr;
}

std::vector<glm::dvec3> decodePositions(
    const MeshLayout& layout,
    const AttributeLayout& attribute,
    const std::vector<uint8_t>& geometry
){
    const uint64_t count = layout.vertexCount;
    std::vector<glm::dvec3> out;
    out.reserve(static_cast<size_t>(count));

    if(attribute.format == "F32x3"){
        requireRange(geometry.size(), attribute.offset, count * 12, "POSITION attribute");

        for(uint64_t index = 0; index < count; ++index){
            const uint64_t offset = attribute.offset + index * 12;
            out.emplace_back(
                readF32(geometry.data(), geometry.size(), offset, "POSITION attribute"),
                readF32(geometry.data(), geometry.size(), offset + 4, "POSITION attribute"),
                readF32(geometry.data(), geometry.size(), offset + 8, "POSITION attribute")
            );
        }

        return out;
    }

    if(attribute.format == "I16x3"){
        requireRange(geometry.size(), attribute.offset, count * 6, "POSITION attribute");

        for(uint64_t index = 0; index < count; ++index){
            const uint64_t offset = attribute.offset + index * 6;
            glm::dvec3 position(0.0);

            for(size_t axis = 0; axis < 3; ++axis){
                position[axis] =
                    static_cast<double>(readI16(geometry.data(), geometry.size(), offset + axis * 2, "POSITION attribute"))
                    * attribute.scale[axis]
                    + attribute.bias[axis];
            }

            out.push_back(position);
        }

        return out;
    }

    throw std::runtime_error("egm: unsupported POSITION format " + attribute.format);
}

std::vector<glm::dvec3> decodeNormals(
    const MeshLayout& layout,
    const AttributeLayout& attribute,
    const std::vector<uint8_t>& geometry
){
    const uint64_t count = layout.vertexCount;
    std::vector<glm::dvec3> out;
    out.reserve(static_cast<size_t>(count));

    if(attribute.format == "F32x3"){
        requireRange(geometry.size(), attribute.offset, count * 12, "NORMAL attribute");

        for(uint64_t index = 0; index < count; ++index){
            const uint64_t offset = attribute.offset + index * 12;
            out.emplace_back(
                readF32(geometry.data(), geometry.size(), offset, "NORMAL attribute"),
                readF32(geometry.data(), geometry.size(), offset + 4, "NORMAL attribute"),
                readF32(geometry.data(), geometry.size(), offset + 8, "NORMAL attribute")
            );
        }

        return out;
    }

    if(attribute.format == "OCT16"){
        requireRange(geometry.size(), attribute.offset, count * 4, "NORMAL attribute");

        for(uint64_t index = 0; index < count; ++index){
            const uint64_t offset = attribute.offset + index * 4;
            double values[3] = {0.0, 0.0, 1.0};
            octahedralDecode(
                readI16(geometry.data(), geometry.size(), offset, "NORMAL attribute"),
                readI16(geometry.data(), geometry.size(), offset + 2, "NORMAL attribute"),
                values
            );
            out.emplace_back(values[0], values[1], values[2]);
        }

        return out;
    }

    throw std::runtime_error("egm: unsupported NORMAL format " + attribute.format);
}

std::vector<glm::dvec2> decodeUvs(
    const MeshLayout& layout,
    const AttributeLayout& attribute,
    const std::vector<uint8_t>& geometry
){
    const uint64_t count = layout.vertexCount;
    std::vector<glm::dvec2> out;
    out.reserve(static_cast<size_t>(count));

    if(attribute.format == "HALF2"){
        requireRange(geometry.size(), attribute.offset, count * 4, "UV0 attribute");

        for(uint64_t index = 0; index < count; ++index){
            const uint64_t offset = attribute.offset + index * 4;
            out.emplace_back(
                halfToFloat(readU16(geometry.data(), geometry.size(), offset, "UV0 attribute")),
                halfToFloat(readU16(geometry.data(), geometry.size(), offset + 2, "UV0 attribute"))
            );
        }

        return out;
    }

    if(attribute.format == "F32x2"){
        requireRange(geometry.size(), attribute.offset, count * 8, "UV0 attribute");

        for(uint64_t index = 0; index < count; ++index){
            const uint64_t offset = attribute.offset + index * 8;
            out.emplace_back(
                readF32(geometry.data(), geometry.size(), offset, "UV0 attribute"),
                readF32(geometry.data(), geometry.size(), offset + 4, "UV0 attribute")
            );
        }

        return out;
    }

    throw std::runtime_error("egm: unsupported UV0 format " + attribute.format);
}

DecodedMesh decodeMesh(const MeshLayout& layout, const Container& container){
    const ChunkEntry* geometryChunk = nullptr;

    if(layout.geomChunk >= container.chunks.size()){
        metaError("mesh '" + layout.name + "' references a GEOM chunk that does not exist");
    }

    geometryChunk = &container.chunks[layout.geomChunk];

    if(geometryChunk->type != kChunkGeom){
        metaError("mesh '" + layout.name + "' geomChunk does not point at GEOM");
    }

    if(layout.indexChunk >= container.chunks.size()){
        metaError("mesh '" + layout.name + "' references an INDX chunk that does not exist");
    }

    if(container.chunks[layout.indexChunk].type != kChunkIndx){
        metaError("mesh '" + layout.name + "' indexChunk does not point at INDX");
    }

    if(layout.vertexCount > kMaxVertices){
        metaError("mesh '" + layout.name + "' has too many vertices");
    }

    if(layout.indexCount > kMaxIndices){
        metaError("mesh '" + layout.name + "' has too many indices");
    }

    if(layout.indexCount % 3 != 0){
        metaError("mesh '" + layout.name + "' index count is not a multiple of three");
    }

    const std::vector<uint8_t> geometry = container.payload(*geometryChunk);
    const std::vector<uint8_t> indexBytes = container.payload(container.chunks[layout.indexChunk]);

    DecodedMesh decoded;

    const AttributeLayout* positionAttribute = findAttribute(layout, "POSITION");

    if(positionAttribute == nullptr){
        metaError("mesh '" + layout.name + "' has no POSITION attribute");
    }

    decoded.positions = decodePositions(layout, *positionAttribute, geometry);

    if(const AttributeLayout* normalAttribute = findAttribute(layout, "NORMAL")){
        decoded.normals = decodeNormals(layout, *normalAttribute, geometry);
        decoded.hasNormals = true;
    }

    if(const AttributeLayout* uvAttribute = findAttribute(layout, "UV0")){
        decoded.uvs = decodeUvs(layout, *uvAttribute, geometry);
        decoded.hasUvs = true;
    }

    const uint64_t indexWidth = layout.wideIndices ? 4 : 2;
    requireRange(indexBytes.size(), 0, layout.indexCount * indexWidth, "index data");

    decoded.indices.reserve(static_cast<size_t>(layout.indexCount));

    for(uint64_t index = 0; index < layout.indexCount; ++index){
        const uint64_t offset = index * indexWidth;
        const uint32_t value = layout.wideIndices
            ? readU32(indexBytes.data(), indexBytes.size(), offset, "index data")
            : readU16(indexBytes.data(), indexBytes.size(), offset, "index data");

        if(value >= layout.vertexCount){
            metaError("mesh '" + layout.name + "' has an index outside its vertex range");
        }

        decoded.indices.push_back(value);
    }

    // Submeshes must cover the index buffer contiguously, which is what the
    // renderer expects when it builds GPU draw ranges.
    const uint64_t faceCount = layout.indexCount / 3;
    uint64_t nextFace = 0;

    for(const SubMesh& subMesh : layout.subMeshes){
        if(subMesh.faceCount == 0 || static_cast<uint64_t>(subMesh.firstFace) != nextFace){
            metaError("mesh '" + layout.name + "' submeshes are not contiguous");
        }

        nextFace += subMesh.faceCount;
    }

    if(nextFace != faceCount){
        metaError("mesh '" + layout.name + "' submeshes do not cover every index");
    }

    decoded.subMeshes = layout.subMeshes;
    return decoded;
}

// ------------------------------------------------------------------ META parsing

std::vector<MeshLayout> parseMeshes(const Json& meta){
    const Json& meshes = requireMember(meta, "meshes", "META");

    if(meshes.type != Json::Type::Array || meshes.items.empty()){
        metaError("'meshes' must be a non-empty array");
    }

    std::vector<MeshLayout> layouts;
    layouts.reserve(meshes.items.size());

    for(const Json& entry : meshes.items){
        MeshLayout layout;
        layout.name = stringOr(entry, "name", "mesh");
        layout.geomChunk = static_cast<uint32_t>(numberMember(entry, "geomChunk", "mesh"));
        layout.indexChunk = static_cast<uint32_t>(numberMember(entry, "indexChunk", "mesh"));
        layout.vertexCount = static_cast<uint64_t>(numberMember(entry, "vertexCount", "mesh"));
        layout.indexCount = static_cast<uint64_t>(numberMember(entry, "indexCount", "mesh"));

        const std::string indexType = stringOr(entry, "indexType", "u16");

        if(indexType == "u32"){
            layout.wideIndices = true;
        }else if(indexType != "u16"){
            metaError("mesh '" + layout.name + "' has an unknown indexType");
        }

        const Json* attributes = entry.find("attributes");

        if(attributes == nullptr || attributes->type != Json::Type::Array){
            metaError("mesh '" + layout.name + "' has no attribute list");
        }

        for(const Json& attribute : attributes->items){
            AttributeLayout decoded;
            decoded.semantic = stringOr(attribute, "semantic", "");
            decoded.format = stringOr(attribute, "format", "");
            decoded.offset = static_cast<uint64_t>(numberOr(attribute, "offset", 0.0));
            decoded.count = static_cast<uint64_t>(numberOr(attribute, "count", 0.0));
            readFloats(attribute, "scale", decoded.scale, 3, "attribute");
            readFloats(attribute, "bias", decoded.bias, 3, "attribute");
            layout.attributes.push_back(std::move(decoded));
        }

        const Json* submeshes = entry.find("submeshes");

        if(submeshes != nullptr){
            if(submeshes->type != Json::Type::Array){
                metaError("mesh '" + layout.name + "' submeshes must be an array");
            }

            for(const Json& submesh : submeshes->items){
                SubMesh range;
                const uint64_t firstIndex = static_cast<uint64_t>(numberOr(submesh, "firstIndex", 0.0));
                const uint64_t indexCount = static_cast<uint64_t>(numberOr(submesh, "indexCount", 0.0));

                if(firstIndex % 3 != 0 || indexCount % 3 != 0){
                    metaError("mesh '" + layout.name + "' submesh ranges must align to triangles");
                }

                range.firstFace = static_cast<size_t>(firstIndex / 3);
                range.faceCount = static_cast<size_t>(indexCount / 3);
                range.materialIndex = static_cast<size_t>(
                    std::max(0.0, numberOr(submesh, "material", 0.0))
                );
                layout.subMeshes.push_back(range);
            }
        }

        if(layout.subMeshes.empty()){
            layout.subMeshes.push_back({0, static_cast<size_t>(layout.indexCount / 3), 0});
        }

        layouts.push_back(std::move(layout));
    }

    return layouts;
}

std::vector<MeshMaterial> parseMaterials(const Json& meta){
    std::vector<MeshMaterial> materials;
    const Json* list = meta.find("materials");

    if(list == nullptr){
        return materials;
    }

    if(list->type != Json::Type::Array){
        metaError("'materials' must be an array");
    }

    materials.reserve(list->items.size());

    for(const Json& entry : list->items){
        MeshMaterial material;
        material.name = stringOr(entry, "name", "");

        double baseColor[4] = {1.0, 1.0, 1.0, 1.0};
        double reflectionColor[3] = {0.04, 0.04, 0.04};
        readFloats(entry, "baseColor", baseColor, 4, "material");
        readFloats(entry, "reflectionColor", reflectionColor, 3, "material");
        material.baseColor = {baseColor[0], baseColor[1], baseColor[2], baseColor[3]};
        material.reflectionColor = {
            reflectionColor[0],
            reflectionColor[1],
            reflectionColor[2],
            1.0
        };

        material.metallic = static_cast<float>(numberOr(entry, "metallic", 0.0));
        material.roughness = static_cast<float>(numberOr(entry, "roughness", 0.5));
        material.normalScale = static_cast<float>(numberOr(entry, "normalScale", 1.0));
        material.ior = static_cast<float>(numberOr(entry, "ior", 0.0));
        material.alphaCutoff = static_cast<float>(numberOr(entry, "alphaCutoff", 0.5));
        material.doubleSided = boolOr(entry, "doubleSided", false);

        const std::string alphaMode = stringOr(entry, "alphaMode", "opaque");

        if(alphaMode == "blend"){
            material.alphaMode = AlphaMode::Blend;
        }else if(alphaMode == "masked" || alphaMode == "opaque"){
            // The renderer has no separate masked pass: alphaCutoff is applied
            // by the opaque pipeline.
            material.alphaMode = AlphaMode::Opaque;
        }else{
            metaError("material '" + material.name + "' has an unknown alphaMode");
        }

        if(const Json* textures = entry.find("textures")){
            if(textures->type != Json::Type::Object){
                metaError("material '" + material.name + "' textures must be an object");
            }

            material.albedoTexture = static_cast<int>(numberOr(*textures, "albedo", -1.0));
            material.normalTexture = static_cast<int>(numberOr(*textures, "normal", -1.0));
            material.ormTexture = static_cast<int>(numberOr(*textures, "orm", -1.0));
        }

        materials.push_back(std::move(material));
    }

    return materials;
}

std::vector<MeshTexture> parseTextures(const Json& meta, const Container& container){
    std::vector<MeshTexture> textures;
    const Json* list = meta.find("textures");

    if(list == nullptr){
        return textures;
    }

    if(list->type != Json::Type::Array){
        metaError("'textures' must be an array");
    }

    textures.reserve(list->items.size());

    for(const Json& entry : list->items){
        MeshTexture texture;
        texture.name = stringOr(entry, "name", "");
        texture.container = stringOr(entry, "container", "png");
        texture.colorSpace = stringOr(entry, "colorSpace", "srgb");
        texture.role = stringOr(entry, "role", "");
        texture.hash = stringOr(entry, "hash", "");
        texture.width = static_cast<int>(numberOr(entry, "width", 0.0));
        texture.height = static_cast<int>(numberOr(entry, "height", 0.0));

        if(texture.width <= 0 || texture.height <= 0
           || texture.width > kMaxTextureDimension || texture.height > kMaxTextureDimension){
            metaError("texture '" + texture.name + "' has an invalid size");
        }

        const uint64_t chunkIndex = static_cast<uint64_t>(numberMember(entry, "chunk", "texture"));

        if(chunkIndex >= container.chunks.size()
           || container.chunks[chunkIndex].type != kChunkText){
            metaError("texture '" + texture.name + "' does not point at a TEXT chunk");
        }

        std::shared_ptr<std::vector<uint8_t>> encoded =
            std::make_shared<std::vector<uint8_t>>(container.payload(container.chunks[chunkIndex]));

        if(encoded->empty()){
            metaError("texture '" + texture.name + "' is empty");
        }

        texture.encoded = encoded;
        texture.key = texture.hash.empty()
            ? "@egm/chunk/" + std::to_string(chunkIndex)
            : "@egm/" + texture.hash;

        textures.push_back(std::move(texture));
    }

    return textures;
}

std::vector<NodeLayout> parseNodes(const Json& meta){
    std::vector<NodeLayout> nodes;
    const Json* list = meta.find("nodes");

    if(list == nullptr){
        return nodes;
    }

    if(list->type != Json::Type::Array){
        metaError("'nodes' must be an array");
    }

    if(list->items.size() > kMaxNodes){
        metaError("too many nodes");
    }

    nodes.reserve(list->items.size());

    for(const Json& entry : list->items){
        NodeLayout node;
        node.name = stringOr(entry, "name", "");
        node.mesh = static_cast<int>(numberOr(entry, "mesh", -1.0));
        node.parent = static_cast<int>(numberOr(entry, "parent", -1.0));
        readFloats(entry, "translation", node.translation, 3, "node");
        readFloats(entry, "rotation", node.rotation, 4, "node");
        readFloats(entry, "scale", node.scale, 3, "node");

        if(const Json* children = entry.find("children")){
            if(children->type != Json::Type::Array){
                metaError("node '" + node.name + "' children must be an array");
            }

            for(const Json& child : children->items){
                if(child.type != Json::Type::Number){
                    metaError("node '" + node.name + "' children must be indices");
                }

                node.children.push_back(static_cast<int>(child.number));
            }
        }

        nodes.push_back(std::move(node));
    }

    return nodes;
}

// ------------------------------------------------------------------ assembly

glm::dmat4 nodeMatrix(const NodeLayout& node){
    const glm::dquat rotation(
        node.rotation[3],
        node.rotation[0],
        node.rotation[1],
        node.rotation[2]
    );

    glm::dmat4 matrix = glm::translate(
        glm::dmat4(1.0),
        glm::dvec3(node.translation[0], node.translation[1], node.translation[2])
    );
    matrix *= glm::mat4_cast(rotation);
    matrix = glm::scale(matrix, glm::dvec3(node.scale[0], node.scale[1], node.scale[2]));
    return matrix;
}

std::vector<glm::dmat4> resolveNodeTransforms(const std::vector<NodeLayout>& nodes){
    std::vector<glm::dmat4> world(nodes.size(), glm::dmat4(1.0));
    std::vector<unsigned char> resolved(nodes.size(), 0);

    for(size_t index = 0; index < nodes.size(); ++index){
        const NodeLayout& node = nodes[index];

        if(node.parent >= 0 && static_cast<size_t>(node.parent) >= nodes.size()){
            metaError("node '" + node.name + "' has an invalid parent");
        }

        if(node.parent >= 0 && static_cast<size_t>(node.parent) == index){
            metaError("node '" + node.name + "' is its own parent");
        }

        for(int child : node.children){
            if(child < 0 || static_cast<size_t>(child) >= nodes.size()){
                metaError("node '" + node.name + "' has an invalid child");
            }
        }
    }

    for(size_t index = 0; index < nodes.size(); ++index){
        if(resolved[index] != 0){
            continue;
        }

        // Walk up to the nearest resolved ancestor, then compose on the way back
        // down. A chain longer than the node count means the hierarchy is cyclic.
        std::vector<size_t> chain;
        size_t current = index;

        while(resolved[current] == 0){
            chain.push_back(current);

            if(chain.size() > nodes.size()){
                metaError("node hierarchy contains a cycle");
            }

            const int parent = nodes[current].parent;

            if(parent < 0){
                break;
            }

            current = static_cast<size_t>(parent);
        }

        for(auto iterator = chain.rbegin(); iterator != chain.rend(); ++iterator){
            const NodeLayout& node = nodes[*iterator];
            glm::dmat4 matrix = nodeMatrix(node);

            if(node.parent >= 0){
                matrix = world[static_cast<size_t>(node.parent)] * matrix;
            }

            world[*iterator] = matrix;
            resolved[*iterator] = 1;
        }
    }

    return world;
}

} // namespace

namespace egm {

Mesh loadModel(const std::filesystem::path& path){
    const Container container = parseContainer(path);
    const ChunkEntry* metaChunk = container.find(kChunkMeta);

    if(metaChunk == nullptr){
        throw std::runtime_error("egm: file has no META chunk");
    }

    const std::vector<uint8_t> metaBytes = container.payload(*metaChunk);
    const std::string metaText(metaBytes.begin(), metaBytes.end());
    const Json meta = JsonParser(metaText).parse();

    if(!meta.find("format") || stringOr(meta, "format", "") != "EngineG.Model"){
        metaError("'format' is not 'EngineG.Model'");
    }

    const double version = numberOr(meta, "version", 0.0);

    if(version < 1.0){
        metaError("unsupported META version " + std::to_string(version));
    }

    const std::vector<MeshLayout> layouts = parseMeshes(meta);
    std::vector<MeshMaterial> materials = parseMaterials(meta);
    std::vector<MeshTexture> textures = parseTextures(meta, container);
    const std::vector<NodeLayout> nodes = parseNodes(meta);

    // Decode every mesh once; instanced nodes reuse the same buffers.
    std::vector<DecodedMesh> decoded;
    decoded.reserve(layouts.size());

    for(const MeshLayout& layout : layouts){
        decoded.push_back(decodeMesh(layout, container));
    }

    for(MeshMaterial& material : materials){
        const int indices[3] = {
            material.albedoTexture,
            material.normalTexture,
            material.ormTexture
        };

        for(int index : indices){
            if(index >= 0 && static_cast<size_t>(index) >= textures.size()){
                throw std::runtime_error(
                    "egm: material '" + material.name + "' references a missing texture"
                );
            }
        }
    }

    if(materials.empty()){
        materials.push_back(MeshMaterial{});
    }

    Mesh mesh;
    mesh.sourcePath = path.u8string();
    mesh.materials = materials;
    mesh.textures = textures;

    const std::vector<glm::dmat4> world = resolveNodeTransforms(nodes);

    struct Instance {
        int mesh = -1;
        glm::dmat4 transform = glm::dmat4(1.0);
    };

    std::vector<Instance> instances;

    for(size_t index = 0; index < nodes.size(); ++index){
        const NodeLayout& node = nodes[index];

        if(node.mesh < 0){
            continue;
        }

        if(static_cast<size_t>(node.mesh) >= decoded.size()){
            metaError("node '" + node.name + "' references a mesh that does not exist");
        }

        instances.push_back({node.mesh, world[index]});
    }

    if(instances.empty()){
        for(size_t index = 0; index < decoded.size(); ++index){
            instances.push_back({static_cast<int>(index), glm::dmat4(1.0)});
        }
    }

    bool anyNormals = false;
    bool anyUvs = false;

    for(const Instance& instance : instances){
        anyNormals = anyNormals || decoded[static_cast<size_t>(instance.mesh)].hasNormals;
        anyUvs = anyUvs || decoded[static_cast<size_t>(instance.mesh)].hasUvs;
    }

    for(const Instance& instance : instances){
        const DecodedMesh& source = decoded[static_cast<size_t>(instance.mesh)];
        const size_t baseVertex = mesh.vertices.size();
        const size_t baseFace = mesh.faces.size();
        const glm::dmat3 normalMatrix = glm::mat3(
            glm::transpose(glm::inverse(instance.transform))
        );

        mesh.vertices.reserve(mesh.vertices.size() + source.positions.size());

        for(size_t index = 0; index < source.positions.size(); ++index){
            const glm::dvec4 homogeneous = instance.transform * glm::dvec4(source.positions[index], 1.0);
            mesh.vertices.push_back({homogeneous.x, homogeneous.y, homogeneous.z});
        }

        if(anyNormals){
            if(!mesh.normals.has_value()){
                mesh.normals.emplace();
                mesh.normals->reserve(mesh.vertices.size());
            }

            for(size_t index = 0; index < source.positions.size(); ++index){
                Vec3 normal = {0.0, 0.0, 0.0};

                if(source.hasNormals){
                    glm::dvec3 transformed = normalMatrix * source.normals[index];
                    const double length = glm::length(transformed);

                    if(length > 1.0e-12){
                        transformed /= length;
                    }

                    normal = {transformed.x, transformed.y, transformed.z};
                }

                mesh.normals->push_back(normal);
            }
        }

        if(anyUvs){
            if(!mesh.texCoords.has_value()){
                mesh.texCoords.emplace();
                mesh.texCoords->reserve(mesh.vertices.size());
            }

            for(size_t index = 0; index < source.positions.size(); ++index){
                Vec2 uv = {0.0, 0.0};

                if(source.hasUvs){
                    uv = {source.uvs[index].x, source.uvs[index].y};
                }

                mesh.texCoords->push_back(uv);
            }
        }

        for(size_t index = 0; index < source.indices.size(); index += 3){
            mesh.faces.push_back({
                baseVertex + source.indices[index],
                baseVertex + source.indices[index + 1],
                baseVertex + source.indices[index + 2]
            });
        }

        for(const SubMesh& subMesh : source.subMeshes){
            SubMesh shifted = subMesh;
            shifted.firstFace += baseFace;
            mesh.subMeshes.push_back(shifted);
        }
    }

    if(mesh.vertices.empty() || mesh.faces.empty()){
        throw std::runtime_error("egm: file contains no renderable geometry");
    }

    if(mesh.subMeshes.empty()){
        mesh.subMeshes.push_back({0, mesh.faces.size(), 0});
    }

    return mesh;
}

} // namespace egm
