#pragma once

#include <engine/objects/MonoBehavior.hpp>

class Spin : public MonoBehavior {
public:
    void onUpdate(double deltaSeconds) override;
};
