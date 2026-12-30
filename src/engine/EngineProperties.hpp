#ifndef ENGINE_ENGINEPROPERTIES_HPP
#define ENGINE_ENGINEPROPERTIES_HPP

#include <cmath>
#include <optional>
#include <string>

// Default window configuration consumed by the graphics part of Engine.
struct EngineWindowProperties {
    // nullopt centers the window in the primary monitor work area.
    std::optional<int> x;
    std::optional<int> y;
    int width = 1600;
    int height = 900;
    std::string title = "EngineG";
    bool resizable = true;
};

struct EngineGraphicsProperties {
    EngineWindowProperties window;
};

// Startup audio configuration consumed by the audio part of Engine.
// Runtime changes through AudioControl never write back to these values.
struct EngineAudioProperties {
    float masterVolume = 0.85f;
    bool muted = false;
};

// Fixed logic-step rate used by generated games and the editor's in-process
// game runtime. Each logic step advances exactly 1 / frameRate seconds.
// The frame rate must be strictly greater than this bound.
inline constexpr double kEngineLogicFrameRateMin = 0.0;
inline constexpr double kEngineLogicFrameRateDefault = 60.0;

inline bool isValidEngineLogicFrameRate(double frameRate){
    return std::isfinite(frameRate) &&
           frameRate > kEngineLogicFrameRateMin;
}

inline double sanitizeEngineLogicFrameRate(double frameRate){
    return isValidEngineLogicFrameRate(frameRate)
        ? frameRate
        : kEngineLogicFrameRateDefault;
}

struct EngineLogicProperties {
    double frameRate = kEngineLogicFrameRateDefault;
};

struct EngineProperties {
    EngineGraphicsProperties graphics;
    EngineAudioProperties audio;
    EngineLogicProperties logic;
};

#endif
