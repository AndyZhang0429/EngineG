#ifndef OBJECT_CANVAS_HPP
#define OBJECT_CANVAS_HPP

#include "BasicObject2D.hpp"
#include "GraphicPipe.hpp"

class BasicObject;

// A 2D canvas property. The canvas rectangle is described by its Transform2D
// (x/y top-left, width/height normalized). The GraphicPipe output endpoint is
// bound by the engine.
struct Canvas {
    // Pipe whose output is displayed by this canvas.
    GraphicPipe* pipe = nullptr;
};

class CanvasProp {
    public:
        Canvas canvas;
};

class Canvas2D : public BasicObject2D, registerProperty(CanvasProp) {
};

// Root of a standalone 2D hierarchy.
class Root2D : public BasicObject2D {
};

#endif
