#ifndef TEST_CAMERAORBIT_HPP
#define TEST_CAMERAORBIT_HPP

#include <engine/objects/MonoBehavior.hpp>

class CameraOrbit : public MonoBehavior {
    public:
        CameraOrbit() = default;

        void onStart() override;
        void onUpdate(double deltaSeconds) override;

    private:
        double orbitRadius_ = 0.0;
        double orbitHeight_ = 0.0;
        double orbitAngle_ = 0.0;
};

#endif
