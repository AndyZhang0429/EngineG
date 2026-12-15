#ifndef TEST_TOGGLERENDERERBEHAVIOR_HPP
#define TEST_TOGGLERENDERERBEHAVIOR_HPP

#include <engine/objects/MonoBehavior.hpp>

class ToggleRendererBehavior : public MonoBehavior {
    public:
        ToggleRendererBehavior() = default;

        void onUpdate(double deltaSeconds) override;
};

#endif
