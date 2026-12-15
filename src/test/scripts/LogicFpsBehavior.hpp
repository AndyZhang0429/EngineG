#ifndef TEST_LOGICFPSBEHAVIOR_HPP
#define TEST_LOGICFPSBEHAVIOR_HPP

#include <engine/objects/MonoBehavior.hpp>

class LogicFpsBehavior : public MonoBehavior {
    public:
        LogicFpsBehavior() = default;

        void onUpdate(double deltaSeconds) override;

    private:
        double elapsedSeconds_ = 0.0;
        int updateCount_ = 0;
};

#endif
