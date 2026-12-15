#ifndef TEST_OBJECTS_TESTROOT2D_HPP
#define TEST_OBJECTS_TESTROOT2D_HPP

#include <engine/objects/Canvas.hpp>
#include <engine/objects/GraphicPipe.hpp>

#include "TestPanel2D.hpp"
#include "CanvasInitScript.hpp"

class TestCanvas2D : public Canvas2D {
    public:
        TestCanvas2D(){
            initScript.setOwner(this);
            registerBehavior(&initScript);
        }

    private:
        CanvasInitScript initScript;
};

// Owns the 2D scene objects as members. const_children only borrows pointers
// to those members for DFS traversal, so their addresses and lifetime are
// fixed for the lifetime of the root.
class TestRoot2D : public Root2D {
    public:
        GraphicPipe cameraPipe;
        TestCanvas2D canvas2D;
        TestPanel2D panel2D;

        TestRoot2D(){
            cameraPipe.imageWidth = 640;
            cameraPipe.imageHeight = 360;

            canvas2D.canvas.pipe = &cameraPipe;

            const_children.push_back(&canvas2D);
            const_children.push_back(&panel2D);
        }
};

#endif
