#ifndef ENGINE_ENGINEPROPERTIES_HPP
#define ENGINE_ENGINEPROPERTIES_HPP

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
    // Relative to the project's Assets directory.
    std::string pipeline = "Audio/pipeline.json";
    float masterVolume = 0.85f;
    bool muted = false;
};

struct EngineProperties {
    EngineGraphicsProperties graphics;
    EngineAudioProperties audio;
};

#endif
