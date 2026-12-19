#include "EngineGPlatform.hpp"

#include <portable-file-dialogs.h>

#include <filesystem>
#include <string>
#include <system_error>

namespace engineg::platform {

bool pickFolder(
    const std::filesystem::path& initialPath,
    std::filesystem::path& selectedPath,
    std::string& error,
    const std::string& title
){
    selectedPath.clear();
    error.clear();

    try{
        std::filesystem::path start = initialPath;
        std::error_code filesystemError;
        if(!start.empty() &&
           !std::filesystem::is_directory(start, filesystemError)){
            start = start.parent_path();
        }
        if(!start.empty() &&
           !std::filesystem::is_directory(start, filesystemError)){
            start.clear();
        }
        pfd::select_folder dialog(
            title,
            start.empty() ? std::string() : start.u8string(),
            start.empty() ? pfd::opt::none : pfd::opt::force_path
        );
        const std::string result = dialog.result();
        if(result.empty()){
            return false;
        }
        selectedPath = std::filesystem::u8path(result);
        return true;
    }catch(const std::exception& exception){
        error = std::string("Cannot open the system folder picker: ") +
            exception.what();
        return false;
    }
}

} // namespace engineg::platform
