#ifndef OBJECT_PROPERTIES_GRAPHICPIPEINPUT_HPP
#define OBJECT_PROPERTIES_GRAPHICPIPEINPUT_HPP

#include "../GraphicPipe.hpp"

// Mounted on the 3D camera object to bind its output to a pipe's input.
class GraphicPipeInputProp {
    public:
        GraphicPipe* pipe = nullptr;
};

#endif
