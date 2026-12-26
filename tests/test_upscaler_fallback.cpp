// gow3 (issue #18): the upscaler fallback's decisions and its note file. No GPU.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "video_core/renderer_vulkan/upscaler_fallback.h"

using namespace Vulkan::UpscalerFallback;

int main() {
    uint32_t w = 0, h = 0;
    assert(SmallerScene(3840, 2160, w, h) && w == 2560 && h == 1440);
    assert(SmallerScene(3200, 1800, w, h) && w == 2560 && h == 1440);
    assert(SmallerScene(2560, 1440, w, h) && w == 1920 && h == 1080);
    assert(!SmallerScene(1920, 1080, w, h));
    assert(!SmallerScene(1280, 720, w, h));

    // The simulated failure: FSR 3 context creation fails at 4K.
    assert(OnContextFailure(true, 3840, 2160, false) == Action::MarkSmallerScene);
    assert(OnContextFailure(false, 3840, 2160, false) == Action::Continue);  // switch off: as before
    assert(OnContextFailure(true, 3840, 2160, true) == Action::Continue);    // written once per session
    assert(OnContextFailure(true, 1920, 1080, false) == Action::Continue);   // nothing smaller to ask for

    const std::string text = MarkerJson(3840, 2160, 2560, 1440, "why");
    assert(text == "{\"from\": \"3840x2160\", \"scene\": \"2560x1440\", \"budget\": \"auto\", \"why\": \"why\"}\n");
    assert(MarkerJson(3840, 2160, 2560, 1440, "why", "6144").find("\"budget\": \"6144\"") != std::string::npos);
    // The budget as the note records it: digits only, anything else (unset, empty, "auto", junk) is "auto".
    assert(BudgetText(nullptr) == "auto" && BudgetText("") == "auto" && BudgetText("auto") == "auto");
    assert(BudgetText("6144") == "6144" && BudgetText("61x4") == "auto" && BudgetText("\"") == "auto");

    // The note lands in the folder it is given, and only where there is a folder.
    assert(!WriteMarker(nullptr, 3840, 2160, "x") && !WriteMarker("", 3840, 2160, "x"));
    assert(!WriteMarker(".", 1920, 1080, "x"));
    const char* dir = std::getenv("TEMP");
    if (dir) {
        assert(WriteMarker(dir, 3840, 2160, "upscaler context creation failed"));
        std::string path = std::string(dir) + "/scene_fallback.json";
        std::FILE* f = std::fopen(path.c_str(), "rb");
        assert(f);
        char buf[256] = {};
        const size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
        std::fclose(f);
        assert(std::string(buf, n).find("\"scene\": \"2560x1440\"") != std::string::npos);
        std::remove(path.c_str());
    }
    std::puts("upscaler-fallback-test: ok");
    return 0;
}
