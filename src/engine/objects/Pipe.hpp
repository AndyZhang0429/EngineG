#ifndef OBJECT_PIPE_HPP
#define OBJECT_PIPE_HPP

// Base class for image pipes. A pipe owns the image dimensions crossing it;
// concrete pipes define what is connected to their input and output.
class Pipe {
    public:
        virtual ~Pipe() = default;

        int imageWidth = 0;
        int imageHeight = 0;
};

#endif
