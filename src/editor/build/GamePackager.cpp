#include "editor/build/GamePackager.hpp"

#include <platform/EngineGPlatform.hpp>

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace editor {

namespace {

namespace fs = std::filesystem;

#if defined(_WIN32)
std::string lowerAsciiCopy(std::string value){
    for(char& character : value){
        if(character >= 'A' && character <= 'Z'){
            character = static_cast<char>(character - 'A' + 'a');
        }
    }
    return value;
}
#endif

bool pathStartsWith(const fs::path& path, const fs::path& prefix){
    auto pathIt = path.begin();
    for(auto prefixIt = prefix.begin();
        prefixIt != prefix.end();
        ++prefixIt, ++pathIt){
        if(pathIt == path.end()){
            return false;
        }
#if defined(_WIN32)
        // Windows filesystem paths are case-insensitive.
        const std::wstring pathPart = pathIt->native();
        const std::wstring prefixPart = prefixIt->native();
        std::wstring lowerPathPart = pathPart;
        std::wstring lowerPrefixPart = prefixPart;
        std::transform(
            lowerPathPart.begin(),
            lowerPathPart.end(),
            lowerPathPart.begin(),
            [](wchar_t character){
                return static_cast<wchar_t>(towlower(character));
            }
        );
        std::transform(
            lowerPrefixPart.begin(),
            lowerPrefixPart.end(),
            lowerPrefixPart.begin(),
            [](wchar_t character){
                return static_cast<wchar_t>(towlower(character));
            }
        );
        if(lowerPathPart != lowerPrefixPart){
            return false;
        }
#else
        if(*pathIt != *prefixIt){
            return false;
        }
#endif
    }
    return true;
}

bool isRuntimeModuleLibrary(
    const fs::path& file,
    const std::string& projectTarget
){
#if defined(_WIN32)
    return lowerAsciiCopy(file.filename().string()) ==
        lowerAsciiCopy(projectTarget + "Runtime.dll");
#elif defined(__APPLE__)
    return file.filename().string().rfind(
        projectTarget + "Runtime.",
        0
    ) == 0;
#else
    return file.filename().string().rfind(
        projectTarget + "Runtime.",
        0
    ) == 0;
#endif
}

bool isSharedRuntimeLibrary(
    const fs::path& file,
    const std::string& projectTarget
){
    if(isRuntimeModuleLibrary(file, projectTarget)){
        return false;
    }
#if defined(_WIN32)
    return lowerAsciiCopy(file.extension().string()) == ".dll";
#elif defined(__APPLE__)
    return file.filename().string().find(".dylib") !=
        std::string::npos;
#else
    return file.filename().string().find(".so") !=
        std::string::npos;
#endif
}

bool copyRegularFile(
    const fs::path& source,
    const fs::path& target,
    std::string& error
){
    std::error_code filesystemError;
    fs::copy_file(
        source,
        target,
        fs::copy_options::none,
        filesystemError
    );
    if(filesystemError){
        error = "Cannot copy " + source.generic_string() +
            " to " + target.generic_string() + ": " +
            filesystemError.message();
        return false;
    }
    return true;
}

bool copyDirectoryContents(
    const fs::path& source,
    const fs::path& destination,
    std::string& error
){
    std::error_code filesystemError;
    fs::create_directories(destination, filesystemError);
    if(filesystemError){
        error = "Cannot create directory " +
            destination.generic_string() + ": " +
            filesystemError.message();
        return false;
    }

    fs::recursive_directory_iterator iterator(
        source,
        filesystemError
    );
    const fs::recursive_directory_iterator end;
    if(filesystemError){
        error = "Cannot read directory " + source.generic_string() +
            ": " + filesystemError.message();
        return false;
    }

    for(; iterator != end; iterator.increment(filesystemError)){
        if(filesystemError){
            error = "Cannot read " + source.generic_string() +
                ": " + filesystemError.message();
            return false;
        }

        const fs::directory_entry& entry = *iterator;
        const fs::path relative = fs::relative(
            entry.path(),
            source,
            filesystemError
        );
        if(filesystemError){
            error = "Cannot resolve " + entry.path().generic_string() +
                ": " + filesystemError.message();
            return false;
        }
        const fs::path target = destination / relative;

        if(entry.is_directory(filesystemError)){
            if(filesystemError){
                error = "Cannot inspect " + entry.path().generic_string() +
                    ": " + filesystemError.message();
                return false;
            }
            fs::create_directories(target, filesystemError);
            if(filesystemError){
                error = "Cannot create directory " +
                    target.generic_string() + ": " +
                    filesystemError.message();
                return false;
            }
            continue;
        }

        if(!entry.is_regular_file(filesystemError)){
            if(filesystemError){
                error = "Cannot inspect " + entry.path().generic_string() +
                    ": " + filesystemError.message();
                return false;
            }
            continue;
        }

        fs::create_directories(target.parent_path(), filesystemError);
        if(filesystemError){
            error = "Cannot create directory " +
                target.parent_path().generic_string() + ": " +
                filesystemError.message();
            return false;
        }
        fs::copy_file(
            entry.path(),
            target,
            fs::copy_options::none,
            filesystemError
        );
        if(filesystemError){
            error = "Cannot copy " + entry.path().generic_string() +
                " to " + target.generic_string() + ": " +
                filesystemError.message();
            return false;
        }
    }

    return true;
}

} // namespace

bool validateGamePackageDestination(
    const fs::path& projectRoot,
    const fs::path& destination,
    std::string& error
){
    error.clear();
    std::error_code filesystemError;

    if(!fs::is_directory(destination, filesystemError) ||
       filesystemError){
        error = "Package destination does not exist or is not a folder: " +
            destination.generic_string();
        return false;
    }

    const fs::path normalizedProject = fs::weakly_canonical(
        projectRoot,
        filesystemError
    );
    if(filesystemError){
        error = "Cannot resolve project folder " +
            projectRoot.generic_string() + ": " +
            filesystemError.message();
        return false;
    }
    const fs::path normalizedDestination = fs::weakly_canonical(
        destination,
        filesystemError
    );
    if(filesystemError){
        error = "Cannot resolve package destination " +
            destination.generic_string() + ": " +
            filesystemError.message();
        return false;
    }

    if(pathStartsWith(normalizedDestination, normalizedProject)){
        error = "Package destination must be outside the project folder.";
        return false;
    }

    if(!fs::is_empty(normalizedDestination, filesystemError)){
        if(filesystemError){
            error = "Cannot inspect package destination " +
                destination.generic_string() + ": " +
                filesystemError.message();
        }else{
            error = "Package destination must be empty.";
        }
        return false;
    }
    if(filesystemError){
        error = "Cannot inspect package destination " +
            destination.generic_string() + ": " +
            filesystemError.message();
        return false;
    }

    return true;
}

bool packageGameBinary(
    const fs::path& projectRoot,
    const std::string& projectTarget,
    const fs::path& destination,
    std::string& error
){
    error.clear();
    std::string destinationError;
    if(!validateGamePackageDestination(
           projectRoot,
           destination,
           destinationError
       )){
        error = destinationError;
        return false;
    }

    std::error_code filesystemError;
    const fs::path sourceBin = projectRoot / "Bin";
    const fs::path sourceExecutable =
        sourceBin /
        engineg::platform::executableFileName(projectTarget);
    if(!fs::is_regular_file(sourceExecutable, filesystemError) ||
       filesystemError){
        error = "Game executable was not produced: " +
            sourceExecutable.generic_string();
        return false;
    }

    const fs::path sourceAssets = projectRoot / "Assets";
    if(!fs::is_directory(sourceAssets, filesystemError) ||
       filesystemError){
        error = "Project Assets folder does not exist: " +
            sourceAssets.generic_string();
        return false;
    }

    std::vector<fs::path> sharedLibraries;
    fs::directory_iterator binIterator(sourceBin, filesystemError);
    const fs::directory_iterator binEnd;
    if(filesystemError){
        error = "Cannot read project Bin folder " +
            sourceBin.generic_string() + ": " +
            filesystemError.message();
        return false;
    }
    for(; binIterator != binEnd;
        binIterator.increment(filesystemError)){
        if(filesystemError){
            error = "Cannot read project Bin folder " +
                sourceBin.generic_string() + ": " +
                filesystemError.message();
            return false;
        }
        if(!binIterator->is_regular_file(filesystemError) ||
           filesystemError){
            if(filesystemError){
                error = "Cannot inspect " +
                    binIterator->path().generic_string() + ": " +
                    filesystemError.message();
                return false;
            }
            continue;
        }
        if(isSharedRuntimeLibrary(
               binIterator->path(),
               projectTarget
           )){
            sharedLibraries.push_back(binIterator->path());
        }
    }
    std::sort(sharedLibraries.begin(), sharedLibraries.end());

    std::vector<fs::path> copiedFiles;
    const auto cleanup = [&](){
        std::error_code cleanupError;
        fs::remove_all(destination / "Assets", cleanupError);
        for(auto iterator = copiedFiles.rbegin();
            iterator != copiedFiles.rend();
            ++iterator){
            fs::remove(*iterator, cleanupError);
        }
    };

    const fs::path destinationExecutable =
        destination / sourceExecutable.filename();
    if(!copyRegularFile(
           sourceExecutable,
           destinationExecutable,
           error
       )){
        cleanup();
        return false;
    }
    copiedFiles.push_back(destinationExecutable);

    for(const fs::path& library : sharedLibraries){
        const fs::path destinationLibrary =
            destination / library.filename();
        if(!copyRegularFile(
               library,
               destinationLibrary,
               error
           )){
            cleanup();
            return false;
        }
        copiedFiles.push_back(destinationLibrary);
    }

    if(!copyDirectoryContents(
           sourceAssets,
           destination / "Assets",
           error
       )){
        cleanup();
        return false;
    }

    return true;
}

} // namespace editor
