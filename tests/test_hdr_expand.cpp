// SPDX-License-Identifier: GPL-2.0-or-later
// The HDR expansion of frame generation with HDR output (post_process.frag, hdr mode 3).
//   test_hdr_expand                      anchors and properties of the CPU reference
//   test_hdr_expand --check <dir> <index> <paper_white> <peak> <boost> [tolerance]
//        compares the dumps GOW3_FRAME_DUMP_TRIGGER wrote (fgsdr, fghudless, output, fggen,
//        fggenhdr; 10-bit A2B10G10R10 for the HDR ones) with the reference, sample by sample.
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "gow3_hdr_expand.h"

namespace H = Gow3HdrExpand;

static bool Near(double a, double b, double eps) {
    return std::fabs(a - b) <= eps;
}

static void SelfTest() {
    // Black is PQ(0) (about 0) and SDR white at paper white 200 nits is the PQ code of 200 nits for all
    // three channels (BT.709 white is BT.2020 white), about 0.5788 (203 nits is 0.5807).
    const H::Rgb black = H::Expand({0, 0, 0}, 200, 200);
    assert(Near(black[0], 0.0, 1e-5)); // PQ(0) is 7e-7, not 0
    const H::Rgb white = H::Expand({1, 1, 1}, 200, 200);
    assert(Near(white[0], H::PqEncode(200.0), 1e-9) && Near(white[0], white[1], 1e-6) &&
           Near(white[1], white[2], 1e-6));
    assert(Near(H::PqEncode(203.0), 0.5807, 2e-4) && Near(H::PqEncode(1000.0), 0.7518, 2e-4) &&
           Near(H::PqEncode(10000.0), 1.0, 1e-9));
    // The boost raises highlights only: mid grey is the same with and without it, white goes to the peak.
    const H::Rgb mid_plain = H::Expand({0.5, 0.5, 0.5}, 200, 200);
    const H::Rgb mid_boost = H::Expand({0.5, 0.5, 0.5}, 200, 1000);
    assert(Near(mid_plain[1], mid_boost[1], 1e-9));
    const H::Rgb white_boost = H::Expand({1, 1, 1}, 200, 1000);
    assert(Near(white_boost[1], H::PqEncode(1000.0), 1e-6));
    // Monotonic in the input.
    double last = -1.0;
    for (int i = 0; i <= 255; ++i) {
        const double v = H::Expand({i / 255.0, i / 255.0, i / 255.0}, 200, 600)[1];
        assert(v >= last);
        last = v;
    }
    // The HUD keeps paper white: where the frame differs from the picture before the UI the boost
    // is gone; where it is equal it applies.
    const H::Rgb scene = {0.95, 0.95, 0.95}, hud = {1, 1, 1};
    const H::Rgb on_scene = H::ExpandPixel(scene, scene, scene, true, 200, 1000);
    const H::Rgb behind = {0.7, 0.7, 0.7}; // the picture before the UI under a white HUD pixel
    const H::Rgb on_hud = H::ExpandPixel(hud, hud, behind, true, 200, 1000);
    assert(Near(on_scene[1], H::Expand(scene, 200, 1000)[1], 1e-12));
    assert(Near(on_hud[1], H::PqEncode(200.0), 1e-6));
    // No HUD picture: the boost applies everywhere (a generated frame and the game's frame alike).
    assert(Near(H::ExpandPixel(hud, hud, scene, false, 200, 1000)[1], H::PqEncode(1000.0), 1e-6));
    assert(H::HudWeight({0.5, 0.5, 0.5}, {0.5, 0.5, 0.5}) == 0.0 &&
           H::HudWeight({1, 1, 1}, {0.9, 0.9, 0.9}) == 1.0);
    // Effective peak: boost 0 is paper white, 100 the peak, below paper white no negative boost.
    assert(Near(H::EffectivePeak(200, 1000, 0), 200, 1e-9) && Near(H::EffectivePeak(200, 1000, 100), 1000, 1e-9));
    assert(Near(H::EffectivePeak(200, 150, 100), 200, 1e-9));
    std::puts("PASS: hdr expand reference");
}

static std::vector<std::uint8_t> ReadFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

