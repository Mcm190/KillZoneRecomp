// OWL texconv for Linux: WIC's cubic scaler as texconv.exe uses it (see wic_cubic.h).
#include "wic_cubic.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

using namespace DirectX;

namespace OwlWicCubic {
namespace {

constexpr int kBits = 14;

struct Taps {
    std::vector<int32_t> index;   // 4 per output pixel, clamped to the image
    std::vector<int32_t> weight;  // 4 per output pixel, in 1/16384
};

double catmull_rom(double x) {
    x = std::fabs(x);
    if (x < 1) return 1.5 * x * x * x - 2.5 * x * x + 1;
    if (x < 2) return -0.5 * x * x * x + 2.5 * x * x - 4 * x + 2;
    return 0;
}

Taps make_taps(size_t n_in, size_t n_out) {
    Taps t;
    t.index.resize(n_out * 4);
    t.weight.resize(n_out * 4);
    const double s = double(n_in) / double(n_out);
    for (size_t o = 0; o < n_out; ++o) {
        const double c = (double(o) + 0.5) * s - 0.5;
        const long f = long(std::floor(c));
        for (int j = 0; j < 4; ++j) {
            const long i = f - 1 + j;
            t.index[o * 4 + j] = int32_t(std::clamp<long>(i, 0, long(n_in) - 1));
            t.weight[o * 4 + j] = int32_t(std::lround(catmull_rom(double(i) - c) * (1 << kBits)));
        }
    }
    return t;
}

inline uint8_t clamp8(int32_t v) { return uint8_t(std::clamp(v, 0, 255)); }

// Scales `channels` interleaved 8-bit channels (stride 4) of a w x h plane to nw x nh. A pass whose size
// does not change is skipped, as WIC's identity weights (1 at the centre tap) would give the same values.
void scale_plane(const uint8_t* src, size_t w, size_t h, size_t src_pitch, size_t nw, size_t nh,
                 const int* channels, int nch, uint8_t* dst, size_t dst_pitch) {
    std::vector<uint8_t> mid(nw * h * 4);
    if (nw == w) {
        for (size_t y = 0; y < h; ++y) std::memcpy(&mid[y * nw * 4], src + y * src_pitch, w * 4);
    } else {
        const Taps tx = make_taps(w, nw);
        #pragma omp parallel for schedule(static)
        for (long y = 0; y < long(h); ++y) {
            const uint8_t* row = src + size_t(y) * src_pitch;
            uint8_t* out = &mid[size_t(y) * nw * 4];
            for (size_t x = 0; x < nw; ++x) {
                const int32_t* ix = &tx.index[x * 4];
                const int32_t* wx = &tx.weight[x * 4];
                for (int k = 0; k < nch; ++k) {
                    const int c = channels[k];
                    int32_t acc = 0;
                    for (int j = 0; j < 4; ++j) acc += wx[j] * row[size_t(ix[j]) * 4 + c];
                    out[x * 4 + c] = clamp8(acc >> kBits);  // arithmetic shift: floor
                }
            }
        }
    }
    if (nh == h) {
        for (size_t y = 0; y < nh; ++y)
            for (size_t x = 0; x < nw; ++x)
                for (int k = 0; k < nch; ++k) dst[y * dst_pitch + x * 4 + channels[k]] = mid[(y * nw + x) * 4 + channels[k]];
        return;
    }
    const Taps ty = make_taps(h, nh);
    #pragma omp parallel for schedule(static)
    for (long y = 0; y < long(nh); ++y) {
        const int32_t* iy = &ty.index[size_t(y) * 4];
        const int32_t* wy = &ty.weight[size_t(y) * 4];
        uint8_t* out = dst + size_t(y) * dst_pitch;
        for (size_t x = 0; x < nw; ++x)
            for (int k = 0; k < nch; ++k) {
                const int c = channels[k];
                int32_t acc = 0;
                for (int j = 0; j < 4; ++j) acc += wy[j] * mid[(size_t(iy[j]) * nw + x) * 4 + c];
                out[x * 4 + c] = clamp8(acc >> kBits);
            }
    }
}

void scale_rgba(const Image& src, const Image& dst, bool separate_alpha) {
    const size_t w = src.width, h = src.height;
    static const int kAll[4] = {0, 1, 2, 3}, kColour[3] = {0, 1, 2}, kAlpha[1] = {3};
    if (separate_alpha) {
        scale_plane(src.pixels, w, h, src.rowPitch, dst.width, dst.height, kColour, 3, dst.pixels, dst.rowPitch);
        scale_plane(src.pixels, w, h, src.rowPitch, dst.width, dst.height, kAlpha, 1, dst.pixels, dst.rowPitch);
        return;
    }
    std::vector<uint8_t> pm(w * h * 4);
    for (size_t y = 0; y < h; ++y) {
        const uint8_t* s = src.pixels + y * src.rowPitch;
        uint8_t* d = &pm[y * w * 4];
        for (size_t x = 0; x < w; ++x) {
            const uint32_t a = s[x * 4 + 3];
            for (int c = 0; c < 3; ++c) d[x * 4 + c] = uint8_t((s[x * 4 + c] * a + 127) / 255);
            d[x * 4 + 3] = uint8_t(a);
        }
    }
    scale_plane(pm.data(), w, h, w * 4, dst.width, dst.height, kAll, 4, dst.pixels, dst.rowPitch);
    static uint32_t recip[256];
    if (!recip[1])
        for (uint32_t a = 1; a < 256; ++a) recip[a] = (255u << 15) / a;
    for (size_t y = 0; y < dst.height; ++y) {
        uint8_t* d = dst.pixels + y * dst.rowPitch;
        for (size_t x = 0; x < dst.width; ++x) {
            const uint32_t a = d[x * 4 + 3];
            for (int c = 0; c < 3; ++c) d[x * 4 + c] = uint8_t(std::min<uint32_t>(255, (d[x * 4 + c] * recip[a]) >> 15));
        }
    }
}

} // namespace

bool Handles(const Image& image, TEX_FILTER_FLAGS filter) {
    if ((filter & TEX_FILTER_MODE_MASK) != TEX_FILTER_CUBIC) return false;
    if (filter & (TEX_FILTER_SRGB | TEX_FILTER_WRAP | TEX_FILTER_MIRROR | TEX_FILTER_FORCE_NON_WIC)) return false;
    return image.format == DXGI_FORMAT_R8G8B8A8_UNORM || image.format == DXGI_FORMAT_B8G8R8A8_UNORM;
}

HRESULT Resize(const Image& src, size_t width, size_t height, bool separate_alpha, ScratchImage& out) {
    HRESULT hr = out.Initialize2D(src.format, width, height, 1, 1);
    if (FAILED(hr)) return hr;
    scale_rgba(src, *out.GetImage(0, 0, 0), separate_alpha);
    return S_OK;
}

HRESULT GenerateMipMaps(const Image& base, size_t levels, bool separate_alpha, ScratchImage& out) {
    size_t full = 1;
    for (size_t w = base.width, h = base.height; w > 1 || h > 1; w = std::max<size_t>(1, w / 2), h = std::max<size_t>(1, h / 2)) ++full;
    if (levels == 0 || levels > full) levels = full;
    HRESULT hr = out.Initialize2D(base.format, base.width, base.height, 1, levels);
    if (FAILED(hr)) return hr;
    const Image* top = out.GetImage(0, 0, 0);
    for (size_t y = 0; y < base.height; ++y)
        std::memcpy(top->pixels + y * top->rowPitch, base.pixels + y * base.rowPitch, base.width * 4);
    for (size_t level = 1; level < levels; ++level) scale_rgba(base, *out.GetImage(level, 0, 0), separate_alpha);
    return S_OK;
}

} // namespace OwlWicCubic
