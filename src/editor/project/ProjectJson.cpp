#include "ProjectJson.hpp"
#include "editor/Strings.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>

namespace editor {

namespace {

using ordered_json = nlohmann::ordered_json;

struct ParseContext {
    ValidationResult& issues;
    std::string location;
    bool failed = false;

    void error(const std::string& field, const std::string& message){
        if(field.empty()){
            issues.addError(location, message);
        }else{
            issues.addError(location, field + ": " + message);
        }
        failed = true;
    }
};

std::string joinField(const std::string& prefix, const std::string& name){
    if(prefix.empty()){
        return name;
    }
    return prefix + "." + name;
}

std::string indexPath(const std::string& prefix, std::size_t index){
    return prefix + "[" + std::to_string(index) + "]";
}

void rejectUnknownFields(
    const ordered_json& object,
    std::initializer_list<const char*> allowed,
    const std::string& prefix,
    ParseContext& ctx
){
    for(auto it = object.begin(); it != object.end(); ++it){
        const std::string& key = it.key();
        const bool known = std::any_of(
            allowed.begin(),
            allowed.end(),
            [&key](const char* candidate){
                return key == candidate;
            }
        );

        if(!known){
            ctx.error(
                joinField(prefix, key),
                Strings::getString("engineg.json.error.unknown_field")
            );
        }
    }
}

bool readString(const ordered_json& object, const char* key,
                const std::string& prefix, bool required,
                std::string& out, ParseContext& ctx){
    const auto it = object.find(key);
    const std::string path = joinField(prefix, key);

    if(it == object.end()){
        if(required){
            ctx.error(
                path,
                Strings::getString(
                    "engineg.json.error.missing_required_field"
                )
            );
        }
        return !required;
    }
    if(!it->is_string()){
        ctx.error(
            path,
            Strings::getString("engineg.json.error.must_be_string")
        );
        return false;
    }

    out = it->get<std::string>();
    return true;
}

bool readBool(const ordered_json& object, const char* key,
              const std::string& prefix, bool required,
              bool& out, ParseContext& ctx){
    const auto it = object.find(key);
    const std::string path = joinField(prefix, key);

    if(it == object.end()){
        if(required){
            ctx.error(
                path,
                Strings::getString(
                    "engineg.json.error.missing_required_field"
                )
            );
        }
        return !required;
    }
    if(!it->is_boolean()){
        ctx.error(
            path,
            Strings::getString("engineg.json.error.must_be_boolean")
        );
        return false;
    }

    out = it->get<bool>();
    return true;
}

bool intFromJson(const ordered_json& value, int& out){
    if(value.is_number_unsigned()){
        const std::uint64_t number = value.get<std::uint64_t>();
        if(number > static_cast<std::uint64_t>(std::numeric_limits<int>::max())){
            return false;
        }
        out = static_cast<int>(number);
        return true;
    }
    if(value.is_number_integer()){
        const std::int64_t number = value.get<std::int64_t>();
        if(number < std::numeric_limits<int>::min() ||
           number > std::numeric_limits<int>::max()){
            return false;
        }
        out = static_cast<int>(number);
        return true;
    }
    return false;
}

bool readInt(const ordered_json& object, const char* key,
             const std::string& prefix, bool required,
             int& out, ParseContext& ctx){
    const auto it = object.find(key);
    const std::string path = joinField(prefix, key);

    if(it == object.end()){
        if(required){
            ctx.error(
                path,
                Strings::getString(
                    "engineg.json.error.missing_required_field"
                )
            );
        }
        return !required;
    }
    if(!it->is_number_integer()){
        ctx.error(
            path,
            Strings::getString("engineg.json.error.must_be_integer")
        );
        return false;
    }
    if(!intFromJson(*it, out)){
        ctx.error(
            path,
            Strings::getString(
                "engineg.json.error.integer_out_of_range"
            )
        );
        return false;
    }

    return true;
}

bool numberFromJson(const ordered_json& value, double& out){
    if(!value.is_number()){
        return false;
    }

    const double number = value.get<double>();
    if(!std::isfinite(number)){
        return false;
    }
    out = number;
    return true;
}

bool readNumber(const ordered_json& object, const char* key,
                const std::string& prefix, bool required,
                double& out, ParseContext& ctx){
    const auto it = object.find(key);
    const std::string path = joinField(prefix, key);

    if(it == object.end()){
        if(required){
            ctx.error(
                path,
                Strings::getString(
                    "engineg.json.error.missing_required_field"
                )
            );
        }
        return !required;
    }
    if(!it->is_number()){
        ctx.error(
            path,
            Strings::getString("engineg.json.error.must_be_number")
        );
        return false;
    }
    if(!numberFromJson(*it, out)){
        ctx.error(
            path,
            Strings::getString(
                "engineg.json.error.must_be_finite_number"
            )
        );
        return false;
    }

    return true;
}

bool readFloat(const ordered_json& object, const char* key,
               const std::string& prefix, bool required,
               float& out, ParseContext& ctx){
    double number = 0.0;
    const auto it = object.find(key);
    const std::string path = joinField(prefix, key);

    if(it == object.end()){
        if(required){
            ctx.error(
                path,
                Strings::getString(
                    "engineg.json.error.missing_required_field"
                )
            );
        }
        return !required;
    }
    if(!it->is_number()){
        ctx.error(
            path,
            Strings::getString("engineg.json.error.must_be_number")
        );
        return false;
    }
    if(!numberFromJson(*it, number)){
        ctx.error(
            path,
            Strings::getString(
                "engineg.json.error.must_be_finite_number"
            )
        );
        return false;
    }
    if(std::fabs(number) > static_cast<double>(std::numeric_limits<float>::max())){
        ctx.error(
            path,
            Strings::getString("engineg.json.error.float_out_of_range")
        );
        return false;
    }

    out = static_cast<float>(number);
    return true;
}

template <std::size_t N>
bool readNumberArray(const ordered_json& object, const char* key,
                     const std::string& prefix, bool required,
                     std::array<double, N>& out, ParseContext& ctx){
    const auto it = object.find(key);
    const std::string path = joinField(prefix, key);

    if(it == object.end()){
        if(required){
            ctx.error(
                path,
                Strings::getString(
                    "engineg.json.error.missing_required_field"
                )
            );
        }
        return !required;
    }
    if(!it->is_array()){
        ctx.error(
            path,
            Strings::getString("engineg.json.error.must_be_array")
        );
        return false;
    }
    if(it->size() != N){
        ctx.error(
            path,
            Strings::format(
                "engineg.json.error.must_contain_numbers",
                N
            )
        );
        return false;
    }

    std::array<double, N> values{};
    for(std::size_t index = 0; index < N; ++index){
        double number = 0.0;
        if(!numberFromJson((*it)[index], number)){
            ctx.error(
                indexPath(path, index),
                Strings::getString(
                    "engineg.json.error.must_be_finite_number"
                )
            );
            return false;
        }
        values[index] = number;
    }

    out = values;
    return true;
}

bool readIntArray(const ordered_json& object, const char* key,
                  const std::string& prefix, bool required,
                  std::vector<int>& out, ParseContext& ctx){
    const auto it = object.find(key);
    const std::string path = joinField(prefix, key);

    if(it == object.end()){
        if(required){
            ctx.error(
                path,
                Strings::getString(
                    "engineg.json.error.missing_required_field"
                )
            );
        }
        return !required;
    }
    if(!it->is_array()){
        ctx.error(
            path,
            Strings::getString("engineg.json.error.must_be_array")
        );
        return false;
    }

    std::vector<int> values;
    values.reserve(it->size());
    bool ok = true;
    for(std::size_t index = 0; index < it->size(); ++index){
        const ordered_json& element = (*it)[index];
        int number = 0;
        if(!element.is_number_integer() || !intFromJson(element, number)){
            ctx.error(
                indexPath(path, index),
                Strings::getString("engineg.json.error.must_be_integer")
            );
            ok = false;
            continue;
        }
        values.push_back(number);
    }

    out = std::move(values);
    return ok;
}

bool readStringArray(const ordered_json& object, const char* key,
                     const std::string& prefix, bool required,
                     std::vector<std::string>& out, ParseContext& ctx){
    const auto it = object.find(key);
    const std::string path = joinField(prefix, key);

    if(it == object.end()){
        if(required){
            ctx.error(
                path,
                Strings::getString(
                    "engineg.json.error.missing_required_field"
                )
            );
        }
        return !required;
    }
    if(!it->is_array()){
        ctx.error(
            path,
            Strings::getString("engineg.json.error.must_be_array")
        );
        return false;
    }

    std::vector<std::string> values;
    values.reserve(it->size());
    bool ok = true;
    for(std::size_t index = 0; index < it->size(); ++index){
        const ordered_json& element = (*it)[index];
        if(!element.is_string()){
            ctx.error(
                indexPath(path, index),
                Strings::getString("engineg.json.error.must_be_string")
            );
            ok = false;
            continue;
        }
        values.push_back(element.get<std::string>());
    }

    out = std::move(values);
    return ok;
}

bool readObjectField(const ordered_json& object, const char* key,
                     const std::string& prefix, bool required,
                     const ordered_json*& out, ParseContext& ctx){
    const auto it = object.find(key);
    const std::string path = joinField(prefix, key);
    out = nullptr;

    if(it == object.end()){
        if(required){
            ctx.error(
                path,
                Strings::getString(
                    "engineg.json.error.missing_required_field"
                )
            );
        }
        return !required;
    }
    if(!it->is_object()){
        ctx.error(
            path,
            Strings::getString("engineg.json.error.must_be_object")
        );
        return false;
    }

    out = &(*it);
    return true;
}

bool parseJsonText(
    const std::string& text,
    const std::string& location,
    ValidationResult& issues,
    ordered_json& out
){
    try{
        out = ordered_json::parse(text);
    }catch(const nlohmann::json::exception& exception){
        issues.addError(
            location,
            Strings::format("engineg.json.error.invalid_json", exception.what())
        );
        return false;
    }

    if(!out.is_object()){
        issues.addError(
            location,
            Strings::getString("engineg.json.error.root_must_be_object")
        );
        return false;
    }
    return true;
}

bool parseTransform(const ordered_json& object, TransformData& transform,
                    const std::string& prefix, ParseContext& ctx){
    rejectUnknownFields(object, {"translate", "rotate", "scale"}, prefix, ctx);

    bool ok = true;
    ok = readNumberArray(object, "translate", prefix, true, transform.translate, ctx) && ok;
    ok = readNumberArray(object, "rotate", prefix, true, transform.rotate, ctx) && ok;
    ok = readNumberArray(object, "scale", prefix, true, transform.scale, ctx) && ok;
    return ok;
}

bool parseTransform2D(const ordered_json& object, Transform2DData& transform,
                      const std::string& prefix, ParseContext& ctx){
    rejectUnknownFields(object, {"position", "width", "height"}, prefix, ctx);

    bool ok = true;
    ok = readNumberArray(object, "position", prefix, true, transform.position, ctx) && ok;
    ok = readNumber(object, "width", prefix, true, transform.width, ctx) && ok;
    ok = readNumber(object, "height", prefix, true, transform.height, ctx) && ok;
    return ok;
}

bool parseMeshProp(const ordered_json& object, MeshPropData& mesh,
                   const std::string& prefix, ParseContext& ctx){
    rejectUnknownFields(object, {"source", "color"}, prefix, ctx);

    bool ok = true;
    ok = readString(object, "source", prefix, true, mesh.source, ctx) && ok;
    ok = readNumberArray(object, "color", prefix, true, mesh.color, ctx) && ok;
    return ok;
}

bool parseShaderProp(const ordered_json& object, ShaderPropData& shader,
                     const std::string& prefix, ParseContext& ctx){
    rejectUnknownFields(object, {"config"}, prefix, ctx);

    return readString(object, "config", prefix, true, shader.config, ctx);
}

bool parseCameraProp(const ordered_json& object, CameraPropData& camera,
                     const std::string& prefix, ParseContext& ctx){
    rejectUnknownFields(
        object,
        {"fov", "near", "far", "rayTracing", "rayTracingSupersampling",
         "raytracingShader", "skyboxMode", "skybox", "skyboxTime",
         "skyboxVariant", "clearColor"},
        prefix,
        ctx
    );

    bool ok = true;
    ok = readNumber(object, "fov", prefix, true, camera.fov, ctx) && ok;
    ok = readNumber(object, "near", prefix, true, camera.nearPlane, ctx) && ok;
    ok = readNumber(object, "far", prefix, true, camera.farPlane, ctx) && ok;
    ok = readBool(object, "rayTracing", prefix, true, camera.rayTracing, ctx) && ok;
    ok = readInt(
        object,
        "rayTracingSupersampling",
        prefix,
        true,
        camera.rayTracingSupersampling,
        ctx
    ) && ok;
    ok = readString(
        object,
        "raytracingShader",
        prefix,
        false,
        camera.raytracingShader,
        ctx
    ) && ok;
    const auto skyboxModeIt = object.find("skyboxMode");
    if(skyboxModeIt != object.end()){
        std::string modeName;
        ok = readString(
            object,
            "skyboxMode",
            prefix,
            false,
            modeName,
            ctx
        ) && ok;
        if(skyboxModeIt->is_string() &&
           !parseSkyboxMode(modeName, camera.skyboxMode)){
            ctx.error(
                prefix + ".skyboxMode",
                Strings::getString(
                    "engineg.json.error.skybox_mode_invalid"
                )
            );
            ok = false;
        }
    }
    ok = readString(
        object,
        "skybox",
        prefix,
        false,
        camera.skybox,
        ctx
    ) && ok;
    int skyboxTimeValue = static_cast<int>(camera.skyboxTime);
    ok = readInt(
        object,
        "skyboxTime",
        prefix,
        false,
        skyboxTimeValue,
        ctx
    ) && ok;
    camera.skyboxTime = static_cast<std::int32_t>(skyboxTimeValue);
    int skyboxVariantValue = static_cast<int>(camera.skyboxVariant);
    ok = readInt(
        object,
        "skyboxVariant",
        prefix,
        false,
        skyboxVariantValue,
        ctx
    ) && ok;
    camera.skyboxVariant = static_cast<std::int32_t>(skyboxVariantValue);
    ok = readNumberArray(
        object,
        "clearColor",
        prefix,
        false,
        camera.clearColor,
        ctx
    ) && ok;
    return ok;
}

bool parseLightProp(const ordered_json& object, LightPropData& light,
                    const std::string& prefix, ParseContext& ctx){
    rejectUnknownFields(
        object,
        {"type", "color", "intensity", "range"},
        prefix,
        ctx
    );

    bool ok = true;
    ok = readString(object, "type", prefix, true, light.type, ctx) && ok;
    ok = readNumberArray(object, "color", prefix, true, light.color, ctx) && ok;
    ok = readNumber(object, "intensity", prefix, true, light.intensity, ctx) && ok;
    ok = readNumber(object, "range", prefix, true, light.range, ctx) && ok;
    return ok;
}

bool parseGraphicPipeInputProp(
    const ordered_json& object,
    GraphicPipeInputPropData& input,
    const std::string& prefix,
    ParseContext& ctx
){
    rejectUnknownFields(object, {"pipe"}, prefix, ctx);
    return readInt(object, "pipe", prefix, false, input.pipe, ctx);
}

bool parseAnimatorProp(const ordered_json& object, AnimatorPropData& animator,
                       const std::string& prefix, ParseContext& ctx){
    rejectUnknownFields(
        object,
        {"clip", "speed", "loop", "autoplay"},
        prefix,
        ctx
    );

    bool ok = true;
    ok = readString(object, "clip", prefix, false, animator.clip, ctx) && ok;
    ok = readFloat(object, "speed", prefix, false, animator.speed, ctx) && ok;
    ok = readBool(object, "loop", prefix, false, animator.loop, ctx) && ok;
    ok = readBool(object, "autoplay", prefix, false, animator.autoplay, ctx) && ok;
    return ok;
}

bool parseRectProp(const ordered_json& object, Rect2DPropData& rect,
                   const std::string& prefix, ParseContext& ctx){
    rejectUnknownFields(object, {"color"}, prefix, ctx);
    return readNumberArray(object, "color", prefix, true, rect.color, ctx);
}

bool parseTextProp(const ordered_json& object, TextPropData& text,
                   const std::string& prefix, ParseContext& ctx){
    rejectUnknownFields(
        object,
        {"text", "font", "fontSize", "color", "hAlign", "vAlign",
         "lineSpacing", "maxWidth"},
        prefix,
        ctx
    );
    bool ok = true;
    ok = readString(object, "text", prefix, true, text.text, ctx) && ok;
    ok = readString(object, "font", prefix, false, text.font, ctx) && ok;
    ok = readNumber(object, "fontSize", prefix, false, text.fontSize, ctx) && ok;
    ok = readNumberArray(object, "color", prefix, false, text.color, ctx) && ok;
    ok = readString(object, "hAlign", prefix, false, text.hAlign, ctx) && ok;
    ok = readString(object, "vAlign", prefix, false, text.vAlign, ctx) && ok;
    ok = readNumber(object, "lineSpacing", prefix, false, text.lineSpacing, ctx) && ok;
    ok = readNumber(object, "maxWidth", prefix, false, text.maxWidth, ctx) && ok;
    return ok;
}

bool parseText3DProp(const ordered_json& object, Text3DPropData& text,
                     const std::string& prefix, ParseContext& ctx){
    rejectUnknownFields(
        object,
        {"text", "font", "fontSize", "color", "hAlign", "vAlign",
         "lineSpacing", "maxWidth", "billboard"},
        prefix,
        ctx
    );
    bool ok = true;
    ok = readString(object, "text", prefix, true, text.text, ctx) && ok;
    ok = readString(object, "font", prefix, false, text.font, ctx) && ok;
    ok = readNumber(object, "fontSize", prefix, false, text.fontSize, ctx) && ok;
    ok = readNumberArray(object, "color", prefix, false, text.color, ctx) && ok;
    ok = readString(object, "hAlign", prefix, false, text.hAlign, ctx) && ok;
    ok = readString(object, "vAlign", prefix, false, text.vAlign, ctx) && ok;
    ok = readNumber(object, "lineSpacing", prefix, false, text.lineSpacing, ctx) && ok;
    ok = readNumber(object, "maxWidth", prefix, false, text.maxWidth, ctx) && ok;
    ok = readBool(object, "billboard", prefix, false, text.billboard, ctx) && ok;
    return ok;
}

bool parseSpriteProp(const ordered_json& object, SpritePropData& sprite,
                     const std::string& prefix, ParseContext& ctx){
    rejectUnknownFields(
        object,
        {"source", "color", "uv", "filter", "flipX", "flipY"},
        prefix,
        ctx
    );
    bool ok = true;
    ok = readString(object, "source", prefix, true, sprite.source, ctx) && ok;
    ok = readNumberArray(object, "color", prefix, false, sprite.color, ctx) && ok;
    ok = readNumberArray(object, "uv", prefix, false, sprite.uv, ctx) && ok;
    ok = readString(object, "filter", prefix, false, sprite.filter, ctx) && ok;
    ok = readBool(object, "flipX", prefix, false, sprite.flipX, ctx) && ok;
    ok = readBool(object, "flipY", prefix, false, sprite.flipY, ctx) && ok;
    return ok;
}

bool parseSvgProp(const ordered_json& object, SvgPropData& svg,
                  const std::string& prefix, ParseContext& ctx){
    rejectUnknownFields(object, {"source", "color"}, prefix, ctx);
    bool ok = true;
    ok = readString(object, "source", prefix, true, svg.source, ctx) && ok;
    ok = readNumberArray(object, "color", prefix, false, svg.color, ctx) && ok;
    return ok;
}

bool parseVideoProp(const ordered_json& object, VideoPropData& video,
                    const std::string& prefix, ParseContext& ctx){
    rejectUnknownFields(
        object,
        {"source", "loop", "autoplay", "speed", "opacity", "fit"},
        prefix,
        ctx
    );
    bool ok = true;
    ok = readString(object, "source", prefix, true, video.source, ctx) && ok;
    ok = readBool(object, "loop", prefix, false, video.loop, ctx) && ok;
    ok = readBool(object, "autoplay", prefix, false, video.autoplay, ctx) && ok;
    ok = readNumber(object, "speed", prefix, false, video.speed, ctx) && ok;
    ok = readNumber(object, "opacity", prefix, false, video.opacity, ctx) && ok;
    ok = readString(object, "fit", prefix, false, video.fit, ctx) && ok;
    return ok;
}

bool parseParticleSystemProp(
    const ordered_json& object,
    ParticleSystemPropData& particles,
    const std::string& prefix,
    ParseContext& ctx
){
    rejectUnknownFields(
        object,
        {"texture", "maxParticles", "duration", "loop", "autoplay",
         "emissionRate", "burstCount", "lifetime", "startSpeed", "startSize",
         "startColor", "endColor", "gravity", "shape", "shapeSize",
         "simulateInWorldSpace", "blendMode", "seed"},
        prefix,
        ctx
    );
    bool ok = true;
    ok = readString(object, "texture", prefix, false, particles.texture, ctx) && ok;
    ok = readInt(object, "maxParticles", prefix, false, particles.maxParticles, ctx) && ok;
    ok = readNumber(object, "duration", prefix, false, particles.duration, ctx) && ok;
    ok = readBool(object, "loop", prefix, false, particles.loop, ctx) && ok;
    ok = readBool(object, "autoplay", prefix, false, particles.autoplay, ctx) && ok;
    ok = readNumber(object, "emissionRate", prefix, false, particles.emissionRate, ctx) && ok;
    ok = readInt(object, "burstCount", prefix, false, particles.burstCount, ctx) && ok;
    ok = readNumberArray(object, "lifetime", prefix, false, particles.lifetime, ctx) && ok;
    ok = readNumberArray(object, "startSpeed", prefix, false, particles.startSpeed, ctx) && ok;
    ok = readNumberArray(object, "startSize", prefix, false, particles.startSize, ctx) && ok;
    ok = readNumberArray(object, "startColor", prefix, false, particles.startColor, ctx) && ok;
    ok = readNumberArray(object, "endColor", prefix, false, particles.endColor, ctx) && ok;
    ok = readNumberArray(object, "gravity", prefix, false, particles.gravity, ctx) && ok;
    ok = readString(object, "shape", prefix, false, particles.shape, ctx) && ok;
    ok = readNumberArray(object, "shapeSize", prefix, false, particles.shapeSize, ctx) && ok;
    ok = readBool(
        object, "simulateInWorldSpace", prefix, false,
        particles.simulateInWorldSpace, ctx
    ) && ok;
    ok = readString(object, "blendMode", prefix, false, particles.blendMode, ctx) && ok;
    ok = readInt(object, "seed", prefix, false, particles.seed, ctx) && ok;
    return ok;
}

bool parseParticleSystem2DProp(
    const ordered_json& object,
    ParticleSystem2DPropData& particles,
    const std::string& prefix,
    ParseContext& ctx
){
    rejectUnknownFields(
        object,
        {"texture", "maxParticles", "duration", "loop", "autoplay",
         "emissionRate", "burstCount", "lifetime", "startSpeed", "startSize",
         "startColor", "endColor", "gravity", "shape", "shapeSize",
         "simulateInWorldSpace", "blendMode", "seed"},
        prefix,
        ctx
    );
    bool ok = true;
    ok = readString(object, "texture", prefix, false, particles.texture, ctx) && ok;
    ok = readInt(object, "maxParticles", prefix, false, particles.maxParticles, ctx) && ok;
    ok = readNumber(object, "duration", prefix, false, particles.duration, ctx) && ok;
    ok = readBool(object, "loop", prefix, false, particles.loop, ctx) && ok;
    ok = readBool(object, "autoplay", prefix, false, particles.autoplay, ctx) && ok;
    ok = readNumber(object, "emissionRate", prefix, false, particles.emissionRate, ctx) && ok;
    ok = readInt(object, "burstCount", prefix, false, particles.burstCount, ctx) && ok;
    ok = readNumberArray(object, "lifetime", prefix, false, particles.lifetime, ctx) && ok;
    ok = readNumberArray(object, "startSpeed", prefix, false, particles.startSpeed, ctx) && ok;
    ok = readNumberArray(object, "startSize", prefix, false, particles.startSize, ctx) && ok;
    ok = readNumberArray(object, "startColor", prefix, false, particles.startColor, ctx) && ok;
    ok = readNumberArray(object, "endColor", prefix, false, particles.endColor, ctx) && ok;
    ok = readNumberArray(object, "gravity", prefix, false, particles.gravity, ctx) && ok;
    ok = readString(object, "shape", prefix, false, particles.shape, ctx) && ok;
    ok = readNumberArray(object, "shapeSize", prefix, false, particles.shapeSize, ctx) && ok;
    ok = readBool(
        object, "simulateInWorldSpace", prefix, false,
        particles.simulateInWorldSpace, ctx
    ) && ok;
    ok = readString(object, "blendMode", prefix, false, particles.blendMode, ctx) && ok;
    ok = readInt(object, "seed", prefix, false, particles.seed, ctx) && ok;
    return ok;
}

bool parseCanvasProp(const ordered_json& object, CanvasPropData& canvas,
                     const std::string& prefix, ParseContext& ctx){
    rejectUnknownFields(object, {"pipe"}, prefix, ctx);
    return readInt(object, "pipe", prefix, false, canvas.pipe, ctx);
}

bool parseAudioEmitterProp(
    const ordered_json& object,
    AudioEmitterPropData& emitter,
    const std::string& prefix,
    ParseContext& ctx
){
    rejectUnknownFields(
        object,
        {"clip", "autoplay", "loop", "volume", "pitch", "bus",
         "attenuationModel", "minDistance", "maxDistance", "rolloff",
         "innerAngle", "outerAngle", "outerGain", "doppler", "occlusion",
         "reflections"},
        prefix,
        ctx
    );
    bool ok = true;
    ok = readString(object, "clip", prefix, false, emitter.clip, ctx) && ok;
    ok = readBool(object, "autoplay", prefix, false, emitter.autoplay, ctx) && ok;
    ok = readBool(object, "loop", prefix, false, emitter.loop, ctx) && ok;
    ok = readFloat(object, "volume", prefix, false, emitter.volume, ctx) && ok;
    ok = readFloat(object, "pitch", prefix, false, emitter.pitch, ctx) && ok;
    std::string legacyBus;
    ok = readString(object, "bus", prefix, false, legacyBus, ctx) && ok;
    ok = readString(
        object, "attenuationModel", prefix, false, emitter.attenuationModel, ctx
    ) && ok;
    ok = readFloat(object, "minDistance", prefix, false, emitter.minDistance, ctx) && ok;
    ok = readFloat(object, "maxDistance", prefix, false, emitter.maxDistance, ctx) && ok;
    ok = readFloat(object, "rolloff", prefix, false, emitter.rolloff, ctx) && ok;
    ok = readFloat(object, "innerAngle", prefix, false, emitter.innerAngle, ctx) && ok;
    ok = readFloat(object, "outerAngle", prefix, false, emitter.outerAngle, ctx) && ok;
    ok = readFloat(object, "outerGain", prefix, false, emitter.outerGain, ctx) && ok;
    ok = readFloat(object, "doppler", prefix, false, emitter.doppler, ctx) && ok;
    ok = readBool(object, "occlusion", prefix, false, emitter.occlusion, ctx) && ok;
    ok = readBool(object, "reflections", prefix, false, emitter.reflections, ctx) && ok;
    return ok;
}

bool parseAudioSource2DProp(
    const ordered_json& object,
    AudioSource2DPropData& source,
    const std::string& prefix,
    ParseContext& ctx
){
    rejectUnknownFields(
        object,
        {"clip", "autoplay", "loop", "volume", "pitch", "pan", "bus"},
        prefix,
        ctx
    );
    bool ok = true;
    ok = readString(object, "clip", prefix, false, source.clip, ctx) && ok;
    ok = readBool(object, "autoplay", prefix, false, source.autoplay, ctx) && ok;
    ok = readBool(object, "loop", prefix, false, source.loop, ctx) && ok;
    ok = readFloat(object, "volume", prefix, false, source.volume, ctx) && ok;
    ok = readFloat(object, "pitch", prefix, false, source.pitch, ctx) && ok;
    ok = readFloat(object, "pan", prefix, false, source.pan, ctx) && ok;
    std::string legacyBus;
    ok = readString(object, "bus", prefix, false, legacyBus, ctx) && ok;
    return ok;
}

bool parseAcousticProp(
    const ordered_json& object,
    AcousticPropData& acoustic,
    const std::string& prefix,
    ParseContext& ctx
){
    rejectUnknownFields(
        object,
        {"enabled", "geometry", "absorption", "transmission", "scattering"},
        prefix,
        ctx
    );
    bool ok = true;
    ok = readBool(object, "enabled", prefix, false, acoustic.enabled, ctx) && ok;
    ok = readString(object, "geometry", prefix, false, acoustic.geometry, ctx) && ok;
    ok = readNumberArray(
        object, "absorption", prefix, false, acoustic.absorption, ctx
    ) && ok;
    ok = readNumberArray(
        object, "transmission", prefix, false, acoustic.transmission, ctx
    ) && ok;
    ok = readNumber(object, "scattering", prefix, false, acoustic.scattering, ctx) && ok;
    return ok;
}

bool parseRecorderProp(
    const ordered_json& object,
    RecorderPropData& recorder,
    const std::string& prefix,
    ParseContext& ctx
){
    (void)recorder;
    rejectUnknownFields(object, {}, prefix, ctx);
    return true;
}

bool parseProps(const ordered_json& object, PropsData& props, ParseContext& ctx){
    bool ok = true;

    for(auto it = object.begin(); it != object.end(); ++it){
        const std::string& key = it.key();
        const ordered_json& value = it.value();
        const std::string prefix = joinField("props", key);

        const auto requireObject = [&]() -> bool {
            if(!value.is_object()){
                ctx.error(
                    prefix,
                    Strings::getString("engineg.json.error.must_be_object")
                );
                return false;
            }
            return true;
        };

        if(key == "mesh"){
            MeshPropData parsed;
            if(requireObject()){
                ok = parseMeshProp(value, parsed, prefix, ctx) && ok;
                props.mesh = parsed;
            }else{
                ok = false;
            }
        }else if(key == "shader"){
            ShaderPropData parsed;
            if(requireObject()){
                ok = parseShaderProp(value, parsed, prefix, ctx) && ok;
                props.shader = parsed;
            }else{
                ok = false;
            }
        }else if(key == "camera"){
            CameraPropData parsed;
            if(requireObject()){
                ok = parseCameraProp(value, parsed, prefix, ctx) && ok;
                props.camera = parsed;
            }else{
                ok = false;
            }
        }else if(key == "light"){
            LightPropData parsed;
            if(requireObject()){
                ok = parseLightProp(value, parsed, prefix, ctx) && ok;
                props.light = parsed;
            }else{
                ok = false;
            }
        }else if(key == "graphicPipeInput"){
            GraphicPipeInputPropData parsed;
            if(requireObject()){
                ok = parseGraphicPipeInputProp(value, parsed, prefix, ctx) && ok;
                props.graphicPipeInput = parsed;
            }else{
                ok = false;
            }
        }else if(key == "animator"){
            AnimatorPropData parsed;
            if(requireObject()){
                ok = parseAnimatorProp(value, parsed, prefix, ctx) && ok;
                props.animator = parsed;
            }else{
                ok = false;
            }
        }else if(key == "rect"){
            Rect2DPropData parsed;
            if(requireObject()){
                ok = parseRectProp(value, parsed, prefix, ctx) && ok;
                props.rect = parsed;
            }else{
                ok = false;
            }
        }else if(key == "text"){
            TextPropData parsed;
            if(requireObject()){
                ok = parseTextProp(value, parsed, prefix, ctx) && ok;
                props.text = parsed;
            }else{
                ok = false;
            }
        }else if(key == "text3D"){
            Text3DPropData parsed;
            if(requireObject()){
                ok = parseText3DProp(value, parsed, prefix, ctx) && ok;
                props.text3D = parsed;
            }else{
                ok = false;
            }
        }else if(key == "sprite"){
            SpritePropData parsed;
            if(requireObject()){
                ok = parseSpriteProp(value, parsed, prefix, ctx) && ok;
                props.sprite = parsed;
            }else{
                ok = false;
            }
        }else if(key == "svg"){
            SvgPropData parsed;
            if(requireObject()){
                ok = parseSvgProp(value, parsed, prefix, ctx) && ok;
                props.svg = parsed;
            }else{
                ok = false;
            }
        }else if(key == "video"){
            VideoPropData parsed;
            if(requireObject()){
                ok = parseVideoProp(value, parsed, prefix, ctx) && ok;
                props.video = parsed;
            }else{
                ok = false;
            }
        }else if(key == "particleSystem"){
            ParticleSystemPropData parsed;
            if(requireObject()){
                ok = parseParticleSystemProp(value, parsed, prefix, ctx) && ok;
                props.particleSystem = parsed;
            }else{
                ok = false;
            }
        }else if(key == "particleSystem2D"){
            ParticleSystem2DPropData parsed;
            if(requireObject()){
                ok = parseParticleSystem2DProp(value, parsed, prefix, ctx) && ok;
                props.particleSystem2D = parsed;
            }else{
                ok = false;
            }
        }else if(key == "canvas"){
            CanvasPropData parsed;
            if(requireObject()){
                ok = parseCanvasProp(value, parsed, prefix, ctx) && ok;
                props.canvas = parsed;
            }else{
                ok = false;
            }
        }else if(key == "audioEmitter"){
            AudioEmitterPropData parsed;
            if(requireObject()){
                ok = parseAudioEmitterProp(value, parsed, prefix, ctx) && ok;
                props.audioEmitter = parsed;
            }else{
                ok = false;
            }
        }else if(key == "audioSource2D"){
            AudioSource2DPropData parsed;
            if(requireObject()){
                ok = parseAudioSource2DProp(value, parsed, prefix, ctx) && ok;
                props.audioSource2D = parsed;
            }else{
                ok = false;
            }
        }else if(key == "acoustic"){
            AcousticPropData parsed;
            if(requireObject()){
                ok = parseAcousticProp(value, parsed, prefix, ctx) && ok;
                props.acoustic = parsed;
            }else{
                ok = false;
            }
        }else if(key == "recorder"){
            RecorderPropData parsed;
            if(requireObject()){
                ok = parseRecorderProp(value, parsed, prefix, ctx) && ok;
                props.recorder = parsed;
            }else{
                ok = false;
            }
        }else{
            ctx.error(
                prefix,
                Strings::getString("engineg.json.error.unknown_property")
            );
            ok = false;
        }
    }

    return ok;
}

bool parsePipe(const ordered_json& object, PipeData& pipe,
               const std::string& prefix, ParseContext& ctx){
    // Legacy imageWidth/imageHeight fields are accepted and ignored: image
    // pipe sizes follow the connected canvas at runtime.
    rejectUnknownFields(object, {"id", "imageWidth", "imageHeight"}, prefix, ctx);

    bool ok = true;
    ok = readInt(object, "id", prefix, true, pipe.id, ctx) && ok;
    return ok;
}

bool parsePropertyPipe(
    const ordered_json& object,
    PropertyPipeData& pipe,
    const std::string& prefix,
    ParseContext& ctx
){
    rejectUnknownFields(
        object,
        {"id", "sourceObject", "sourcePort", "targetObject", "targetPort"},
        prefix,
        ctx
    );

    bool ok = true;
    ok = readInt(object, "id", prefix, true, pipe.id, ctx) && ok;
    ok = readInt(
        object,
        "sourceObject",
        prefix,
        true,
        pipe.sourceObject,
        ctx
    ) && ok;
    ok = readString(
        object,
        "sourcePort",
        prefix,
        true,
        pipe.sourcePort,
        ctx
    ) && ok;
    ok = readInt(
        object,
        "targetObject",
        prefix,
        true,
        pipe.targetObject,
        ctx
    ) && ok;
    ok = readString(
        object,
        "targetPort",
        prefix,
        true,
        pipe.targetPort,
        ctx
    ) && ok;
    return ok;
}

bool parsePipelineTool(
    const ordered_json& object,
    PipelineToolData& tool,
    const std::string& prefix,
    ParseContext& ctx
){
    rejectUnknownFields(
        object,
        {"id", "kind", "factor", "color", "value", "image"},
        prefix,
        ctx
    );

    bool ok = true;
    ok = readInt(object, "id", prefix, true, tool.id, ctx) && ok;
    std::string kind;
    ok = readString(object, "kind", prefix, true, kind, ctx) && ok;
    if(!kind.empty() && !parsePipelineToolKind(kind, tool.kind)){
        ctx.error(
            prefix + ".kind",
            Strings::getString("engineg.json.error.unknown_tool_kind")
        );
        ok = false;
    }
    ok = readFloat(object, "factor", prefix, false, tool.factor, ctx) && ok;
    ok = readNumberArray(object, "color", prefix, false, tool.color, ctx) && ok;
    ok = readInt(object, "value", prefix, false, tool.value, ctx) && ok;
    ok = readString(object, "image", prefix, false, tool.image, ctx) && ok;
    return ok;
}

bool parsePipelineLink(
    const ordered_json& object,
    PipelineLinkData& link,
    const std::string& prefix,
    ParseContext& ctx
){
    rejectUnknownFields(
        object,
        {
            "id", "kind", "source", "sourcePort",
            "target", "targetPort"
        },
        prefix,
        ctx
    );

    bool ok = true;
    ok = readInt(object, "id", prefix, true, link.id, ctx) && ok;
    std::string kind;
    ok = readString(object, "kind", prefix, true, kind, ctx) && ok;
    if(!kind.empty()){
        if(kind == "image"){
            link.image = true;
        }else if(kind == "int"){
            link.image = false;
        }else{
            ctx.error(
                prefix + ".kind",
                Strings::getString("engineg.json.error.link_kind_invalid")
            );
            ok = false;
        }
    }
    ok = readInt(object, "source", prefix, true, link.sourceNode, ctx) && ok;
    ok = readString(
        object,
        "sourcePort",
        prefix,
        true,
        link.sourcePort,
        ctx
    ) && ok;
    ok = readInt(object, "target", prefix, true, link.targetNode, ctx) && ok;
    ok = readString(
        object,
        "targetPort",
        prefix,
        true,
        link.targetPort,
        ctx
    ) && ok;
    return ok;
}

bool parseAudioTool(
    const ordered_json& object,
    AudioToolData& tool,
    const std::string& prefix,
    ParseContext& ctx
){
    rejectUnknownFields(
        object,
        {"id", "effect", "params", "curve"},
        prefix,
        ctx
    );
    bool ok = true;
    ok = readInt(object, "id", prefix, true, tool.id, ctx) && ok;
    std::string effect;
    ok = readString(object, "effect", prefix, true, effect, ctx) && ok;
    std::transform(
        effect.begin(),
        effect.end(),
        effect.begin(),
        [](unsigned char character){
            return static_cast<char>(std::tolower(character));
        }
    );
    tool.effect.type = effect;
    const auto paramsIt = object.find("params");
    if(paramsIt != object.end()){
        if(!paramsIt->is_object()){
            ctx.error(
                prefix + ".params",
                Strings::getString("engineg.json.error.must_be_object")
            );
            ok = false;
        }else{
            for(auto paramIt = paramsIt->begin(); paramIt != paramsIt->end(); ++paramIt){
                double value = 0.0;
                bool parsed = false;
                if(paramIt->is_boolean()){
                    value = paramIt->get<bool>() ? 1.0 : 0.0;
                    parsed = true;
                }else if(paramIt->is_number()){
                    value = paramIt->get<double>();
                    parsed = std::isfinite(value);
                }else if(paramIt->is_string()){
                    const std::string text = paramIt->get<std::string>();
                    if(text == "triangle"){
                        value = 1.0;
                        parsed = true;
                    }else if(text == "sine"){
                        value = 0.0;
                        parsed = true;
                    }
                }
                if(!parsed){
                    ctx.error(
                        prefix + ".params." + paramIt.key(),
                        Strings::getString("engineg.json.error.must_be_number")
                    );
                    ok = false;
                    continue;
                }
                tool.effect.params[paramIt.key()] = value;
            }
        }
    }
    const auto curveIt = object.find("curve");
    if(curveIt != object.end()){
        if(!curveIt->is_array()){
            ctx.error(
                prefix + ".curve",
                Strings::getString("engineg.json.error.must_be_array")
            );
            ok = false;
        }else{
            for(std::size_t index = 0; index < curveIt->size(); ++index){
                const ordered_json& entry = (*curveIt)[index];
                const std::string curvePrefix =
                    prefix + ".curve[" + std::to_string(index) + "]";
                if(!entry.is_object()){
                    ctx.error(
                        curvePrefix,
                        Strings::getString(
                            "engineg.json.error.must_be_object"
                        )
                    );
                    ok = false;
                    continue;
                }
                rejectUnknownFields(
                    entry,
                    {"frequency", "gainDb"},
                    curvePrefix,
                    ctx
                );
                AudioEqPointData point;
                ok = readNumber(
                    entry,
                    "frequency",
                    curvePrefix,
                    true,
                    point.frequency,
                    ctx
                ) && ok;
                ok = readNumber(
                    entry,
                    "gainDb",
                    curvePrefix,
                    true,
                    point.gainDb,
                    ctx
                ) && ok;
                tool.eqCurve.push_back(point);
            }
        }
    }
    return ok;
}

bool parseAudioLink(
    const ordered_json& object,
    AudioLinkData& link,
    const std::string& prefix,
    ParseContext& ctx
){
    rejectUnknownFields(
        object,
        {"source", "target", "sourcePort", "targetPort"},
        prefix,
        ctx
    );
    bool ok = true;
    ok = readInt(object, "source", prefix, true, link.sourceNode, ctx) && ok;
    ok = readInt(object, "target", prefix, true, link.targetNode, ctx) && ok;
    ok = readString(
        object, "sourcePort", prefix, false, link.sourcePort, ctx
    ) && ok;
    ok = readString(
        object, "targetPort", prefix, false, link.targetPort, ctx
    ) && ok;
    return ok;
}

ordered_json numberArray(const std::array<double, 2>& values){
    return ordered_json::array({values[0], values[1]});
}

ordered_json numberArray(const std::array<double, 3>& values){
    return ordered_json::array({values[0], values[1], values[2]});
}

ordered_json numberArray(const std::array<double, 4>& values){
    return ordered_json::array({values[0], values[1], values[2], values[3]});
}

bool readIntOrNull(
    const ordered_json& object,
    const char* key,
    const std::string& prefix,
    std::optional<int>& out,
    ParseContext& ctx
){
    const auto it = object.find(key);
    const std::string path = joinField(prefix, key);
    if(it == object.end()){
        return true;
    }
    if(it->is_null()){
        out.reset();
        return true;
    }
    int value = 0;
    if(!it->is_number_integer()){
        ctx.error(path, "must be an integer or null");
        return false;
    }
    if(!intFromJson(*it, value)){
        ctx.error(
            path,
            Strings::getString("engineg.json.error.integer_out_of_range")
        );
        return false;
    }
    out = value;
    return true;
}

bool parseEngineWindow(
    const ordered_json& object,
    EngineWindowData& window,
    const std::string& prefix,
    ParseContext& ctx
){
    rejectUnknownFields(
        object,
        {"x", "y", "width", "height", "title", "resizable"},
        prefix,
        ctx
    );
    bool ok = true;
    ok = readIntOrNull(object, "x", prefix, window.x, ctx) && ok;
    ok = readIntOrNull(object, "y", prefix, window.y, ctx) && ok;
    ok = readInt(object, "width", prefix, false, window.width, ctx) && ok;
    ok = readInt(object, "height", prefix, false, window.height, ctx) && ok;
    ok = readString(object, "title", prefix, false, window.title, ctx) && ok;
    ok = readBool(object, "resizable", prefix, false, window.resizable, ctx) && ok;
    return ok;
}

bool parseEngineData(
    const ordered_json& object,
    EngineData& engine,
    ParseContext& ctx
){
    rejectUnknownFields(object, {"graphics", "audio", "logic"}, "engine", ctx);
    bool ok = true;

    const ordered_json* graphics = nullptr;
    if(readObjectField(object, "graphics", "engine", false, graphics, ctx) &&
       graphics != nullptr){
        rejectUnknownFields(*graphics, {"window"}, "engine.graphics", ctx);
        const ordered_json* window = nullptr;
        if(readObjectField(
               *graphics,
               "window",
               "engine.graphics",
               false,
               window,
               ctx
           ) && window != nullptr){
            ok = parseEngineWindow(
                *window,
                engine.graphics.window,
                "engine.graphics.window",
                ctx
            ) && ok;
        }
    }else if(graphics == nullptr && object.contains("graphics")){
        ok = false;
    }

    const ordered_json* audio = nullptr;
    if(readObjectField(object, "audio", "engine", false, audio, ctx) &&
       audio != nullptr){
        rejectUnknownFields(
            *audio,
            // "pipeline" is accepted for older projects but ignored: global
            // audio settings now live in Objects/engine.json.
            {"pipeline", "masterVolume", "muted"},
            "engine.audio",
            ctx
        );
        ok = readNumber(
            *audio,
            "masterVolume",
            "engine.audio",
            false,
            engine.audio.masterVolume,
            ctx
        ) && ok;
        ok = readBool(
            *audio,
            "muted",
            "engine.audio",
            false,
            engine.audio.muted,
            ctx
        ) && ok;
    }else if(audio == nullptr && object.contains("audio")){
        ok = false;
    }

    const ordered_json* logic = nullptr;
    if(readObjectField(object, "logic", "engine", false, logic, ctx) &&
       logic != nullptr){
        rejectUnknownFields(*logic, {"frameRate"}, "engine.logic", ctx);
        ok = readNumber(
            *logic,
            "frameRate",
            "engine.logic",
            false,
            engine.logic.frameRate,
            ctx
        ) && ok;
    }else if(logic == nullptr && object.contains("logic")){
        ok = false;
    }
    return ok;
}

std::string dumpJson(const ordered_json& value){
    return value.dump(4, ' ', false, ordered_json::error_handler_t::replace) + "\n";
}

} // namespace

std::string serializeProjectData(const ProjectData& data){
    EngineWindowData window;
    WindowData windowMirror;
    resolveProjectWindow(data, window, windowMirror);

    ordered_json root;
    root["format"] = data.format;
    root["version"] = kProjectFormatVersion;
    root["name"] = data.name;
    root["target"] = data.target;

    ordered_json windowJson;
    windowJson["x"] = window.x.has_value() ? ordered_json(*window.x) : ordered_json(nullptr);
    windowJson["y"] = window.y.has_value() ? ordered_json(*window.y) : ordered_json(nullptr);
    windowJson["width"] = window.width;
    windowJson["height"] = window.height;
    windowJson["title"] = window.title;
    windowJson["resizable"] = window.resizable;

    ordered_json graphics;
    graphics["window"] = std::move(windowJson);

    ordered_json audio;
    audio["masterVolume"] = data.engine.audio.masterVolume;
    audio["muted"] = data.engine.audio.muted;

    ordered_json logic;
    logic["frameRate"] = data.engine.logic.frameRate;

    ordered_json engine;
    engine["graphics"] = std::move(graphics);
    engine["audio"] = std::move(audio);
    engine["logic"] = std::move(logic);
    root["engine"] = std::move(engine);

    return dumpJson(root);
}

std::string serializeEngineState(const EngineStateData& engine){
    ordered_json root;
    root["format"] = engine.format;
    root["version"] = engine.version;

    ordered_json roots;
    roots["world3D"] = engine.world3D;
    roots["ui2D"] = engine.ui2D;
    root["roots"] = std::move(roots);

    root["audioPipeline"] = ordered_json::parse(
        serializeAudioPipeline(engine.audioPipeline)
    );

    ordered_json pipes = ordered_json::array();
    for(const PipeData& pipe : engine.pipes){
        ordered_json entry;
        entry["id"] = pipe.id;
        pipes.push_back(std::move(entry));
    }
    root["pipes"] = std::move(pipes);

    ordered_json propertyPipes = ordered_json::array();
    for(const PropertyPipeData& pipe : engine.propertyPipes){
        ordered_json entry;
        entry["id"] = pipe.id;
        entry["sourceObject"] = pipe.sourceObject;
        entry["sourcePort"] = pipe.sourcePort;
        entry["targetObject"] = pipe.targetObject;
        entry["targetPort"] = pipe.targetPort;
        propertyPipes.push_back(std::move(entry));
    }
    root["propertyPipes"] = std::move(propertyPipes);

    ordered_json pipelineTools = ordered_json::array();
    for(const PipelineToolData& tool : engine.pipelineTools){
        ordered_json entry;
        entry["id"] = tool.id;
        entry["kind"] = pipelineToolKindName(tool.kind);
        switch(tool.kind){
            case PipelineToolKind::Blend:
                entry["factor"] = tool.factor;
                break;
            case PipelineToolKind::Color:
                entry["color"] = numberArray(tool.color);
                break;
            case PipelineToolKind::Value:
                entry["value"] = tool.value;
                break;
            case PipelineToolKind::Image:
                entry["image"] = tool.image;
                break;
            case PipelineToolKind::Invert:
            case PipelineToolKind::Split:
            case PipelineToolKind::Copy:
                break;
        }
        pipelineTools.push_back(std::move(entry));
    }
    root["pipelineTools"] = std::move(pipelineTools);

    ordered_json pipelineLinks = ordered_json::array();
    for(const PipelineLinkData& link : engine.pipelineLinks){
        ordered_json entry;
        entry["id"] = link.id;
        entry["kind"] = link.image ? "image" : "int";
        entry["source"] = link.sourceNode;
        entry["sourcePort"] = link.sourcePort;
        entry["target"] = link.targetNode;
        entry["targetPort"] = link.targetPort;
        pipelineLinks.push_back(std::move(entry));
    }
    root["pipelineLinks"] = std::move(pipelineLinks);

    ordered_json audioTools = ordered_json::array();
    for(const AudioToolData& tool : engine.audioTools){
        ordered_json entry;
        entry["id"] = tool.id;
        entry["effect"] = tool.effect.type;
        ordered_json params = ordered_json::object();
        for(const auto& parameter : tool.effect.params){
            params[parameter.first] = parameter.second;
        }
        entry["params"] = std::move(params);
        if(!tool.eqCurve.empty()){
            ordered_json curve = ordered_json::array();
            for(const AudioEqPointData& point : tool.eqCurve){
                ordered_json item;
                item["frequency"] = point.frequency;
                item["gainDb"] = point.gainDb;
                curve.push_back(std::move(item));
            }
            entry["curve"] = std::move(curve);
        }
        audioTools.push_back(std::move(entry));
    }
    root["audioTools"] = std::move(audioTools);

    ordered_json audioLinks = ordered_json::array();
    for(const AudioLinkData& link : engine.audioLinks){
        ordered_json entry;
        entry["source"] = link.sourceNode;
        entry["target"] = link.targetNode;
        entry["sourcePort"] = link.sourcePort;
        entry["targetPort"] = link.targetPort;
        audioLinks.push_back(std::move(entry));
    }
    root["audioLinks"] = std::move(audioLinks);

    return dumpJson(root);
}

std::string serializeObject(const ObjectData& object){
    ordered_json root;
    root["id"] = object.id;
    root["name"] = object.name;
    root["class"] = object.className;
    root["world"] = worldName(object.world);
    root["parent"] = object.parent;
    root["children"] = object.children;
    root["hidden"] = object.hidden;

    if(object.transform.has_value()){
        const TransformData& transform = *object.transform;
        ordered_json value;
        value["translate"] = numberArray(transform.translate);
        value["rotate"] = numberArray(transform.rotate);
        value["scale"] = numberArray(transform.scale);
        root["transform"] = std::move(value);
    }
    if(object.transform2D.has_value()){
        const Transform2DData& transform = *object.transform2D;
        ordered_json value;
        value["position"] = numberArray(transform.position);
        value["width"] = transform.width;
        value["height"] = transform.height;
        root["transform2D"] = std::move(value);
    }

    ordered_json props = ordered_json::object();
    if(object.props.mesh.has_value()){
        const MeshPropData& mesh = *object.props.mesh;
        ordered_json value;
        value["source"] = mesh.source;
        value["color"] = numberArray(mesh.color);
        props["mesh"] = std::move(value);
    }
    if(object.props.shader.has_value()){
        ordered_json value;
        value["config"] = object.props.shader->config;
        props["shader"] = std::move(value);
    }
    if(object.props.camera.has_value()){
        const CameraPropData& camera = *object.props.camera;
        ordered_json value;
        value["fov"] = camera.fov;
        value["near"] = camera.nearPlane;
        value["far"] = camera.farPlane;
        value["rayTracing"] = camera.rayTracing;
        value["rayTracingSupersampling"] = camera.rayTracingSupersampling;
        value["skyboxMode"] = skyboxModeName(camera.skyboxMode);
        value["skybox"] = camera.skybox;
        value["skyboxTime"] = camera.skyboxTime;
        value["skyboxVariant"] = camera.skyboxVariant;
        value["clearColor"] = numberArray(camera.clearColor);
        if(!camera.raytracingShader.empty()){
            value["raytracingShader"] = camera.raytracingShader;
        }
        props["camera"] = std::move(value);
    }
    if(object.props.light.has_value()){
        const LightPropData& light = *object.props.light;
        ordered_json value;
        value["type"] = light.type;
        value["color"] = numberArray(light.color);
        value["intensity"] = light.intensity;
        value["range"] = light.range;
        props["light"] = std::move(value);
    }
    if(object.props.graphicPipeInput.has_value()){
        ordered_json value;
        value["pipe"] = object.props.graphicPipeInput->pipe;
        props["graphicPipeInput"] = std::move(value);
    }
    if(object.props.animator.has_value()){
        const AnimatorPropData& animator = *object.props.animator;
        ordered_json value;
        value["clip"] = animator.clip;
        value["speed"] = animator.speed;
        value["loop"] = animator.loop;
        value["autoplay"] = animator.autoplay;
        props["animator"] = std::move(value);
    }
    if(object.props.rect.has_value()){
        ordered_json value;
        value["color"] = numberArray(object.props.rect->color);
        props["rect"] = std::move(value);
    }
    if(object.props.text.has_value()){
        const TextPropData& text = *object.props.text;
        ordered_json value;
        value["text"] = text.text;
        value["font"] = text.font;
        value["fontSize"] = text.fontSize;
        value["color"] = numberArray(text.color);
        value["hAlign"] = text.hAlign;
        value["vAlign"] = text.vAlign;
        value["lineSpacing"] = text.lineSpacing;
        value["maxWidth"] = text.maxWidth;
        props["text"] = std::move(value);
    }
    if(object.props.text3D.has_value()){
        const Text3DPropData& text = *object.props.text3D;
        ordered_json value;
        value["text"] = text.text;
        value["font"] = text.font;
        value["fontSize"] = text.fontSize;
        value["color"] = numberArray(text.color);
        value["hAlign"] = text.hAlign;
        value["vAlign"] = text.vAlign;
        value["lineSpacing"] = text.lineSpacing;
        value["maxWidth"] = text.maxWidth;
        value["billboard"] = text.billboard;
        props["text3D"] = std::move(value);
    }
    if(object.props.sprite.has_value()){
        const SpritePropData& sprite = *object.props.sprite;
        ordered_json value;
        value["source"] = sprite.source;
        value["color"] = numberArray(sprite.color);
        value["uv"] = numberArray(sprite.uv);
        value["filter"] = sprite.filter;
        value["flipX"] = sprite.flipX;
        value["flipY"] = sprite.flipY;
        props["sprite"] = std::move(value);
    }
    if(object.props.svg.has_value()){
        const SvgPropData& svg = *object.props.svg;
        ordered_json value;
        value["source"] = svg.source;
        value["color"] = numberArray(svg.color);
        props["svg"] = std::move(value);
    }
    if(object.props.video.has_value()){
        const VideoPropData& video = *object.props.video;
        ordered_json value;
        value["source"] = video.source;
        value["loop"] = video.loop;
        value["autoplay"] = video.autoplay;
        value["speed"] = video.speed;
        value["opacity"] = video.opacity;
        value["fit"] = video.fit;
        props["video"] = std::move(value);
    }
    if(object.props.particleSystem.has_value()){
        const ParticleSystemPropData& particles = *object.props.particleSystem;
        ordered_json value;
        value["texture"] = particles.texture;
        value["maxParticles"] = particles.maxParticles;
        value["duration"] = particles.duration;
        value["loop"] = particles.loop;
        value["autoplay"] = particles.autoplay;
        value["emissionRate"] = particles.emissionRate;
        value["burstCount"] = particles.burstCount;
        value["lifetime"] = numberArray(particles.lifetime);
        value["startSpeed"] = numberArray(particles.startSpeed);
        value["startSize"] = numberArray(particles.startSize);
        value["startColor"] = numberArray(particles.startColor);
        value["endColor"] = numberArray(particles.endColor);
        value["gravity"] = numberArray(particles.gravity);
        value["shape"] = particles.shape;
        value["shapeSize"] = numberArray(particles.shapeSize);
        value["simulateInWorldSpace"] = particles.simulateInWorldSpace;
        value["blendMode"] = particles.blendMode;
        value["seed"] = particles.seed;
        props["particleSystem"] = std::move(value);
    }
    if(object.props.particleSystem2D.has_value()){
        const ParticleSystem2DPropData& particles = *object.props.particleSystem2D;
        ordered_json value;
        value["texture"] = particles.texture;
        value["maxParticles"] = particles.maxParticles;
        value["duration"] = particles.duration;
        value["loop"] = particles.loop;
        value["autoplay"] = particles.autoplay;
        value["emissionRate"] = particles.emissionRate;
        value["burstCount"] = particles.burstCount;
        value["lifetime"] = numberArray(particles.lifetime);
        value["startSpeed"] = numberArray(particles.startSpeed);
        value["startSize"] = numberArray(particles.startSize);
        value["startColor"] = numberArray(particles.startColor);
        value["endColor"] = numberArray(particles.endColor);
        value["gravity"] = numberArray(particles.gravity);
        value["shape"] = particles.shape;
        value["shapeSize"] = numberArray(particles.shapeSize);
        value["simulateInWorldSpace"] = particles.simulateInWorldSpace;
        value["blendMode"] = particles.blendMode;
        value["seed"] = particles.seed;
        props["particleSystem2D"] = std::move(value);
    }
    if(object.props.canvas.has_value()){
        ordered_json value;
        value["pipe"] = object.props.canvas->pipe;
        props["canvas"] = std::move(value);
    }
    if(object.props.audioEmitter.has_value()){
        const AudioEmitterPropData& emitter = *object.props.audioEmitter;
        ordered_json value;
        value["clip"] = emitter.clip;
        value["autoplay"] = emitter.autoplay;
        value["loop"] = emitter.loop;
        value["volume"] = emitter.volume;
        value["pitch"] = emitter.pitch;
        value["attenuationModel"] = emitter.attenuationModel;
        value["minDistance"] = emitter.minDistance;
        value["maxDistance"] = emitter.maxDistance;
        value["rolloff"] = emitter.rolloff;
        value["innerAngle"] = emitter.innerAngle;
        value["outerAngle"] = emitter.outerAngle;
        value["outerGain"] = emitter.outerGain;
        value["doppler"] = emitter.doppler;
        value["occlusion"] = emitter.occlusion;
        value["reflections"] = emitter.reflections;
        props["audioEmitter"] = std::move(value);
    }
    if(object.props.audioSource2D.has_value()){
        const AudioSource2DPropData& source = *object.props.audioSource2D;
        ordered_json value;
        value["clip"] = source.clip;
        value["autoplay"] = source.autoplay;
        value["loop"] = source.loop;
        value["volume"] = source.volume;
        value["pitch"] = source.pitch;
        value["pan"] = source.pan;
        props["audioSource2D"] = std::move(value);
    }
    if(object.props.acoustic.has_value()){
        const AcousticPropData& acoustic = *object.props.acoustic;
        ordered_json value;
        value["enabled"] = acoustic.enabled;
        value["geometry"] = acoustic.geometry;
        value["absorption"] = numberArray(acoustic.absorption);
        value["transmission"] = numberArray(acoustic.transmission);
        value["scattering"] = acoustic.scattering;
        props["acoustic"] = std::move(value);
    }
    if(object.props.recorder.has_value()){
        props["recorder"] = ordered_json::object();
    }
    root["props"] = std::move(props);
    root["behavior"] = object.behaviors;

    return dumpJson(root);
}

bool parseProjectData(
    const std::string& text,
    ProjectData& data,
    ValidationResult& issues,
    const std::string& location
){
    ordered_json root;
    if(!parseJsonText(text, location, issues, root)){
        return false;
    }

    ParseContext ctx{issues, location};
    int declaredVersion = 0;
    const auto declaredVersionIt = root.find("version");
    const bool legacy = declaredVersionIt != root.end() &&
        declaredVersionIt->is_number_integer() &&
        intFromJson(*declaredVersionIt, declaredVersion) &&
        declaredVersion == kLegacyProjectFormatVersion;
    if(legacy){
        rejectUnknownFields(
            root,
            {"format", "version", "name", "target", "window"},
            "",
            ctx
        );
    }else{
        rejectUnknownFields(
            root,
            {"format", "version", "name", "target", "engine"},
            "",
            ctx
        );
    }

    ProjectData parsed;
    bool ok = true;
    ok = readString(root, "format", "", true, parsed.format, ctx) && ok;
    ok = readInt(root, "version", "", true, parsed.version, ctx) && ok;
    ok = readString(root, "name", "", true, parsed.name, ctx) && ok;
    ok = readString(root, "target", "", true, parsed.target, ctx) && ok;

    if(legacy){
        const ordered_json* window = nullptr;
        if(readObjectField(root, "window", "", true, window, ctx) &&
           window != nullptr){
            rejectUnknownFields(
                *window,
                {"width", "height", "title"},
                "window",
                ctx
            );
            EngineWindowData& migrated = parsed.engine.graphics.window;
            migrated.x.reset();
            migrated.y.reset();
            migrated.resizable = true;
            ok = readInt(*window, "width", "window", true, migrated.width, ctx) && ok;
            ok = readInt(*window, "height", "window", true, migrated.height, ctx) && ok;
            ok = readString(*window, "title", "window", true, migrated.title, ctx) && ok;
        }else{
            ok = false;
        }
    }else{
        // v2 window.title defaults to the project name when omitted.
        parsed.engine.graphics.window.title = parsed.name;
        if(root.contains("engine")){
            const ordered_json* engine = nullptr;
            if(readObjectField(root, "engine", "", false, engine, ctx) &&
               engine != nullptr){
                ok = parseEngineData(*engine, parsed.engine, ctx) && ok;
            }else{
                ok = false;
            }
        }
    }

    if(parsed.format != kProjectDataFormat){
        ctx.error(
            "format",
            Strings::format(
                "engineg.json.error.expected_format",
                kProjectDataFormat
            )
        );
        ok = false;
    }
    if(parsed.version != kLegacyProjectFormatVersion &&
       parsed.version != kProjectFormatVersion){
        ctx.error(
            "version",
            Strings::format(
                "engineg.json.error.unsupported_version",
                parsed.version,
                kProjectFormatVersion
            )
        );
        ok = false;
    }

    parsed.version = kProjectFormatVersion;
    parsed.window = mirrorWindowData(parsed.engine.graphics.window);
    parsed.legacyWindowMirror = parsed.window;
    data = std::move(parsed);
    return ok && !ctx.failed;
}

bool parseEngineState(
    const std::string& text,
    EngineStateData& engine,
    ValidationResult& issues,
    const std::string& location
){
    ordered_json root;
    if(!parseJsonText(text, location, issues, root)){
        return false;
    }

    ParseContext ctx{issues, location};
    rejectUnknownFields(
        root,
        {
            "format", "version", "roots", "pipes", "propertyPipes",
            "pipelineTools", "pipelineLinks", "audioTools", "audioLinks",
            "audioPipeline"
        },
        "",
        ctx
    );

    EngineStateData parsed;
    bool ok = true;
    ok = readString(root, "format", "", true, parsed.format, ctx) && ok;
    ok = readInt(root, "version", "", true, parsed.version, ctx) && ok;

    const auto audioPipelineIt = root.find("audioPipeline");
    if(audioPipelineIt != root.end()){
        if(!audioPipelineIt->is_object()){
            ctx.error(
                "audioPipeline",
                Strings::getString("engineg.json.error.must_be_object")
            );
            ok = false;
        }else{
            std::vector<AudioPipelineDiagnostic> diagnostics;
            AudioPipeline parsedPipeline = AudioPipeline::builtinDefault();
            const bool pipelineOk = parseAudioPipeline(
                audioPipelineIt->dump(),
                parsedPipeline,
                diagnostics,
                "audioPipeline"
            );
            for(const AudioPipelineDiagnostic& diagnostic : diagnostics){
                if(diagnostic.severity == AudioDiagnosticSeverity::Error){
                    ctx.error(
                        "audioPipeline" +
                            (diagnostic.path.empty()
                                ? std::string()
                                : "." + diagnostic.path),
                        diagnostic.message
                    );
                    ok = false;
                }
            }
            if(pipelineOk){
                parsed.audioPipeline = std::move(parsedPipeline);
            }
        }
    }

    const ordered_json* roots = nullptr;
    if(readObjectField(root, "roots", "", true, roots, ctx) && roots != nullptr){
        rejectUnknownFields(*roots, {"world3D", "ui2D"}, "roots", ctx);
        ok = readInt(*roots, "world3D", "roots", true, parsed.world3D, ctx) && ok;
        ok = readInt(*roots, "ui2D", "roots", true, parsed.ui2D, ctx) && ok;
    }else{
        ok = false;
    }

    const auto pipesIt = root.find("pipes");
    if(pipesIt == root.end()){
        ctx.error(
            "pipes",
            Strings::getString("engineg.json.error.missing_required_field")
        );
        ok = false;
    }else if(!pipesIt->is_array()){
        ctx.error(
            "pipes",
            Strings::getString("engineg.json.error.must_be_array")
        );
        ok = false;
    }else{
        for(std::size_t index = 0; index < pipesIt->size(); ++index){
            const ordered_json& entry = (*pipesIt)[index];
            const std::string prefix = "pipes[" + std::to_string(index) + "]";
            if(!entry.is_object()){
                ctx.error(
                    prefix,
                    Strings::getString("engineg.json.error.must_be_object")
                );
                ok = false;
                continue;
            }

            PipeData pipe;
            ok = parsePipe(entry, pipe, prefix, ctx) && ok;
            parsed.pipes.push_back(std::move(pipe));
        }
    }

    const auto propertyPipesIt = root.find("propertyPipes");
    if(propertyPipesIt != root.end()){
        if(!propertyPipesIt->is_array()){
            ctx.error(
                "propertyPipes",
                Strings::getString("engineg.json.error.must_be_array")
            );
            ok = false;
        }else{
            for(std::size_t index = 0; index < propertyPipesIt->size(); ++index){
                const ordered_json& entry = (*propertyPipesIt)[index];
                const std::string prefix =
                    "propertyPipes[" + std::to_string(index) + "]";
                if(!entry.is_object()){
                    ctx.error(
                        prefix,
                        Strings::getString(
                            "engineg.json.error.must_be_object"
                        )
                    );
                    ok = false;
                    continue;
                }

                PropertyPipeData pipe;
                ok = parsePropertyPipe(entry, pipe, prefix, ctx) && ok;
                parsed.propertyPipes.push_back(std::move(pipe));
            }
        }
    }

    const auto pipelineToolsIt = root.find("pipelineTools");
    if(pipelineToolsIt != root.end()){
        if(!pipelineToolsIt->is_array()){
            ctx.error(
                "pipelineTools",
                Strings::getString("engineg.json.error.must_be_array")
            );
            ok = false;
        }else{
            for(std::size_t index = 0; index < pipelineToolsIt->size(); ++index){
                const ordered_json& entry = (*pipelineToolsIt)[index];
                const std::string prefix =
                    "pipelineTools[" + std::to_string(index) + "]";
                if(!entry.is_object()){
                    ctx.error(
                        prefix,
                        Strings::getString(
                            "engineg.json.error.must_be_object"
                        )
                    );
                    ok = false;
                    continue;
                }

                PipelineToolData tool;
                ok = parsePipelineTool(entry, tool, prefix, ctx) && ok;
                parsed.pipelineTools.push_back(std::move(tool));
            }
        }
    }

    const auto pipelineLinksIt = root.find("pipelineLinks");
    if(pipelineLinksIt != root.end()){
        if(!pipelineLinksIt->is_array()){
            ctx.error(
                "pipelineLinks",
                Strings::getString("engineg.json.error.must_be_array")
            );
            ok = false;
        }else{
            for(std::size_t index = 0; index < pipelineLinksIt->size(); ++index){
                const ordered_json& entry = (*pipelineLinksIt)[index];
                const std::string prefix =
                    "pipelineLinks[" + std::to_string(index) + "]";
                if(!entry.is_object()){
                    ctx.error(
                        prefix,
                        Strings::getString(
                            "engineg.json.error.must_be_object"
                        )
                    );
                    ok = false;
                    continue;
                }

                PipelineLinkData link;
                ok = parsePipelineLink(entry, link, prefix, ctx) && ok;
                parsed.pipelineLinks.push_back(std::move(link));
            }
        }
    }

    const auto audioToolsIt = root.find("audioTools");
    if(audioToolsIt != root.end()){
        if(!audioToolsIt->is_array()){
            ctx.error(
                "audioTools",
                Strings::getString("engineg.json.error.must_be_array")
            );
            ok = false;
        }else{
            for(std::size_t index = 0; index < audioToolsIt->size(); ++index){
                const ordered_json& entry = (*audioToolsIt)[index];
                const std::string prefix =
                    "audioTools[" + std::to_string(index) + "]";
                if(!entry.is_object()){
                    ctx.error(
                        prefix,
                        Strings::getString(
                            "engineg.json.error.must_be_object"
                        )
                    );
                    ok = false;
                    continue;
                }
                AudioToolData tool;
                ok = parseAudioTool(entry, tool, prefix, ctx) && ok;
                parsed.audioTools.push_back(std::move(tool));
            }
        }
    }

    const auto audioLinksIt = root.find("audioLinks");
    if(audioLinksIt != root.end()){
        if(!audioLinksIt->is_array()){
            ctx.error(
                "audioLinks",
                Strings::getString("engineg.json.error.must_be_array")
            );
            ok = false;
        }else{
            for(std::size_t index = 0; index < audioLinksIt->size(); ++index){
                const ordered_json& entry = (*audioLinksIt)[index];
                const std::string prefix =
                    "audioLinks[" + std::to_string(index) + "]";
                if(!entry.is_object()){
                    ctx.error(
                        prefix,
                        Strings::getString(
                            "engineg.json.error.must_be_object"
                        )
                    );
                    ok = false;
                    continue;
                }
                AudioLinkData link;
                ok = parseAudioLink(entry, link, prefix, ctx) && ok;
                parsed.audioLinks.push_back(std::move(link));
            }
        }
    }

    if(parsed.format != kEngineStateFormat){
        ctx.error(
            "format",
            Strings::format(
                "engineg.json.error.expected_format",
                kEngineStateFormat
            )
        );
        ok = false;
    }
    if(parsed.version != kEngineStateFormatVersion){
        ctx.error(
            "version",
            Strings::format(
                "engineg.json.error.unsupported_version",
                parsed.version,
                kEngineStateFormatVersion
            )
        );
        ok = false;
    }

    engine = std::move(parsed);
    return ok && !ctx.failed;
}

bool parseObject(
    const std::string& text,
    ObjectData& object,
    ValidationResult& issues,
    const std::string& location
){
    ordered_json root;
    if(!parseJsonText(text, location, issues, root)){
        return false;
    }

    ParseContext ctx{issues, location};
    rejectUnknownFields(
        root,
        {
            "id", "name", "class", "world", "parent", "children",
            "hidden", "transform", "transform2D", "props", "behavior"
        },
        "",
        ctx
    );

    ObjectData parsed;
    bool ok = true;
    ok = readInt(root, "id", "", true, parsed.id, ctx) && ok;
    ok = readString(root, "name", "", true, parsed.name, ctx) && ok;
    ok = readString(root, "class", "", true, parsed.className, ctx) && ok;

    std::string world;
    ok = readString(root, "world", "", true, world, ctx) && ok;
    if(world == "3d"){
        parsed.world = World::ThreeD;
    }else if(world == "2d"){
        parsed.world = World::TwoD;
    }else if(!world.empty()){
        ctx.error(
            "world",
            Strings::getString("engineg.json.error.world_invalid")
        );
        ok = false;
    }

    ok = readInt(root, "parent", "", true, parsed.parent, ctx) && ok;
    ok = readIntArray(root, "children", "", true, parsed.children, ctx) && ok;
    ok = readBool(root, "hidden", "", false, parsed.hidden, ctx) && ok;

    const ordered_json* transform = nullptr;
    if(readObjectField(root, "transform", "", false, transform, ctx) && transform != nullptr){
        TransformData value;
        ok = parseTransform(*transform, value, "transform", ctx) && ok;
        parsed.transform = value;
    }

    const ordered_json* transform2D = nullptr;
    if(readObjectField(root, "transform2D", "", false, transform2D, ctx) && transform2D != nullptr){
        Transform2DData value;
        ok = parseTransform2D(*transform2D, value, "transform2D", ctx) && ok;
        parsed.transform2D = value;
    }

    const ordered_json* props = nullptr;
    if(readObjectField(root, "props", "", true, props, ctx) && props != nullptr){
        ok = parseProps(*props, parsed.props, ctx) && ok;
    }else{
        ok = false;
    }

    ok = readStringArray(root, "behavior", "", true, parsed.behaviors, ctx) && ok;

    object = std::move(parsed);
    return ok && !ctx.failed;
}

} // namespace editor
