#include "editor/build/GamePackager.hpp"
#include "editor/Strings.hpp"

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
        error = Strings::format(
            "engineg.package.error.cannot_copy",
            source.generic_string(),
            target.generic_string(),
            filesystemError.message()
        );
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
        error = Strings::format(
            "engineg.package.error.cannot_create_directory",
            destination.generic_string(),
            filesystemError.message()
        );
        return false;
    }

    fs::recursive_directory_iterator iterator(
        source,
        filesystemError
    );
    const fs::recursive_directory_iterator end;
    if(filesystemError){
        error = Strings::format(
            "engineg.package.error.cannot_read_directory",
            source.generic_string(),
            filesystemError.message()
        );
        return false;
    }

    for(; iterator != end; iterator.increment(filesystemError)){
        if(filesystemError){
            error = Strings::format(
                "engineg.package.error.cannot_read",
                source.generic_string(),
                filesystemError.message()
            );
            return false;
        }

        const fs::directory_entry& entry = *iterator;
        const fs::path relative = fs::relative(
            entry.path(),
            source,
            filesystemError
        );
        if(filesystemError){
            error = Strings::format(
                "engineg.package.error.cannot_resolve",
                entry.path().generic_string(),
                filesystemError.message()
            );
            return false;
        }
        const fs::path target = destination / relative;

        if(entry.is_directory(filesystemError)){
            if(filesystemError){
                error = Strings::format(
                    "engineg.package.error.cannot_inspect",
                    entry.path().generic_string(),
                    filesystemError.message()
                );
                return false;
            }
            fs::create_directories(target, filesystemError);
            if(filesystemError){
                error = Strings::format(
                    "engineg.package.error.cannot_create_directory",
                    target.generic_string(),
                    filesystemError.message()
                );
                return false;
            }
            continue;
        }

        if(!entry.is_regular_file(filesystemError)){
            if(filesystemError){
                error = Strings::format(
                    "engineg.package.error.cannot_inspect",
                    entry.path().generic_string(),
                    filesystemError.message()
                );
                return false;
            }
            continue;
        }

        fs::create_directories(target.parent_path(), filesystemError);
        if(filesystemError){
            error = Strings::format(
                "engineg.package.error.cannot_create_directory",
                target.parent_path().generic_string(),
                filesystemError.message()
            );
            return false;
        }
        fs::copy_file(
            entry.path(),
            target,
            fs::copy_options::none,
            filesystemError
        );
        if(filesystemError){
            error = Strings::format(
                "engineg.package.error.cannot_copy",
                entry.path().generic_string(),
                target.generic_string(),
                filesystemError.message()
            );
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
        error = Strings::format(
            "engineg.package.error.destination_missing",
            destination.generic_string()
        );
        return false;
    }

    const fs::path normalizedProject = fs::weakly_canonical(
        projectRoot,
        filesystemError
    );
    if(filesystemError){
        error = Strings::format(
            "engineg.package.error.resolve_project",
            projectRoot.generic_string(),
            filesystemError.message()
        );
        return false;
    }
    const fs::path normalizedDestination = fs::weakly_canonical(
        destination,
        filesystemError
    );
    if(filesystemError){
        error = Strings::format(
            "engineg.package.error.resolve_destination",
            destination.generic_string(),
            filesystemError.message()
        );
        return false;
    }

    if(pathStartsWith(normalizedDestination, normalizedProject)){
        error = Strings::getString(
            "engineg.package.error.destination_inside_project"
        );
        return false;
    }

    if(!fs::is_empty(normalizedDestination, filesystemError)){
        if(filesystemError){
            error = Strings::format(
                "engineg.package.error.inspect_destination",
                destination.generic_string(),
                filesystemError.message()
            );
        }else{
            error = Strings::getString(
                "engineg.package.error.destination_not_empty"
            );
        }
        return false;
    }
    if(filesystemError){
        error = Strings::format(
            "engineg.package.error.inspect_destination",
            destination.generic_string(),
            filesystemError.message()
        );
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
        error = Strings::format(
            "engineg.package.error.executable_missing",
            sourceExecutable.generic_string()
        );
        return false;
    }

    const fs::path sourceAssets = projectRoot / "Assets";
    if(!fs::is_directory(sourceAssets, filesystemError) ||
       filesystemError){
        error = Strings::format(
            "engineg.package.error.assets_missing",
            sourceAssets.generic_string()
        );
        return false;
    }

    std::vector<fs::path> sharedLibraries;
    fs::directory_iterator binIterator(sourceBin, filesystemError);
    const fs::directory_iterator binEnd;
    if(filesystemError){
        error = Strings::format(
            "engineg.package.error.read_bin",
            sourceBin.generic_string(),
            filesystemError.message()
        );
        return false;
    }
    for(; binIterator != binEnd;
        binIterator.increment(filesystemError)){
        if(filesystemError){
            error = Strings::format(
                "engineg.package.error.read_bin",
                sourceBin.generic_string(),
                filesystemError.message()
            );
            return false;
        }
        if(!binIterator->is_regular_file(filesystemError) ||
           filesystemError){
            if(filesystemError){
                error = Strings::format(
                    "engineg.package.error.cannot_inspect",
                    binIterator->path().generic_string(),
                    filesystemError.message()
                );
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
