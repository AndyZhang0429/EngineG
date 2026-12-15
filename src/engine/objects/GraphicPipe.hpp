#ifndef OBJECT_GRAPHICPIPE_HPP
#define OBJECT_GRAPHICPIPE_HPP

#include "Pipe.hpp"

class BasicObject;
struct Canvas;

// Connects a 3D camera output to a 2D canvas input.
//
// Camera objects bind the pipe's input endpoint; Canvas properties bind its
// output endpoint. Image dimensions are inherited from Pipe.
class GraphicPipe : public Pipe {
    public:
        void bindInput(BasicObject* camera){
            input_ = camera;
        }

        void bindOutput(Canvas* canvas){
            output_ = canvas;
        }

        BasicObject* input() const{
            return input_;
        }

        Canvas* output() const{
            return output_;
        }

        bool hasInput() const{
            return input_ != nullptr;
        }

        bool hasOutput() const{
            return output_ != nullptr;
        }

        bool complete() const{
            return input_ != nullptr && output_ != nullptr;
        }

    private:
        BasicObject* input_ = nullptr;
        Canvas* output_ = nullptr;
};

#endif
