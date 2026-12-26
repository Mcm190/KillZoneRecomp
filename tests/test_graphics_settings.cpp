// gow3.ini graphics keys (gow3_settings.cpp, gow3_graphics.h).
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include "gow3_graphics.h"
#include "gow3_settings.h"
#ifndef _WIN32 // Windows' _putenv_s; there an empty value removes the variable
static int owl_putenv(const char* name, const char* value) { return *value ? setenv(name, value, 1) : unsetenv(name); }
#define _putenv_s owl_putenv
#endif

namespace G = Gow3Graphics;

extern "C" uintptr_t gow3_cheat_flag(unsigned id);
extern "C" void gow3_cheat_status(unsigned id);

static std::string Read(const char* path) {
    std::ifstream in(path);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

int main() {
    assert(G::ParseDisplayMode("borderless") == G::Borderless && G::ParseDisplayMode("bogus") == G::Windowed);
    assert(G::ParseFpsLimit(240) == 240 && G::ParseFpsLimit(75) == 75 && G::ParseFpsLimit(77) == 0);
    assert(G::ParseFpsLimit(-1) == -1 && G::ParseFpsLimit(-3) == -3 && G::ParseFpsLimit(-4) == 0);
    // Monitor limits: refresh, half, just under (refresh - refresh^2/3600); unknown refresh is 60.
    assert(G::ResolveLimit(90, 144.0) == 90 && G::ResolveLimit(0, 144.0) == 0);
    assert(G::ResolveLimit(G::LimitRefresh, 144.0) == 144 && G::ResolveLimit(G::LimitRefresh, 119.88) == 120);
    assert(G::ResolveLimit(G::LimitHalfRefresh, 144.0) == 72 && G::ResolveLimit(G::LimitHalfRefresh, 60.0) == 30);
    assert(G::ResolveLimit(G::LimitUnderRefresh, 144.0) == 138 && G::ResolveLimit(G::LimitUnderRefresh, 120.0) == 116);
    assert(G::ResolveLimit(G::LimitUnderRefresh, 60.0) == 59 && G::ResolveLimit(G::LimitRefresh, 0.0) == 60);
    assert(G::LimitFromName("refresh") == -1 && G::LimitFromName("half") == -2 && G::LimitFromName("under") == -3);
    assert(G::LimitFromName("120") == 0 && G::LimitFromName("") == 0);
    assert(G::ParseResolution("1440p") == 3 && G::ParseResolution("8K") == 0);
    assert(G::ParseFramesQueued(2) == 2 && G::ParseFramesQueued(0) == 0 && G::ParseFramesQueued(5) == 1);
    assert(G::ParseRcasStrength(100) == 100 && G::ParseRcasStrength(101) == 75 && G::ParseRcasStrength(-1) == 75);
    assert(G::RcasAttenuation(100) == 0.0f && G::RcasAttenuation(0) == 2.0f && G::RcasAttenuation(75) == 0.5f);
    assert(G::FsrPassRuns(true, false, 1280, 720, 2560, 1440) && !G::FsrPassRuns(false, false, 1280, 720, 2560, 1440));
    assert(G::FsrPassRuns(false, true, 1920, 1080, 1920, 1080) && !G::FsrPassRuns(true, false, 1920, 1080, 1920, 1080));
    assert(!G::FsrPassRuns(true, true, 2560, 1440, 1920, 1080));  // larger image: regular scaling
    // The engine steps 1/60 s per frame: presenting faster speeds the game up.
    assert(G::PresentLimit(120) == 60 && G::PresentLimit(240) == 60 && G::PresentLimit(60) == 60);
    assert(G::PresentLimit(0) == 0 && G::PresentLimit(30) == 30);  // 0: paced by vblank

    const char* path = "graphics-settings-test.ini";
    {
        std::ofstream out(path);
        out << "display_mode=borderless\nvsync=0\nfps_limit=240\nasync_shaders=0\n"
               "render_resolution=1440p\nengine_fps=240\ndeferred_readback=0\nstale_readback=1\n"
               "fsr1=1\nrcas=0\nrcas_strength=40\nframes_queued=2\n";
    }
    _putenv_s("GOW3_CONFIG", path);
    _putenv_s("GOW3_ASYNC_SHADERS", "");
    auto& v = Gow3Settings::Get();
    Gow3Settings::Load();
    assert(v.display_mode == G::Borderless && !v.vsync && v.fps_limit == 240 && !v.async_shaders);
    assert(v.render_resolution == 3 && !v.deferred_readback && v.stale_readback);
    // FSR 1 is in the menus: a saved fsr1=1 turns it on, and GOW3_FSR1 wins over the file.
    assert(v.fsr1 && !v.rcas && v.rcas_strength == 40 && v.frames_queued == 2);
    _putenv_s("GOW3_FSR1", "0");
    Gow3Settings::Load();
    assert(!v.fsr1);
    _putenv_s("GOW3_FSR1", "");
    Gow3Settings::Load();
    assert(!Gow3Settings::GraphicsNeedRestart());
    v.deferred_readback = true;  // a startup option: needs a restart
    assert(Gow3Settings::GraphicsNeedRestart());
    v.fps_limit = 60;  // live: no restart because of it
    v.deferred_readback = false;
    assert(!Gow3Settings::GraphicsNeedRestart());

    Gow3Settings::Save();
    const std::string saved = Read(path);
    for (const char* line : {"display_mode=borderless\n", "vsync=0\n", "fps_limit=60\n", "async_shaders=0\n",
                             "render_resolution=1440p\n", "deferred_readback=0\n",
                             "stale_readback=1\n", "fsr1=1\n", "rcas=0\n", "rcas_strength=40\n",
                             "frames_queued=2\n"}) {
        assert(saved.find(line) != std::string::npos);
    }
    assert(saved.find("engine_fps") == std::string::npos);  // the retired key is dropped at the next save

    {
        std::ofstream out(path);
        out << "display_mode=huge\nfps_limit=7\nrender_resolution=8K\nengine_fps=1\n"
               "rcas_strength=250\nframes_queued=9\n";
    }
    _putenv_s("GOW3_ASYNC_SHADERS", "1");  // the environment still wins at start
    v.async_shaders = false;
    Gow3Settings::Load();
    assert(v.display_mode == G::Windowed && v.fps_limit == 0 && v.render_resolution == 0);
    assert(v.rcas_strength == 75 && v.frames_queued == 1);
    assert(v.async_shaders);
    {
        std::ofstream out(path);
        out << "cheat_god=1\ncheat_chapters=1\n";
    }
    Gow3Settings::Load();
    Gow3Settings::Save();
    const std::string cheats = Read(path);
    assert(cheats.find("cheat_god=1\n") != std::string::npos);
    assert(cheats.find("cheat_chapters=1\n") != std::string::npos);
    // The free camera is never saved: it starts off.
    v.cheats[GOW3_CHEAT_FREE_CAMERA] = true;
    Gow3Settings::Save();
    v.cheats[GOW3_CHEAT_FREE_CAMERA] = false;
    Gow3Settings::Load();
    assert(!v.cheats[GOW3_CHEAT_FREE_CAMERA]);
    // The loader's side (src/probe.c).
    assert(gow3_cheat_flag(GOW3_CHEAT_GOD) == reinterpret_cast<uintptr_t>(&v.cheats[GOW3_CHEAT_GOD]));
    assert(!gow3_cheat_flag(GOW3_CHEAT_COUNT));
    gow3_cheat_status(GOW3_CHEAT_GOD);
    gow3_cheat_status(GOW3_CHEAT_COUNT);
    assert(v.cheats_supported == 1u << GOW3_CHEAT_GOD);
    // OWL 1.4 (B25, B62, B37): picture options. Their defaults leave the post-process pass as it was.
    {
        const G::Picture p = G::MakePicture(0, 100, 100, 100, 0.0f, 0, 100);
        assert(p.adjust == 0 && p.brightness == 0.0f && p.contrast == 1.0f && p.saturation == 1.0f && p.gamma == 1.0f);
        assert(G::MakePicture(0, 100, 100, 100, 0.0f, 2, 0).adjust == 0);    // a filter at 0 % is off
        assert(G::MakePicture(0, 100, 100, 100, 0.0f, 9, 100).adjust == 0);  // an unknown mode is off
        assert(G::MakePicture(5, 100, 100, 100, 0.0f, 0, 100).adjust == G::PictureColour);
        assert(G::MakePicture(0, 100, 100, 101, 0.0f, 0, 100).adjust == G::PictureColour);
        assert(G::MakePicture(0, 100, 100, 100, 0.5f, 0, 100).adjust == G::PictureCas);
        assert(G::MakePicture(0, 100, 100, 100, 0.0f, 3, 50).adjust == G::PictureVision);
        assert(G::MakePicture(999, 999, -5, 10, 7.0f, 0, 100).brightness == 0.25f);  // clamped to +50 / 200
        assert(G::MakePicture(999, 999, -5, 10, 7.0f, 0, 100).contrast == 1.5f);
        assert(G::MakePicture(999, 999, -5, 10, 7.0f, 0, 100).saturation == 0.0f);
        assert(G::MakePicture(999, 999, -5, 10, 7.0f, 0, 100).gamma == 0.5f);
        assert(G::MakePicture(999, 999, -5, 10, 7.0f, 0, 100).cas == 1.0f);
        // The steps leave a pixel alone at the defaults, and keep grey grey at any saturation.
        const std::array<float, 3> px{0.2f, 0.5f, 0.9f};
        assert(G::PicturePixel(p, px) == px);
        const auto grey = G::PicturePixel(G::MakePicture(0, 100, 200, 100, 0.0f, 0, 100), {0.4f, 0.4f, 0.4f});
        assert(std::abs(grey[0] - 0.4f) < 1e-5f && std::abs(grey[2] - 0.4f) < 1e-5f);
        // Brightness +50 lifts by a quarter; contrast spreads around mid-grey; gamma keeps black and white.
        assert(std::abs(G::PicturePixel(G::MakePicture(50, 100, 100, 100, 0.0f, 0, 100), px)[0] - 0.45f) < 1e-5f);
        assert(std::abs(G::PicturePixel(G::MakePicture(0, 150, 100, 100, 0.0f, 0, 100), px)[0] - 0.05f) < 1e-5f);
        const auto ends = G::PicturePixel(G::MakePicture(0, 100, 100, 160, 0.0f, 0, 100), {0.0f, 1.0f, 0.25f});
        assert(ends[0] == 0.0f && ends[1] == 1.0f && ends[2] > 0.25f);
        // Daltonizing: identity at 0 %, and grey (on the simulation's neutral axis) stays nearly grey.
        for (int mode = 1; mode <= 3; ++mode) {
            const auto id = G::VisionMatrix(mode, 0);
            assert(id[0] == 1.0f && id[1] == 0.0f && id[4] == 1.0f && id[8] == 1.0f);
            const auto m = G::VisionMatrix(mode, 100);
            for (int r = 0; r < 3; ++r) {
                const float row = m[size_t(r * 3)] + m[size_t(r * 3 + 1)] + m[size_t(r * 3 + 2)];
                assert(std::abs(row - 1.0f) < 0.02f);  // white stays white
            }
            const auto grey_out = G::PicturePixel(G::MakePicture(0, 100, 100, 100, 0.0f, mode, 100), {0.5f, 0.5f, 0.5f});
            for (float c : grey_out) assert(std::abs(c - 0.5f) < 0.01f);
        }
        // Red and green, the pair protanopia and deuteranopia confuse, end up further apart in blue.
        const auto red = G::PicturePixel(G::MakePicture(0, 100, 100, 100, 0.0f, 1, 100), {0.8f, 0.2f, 0.1f});
        const auto green = G::PicturePixel(G::MakePicture(0, 100, 100, 100, 0.0f, 1, 100), {0.2f, 0.6f, 0.1f});
        assert(std::abs(red[2] - green[2]) > 0.2f);
        // CAS: a flat area stays flat; an edge gets steeper.
        assert(std::abs(G::CasPixel(1.0f, 0.5f, {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f}) - 0.5f) < 1e-6f);
        assert(G::CasPixel(1.0f, 0.6f, {0.4f, 0.4f, 0.4f, 0.6f, 0.6f, 0.6f, 0.6f, 0.6f}) > 0.6f);
        assert(G::ParseSharpenFilter("cas") == 1 && G::ParseSharpenFilter("rcas") == 0 && G::ParseSharpenFilter("x") == 0);
        assert(G::ParseColourBlind("deuteranopia") == 2 && G::ParseColourBlind("3") == 3 && G::ParseColourBlind("9") == 0);
        assert(G::ParseSafeArea(80) == 90 && G::ParseSafeArea(95) == 95 && G::ParseSafeArea(120) == 100);
    }
    {
        // A settings.ini with none of the keys: the defaults (nothing changed).
        { std::ofstream out(path); out << "vsync=1\n"; }
        Gow3Settings::Load();
        assert(v.sharpen_filter == 0 && v.picture_brightness == 0 && v.picture_contrast == 100);
        assert(v.picture_saturation == 100 && v.picture_gamma == 100 && v.colour_blind == 0);
        assert(v.colour_blind_strength == 100 && v.safe_area == 100);
        // Saved and read back, out-of-range values clamped, the environment wins.
        {
            std::ofstream out(path);
            out << "sharpen_filter=cas\npicture_brightness=-80\npicture_contrast=120\npicture_saturation=300\n"
                   "picture_gamma=40\ncolour_blind=tritanopia\ncolour_blind_strength=60\nsafe_area=85\n";
        }
        _putenv_s("GOW3_PICTURE_CONTRAST", "90");
        Gow3Settings::Load();
        _putenv_s("GOW3_PICTURE_CONTRAST", "");
        assert(v.sharpen_filter == 1 && v.picture_brightness == -50 && v.picture_contrast == 90);
        assert(v.picture_saturation == 200 && v.picture_gamma == 50 && v.colour_blind == 3);
        assert(v.colour_blind_strength == 60 && v.safe_area == 90);
        Gow3Settings::Save();
        const std::string text = Read(path);
        for (const char* line : {"sharpen_filter=cas\n", "picture_brightness=-50\n", "picture_contrast=90\n",
                                 "picture_saturation=200\n", "picture_gamma=50\n", "colour_blind=tritanopia\n",
                                 "colour_blind_strength=60\n", "safe_area=90\n"}) {
            assert(text.find(line) != std::string::npos);
        }
        assert(Gow3Settings::SetText("colour_blind", "protanopia") && v.colour_blind == 1);
        assert(Gow3Settings::SetText("sharpen_filter", "rcas") && v.sharpen_filter == 0);
    }
    std::remove(path);
    std::puts("PASS: graphics settings");
}
