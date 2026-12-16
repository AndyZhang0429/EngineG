#ifndef TEST_SCRIPTS_ARMSWINGBEHAVIOR_HPP
#define TEST_SCRIPTS_ARMSWINGBEHAVIOR_HPP

#include <engine/objects/MonoBehavior.hpp>
#include <engine/objects/Utils.hpp>

#include <string>

// Unity-style component: builds a short back-and-forth rotation clip for one
// arm bone when the model has no authored clips, then hands it to AnimatorProp.
class ArmSwingBehavior : public MonoBehavior {
    public:
        // Inspector-style fields.
        std::string boneName = "左腕";
        std::string clipName = "ArmSwing";
        Vec3 axis = {0.0, 0.0, 1.0};
        double angleDegrees = 60.0;
        double duration = 2.0;
        bool onlyWhenNoClip = true;

        void onInit() override;
};

#endif
