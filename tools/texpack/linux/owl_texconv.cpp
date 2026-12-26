// OWL texconv for Linux: the subset of Microsoft's texconv (DirectXTex, MIT) that the texture pack
// builder (tools/texpack/build_pack.py) uses, on top of the same DirectXTex library. Microsoft's own
// texconv tool is Windows-only (it needs WIC and Direct3D); PNG goes through libpng here, everything
// else (DDS, BC decode, resize, mip maps, BC1/4/5 encoders) is DirectXTex's CPU code. BC7 goes to the GPU
// through Vulkan with DirectXTex's own BC7 compute shader, as texconv.exe does through DirectCompute
// (gpu_bc7.cpp); -nogpu, or no usable Vulkan GPU, uses DirectXTex's CPU BC7 encoder. -if CUBIC resizes and
// makes mip levels the way Windows' WIC does for texconv.exe (wic_cubic.cpp), so both packs have the same
// pixels; --directxtex-filter uses DirectXTex's own cubic filter instead.
//
//   owl-texconv [-nologo] [-y] [--ignore-srgb] [-f FORMAT] [-m LEVELS] [-w W] [-h H] [-if FILTER]
//               [-sepalpha] [-nogpu] [-bc u|d|q|x...] [-singleproc] [-ft dds|png] [-o DIR] FILES...
//
// Output: DIR/<input name without extension>.<dds|png>.
// Exit 1 when any file failed (the others are still written), as texconv does.

#include "DirectXTex.h"
#include "gpu_bc7.h"
#include "wic_cubic.h"

#include <png.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace DirectX;
namespace fs = std::filesystem;

namespace {

// One Vulkan device per run, made on the first BC7 texture. texconv.exe's default alpha weight is 1.0.
OwlGpuBC7::Encoder* gpu_encoder() {
    static bool tried = false;
    static OwlGpuBC7::EncoderPtr encoder;
    if (!tried) {
        tried = true;
        std::string name, why;
        encoder = OwlGpuBC7::Create(name, why);
        if (encoder) std::fprintf(stderr, "BC7 on the GPU: %s\n", name.c_str());
        else std::fprintf(stderr, "BC7 on the CPU: %s\n", why.c_str());
    }
    return encoder.get();
}

struct Options {
    bool overwrite = false, ignore_srgb = false, sepalpha = false, png_out = false, gpu = true, wic = true;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    size_t levels = 0, width = 0, height = 0;
    TEX_FILTER_FLAGS filter = TEX_FILTER_DEFAULT;
    TEX_COMPRESS_FLAGS compress = TEX_COMPRESS_PARALLEL;
    fs::path out_dir = ".";
    std::vector<std::string> files;
};

struct FormatName { const char* name; DXGI_FORMAT format; };
const FormatName kFormats[] = {
    {"BC1_UNORM", DXGI_FORMAT_BC1_UNORM},     {"BC1_UNORM_SRGB", DXGI_FORMAT_BC1_UNORM_SRGB},
    {"BC3_UNORM", DXGI_FORMAT_BC3_UNORM},     {"BC4_UNORM", DXGI_FORMAT_BC4_UNORM},
    {"BC4_SNORM", DXGI_FORMAT_BC4_SNORM},     {"BC5_UNORM", DXGI_FORMAT_BC5_UNORM},
    {"BC5_SNORM", DXGI_FORMAT_BC5_SNORM},     {"BC7_UNORM", DXGI_FORMAT_BC7_UNORM},
    {"BC7_UNORM_SRGB", DXGI_FORMAT_BC7_UNORM_SRGB}, {"R8G8B8A8_UNORM", DXGI_FORMAT_R8G8B8A8_UNORM},
    {"B8G8R8A8_UNORM", DXGI_FORMAT_B8G8R8A8_UNORM},
};

bool parse_size(const char* text, size_t& out) {
    char* end = nullptr;
    const unsigned long value = std::strtoul(text, &end, 10);
    if (!end || *end || value > 16384) return false;
    out = value;
    return true;
}

bool parse(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto value = [&](const char*& v) {
            if (i + 1 >= argc) { std::fprintf(stderr, "%s needs a value\n", a.c_str()); return false; }
            v = argv[++i];
            return true;
        };
        const char* v = nullptr;
        if (a == "-nologo") {
        } else if (a == "-nogpu") {
            o.gpu = false;
        } else if (a == "--directxtex-filter") {
            o.wic = false;  // DirectXTex's own cubic filter instead of the Windows (WIC) one
        } else if (a == "-y") {
            o.overwrite = true;
        } else if (a == "--ignore-srgb") {
            o.ignore_srgb = true;
        } else if (a == "-sepalpha") {
            o.sepalpha = true;
        } else if (a == "-singleproc") {
            o.compress &= ~TEX_COMPRESS_PARALLEL;
        } else if (a == "-f") {
            if (!value(v)) return false;
            o.format = DXGI_FORMAT_UNKNOWN;
            for (const auto& f : kFormats)
                if (!std::strcmp(f.name, v)) o.format = f.format;
            if (o.format == DXGI_FORMAT_UNKNOWN) { std::fprintf(stderr, "unsupported format %s\n", v); return false; }
        } else if (a == "-m" || a == "-w" || a == "-h") {
            if (!value(v)) return false;
            size_t& target = a == "-m" ? o.levels : a == "-w" ? o.width : o.height;
            if (!parse_size(v, target)) { std::fprintf(stderr, "bad %s value %s\n", a.c_str(), v); return false; }
        } else if (a == "-if") {
            if (!value(v)) return false;
            const std::string f = v;
            if (f == "CUBIC") o.filter = TEX_FILTER_CUBIC;
            else if (f == "LINEAR") o.filter = TEX_FILTER_LINEAR;
            else if (f == "POINT") o.filter = TEX_FILTER_POINT;
            else if (f == "BOX" || f == "FANT") o.filter = TEX_FILTER_BOX;
            else if (f == "TRIANGLE") o.filter = TEX_FILTER_TRIANGLE;
            else { std::fprintf(stderr, "unsupported filter %s\n", v); return false; }
        } else if (a == "-bc") {
            if (!value(v)) return false;
            for (const char* c = v; *c; ++c) {
                switch (*c) {
                case 'u': o.compress |= TEX_COMPRESS_UNIFORM; break;
                case 'd': o.compress |= TEX_COMPRESS_DITHER; break;
                case 'q': o.compress |= TEX_COMPRESS_BC7_QUICK; break;
                case 'x': o.compress |= TEX_COMPRESS_BC7_USE_3SUBSETS; break;
                default: std::fprintf(stderr, "unsupported -bc flag %c\n", *c); return false;
                }
            }
        } else if (a == "-ft") {
            if (!value(v)) return false;
            const std::string t = v;
            if (t == "png") o.png_out = true;
            else if (t == "dds") o.png_out = false;
            else { std::fprintf(stderr, "unsupported file type %s\n", v); return false; }
        } else if (a == "-o") {
            if (!value(v)) return false;
            o.out_dir = v;
        } else if (!a.empty() && a[0] == '-') {
            std::fprintf(stderr, "unsupported option %s\n", a.c_str());
            return false;
        } else {
            o.files.push_back(a);
        }
    }
    if (o.files.empty()) { std::fprintf(stderr, "no input files\n"); return false; }
    return true;
}

