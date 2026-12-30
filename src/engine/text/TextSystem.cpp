#include "TextSystem.hpp"
#include "DefaultFontData.hpp"

#define STB_TRUETYPE_IMPLEMENTATION
#include <stb/stb_truetype.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <unordered_map>

namespace engineg::text {

namespace {

struct LoadedFont {
    std::vector<uint8_t> data;
    stbtt_fontinfo info{};
    bool valid = false;
    float ascent = 0.0f;
    float descent = 0.0f;
    float lineGap = 0.0f;
    float pixelHeight = 0.0f;
    float scale = 0.0f;

    bool init(std::vector<uint8_t> bytes, float pixelHeightPx){
        data = std::move(bytes);
        if(data.empty()){
            return false;
        }
        const int offset = stbtt_GetFontOffsetForIndex(data.data(), 0);
        if(offset < 0 || !stbtt_InitFont(&info, data.data(), offset)){
            data.clear();
            return false;
        }
        int ascentI = 0;
        int descentI = 0;
        int lineGapI = 0;
        stbtt_GetFontVMetrics(&info, &ascentI, &descentI, &lineGapI);
        ascent = static_cast<float>(ascentI);
        descent = static_cast<float>(descentI);
        lineGap = static_cast<float>(lineGapI);
        pixelHeight = pixelHeightPx;
        scale = stbtt_ScaleForPixelHeight(&info, pixelHeightPx);
        valid = true;
        return true;
    }
};

struct FontSlot {
    std::string path;
    std::unique_ptr<LoadedFont> font;
};

std::vector<uint8_t> readFileBytes(const std::filesystem::path& path){
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if(!stream){
        return {};
    }
    const std::streamoff size = stream.tellg();
    if(size <= 0){
        return {};
    }
    stream.seekg(0, std::ios::beg);
    std::vector<uint8_t> bytes(static_cast<std::size_t>(size));
    if(!stream.read(reinterpret_cast<char*>(bytes.data()), size)){
        return {};
    }
    return bytes;
}

std::unique_ptr<LoadedFont> makeDefaultFont(float pixelHeight){
    std::vector<uint8_t> bytes(
        kDefaultFontData,
        kDefaultFontData + kDefaultFontSize
    );
    auto font = std::make_unique<LoadedFont>();
    if(!font->init(std::move(bytes), pixelHeight)){
        return nullptr;
    }
    return font;
}

std::vector<uint32_t> decodeUtf8(const std::string& input){
    std::vector<uint32_t> codepoints;
    codepoints.reserve(input.size());
    std::size_t index = 0;
    while(index < input.size()){
        const uint8_t first = static_cast<uint8_t>(input[index]);
        if(first == '\r'){
            if(index + 1 < input.size() && input[index + 1] == '\n'){
                ++index;
            }
            codepoints.push_back('\n');
            ++index;
            continue;
        }
        if(first < 0x80){
            codepoints.push_back(first);
            ++index;
            continue;
        }
        int extra = 0;
        uint32_t value = 0;
        if((first & 0xE0) == 0xC0){
            extra = 1;
            value = first & 0x1F;
        }else if((first & 0xF0) == 0xE0){
            extra = 2;
            value = first & 0x0F;
        }else if((first & 0xF8) == 0xF0){
            extra = 3;
            value = first & 0x07;
        }else{
            codepoints.push_back(0xFFFD);
            ++index;
            continue;
        }
        if(index + static_cast<std::size_t>(extra) >= input.size()){
            codepoints.push_back(0xFFFD);
            ++index;
            continue;
        }
        bool valid = true;
        for(int i = 1; i <= extra; ++i){
            const uint8_t next = static_cast<uint8_t>(input[index + static_cast<std::size_t>(i)]);
            if((next & 0xC0) != 0x80){
                valid = false;
                break;
            }
            value = (value << 6) | (next & 0x3F);
        }
        if(!valid || value > 0x10FFFF ||
           (value >= 0xD800 && value <= 0xDFFF)){
            codepoints.push_back(0xFFFD);
            ++index;
            continue;
        }
        codepoints.push_back(value);
        index += static_cast<std::size_t>(extra) + 1;
    }
    return codepoints;
}

struct ResolvedGlyph {
    const LoadedFont* font = nullptr;
    int codepoint = 0;
    bool fallback = false;
    bool missing = false;
};

struct GlyphPlacement {
    const LoadedFont* font = nullptr;
    int codepoint = 0;
    float penX = 0.0f;
    float baseline = 0.0f;
    float advance = 0.0f;
    int line = 0;
};

struct LayoutResult {
    TextLayout layout;
    std::vector<GlyphPlacement> glyphs;
    float pixelHeight = 1.0f;
    float lineHeight = 1.0f;
};

ResolvedGlyph resolveGlyph(
    uint32_t codepoint,
    const LoadedFont* primary,
    const LoadedFont* fallback
){
    ResolvedGlyph resolved;
    if(primary != nullptr && primary->valid &&
       stbtt_FindGlyphIndex(&primary->info, static_cast<int>(codepoint)) != 0){
        resolved.font = primary;
        resolved.codepoint = static_cast<int>(codepoint);
        return resolved;
    }
    if(fallback != nullptr && fallback->valid &&
       stbtt_FindGlyphIndex(&fallback->info, static_cast<int>(codepoint)) != 0){
        resolved.font = fallback;
        resolved.codepoint = static_cast<int>(codepoint);
        resolved.fallback = primary != nullptr && primary != fallback;
        return resolved;
    }
    resolved.missing = true;
    resolved.fallback = true;
    const LoadedFont* substitute = fallback != nullptr && fallback->valid
        ? fallback
        : primary;
    if(substitute != nullptr && substitute->valid &&
       stbtt_FindGlyphIndex(&substitute->info, '?') != 0){
        resolved.font = substitute;
        resolved.codepoint = '?';
    }
    return resolved;
}

struct FontSet {
    std::unique_ptr<LoadedFont> defaultFont;
    std::unique_ptr<LoadedFont> userFont;
    const LoadedFont* primary = nullptr;
    const LoadedFont* fallback = nullptr;
    bool fontFallback = false;
    std::string diagnostic;
};

void buildFonts(
    const TextStyle& style,
    float pixelHeight,
    const std::string& fontRoot,
    FontSet& fonts
){
    fonts.defaultFont = makeDefaultFont(pixelHeight);
    fonts.userFont.reset();
    fonts.fontFallback = false;
    fonts.diagnostic.clear();
    if(!style.font.empty()){
        std::filesystem::path fontPath = std::filesystem::u8path(style.font);
        if(fontPath.is_relative() && !fontRoot.empty()){
            fontPath = std::filesystem::u8path(fontRoot) / fontPath;
        }
        if(!fontPath.is_absolute() && fontRoot.empty()){
            fontPath = std::filesystem::current_path() / fontPath;
        }
        std::error_code error;
        if(std::filesystem::is_regular_file(fontPath, error)){
            std::vector<uint8_t> bytes = readFileBytes(fontPath);
            auto loaded = std::make_unique<LoadedFont>();
            if(loaded->init(std::move(bytes), pixelHeight)){
                fonts.userFont = std::move(loaded);
            }else{
                fonts.fontFallback = true;
                fonts.diagnostic = "font is not a readable TTF/OTF file: " + style.font;
            }
        }else{
            fonts.fontFallback = true;
            fonts.diagnostic = "font file was not found: " + style.font;
        }
    }
    const LoadedFont* primary = fonts.userFont != nullptr
        ? fonts.userFont.get()
        : fonts.defaultFont.get();
    const LoadedFont* fallback = fonts.defaultFont.get();
    if(primary == nullptr){
        primary = fallback;
    }
    if(primary == nullptr){
        primary = fonts.userFont.get();
    }
    if(fallback == nullptr){
        fallback = primary;
    }
    fonts.primary = primary;
    fonts.fallback = fallback;
}

LayoutResult computeLayout(
    const TextStyle& style,
    float pixelsPerUnit,
    const FontSet& fonts,
    bool collectGlyphs
){
    LayoutResult result;
    const float fontSize = std::isfinite(style.fontSize) ? style.fontSize : 0.0f;
    const float ppu = std::isfinite(pixelsPerUnit) ? pixelsPerUnit : 1.0f;
    if(fontSize <= 0.0f || ppu <= 0.0f){
        result.layout.lineCount = 0;
        return result;
    }
    const float pixelHeight = std::max(1.0f, fontSize * ppu);
    if(fonts.primary == nullptr || fonts.fallback == nullptr){
        result.layout.fontFallback = fonts.fontFallback;
        result.layout.diagnostic = "default text font is unavailable";
        return result;
    }
    const LoadedFont* primary = fonts.primary;
    const LoadedFont* fallback = fonts.fallback;
    result.layout.fontFallback = fonts.fontFallback;
    result.layout.diagnostic = fonts.diagnostic;

    const float scale = primary->scale;
    const float lineHeight = std::max(
        1.0f,
        (primary->ascent - primary->descent + primary->lineGap) * scale *
            std::max(0.0f, style.lineSpacing)
    );
    const float maxWidthPx = style.maxWidth > 0.0f && std::isfinite(style.maxWidth)
        ? style.maxWidth * ppu
        : 0.0f;
    result.pixelHeight = pixelHeight;
    result.lineHeight = lineHeight;

    const std::vector<uint32_t> codepoints = decodeUtf8(style.text);
    int line = 0;
    float penX = 0.0f;
    float lineMaxWidth = 0.0f;
    float blockWidth = 0.0f;
    bool lineHasGlyph = false;
    int previousCodepoint = -1;
    const LoadedFont* previousFont = nullptr;
    bool hasPrevious = false;
    std::set<uint32_t> reportedMissing;

    const auto finishLine = [&](){
        blockWidth = std::max(blockWidth, lineMaxWidth);
        lineMaxWidth = 0.0f;
        lineHasGlyph = false;
        hasPrevious = false;
    };
    const auto advanceLine = [&](){
        finishLine();
        ++line;
        penX = 0.0f;
    };

    for(const uint32_t codepoint : codepoints){
        if(codepoint == '\n'){
            advanceLine();
            continue;
        }
        const ResolvedGlyph resolved = resolveGlyph(codepoint, primary, fallback);
        if(resolved.font == nullptr){
            if(resolved.missing && reportedMissing.insert(codepoint).second){
                result.layout.missingCodepoints.push_back(codepoint);
            }
            continue;
        }
        const float glyphScale = resolved.font->scale;
        int advanceI = 0;
        int bearingI = 0;
        stbtt_GetCodepointHMetrics(
            &resolved.font->info,
            resolved.codepoint,
            &advanceI,
            &bearingI
        );
        float advance = static_cast<float>(advanceI) * glyphScale;
        float kerning = 0.0f;
        if(hasPrevious && previousFont == resolved.font && previousCodepoint >= 0){
            kerning = static_cast<float>(
                stbtt_GetCodepointKernAdvance(
                    &resolved.font->info,
                    previousCodepoint,
                    resolved.codepoint
                )
            ) * glyphScale;
        }
        const bool isSpace = (resolved.codepoint == ' ');
        if(isSpace && penX <= 0.0f && !lineHasGlyph){
            hasPrevious = false;
            continue;
        }
        if(maxWidthPx > 0.0f && lineHasGlyph &&
           penX + kerning + advance > maxWidthPx + 0.001f){
            advanceLine();
            kerning = 0.0f;
            if(isSpace){
                continue;
            }
        }
        penX += kerning;
        if(!isSpace || lineHasGlyph){
            GlyphPlacement placement;
            placement.font = resolved.font;
            placement.codepoint = resolved.codepoint;
            placement.penX = penX;
            placement.baseline = static_cast<float>(line) * lineHeight +
                primary->ascent * scale;
            placement.advance = advance;
            placement.line = line;
            if(collectGlyphs && !isSpace){
                result.glyphs.push_back(placement);
            }
            if(resolved.missing){
                if(reportedMissing.insert(codepoint).second){
                    result.layout.missingCodepoints.push_back(codepoint);
                }
                if(resolved.codepoint == '?'){
                    ++result.layout.fallbackGlyphCount;
                }
            }else{
                if(resolved.fallback){
                    ++result.layout.fallbackGlyphCount;
                }
                if(!isSpace){
                    ++result.layout.glyphCount;
                }
            }
        }
        penX += advance;
        if(!isSpace){
            lineHasGlyph = true;
            lineMaxWidth = std::max(lineMaxWidth, penX);
        }
        previousCodepoint = resolved.codepoint;
        previousFont = resolved.font;
        hasPrevious = true;
    }
    finishLine();

    result.layout.lineCount = line + 1;
    result.layout.width = blockWidth / ppu;
    result.layout.height = (static_cast<float>(line + 1) * lineHeight) / ppu;
    return result;
}

int nextPowerOfTwo(int value){
    int result = 1;
    while(result < value){
        result <<= 1;
    }
    return result;
}

} // namespace

void GlyphAtlas::reset(int atlasWidth, int atlasHeight){
    width = std::max(1, atlasWidth);
    height = std::max(1, atlasHeight);
    alpha.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0);
    cursorX = 0;
    cursorY = 0;
    rowHeight = 0;
    packedGlyphs = 0;
}

