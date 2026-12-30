#ifndef OBJECT_PROPERTIES_TEXT3DPROP_HPP
#define OBJECT_PROPERTIES_TEXT3DPROP_HPP

#include "../Utils.hpp"

#include <string>

// World-space text laid out by the shared TextSystem. The generated text
// geometry uses the engine's unlit transparent particle/text pipeline and is
// independent of the object's shader (which only applies to its mesh).
class Text3DProp {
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
        // Typographic point size used for fixed-size layout and wrapping.
        double fontSize = 24.0;
        Vec4 color = {1.0, 1.0, 1.0, 1.0};
        HAlign hAlign = HAlign::Left;
        VAlign vAlign = VAlign::Top;
        double lineSpacing = 1.2;
        double maxWidth = 0.0;
        bool billboard = false;
};

#endif
