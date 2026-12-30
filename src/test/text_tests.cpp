#include <engine/text/TextSystem.hpp>

#include <cstdio>
#include <string>

using namespace engineg::text;

namespace {

int failures = 0;

void check(bool condition, const char* expression, int line){
    if(!condition){
        std::fprintf(
            stderr,
            "text_tests:%d: check failed: %s\n",
            line,
            expression
        );
        ++failures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void testMeasureAndRenderDefaultFont(){
    TextStyle style;
    style.text = "Hello";
    style.fontSize = 2.0f;
    const float pixelsPerUnit = 48.0f;
    const TextLayout layout = TextRenderer::measure(
        style, pixelsPerUnit, ""
    );
    CHECK(layout.width > 0.0f);
    CHECK(layout.height > 0.0f);
    CHECK(layout.lineCount == 1);
    CHECK(layout.glyphCount == 5);
    CHECK(!layout.fontFallback);

    const RenderedText rendered = TextRenderer::render(
        style, pixelsPerUnit, ""
    );
    CHECK(rendered.width > 0);
    CHECK(rendered.height > 0);
    CHECK(
        rendered.rgba.size() ==
        static_cast<std::size_t>(rendered.width) *
            static_cast<std::size_t>(rendered.height) * 4
    );
    CHECK(rendered.logicalWidth() > 0.0f);
    CHECK(rendered.logicalHeight() > 0.0f);
    bool hasCoverage = false;
    for(std::size_t i = 3; i < rendered.rgba.size(); i += 4){
        if(rendered.rgba[i] > 0){
            hasCoverage = true;
            break;
        }
    }
    CHECK(hasCoverage);
}

void testWrapping(){
    TextStyle style;
    style.text = "Hello World";
    style.fontSize = 1.0f;
    const TextLayout unwrapped = TextRenderer::measure(style, 64.0f, "");
    CHECK(unwrapped.lineCount == 1);

    style.maxWidth = unwrapped.width * 0.5f;
    const TextLayout wrapped = TextRenderer::measure(style, 64.0f, "");
    CHECK(wrapped.lineCount > 1);
    CHECK(wrapped.width <= style.maxWidth + 0.001f);
    CHECK(wrapped.height > unwrapped.height);
}

void testPointSized2DText(){
    // 2D text uses typographic points: 1pt = 96/72 logical pixels.
    constexpr float kPixelsPerPoint = 96.0f / 72.0f;
    TextStyle style;
    style.text = "Hello World";
    style.fontSize = 24.0f;
    const TextLayout unwrapped = TextRenderer::measure(
        style, kPixelsPerPoint, ""
    );
    style.maxWidth = unwrapped.width * 0.5f;
    const TextLayout layout = TextRenderer::measure(
        style, kPixelsPerPoint, ""
    );
    CHECK(layout.lineCount > 1);
    CHECK(layout.width <= style.maxWidth + 0.001f);
    const RenderedText rendered = TextRenderer::render(
        style, kPixelsPerPoint, ""
    );
    CHECK(
        rendered.height >=
        static_cast<int>(24.0f * kPixelsPerPoint)
    );
    CHECK(
        rendered.width <=
        static_cast<int>(style.maxWidth * kPixelsPerPoint) + 1
    );
}

void testMissingFontFallback(){
    TextStyle style;
    style.text = "Fallback";
    style.font = "MissingFont.ttf";
    const TextLayout layout = TextRenderer::measure(style, 32.0f, "");
    CHECK(layout.glyphCount == 8);
    CHECK(layout.fontFallback);
    CHECK(!layout.diagnostic.empty());
    const RenderedText rendered = TextRenderer::render(style, 32.0f, "");
    CHECK(rendered.width > 0);
    CHECK(rendered.height > 0);
}

void testAlignmentOffsets(){
    CHECK(TextRenderer::anchorOffsetX(HAlign::Left, 2.0f, 10.0f) == 0.0f);
    CHECK(
        TextRenderer::anchorOffsetX(HAlign::Center, 2.0f, 10.0f) == 4.0f
    );
    CHECK(
        TextRenderer::anchorOffsetX(HAlign::Right, 2.0f, 10.0f) == 8.0f
    );
    CHECK(TextRenderer::anchorOffsetY(VAlign::Top, 4.0f, 10.0f) == 0.0f);
    CHECK(
        TextRenderer::anchorOffsetY(VAlign::Middle, 4.0f, 10.0f) == 3.0f
    );
    CHECK(
        TextRenderer::anchorOffsetY(VAlign::Bottom, 4.0f, 10.0f) == 6.0f
    );
}

void testGlyphAtlasPacking(){
    GlyphAtlas atlas;
    atlas.reset(16, 16);
    const unsigned char pixels[9] = {1, 1, 1, 1, 1, 1, 1, 1, 1};
    int x = 0;
    int y = 0;
    CHECK(atlas.pack(3, 3, pixels, x, y));
    CHECK(atlas.packedGlyphs == 1);
    CHECK(x == 0 && y == 0);
    CHECK(atlas.alpha[0] == 1);
    // The remaining area is too small for another glyph of this size.
    CHECK(!atlas.pack(16, 16, pixels, x, y));
}

void testUnicodeGlyphs(){
    TextStyle style;
    // Two non-ASCII codepoints present in the bundled DroidSans default font.
    style.text = u8"\u00e9\u2014";
    style.fontSize = 1.0f;
    const TextLayout layout = TextRenderer::measure(style, 64.0f, "");
    CHECK(layout.glyphCount == 2);
    CHECK(layout.width > 0.0f);

    // Unsupported codepoints are reported and drawn with a fallback glyph.
    TextStyle missing;
    missing.text = u8"\u4f60\u597d";
    missing.fontSize = 1.0f;
    const TextLayout missingLayout = TextRenderer::measure(missing, 64.0f, "");
    CHECK(missingLayout.glyphCount == 0);
    CHECK(missingLayout.fallbackGlyphCount == 2);
    CHECK(missingLayout.missingCodepoints.size() == 2);
    CHECK(missingLayout.width > 0.0f);
}

} // namespace

int main(){
    testMeasureAndRenderDefaultFont();
    testWrapping();
    testPointSized2DText();
    testMissingFontFallback();
    testAlignmentOffsets();
    testGlyphAtlasPacking();
    testUnicodeGlyphs();
    if(failures != 0){
        std::fprintf(stderr, "text_tests: %d check(s) failed\n", failures);
        return 1;
    }
    std::printf("text_tests: all checks passed\n");
    return 0;
}