HRESULT load_png(const fs::path& path, ScratchImage& out) {
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&image, path.c_str())) return E_FAIL;
    image.format = PNG_FORMAT_RGBA;  // 8-bit, as stored: no gamma conversion (texconv --ignore-srgb)
    HRESULT hr = out.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM, image.width, image.height, 1, 1);
    if (FAILED(hr)) { png_image_free(&image); return hr; }
    const Image* dst = out.GetImage(0, 0, 0);
    if (!png_image_finish_read(&image, nullptr, dst->pixels, static_cast<png_int_32>(dst->rowPitch), nullptr))
        return E_FAIL;
    return S_OK;
}

HRESULT save_png(const Image& source, const fs::path& path) {
    ScratchImage converted;
    const Image* img = &source;
    if (source.format != DXGI_FORMAT_R8G8B8A8_UNORM) {
        HRESULT hr = Convert(source, DXGI_FORMAT_R8G8B8A8_UNORM, TEX_FILTER_DEFAULT, TEX_THRESHOLD_DEFAULT, converted);
        if (FAILED(hr)) return hr;
        img = converted.GetImage(0, 0, 0);
    }
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    image.width = static_cast<png_uint_32>(img->width);
    image.height = static_cast<png_uint_32>(img->height);
    image.format = PNG_FORMAT_RGBA;
    return png_image_write_to_file(&image, path.c_str(), 0, img->pixels, static_cast<png_int_32>(img->rowPitch),
                                   nullptr) ? S_OK : E_FAIL;
}

