#ifndef TEST_ROOT_INIT_SCRIPT_HPP
#define TEST_ROOT_INIT_SCRIPT_HPP

#include <engine/objects/MonoBehavior.hpp>

class RootInitScript : public MonoBehavior {
    public:
        void onInit() override;
};

#endif
