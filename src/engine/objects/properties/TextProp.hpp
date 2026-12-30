#ifndef OBJECT_PROPERTIES_TEXTPROP_HPP
#define OBJECT_PROPERTIES_TEXTPROP_HPP

#include "../Utils.hpp"

#include <string>

// 2D text laid out by the shared TextSystem and drawn into the owning
// Transform2D rectangle. fontSize and maxWidth are in typographic points
// (1pt = 96/72 logical pixels) and are independent of canvas scaling.
class TextProp {
    public:
        enum class HAlign {
            Left,
            Center,
            Right
        };

        enum class VAlign {
            Top,
            Middle,
            Bottom
        };

        std::string text = "Text";
        std::string font;
        double fontSize = 24.0;
        Vec4 color = {1.0, 1.0, 1.0, 1.0};
        HAlign hAlign = HAlign::Left;
        VAlign vAlign = VAlign::Top;
        double lineSpacing = 1.2;
        double maxWidth = 0.0;
};

#endif
