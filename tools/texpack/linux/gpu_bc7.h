// OWL texconv for Linux: BC7 on the GPU through Vulkan, with DirectXTex's own BC7 compute shader (MIT,
// the one texconv.exe runs through DirectCompute on Windows), driven the way DirectXTex's
// BCDirectCompute.cpp drives it: the same passes, constants and mode choice.
#pragma once

#include "DirectXTex.h"

#include <memory>
#include <string>

namespace OwlGpuBC7 {

class Encoder;

struct EncoderDeleter { void operator()(Encoder*) const; };
using EncoderPtr = std::unique_ptr<Encoder, EncoderDeleter>;

// nullptr when there is no Vulkan loader or no usable GPU (why: in `why`).
EncoderPtr Create(std::string& device_name, std::string& why);

// Like DirectX::Compress to BC7_UNORM (flags: TEX_COMPRESS_BC7_QUICK / _USE_3SUBSETS as there).
HRESULT Compress(Encoder& encoder, const DirectX::Image* images, size_t count, const DirectX::TexMetadata& meta,
                 DirectX::TEX_COMPRESS_FLAGS flags, float alpha_weight, DirectX::ScratchImage& out);

} // namespace OwlGpuBC7
