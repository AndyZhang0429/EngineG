#ifndef ENGINE_TEXT_TEXTSYSTEM_HPP
#define ENGINE_TEXT_TEXTSYSTEM_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace engineg::text {

// Shared text layout and rasterization used by the 2D `text` property and the
// 3D `text3D` property. Fonts are loaded from <fontRoot>/<font> (TTF/OTF);
// an empty or unreadable font falls back to the built-in default font.
enum class HAlign { Left, Center, Right };
enum class VAlign { Top, Middle, Bottom };

struct TextStyle {
    std::string text;
    std::string font;
    float fontSize = 1.0f;
    float maxWidth = 0.0f;
    float lineSpacing = 1.2f;
};

// Logical metrics of a laid-out text block. Units are the same as fontSize
// and maxWidth (normalized canvas units for 2D, world units for 3D).
struct TextLayout {
    float width = 0.0f;
    float height = 0.0f;
    int lineCount = 0;
    std::size_t glyphCount = 0;
    std::size_t fallbackGlyphCount = 0;
    std::vector<uint32_t> missingCodepoints;
    bool fontFallback = false;
    std::string diagnostic;
};

// Simple shelf-packed glyph atlas holding rasterized glyph coverage.
struct GlyphAtlas {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> alpha;
    int cursorX = 0;
    int cursorY = 0;
    int rowHeight = 0;
    std::size_t packedGlyphs = 0;

    void reset(int atlasWidth, int atlasHeight);
    // Returns false when the atlas is full.
    bool pack(
        int glyphWidth,
        int glyphHeight,
        const uint8_t* coverage,
        int& outX,
        int& outY
    );
};

struct RenderedText {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;  // top-down RGBA, white RGB with coverage alpha
    TextLayout layout;
    GlyphAtlas atlas;
    float pixelsPerUnit = 1.0f;

    float logicalWidth() const;
    float logicalHeight() const;
};

class TextRenderer {
    public:
        // Layout at `pixelsPerUnit` so the returned metrics convert back to
        // logical units by dividing pixel sizes by pixelsPerUnit.
        static TextLayout measure(
            const TextStyle& style,
            float pixelsPerUnit,
            const std::string& fontRoot
        );

        static RenderedText render(
            const TextStyle& style,
            float pixelsPerUnit,
            const std::string& fontRoot
        );

        // Logical offsets of the text block origin relative to an anchor at
        // the object origin (3D) or inside a target box (2D).
        static float anchorOffsetX(HAlign align, float blockWidth, float boxWidth);
        static float anchorOffsetY(VAlign align, float blockHeight, float boxHeight);
};

} // namespace engineg::text

#endif
