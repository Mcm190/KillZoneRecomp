// SPDX-License-Identifier: GPL-2.0-or-later
// OWL: the AMD FSR SDK loader (gpu/shadps4/video_core/renderer_vulkan/ffx_sdk_loader.cpp) without
// a GPU or AMD's DLLs: the switches, the plain-language reasons, the export check and the version
// query against fake DLLs (tests/fake_ffx_loader.c), the provider choice and the fallback to
// today's path.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "video_core/renderer_vulkan/ffx_sdk_loader.h"
#include "gow3_settings.h"

#define setenv(name, value) _putenv_s(name, value)

static bool Contains(const std::string& text, const char* part) {
    return text.find(part) != std::string::npos;
}

// The loader refuses a folder without the effect DLL beside it: a stand-in file is enough here.
static void PutUpscaler(const std::string& folder) {
    std::ofstream(std::filesystem::path{folder} / FfxSdk::UpscalerName, std::ios::binary) << "stand-in";
}

int main() {
    using namespace FfxSdk;
    const std::string fakes = FAKE_FFX_DIR;

    // Off unless the launcher names a folder (the default launch stays as it was).
    setenv("GOW3_FSR412", "");
    setenv("GOW3_FFX_DIR", "");
    assert(ConfiguredFolder().empty());
    setenv("GOW3_FFX_DIR", "C:\\somewhere");
    assert(ConfiguredFolder() == "C:\\somewhere");
    setenv("GOW3_FSR412", "0");
    assert(ConfiguredFolder().empty());
    setenv("GOW3_FSR412", "");

    // Plain reasons for every way of not finding it.
    Library none = Load("");
    assert(!none.Ok() && Contains(none.problem, "no AMD FSR SDK folder"));
    Library absent = Load(fakes + "/does-not-exist");
    assert(!absent.Ok() && Contains(absent.problem, "does not exist"));
    Library empty = Load(fakes); // the folder exists, the DLLs are one level down
    assert(!empty.Ok() && Contains(empty.problem, "amd_fidelityfx_loader_vk.dll is not in"));
    std::filesystem::remove(std::filesystem::path{fakes + "/full"} / UpscalerName);
    Library alone = Load(fakes + "/full"); // the loader without the upscaler DLL beside it
    std::printf("alone: %s\n", alone.problem.c_str());
    assert(!alone.Ok() && !alone.module && Contains(alone.problem, "amd_fidelityfx_upscaler_vk.dll is not in"));
    for (const char* variant : {"full", "old", "noexport", "noquery"}) {
        PutUpscaler(fakes + "/" + variant);
    }

    // Not AMD's loader: refused, released again.
    Library noexport = Load(fakes + "/noexport");
    std::printf("noexport: %s\n", noexport.problem.c_str());
    assert(!noexport.Ok() && !noexport.module && Contains(noexport.problem, "missing ffxDispatch"));

    // Complete: every entry point resolved; the SDK lists 3.1.6 and 4.1.2: OWL takes 4.1.2.
    Library full = Load(fakes + "/full");
    std::printf("full: '%s'\n", full.problem.c_str());
    assert(full.Ok() && full.api.CreateContext && full.api.DestroyContext && full.api.Configure &&
           full.api.Query && full.api.Dispatch);
    int device = 0; // stands for the VkDeviceContext
    std::string problem;
    auto providers = QueryProviders(full.api, &device, problem);
    assert(problem.empty() && providers.size() == 2);
    assert(providers[0].name == "3.1.6" && providers[1].name == "4.1.2" && providers[1].id == 0x412);
    Choice choice = ChooseProvider(providers, false);
    assert(choice.index == 1 && choice.problem.empty());
    // The fake refuses the context as a card without a provider would; the reason is readable.
    void* context = nullptr;
    assert(full.api.CreateContext(&context, nullptr, nullptr) == FFX_API_RETURN_NO_PROVIDER);
    assert(Contains(ReturnCodeText(FFX_API_RETURN_NO_PROVIDER), "FFX_API_RETURN_NO_PROVIDER (4)") &&
           Contains(ReturnCodeText(FFX_API_RETURN_NO_PROVIDER), "no FSR build for this graphics card"));
    assert(Contains(ReturnCodeText(99), "unknown (99)"));
    Unload(full);
    assert(!full.module && !full.api.Query);

    // Only FSR 3.1.6 (no FSR 4 on this card or driver): not taken, unless asked for a plumbing test.
    Library old = Load(fakes + "/old");
    assert(old.Ok());
    providers = QueryProviders(old.api, &device, problem);
    assert(problem.empty() && providers.size() == 1);
    choice = ChooseProvider(providers, false);
    std::printf("old: %s\n", choice.problem.c_str());
    assert(choice.index == -1 && Contains(choice.problem, "only 3.1.6") && Contains(choice.problem, "no FSR 4"));
    assert(ChooseProvider(providers, true).index == 0);
    Unload(old);

    // The version query fails: a reason, no providers.
    Library noquery = Load(fakes + "/noquery");
    assert(noquery.Ok());
    providers = QueryProviders(noquery.api, &device, problem);
    std::printf("noquery: %s\n", problem.c_str());
    assert(providers.empty() && Contains(problem, "could not list its FSR builds") &&
           Contains(problem, "FFX_API_RETURN_ERROR (1)"));
    Unload(noquery);
    problem.clear();
    assert(QueryProviders(Api{}, &device, problem).empty() && Contains(problem, "not loaded"));

    // Names: AMD does not document their form; the first x.y(.z) counts.
    const auto parsed = [](const char* name) {
        const Provider p = ParseName(0, name);
        return std::to_string(p.major) + "." + std::to_string(p.minor) + "." + std::to_string(p.patch);
    };
    assert(parsed("4.1.2") == "4.1.2");
    assert(parsed("FSR 4.1.2") == "4.1.2");
    assert(parsed("FSR4_Int8 4.1.2") == "4.1.2");
    assert(parsed("FSR 4.1") == "4.1.0");
    assert(parsed("3.1.6 (analytical)") == "3.1.6");
    assert(parsed("upscaler") == "-1.-1.-1");
    assert(parsed("") == "-1.-1.-1");
    // The newest FSR 4, whatever the order; unparsable names never win.
    std::vector<Provider> mixed = {ParseName(1, "4.1.2"), ParseName(2, "weird"), ParseName(3, "4.2.0"),
                                   ParseName(4, "3.1.6")};
    assert(ChooseProvider(mixed, false).index == 2 && ChooseProvider(mixed, true).index == 2);
    assert(ChooseProvider({}, false).index == -1 &&
           Contains(ChooseProvider({}, false).problem, "offers no FSR build"));

    // When FSR 4.1.2 (AMD SDK) cannot run: FSR 4 v07 where the card runs it, else FSR 3.1.
    assert(Gow3Settings::Fsr412Fallback(true) == Gow3Settings::UpscalerFsr4);
    assert(Gow3Settings::Fsr412Fallback(false) == Gow3Settings::UpscalerFsr3);
    assert(Gow3Settings::IsFsr4(Gow3Settings::UpscalerFsr412));

    std::printf("ffx-sdk-loader-test: PASS\n");
    return 0;
}
