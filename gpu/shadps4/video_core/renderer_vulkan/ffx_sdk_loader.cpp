// SPDX-License-Identifier: GPL-2.0-or-later
// OWL: AMD FSR SDK 2.4 loader (ffx_sdk_loader.h).

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <type_traits>

#include "video_core/renderer_vulkan/ffx_sdk_loader.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace FfxSdk {

std::string ConfiguredFolder() {
    const char* off = std::getenv("GOW3_FSR412");
    if (off && off[0] == '0') {
        return {};
    }
    const char* folder = std::getenv("GOW3_FFX_DIR");
    return folder ? std::string{folder} : std::string{};
}

std::string FindLinuxLibrary(std::string_view path) {
    if (path.empty()) {
        return {};
    }
    std::error_code error;
    const std::filesystem::path given{path};
    if (std::filesystem::is_regular_file(given, error)) {
        return std::filesystem::absolute(given, error).string();
    }
    for (const char* name : {LinuxLibraryName, "libamd_fidelityfx_upscaler_vk.so"}) {
        if (std::filesystem::is_regular_file(given / name, error)) {
            return std::filesystem::absolute(given / name, error).string();
        }
    }
    return {};
}

Provider ParseName(std::uint64_t id, std::string_view name) {
    Provider p{id, std::string{name}, -1, -1, -1};
    for (std::size_t i = 0; i < name.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(name[i]))) {
            continue;
        }
        int parts[3] = {0, 0, 0};
        std::size_t at = i;
        int count = 0;
        while (count < 3 && at < name.size() && std::isdigit(static_cast<unsigned char>(name[at]))) {
            int value = 0;
            while (at < name.size() && std::isdigit(static_cast<unsigned char>(name[at]))) {
                value = std::min(value * 10 + (name[at] - '0'), 1'000'000);
                ++at;
            }
            parts[count++] = value;
            if (count < 3 && at + 1 < name.size() && name[at] == '.' &&
                std::isdigit(static_cast<unsigned char>(name[at + 1]))) {
                ++at;
            } else {
                break;
            }
        }
        if (count >= 2) { // "4.1" counts as 4.1.0
            p.major = parts[0];
            p.minor = parts[1];
            p.patch = parts[2];
            return p;
        }
        i = at; // "FSR4_Int8 4.1.2": the 4 of FSR4 has no dots, look further
    }
    return p;
}

namespace {
bool Newer(const Provider& a, const Provider& b) {
    if (a.major != b.major) return a.major > b.major;
    if (a.minor != b.minor) return a.minor > b.minor;
    return a.patch > b.patch;
}

std::string Names(const std::vector<Provider>& providers) {
    std::string text;
    for (const Provider& p : providers) {
        text += text.empty() ? p.name : ", " + p.name;
    }
    return text;
}
} // namespace

Choice ChooseProvider(const std::vector<Provider>& providers, bool allow_older) {
    Choice choice;
    for (std::size_t i = 0; i < providers.size(); ++i) {
        const Provider& p = providers[i];
        if (p.major < 0 || (!allow_older && p.major < 4)) {
            continue;
        }
        // On a tie the SDK's own order (first listed) wins.
        if (choice.index < 0 || Newer(p, providers[std::size_t(choice.index)])) {
            choice.index = int(i);
        }
    }
    if (choice.index >= 0) {
        return choice;
    }
    if (providers.empty()) {
        choice.problem = "AMD's SDK offers no FSR build for this graphics card or driver";
    } else {
        choice.problem = "AMD's SDK offers only " + Names(providers) +
                         " here, no FSR 4 (it needs a Radeon RX 6000 or newer and a recent AMD driver)";
    }
    return choice;
}

