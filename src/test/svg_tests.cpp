#include <engine/objects/properties/SvgRasterizer.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

int failureCount = 0;

void check(bool condition, const char* expression, int line){
    if(!condition){
        std::fprintf(stderr, "svg_tests:%d: check failed: %s\n", line, expression);
        ++failureCount;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

} // namespace

int main(){
    namespace fs = std::filesystem;
    const fs::path root =
        fs::temp_directory_path() / "engineg_svg_tests";
    std::error_code error;
    fs::create_directories(root, error);

    const fs::path validPath = root / "valid.svg";
    {
        std::ofstream file(validPath, std::ios::binary);
        file << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"32\" height=\"16\" "
                "viewBox=\"0 0 32 16\"><rect x=\"0\" y=\"0\" width=\"32\" "
                "height=\"16\" fill=\"#ff8800\"/></svg>";
    }
    const fs::path brokenPath = root / "broken.svg";
    {
        std::ofstream file(brokenPath, std::ios::binary);
        file << "not an svg document";
    }

    CHECK(validateSvgFile(validPath.u8string()));
    CHECK(!validateSvgFile(brokenPath.u8string()));
    CHECK(!validateSvgFile(validPath.u8string() + ".missing"));

    std::vector<std::uint8_t> rgba;
    int width = 0;
    int height = 0;
    std::string message;
    CHECK(rasterizeSvgFile(validPath.u8string(), rgba, width, height, 1024, &message));
    CHECK(width == 1024);
    CHECK(height == 512);
    CHECK(rgba.size() == static_cast<std::size_t>(width) * height * 4);
    CHECK(!rgba.empty() && rgba[3] > 0);

    CHECK(!rasterizeSvgFile(
        brokenPath.u8string(), rgba, width, height, 1024, &message
    ));
    CHECK(width == 0 && height == 0 && rgba.empty());

    fs::remove_all(root, error);

    if(failureCount != 0){
        std::fprintf(stderr, "svg_tests: %d check(s) failed\n", failureCount);
        return 1;
    }
    std::printf("svg_tests: all checks passed\n");
    return 0;
}
