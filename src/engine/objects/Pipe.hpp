#ifndef OBJECT_PIPE_HPP
#define OBJECT_PIPE_HPP

// Base class for image pipes. The image crossing a pipe has a dynamic size;
// concrete pipes define what is connected to their input and output.
class Pipe {
    public:
        virtual ~Pipe() = default;
};

#endif