std::vector<Provider> QueryProviders(const Api& api, void* device, std::string& problem) {
    std::vector<Provider> providers;
    if (!api.Query) {
        problem = "the SDK is not loaded";
        return providers;
    }
    ffxQueryDescGetVersions query{};
    query.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
    query.createDescType = FFX_API_MAKE_EFFECT_SUB_ID(FFX_API_EFFECT_ID_UPSCALE, 0x00);
    query.device = device;
    std::uint64_t count = 0;
    query.outputCount = &count;
    // AMD's samples query with no context: first the count, then the ids and names.
    if (const ffxReturnCode_t code = api.Query(nullptr, &query.header); code != FFX_API_RETURN_OK) {
        problem = "the SDK could not list its FSR builds: " + ReturnCodeText(code);
        return providers;
    }
    count = std::min<std::uint64_t>(count, 64);
    if (count == 0) {
        return providers;
    }
    std::vector<std::uint64_t> ids(count);
    std::vector<const char*> names(count, nullptr);
    query.versionIds = ids.data();
    query.versionNames = names.data();
    if (const ffxReturnCode_t code = api.Query(nullptr, &query.header); code != FFX_API_RETURN_OK) {
        problem = "the SDK could not list its FSR builds: " + ReturnCodeText(code);
        return providers;
    }
    count = std::min<std::uint64_t>(count, ids.size());
    for (std::uint64_t i = 0; i < count; ++i) {
        providers.push_back(ParseName(ids[i], names[i] ? names[i] : ""));
    }
    return providers;
}

std::string ReturnCodeText(ffxReturnCode_t code) {
    const char* name = "unknown";
    const char* meaning = "an unknown error";
    switch (code) {
    case FFX_API_RETURN_OK: name = "FFX_API_RETURN_OK"; meaning = "no error"; break;
    case FFX_API_RETURN_ERROR: name = "FFX_API_RETURN_ERROR"; meaning = "an error AMD's SDK does not name"; break;
    case FFX_API_RETURN_ERROR_UNKNOWN_DESCTYPE:
        name = "FFX_API_RETURN_ERROR_UNKNOWN_DESCTYPE";
        meaning = "the SDK did not recognise a request (OWL bug or a different SDK version)";
        break;
    case FFX_API_RETURN_ERROR_RUNTIME_ERROR:
        name = "FFX_API_RETURN_ERROR_RUNTIME_ERROR";
        meaning = "Vulkan or the driver refused (an old driver or a missing Vulkan feature)";
        break;
    case FFX_API_RETURN_NO_PROVIDER:
        name = "FFX_API_RETURN_NO_PROVIDER";
        meaning = "no FSR build for this graphics card or driver";
        break;
    case FFX_API_RETURN_ERROR_MEMORY: name = "FFX_API_RETURN_ERROR_MEMORY"; meaning = "out of memory"; break;
    case FFX_API_RETURN_ERROR_PARAMETER:
        name = "FFX_API_RETURN_ERROR_PARAMETER";
        meaning = "an input the SDK refused (OWL bug)";
        break;
    case FFX_API_RETURN_PROVIDER_NO_SUPPORT_NEW_DESCTYPE:
        name = "FFX_API_RETURN_PROVIDER_NO_SUPPORT_NEW_DESCTYPE";
        meaning = "the FSR build is older than the request (update the AMD driver)";
        break;
    default: break;
    }
    char text[192];
    std::snprintf(text, sizeof(text), "%s (%u): %s", name, unsigned(code), meaning);
    return text;
}

#ifdef _WIN32

namespace {
std::filesystem::path FromUtf8(std::string_view text) {
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
    std::wstring wide(std::size_t(std::max(length, 0)), L'\0');
    if (length > 0) {
        MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), wide.data(), length);
    }
    return std::filesystem::path{wide};
}
} // namespace

