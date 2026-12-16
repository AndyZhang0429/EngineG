#include "Editor.hpp"

#include <filesystem>
#include <cstdio>
#include <exception>

int main(int argc, char** argv){
    try{
        const std::filesystem::path initialProject =
            argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::path{};
        editor::EditorApp editor(initialProject);
        return editor.run();
    }catch(const std::exception& exception){
        std::fprintf(stderr, "engineg_editor: %s\n", exception.what());
        return 1;
    }
}