bool GlyphAtlas::pack(
    int glyphWidth,
    int glyphHeight,
    const uint8_t* coverage,
    int& outX,
    int& outY
){
    if(glyphWidth <= 0 || glyphHeight <= 0 || coverage == nullptr){
        return false;
    }
    if(glyphWidth > width || glyphHeight > height){
        return false;
    }
    if(cursorX + glyphWidth > width){
        cursorX = 0;
        cursorY += rowHeight;
        rowHeight = 0;
    }
    if(cursorY + glyphHeight > height){
        return false;
    }
    outX = cursorX;
    outY = cursorY;
    for(int row = 0; row < glyphHeight; ++row){
        std::copy_n(
            coverage + row * glyphWidth,
            glyphWidth,
            alpha.begin() + static_cast<std::ptrdiff_t>(
                (cursorY + row) * width + cursorX
            )
        );
    }
    cursorX += glyphWidth;
    rowHeight = std::max(rowHeight, glyphHeight);
    ++packedGlyphs;
    return true;
}

float RenderedText::logicalWidth() const{
    return layout.width;
}

float RenderedText::logicalHeight() const{
    return layout.height;
}

TextLayout TextRenderer::measure(
    const TextStyle& style,
    float pixelsPerUnit,
    const std::string& fontRoot
){
    FontSet fonts;
    const float fontSize = std::isfinite(style.fontSize) ? style.fontSize : 0.0f;
    const float ppu = std::isfinite(pixelsPerUnit) ? pixelsPerUnit : 1.0f;
    if(fontSize > 0.0f && ppu > 0.0f){
        buildFonts(
            style,
            std::max(1.0f, fontSize * ppu),
            fontRoot,
            fonts
        );
    }
    return computeLayout(style, pixelsPerUnit, fonts, false).layout;
}

