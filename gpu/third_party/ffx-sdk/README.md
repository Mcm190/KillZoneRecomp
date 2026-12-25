# AMD FidelityFX SDK 2.4.0 API headers (FSR 4.1.2, OWL backlog B27)

Copied byte for byte (CRLF kept) from AMD's
[FidelityFX-SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) tag `v2.4.0`,
commit `7539ae8b6568ad29ed78a753404351daf3b5cca7`, folder `Kits/FidelityFX/`:

| Here | AMD's path |
| --- | --- |
| `api/include/ffx_api.h` | `Kits/FidelityFX/api/include/ffx_api.h` |
| `api/include/ffx_api_types.h` | `Kits/FidelityFX/api/include/ffx_api_types.h` |
| `api/include/vk/ffx_api_vk.h` | `Kits/FidelityFX/api/include/vk/ffx_api_vk.h` |
| `upscalers/include/ffx_upscale.h` | `Kits/FidelityFX/upscalers/include/ffx_upscale.h` |

AMD's `Kits/FidelityFX/docs/license.md` of that tag lists these headers under its MIT licence
(Copyright (C) 2026 Advanced Micro Devices, Inc.); the notice is at the top of each file.

**No AMD binaries are here.** OWL's game loads AMD's signed `amd_fidelityfx_loader_vk.dll` and
`amd_fidelityfx_upscaler_vk.dll` at run time from `GOW3_FFX_DIR`
(`gpu/shadps4/video_core/renderer_vulkan/ffx_sdk_loader.cpp`). The launcher downloads them unchanged
from the same commit, checks their SHA-256 and keeps AMD's licence text beside them
(`launcher/kzsf_ffx.py`). OWL does not modify, decompile or redistribute them.
