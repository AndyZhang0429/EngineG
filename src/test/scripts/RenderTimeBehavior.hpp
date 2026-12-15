#ifndef TEST_RENDERTIMEBEHAVIOR_HPP
#define TEST_RENDERTIMEBEHAVIOR_HPP

#include <engine/objects/MonoBehavior.hpp>

#include <chrono>

class RenderTimeBehavior : public MonoBehavior {
    public:
        RenderTimeBehavior() = default;

        void onRender() override;

    private:
        std::chrono::steady_clock::time_point previousRender_{};
        bool hasPreviousRender_ = false;
};

#endif