RenderedText TextRenderer::render(
    const TextStyle& style,
    float pixelsPerUnit,
    const std::string& fontRoot
){
    RenderedText output;
    output.pixelsPerUnit = pixelsPerUnit;
    FontSet fonts;
    const float fontSize = std::isfinite(style.fontSize) ? style.fontSize : 0.0f;
    const float ppu = std::isfinite(pixelsPerUnit) ? pixelsPerUnit : 1.0f;
    if(fontSize > 0.0f && ppu > 0.0f){
        buildFonts(
            style,
            std::max(1.0f, fontSize * ppu),
            fontRoot,
            fonts
        );
    }
    LayoutResult result = computeLayout(style, pixelsPerUnit, fonts, true);
    output.layout = result.layout;

    const int pixelWidth = std::max(
        1,
        static_cast<int>(std::ceil(result.layout.width * pixelsPerUnit))
    );
    const int pixelHeight = std::max(
        1,
        static_cast<int>(std::ceil(result.layout.height * pixelsPerUnit))
    );
    output.width = pixelWidth;
    output.height = pixelHeight;
    output.rgba.assign(
        static_cast<std::size_t>(pixelWidth) * static_cast<std::size_t>(pixelHeight) * 4,
        255
    );
    for(std::size_t index = 3; index < output.rgba.size(); index += 4){
        output.rgba[index] = 0;
    }

    const int padding = static_cast<int>(std::ceil(result.pixelHeight)) * 2 + 8;
    output.atlas.reset(
        nextPowerOfTwo(pixelWidth + padding),
        nextPowerOfTwo(pixelHeight + padding)
    );

    std::vector<uint8_t> coverage;
    for(const GlyphPlacement& placement : result.glyphs){
        const LoadedFont* font = placement.font;
        if(font == nullptr || !font->valid || placement.codepoint <= 0){
            continue;
        }
        int x0 = 0;
        int y0 = 0;
        int x1 = 0;
        int y1 = 0;
        stbtt_GetCodepointBitmapBox(
            &font->info,
            placement.codepoint,
            font->scale,
            font->scale,
            &x0,
            &y0,
            &x1,
            &y1
        );
        const int glyphWidth = x1 - x0;
        const int glyphHeight = y1 - y0;
        if(glyphWidth <= 0 || glyphHeight <= 0){
            continue;
        }
        coverage.assign(
            static_cast<std::size_t>(glyphWidth) * static_cast<std::size_t>(glyphHeight),
            0
        );
        stbtt_MakeCodepointBitmap(
            &font->info,
            coverage.data(),
            glyphWidth,
            glyphHeight,
            glyphWidth,
            font->scale,
            font->scale,
            placement.codepoint
        );
        int atlasX = 0;
        int atlasY = 0;
        const bool packed = output.atlas.pack(
            glyphWidth,
            glyphHeight,
            coverage.data(),
            atlasX,
            atlasY
        );
        const uint8_t* source = packed
            ? output.atlas.alpha.data() +
                  static_cast<std::size_t>(atlasY) * output.atlas.width + atlasX
            : coverage.data();
        const int sourceStride = packed ? output.atlas.width : glyphWidth;
        const int destX = static_cast<int>(std::floor(placement.penX)) + x0;
        const int destY = static_cast<int>(std::floor(placement.baseline)) + y0;
        for(int row = 0; row < glyphHeight; ++row){
            const int targetY = destY + row;
            if(targetY < 0 || targetY >= pixelHeight){
                continue;
            }
            for(int column = 0; column < glyphWidth; ++column){
                const int targetX = destX + column;
                if(targetX < 0 || targetX >= pixelWidth){
                    continue;
                }
                const uint8_t sourceAlpha = source[
                    static_cast<std::size_t>(row) * sourceStride + column
                ];
                if(sourceAlpha == 0){
                    continue;
                }
                uint8_t& destAlpha = output.rgba[
                    (static_cast<std::size_t>(targetY) * pixelWidth + targetX) * 4 + 3
                ];
                const int combined = static_cast<int>(sourceAlpha) +
                    static_cast<int>(destAlpha) *
                    (255 - static_cast<int>(sourceAlpha)) / 255;
                destAlpha = static_cast<uint8_t>(std::min(255, combined));
            }
        }
    }
    return output;
}

float TextRenderer::anchorOffsetX(HAlign align, float blockWidth, float boxWidth){
    switch(align){
        case HAlign::Center:
            return (boxWidth - blockWidth) * 0.5f;
        case HAlign::Right:
            return boxWidth - blockWidth;
        case HAlign::Left:
        default:
            return 0.0f;
    }
}

float TextRenderer::anchorOffsetY(VAlign align, float blockHeight, float boxHeight){
    switch(align){
        case VAlign::Middle:
            return (boxHeight - blockHeight) * 0.5f;
        case VAlign::Bottom:
            return boxHeight - blockHeight;
        case VAlign::Top:
        default:
            return 0.0f;
    }
}

} // namespace engineg::text