Library Load(std::string_view folder) {
    Library library;
    if (folder.empty()) {
        library.problem = "no AMD FSR SDK folder is set (the launcher downloads it)";
        return library;
    }
    const std::filesystem::path dir = FromUtf8(folder);
    library.path = std::string{folder} + "\\" + LoaderName;
    std::error_code error;
    if (!std::filesystem::is_directory(dir, error)) {
        library.problem = "the AMD FSR SDK folder does not exist";
        return library;
    }
    if (!std::filesystem::is_regular_file(dir / LoaderName, error)) {
        library.problem = std::string{LoaderName} + " is not in the AMD FSR SDK folder";
        return library;
    }
    if (!std::filesystem::is_regular_file(dir / UpscalerName, error)) {
        library.problem = std::string{UpscalerName} + " is not in the AMD FSR SDK folder";
        return library;
    }
    // Its own folder first (LOAD_WITH_ALTERED_SEARCH_PATH needs a full path): the loader looks
    // for the upscaler DLL beside itself.
    const std::filesystem::path file = dir / LoaderName;
    const auto absolute = std::filesystem::absolute(file, error);
    HMODULE module = LoadLibraryExW((error ? file : absolute).c_str(), nullptr,
                                    LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module) {
        char text[128];
        std::snprintf(text, sizeof(text), "%s could not be loaded (Windows error %lu)", LoaderName,
                      GetLastError());
        library.problem = text;
        return library;
    }
    library.module = module;
    std::string missing;
    const auto resolve = [&](auto& target, const char* name) {
        target = reinterpret_cast<std::remove_reference_t<decltype(target)>>(
            reinterpret_cast<void*>(GetProcAddress(module, name)));
        if (!target) {
            missing += missing.empty() ? name : std::string{", "} + name;
        }
    };
    Api& api = library.api;
    resolve(api.CreateContext, "ffxCreateContext");
    resolve(api.DestroyContext, "ffxDestroyContext");
    resolve(api.Configure, "ffxConfigure");
    resolve(api.Query, "ffxQuery");
    resolve(api.Dispatch, "ffxDispatch");
    if (!missing.empty()) {
        library.problem = std::string{LoaderName} + " is not AMD's ffx API loader (missing " + missing + ")";
        Unload(library);
        return library;
    }
    return library;
}

void Unload(Library& library) {
    if (library.module) {
        FreeLibrary(static_cast<HMODULE>(library.module));
        library.module = nullptr;
    }
    library.api = {};
}

#else

Library Load(std::string_view folder) {
    Library library;
    if (folder.empty()) {
        library.problem = "no FSR 4 library is set (the launcher asks where it is)";
        return library;
    }
    const std::string file = FindLinuxLibrary(folder);
    library.path = file.empty() ? std::string{folder} : file;
    if (file.empty()) {
        library.problem = std::string{LinuxLibraryName} + " is not in the FSR 4 library's folder";
        return library;
    }
    // Its own symbols only: the game's FSR libraries have names in common with it.
    void* module = dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!module) {
        const char* reason = dlerror();
        library.problem = std::string{"the FSR 4 library could not be loaded ("} + (reason ? reason : "?") + ")";
        return library;
    }
    library.module = module;
    std::string missing;
    const auto resolve = [&](auto& target, const char* name) {
        target = reinterpret_cast<std::remove_reference_t<decltype(target)>>(dlsym(module, name));
        if (!target) {
            missing += missing.empty() ? name : std::string{", "} + name;
        }
    };
    Api& api = library.api;
    resolve(api.CreateContext, "ffxCreateContext");
    resolve(api.DestroyContext, "ffxDestroyContext");
    resolve(api.Configure, "ffxConfigure");
    resolve(api.Query, "ffxQuery");
    resolve(api.Dispatch, "ffxDispatch");
    if (!missing.empty()) {
        library.problem = "the file is not an FSR 4 library (no " + missing + " in it)";
        Unload(library);
    }
    return library;
}

void Unload(Library& library) {
    if (library.module) {
        dlclose(library.module);
        library.module = nullptr;
    }
    library.api = {};
}

#endif

} // namespace FfxSdk
