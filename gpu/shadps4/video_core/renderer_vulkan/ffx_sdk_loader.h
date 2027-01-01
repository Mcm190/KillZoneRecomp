// SPDX-License-Identifier: GPL-2.0-or-later
// OWL: FSR 4.1.2 through AMD's FSR SDK 2.4 (owl-tools/research/FSR-4-1-2-CHECK.md, backlog B27).
// Finds and loads AMD's signed amd_fidelityfx_loader_vk.dll from the folder the launcher names
// (GOW3_FFX_DIR), resolves the ffx API entry points and picks the upscaler provider. No GPU work
// and no Vulkan calls here, so tests/test_ffx_sdk_loader.cpp runs it against fake DLLs. Nothing is
// downloaded here and nothing from AMD is in git: without the DLLs the result says so in plain
// words and the game keeps today's FSR 4 / FSR 3.1 path.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// AMD's header marks its functions __declspec(dllexport) on every platform. Elsewhere (Linux builds,
// where these DLLs never load) that attribute is spelled away for this include only; the file stays
// AMD's, byte for byte. The include guard keeps later ffx headers from seeing it again.
#if !defined(_WIN32) && !defined(__declspec)
#define __declspec(x)
#define OWL_FFX_NO_DECLSPEC
#endif
#include "../../../third_party/ffx-sdk/api/include/ffx_api.h"
#ifdef OWL_FFX_NO_DECLSPEC
#undef __declspec
#undef OWL_FFX_NO_DECLSPEC
#endif

namespace FfxSdk {

inline constexpr const char* LoaderName = "amd_fidelityfx_loader_vk.dll";
/// The loader finds the effect DLL beside itself (SDK 2.4 release notes).
inline constexpr const char* UpscalerName = "amd_fidelityfx_upscaler_vk.dll";

struct Api {
    PfnFfxCreateContext CreateContext{};
    PfnFfxDestroyContext DestroyContext{};
    PfnFfxConfigure Configure{};
    PfnFfxQuery Query{};
    PfnFfxDispatch Dispatch{};
};

struct Library {
    void* module{};      ///< HMODULE; null when loading failed
    Api api{};
    std::string path;    ///< the loader file that was tried
    std::string problem; ///< empty when the library is usable
    [[nodiscard]] bool Ok() const { return module && problem.empty(); }
};

/// Linux: FSR 4.1.1 as one shared library with the same five entry points (github.com/Astyyyyy/fsr4-vk,
/// GPL-3.0), which the player brings; GOW3_FFX_DIR is the file or the folder it is in.
inline constexpr const char* LinuxLibraryName = "amd_fidelityfx_upscaler_vk.so";
/// The library file `path` means (itself, or the one in that folder); empty when there is none.
std::string FindLinuxLibrary(std::string_view path);

/// The folder from GOW3_FFX_DIR, or empty: the SDK is then not looked for at all (the default).
/// GOW3_FSR412=0 also turns it off.
std::string ConfiguredFolder();

/// Loads `folder`\amd_fidelityfx_loader_vk.dll (the upscaler DLL must be beside it) and resolves
/// the five ffx entry points. On failure `problem` is a plain-language reason and the module is
/// released again.
Library Load(std::string_view folder);
void Unload(Library& library);

/// One upscaler build the SDK offers for this device ("4.1.2", "3.1.6", ...).
struct Provider {
    std::uint64_t id{};
    std::string name;
    int major{}, minor{}, patch{}; ///< parsed from the name; -1 when it has no x.y(.z)
};

/// FFX_API_QUERY_DESC_TYPE_GET_VERSIONS for the upscaler on `device` (a VkDeviceContext*).
/// Empty with `problem` set when the query fails.
std::vector<Provider> QueryProviders(const Api& api, void* device, std::string& problem);

/// The first "x.y.z" (or "x.y") in a provider name (AMD's names are not documented: "4.1.2", "FSR 4.1.2"...).
[[nodiscard]] Provider ParseName(std::uint64_t id, std::string_view name);

struct Choice {
    int index = -1;      ///< into the providers; -1: none usable
    std::string problem; ///< why none, in plain words
};
/// The newest FSR 4 (major >= 4) provider. With `allow_older` (GOW3_FFX_ANY_PROVIDER=1, a plumbing
/// test) the newest of any version. FSR 3.1.6 alone means this GPU or driver has no FSR 4: the
/// game then keeps today's path, which is known on these cards, instead of AMD's 3.1.6.
[[nodiscard]] Choice ChooseProvider(const std::vector<Provider>& providers, bool allow_older);

/// "FFX_API_RETURN_NO_PROVIDER (4): no FSR build for this GPU or driver" etc.
[[nodiscard]] std::string ReturnCodeText(ffxReturnCode_t code);

} // namespace FfxSdk