static std::string Find(const std::string& dir, const std::string& name, const std::string& index) {
    // Dumps are named <name>_<index>_<w>x<h>.raw; the size is not known here.
    for (const char* size : {"3840x2160", "2560x1440", "1920x1080", "3200x1800", "1280x720"}) {
        const std::string path = dir + "/" + name + "_" + index + "_" + size + ".raw";
        if (std::ifstream(path, std::ios::binary).good()) {
            return path;
        }
    }
    return {};
}

static H::Rgb Rgba8(const std::vector<std::uint8_t>& data, size_t pixel) {
    return {data[pixel * 4] / 255.0, data[pixel * 4 + 1] / 255.0, data[pixel * 4 + 2] / 255.0};
}

static std::array<int, 3> Rgb10(const std::vector<std::uint8_t>& data, size_t pixel) {
    const std::uint32_t v = std::uint32_t(data[pixel * 4]) | std::uint32_t(data[pixel * 4 + 1]) << 8 |
                            std::uint32_t(data[pixel * 4 + 2]) << 16 | std::uint32_t(data[pixel * 4 + 3]) << 24;
    return {int(v & 1023), int((v >> 10) & 1023), int((v >> 20) & 1023)};
}

static int Compare(const char* what, const std::vector<std::uint8_t>& source, const std::vector<std::uint8_t>& real,
                   const std::vector<std::uint8_t>& hudless, const std::vector<std::uint8_t>& result,
                   double paper, double peak, double tolerance) {
    const size_t pixels = source.size() / 4;
    if (result.size() != source.size() || real.size() != source.size()) {
        std::printf("FAIL %s: sizes differ (%zu, %zu, %zu)\n", what, source.size(), real.size(), result.size());
        return 1;
    }
    const bool split = hudless.size() == source.size();
    double sum = 0.0, worst = 0.0;
    size_t count = 0, over = 0, hud_pixels = 0;
    for (size_t p = 0; p < pixels; p += 97) { // a spread of samples
        const H::Rgb expected = H::ExpandPixel(Rgba8(source, p), Rgba8(real, p),
                                               split ? Rgba8(hudless, p) : Rgba8(real, p), split, paper, peak);
        const auto got = Rgb10(result, p);
        if (split && H::HudWeight(Rgba8(real, p), Rgba8(hudless, p)) > 0.0) {
            ++hud_pixels;
        }
        for (int c = 0; c < 3; ++c) {
            const double diff = std::fabs(expected[c] * 1023.0 - got[c]);
            sum += diff;
            worst = std::max(worst, diff);
            over += diff > tolerance;
            ++count;
        }
    }
    std::printf("%s: %zu samples (%zu on the HUD), mean difference %.3f codes, worst %.1f, %zu over %.1f: %s\n", what,
                count / 3, hud_pixels, sum / double(count), worst, over, tolerance, over ? "FAIL" : "ok");
    return over ? 1 : 0;
}

int main(int argc, char** argv) {
    if (argc >= 7 && std::string(argv[1]) == "--check") {
        const std::string dir = argv[2], index = argv[3];
        const double paper = std::atof(argv[4]), peak = H::EffectivePeak(paper, std::atof(argv[5]), std::atof(argv[6]));
        const double tolerance = argc >= 8 ? std::atof(argv[7]) : 2.0;
        const auto read = [&](const char* name) {
            const std::string path = Find(dir, name, index);
            std::printf("%s: %s\n", name, path.empty() ? "not found" : path.c_str());
            return path.empty() ? std::vector<std::uint8_t>{} : ReadFile(path);
        };
        const auto sdr = read("fgsdr"), hudless = read("fghudless"), output = read("output");
        const auto gen = read("fggen"), gen_hdr = read("fggenhdr");
        int failed = 0, checked = 0;
        if (!sdr.empty() && !output.empty()) {
            failed += Compare("game frame", sdr, sdr, hudless, output, paper, peak, tolerance);
            ++checked;
        }
        if (!gen.empty() && !gen_hdr.empty() && !sdr.empty()) {
            failed += Compare("generated frame", gen, sdr, hudless, gen_hdr, paper, peak, tolerance);
            ++checked;
        }
        if (!checked) {
            std::puts("FAIL: no dumps to compare");
            return 1;
        }
        return failed;
    }
    SelfTest();
    return 0;
}
