#ifndef OBJECT_PROPERTIES_SVGRASTERIZER_HPP
#define OBJECT_PROPERTIES_SVGRASTERIZER_HPP

#include <cstdint>
#include <string>
#include <vector>

// Rasterizes an SVG file into tightly packed, top-down RGBA8 pixels using
// librsvg and Cairo. Text, filters and static SVG are rendered by librsvg;
// the longer image side is scaled to maxDimension so small icons stay sharp
// when stretched by Transform2D. Returns false and fills error (when
// provided) on parse, render or allocation failure.
bool rasterizeSvgFile(
    const std::string& path,
    std::vector<std::uint8_t>& rgba,
    int& width,
    int& height,
    int maxDimension = 1024,
    std::string* error = nullptr
);

// Parses the SVG and checks that it has a valid size/viewBox without
// rasterizing it. Used by project validation so malformed files fail early.
bool validateSvgFile(const std::string& path, std::string* error = nullptr);

#endif