HRESULT convert_file(const Options& o, const fs::path& input) {
    std::string ext = input.extension().string();
    for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    ScratchImage loaded;
    TexMetadata meta{};
    HRESULT hr;
    if (ext == ".png") {
        hr = load_png(input, loaded);
    } else if (ext == ".dds") {
        hr = LoadFromDDSFile(input.wstring().c_str(), DDS_FLAGS_NONE, &meta, loaded);
    } else if (ext == ".tga") {
        hr = LoadFromTGAFile(input.wstring().c_str(), &meta, loaded);
    } else {
        std::fprintf(stderr, "%s: unsupported input type\n", input.c_str());
        return E_FAIL;
    }
    if (FAILED(hr)) return hr;
    if (o.ignore_srgb) loaded.OverrideFormat(MakeLinear(loaded.GetMetadata().format));

    // Work on the top level of the first image only (the pack builder's inputs are 2D textures).
    ScratchImage work;
    const Image* top = loaded.GetImage(0, 0, 0);
    if (IsCompressed(top->format)) {
        hr = Decompress(*top, DXGI_FORMAT_UNKNOWN, work);
        if (FAILED(hr)) return hr;
        top = work.GetImage(0, 0, 0);
    }
    const TEX_FILTER_FLAGS filter = o.filter | (o.sepalpha ? TEX_FILTER_SEPARATE_ALPHA : TEX_FILTER_DEFAULT);
    ScratchImage resized;
    const size_t w = o.width ? o.width : top->width, h = o.height ? o.height : top->height;
    if (w != top->width || h != top->height) {
        hr = (o.wic && OwlWicCubic::Handles(*top, filter)) ? OwlWicCubic::Resize(*top, w, h, o.sepalpha, resized)
                                                           : Resize(*top, w, h, filter, resized);
        if (FAILED(hr)) return hr;
        top = resized.GetImage(0, 0, 0);
    }
    ScratchImage mips;
    const Image* images = top;
    size_t count = 1;
    TexMetadata out_meta{};
    out_meta.width = top->width; out_meta.height = top->height; out_meta.depth = 1;
    out_meta.arraySize = 1; out_meta.mipLevels = 1; out_meta.format = top->format;
    out_meta.dimension = TEX_DIMENSION_TEXTURE2D;
    if (o.levels != 1 && !o.png_out) {
        hr = (o.wic && OwlWicCubic::Handles(*top, filter)) ? OwlWicCubic::GenerateMipMaps(*top, o.levels, o.sepalpha, mips)
                                                           : GenerateMipMaps(*top, filter, o.levels, mips);
        if (FAILED(hr)) return hr;
        images = mips.GetImages(); count = mips.GetImageCount(); out_meta = mips.GetMetadata();
    }

    const fs::path output = o.out_dir / (input.stem().string() + (o.png_out ? ".png" : ".dds"));
    if (!o.overwrite && fs::exists(output)) {
        std::fprintf(stderr, "%s exists (use -y)\n", output.c_str());
        return E_FAIL;
    }
    if (o.png_out) return save_png(*images, output);

    ScratchImage final_image;
    const DXGI_FORMAT target = o.format == DXGI_FORMAT_UNKNOWN ? out_meta.format : o.format;
    if (target != out_meta.format) {
        OwlGpuBC7::Encoder* gpu = (target == DXGI_FORMAT_BC7_UNORM && o.gpu) ? gpu_encoder() : nullptr;
        hr = gpu ? OwlGpuBC7::Compress(*gpu, images, count, out_meta, o.compress, 1.0f, final_image)
            : IsCompressed(target)
            ? Compress(images, count, out_meta, target, o.compress, TEX_THRESHOLD_DEFAULT, final_image)
            : Convert(images, count, out_meta, target, TEX_FILTER_DEFAULT, TEX_THRESHOLD_DEFAULT, final_image);
        if (FAILED(hr)) return hr;
        images = final_image.GetImages(); count = final_image.GetImageCount(); out_meta = final_image.GetMetadata();
    }
    return SaveToDDSFile(images, count, out_meta, DDS_FLAGS_NONE, output.wstring().c_str());
}

} // namespace

int main(int argc, char** argv) {
    Options o;
    if (!parse(argc, argv, o)) return 2;
    std::error_code ec;
    fs::create_directories(o.out_dir, ec);
    int failed = 0;
    for (const auto& file : o.files) {
        const HRESULT hr = convert_file(o, file);
        if (FAILED(hr)) {
            std::fprintf(stderr, "FAILED %s (%08X)\n", file.c_str(), static_cast<unsigned>(hr));
            ++failed;
        } else {
            std::printf("writing %s\n", file.c_str());
        }
    }
    return failed ? 1 : 0;
}
