// kz_texextract without the game: a synthetic lump with one texture record, an update patch that
// changes the texture, and checks that the extractor reads the patched texture (and only with
// --no-patches the old one), plus patches that must be refused.
#define KZ_TEXEXTRACT_NO_MAIN
#include "../tools/texpack/kz_texextract.cpp"

#include <cstdlib>
#include <iostream>
#include <sstream>

static int failures = 0;
#define CHECK(x)                                                                \
    do {                                                                        \
        if (!(x)) {                                                             \
            std::cerr << __FILE__ << ':' << __LINE__ << ": CHECK(" #x ") failed\n"; \
            failures++;                                                         \
        }                                                                       \
    } while (0)

static void Put32(std::vector<u8>& v, u32 x) {
    for (int i = 0; i < 4; i++) v.push_back(u8(x >> (8 * i)));
}

// Unpacked lump bytes: some filler, then one 32x32 BC1 sRGB texture with every level inline.
static std::vector<u8> MakeUnpacked(u8 seed) {
    const u32 w = 32, h = 32, levels = 2, bpb = 8;
    u32 inline_size = 0;
    for (u32 l = 0; l < levels; l++) inline_size += u32(LevelSize(w, h, l, bpb));
    std::vector<u8> b(40, 0xEE);  // filler that cannot pass as a record
    std::vector<u8> rec(59, 0);
    rec[0] = 5;  // log2 32
    rec[1] = 5;
    rec[5] = levels;
    rec[6] = 0x0c;  // BC1
    rec[8] = 1;     // sRGB
    std::memcpy(&rec[47], &inline_size, 4);
    const u32 zero = 0;
    std::memcpy(&rec[51], &zero, 4);
    rec[55] = 0;  // no streamed levels
    b.insert(b.end(), rec.begin(), rec.end());
    for (u32 i = 0; i < inline_size; i++) b.push_back(u8(i * 7 + seed + (i / 8) * 13));
    Put32(b, 0);  // no stream file
    b.insert(b.end(), 40, 0xEE);
    return b;
}

// A packed .core holding the bytes uncompressed (block size = whole lump, stored block).
static std::vector<u8> Pack(const std::vector<u8>& unpacked) {
    std::vector<u8> c;
    Put32(c, 0xCB10C183u);
    Put32(c, 0x10000);
    Put32(c, u32(unpacked.size()));
    c.resize(0x20, 0);
    Put32(c, u32(unpacked.size()));  // one block, stored
    c.insert(c.end(), unpacked.begin(), unpacked.end());
    return c;
}

// The smallest patch the game's format allows: old prefix, new middle, old suffix.
static std::vector<u8> MakePatch(const std::vector<u8>& oldf, const std::vector<u8>& newf) {
    size_t pre = 0;
    while (pre < oldf.size() && pre < newf.size() && oldf[pre] == newf[pre]) pre++;
    size_t suf = 0;
    while (suf < oldf.size() - pre && suf < newf.size() - pre &&
           oldf[oldf.size() - 1 - suf] == newf[newf.size() - 1 - suf])
        suf++;
    std::vector<u8> data(newf.begin() + pre, newf.end() - suf);
    std::vector<std::pair<u32, u32>> pairs;
    if (pre) pairs.push_back({0x80000000u | 0, 0});
    pairs.push_back({u32(pre), 0});
    if (suf) pairs.push_back({0x80000000u | u32(newf.size() - suf), u32(oldf.size() - suf)});
    std::vector<u8> p;
    Put32(p, u32(4 + 8 * pairs.size()));
    Put32(p, u32(data.size()));
    Put32(p, u32(newf.size()));
    for (auto [d, s] : pairs) {
        Put32(p, d);
        Put32(p, s);
    }
    p.insert(p.end(), data.begin(), data.end());
    return p;
}

static u64 Key0Of(const std::vector<u8>& packed) {
    std::vector<u8> un;
    if (!Unpack(packed, un)) return 0;
    const auto t = FindTextures(un);
    if (t.size() != 1) return 0;
    return XXH3_64bits(t[0].inline_data, LevelSize(t[0].w, t[0].h, 0, t[0].fmt->bpb));
}

static void WriteBytes(const fs::path& p, const std::vector<u8>& v) {
    std::ofstream f(p, std::ios::binary);
    f.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size()));
}

static std::string Slurp(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

static std::string Hex(u64 k) {
    char b[20];
    std::snprintf(b, sizeof(b), "%016llx", (unsigned long long)k);
    return b;
}

int main() {
    const auto base = Pack(MakeUnpacked(1)), updated = Pack(MakeUnpacked(2));
    const u64 key_base = Key0Of(base), key_new = Key0Of(updated);
    CHECK(key_base != 0);
    CHECK(key_new != 0);
    CHECK(key_base != key_new);

    // Applying the patch gives the updated .core byte for byte.
    const auto patch = MakePatch(base, updated);
    std::vector<u8> out;
    CHECK(ApplyPatch(base, patch, out));
    CHECK(out == updated);
    CHECK(Key0Of(out) == key_new);

    // A patch that is all new data needs no base (pieces from the data bytes only).
    const auto whole = MakePatch({}, updated);
    CHECK(ApplyPatch({}, whole, out) && out == updated);

    // Refused: truncated, data size wrong, source outside the base, pieces out of order.
    {
        auto p = patch;
        p.pop_back();
        CHECK(!ApplyPatch(base, p, out));
    }
    {
        auto p = patch;
        p[4] ^= 1;
        CHECK(!ApplyPatch(base, p, out));
    }
    {
        auto p = patch;  // last pair: copy from the old file past its end
        const size_t last = 12 + 8 * ((Rd32(p.data()) - 4) / 8 - 1);
        const u32 big = 0x7ffffff0u;
        std::memcpy(&p[last + 4], &big, 4);
        CHECK(!ApplyPatch(base, p, out));
    }
    {
        auto p = patch;  // third piece starts before the second (pieces out of order)
        const u32 back = 0x80000000u | 1;
        std::memcpy(&p[12 + 16], &back, 4);
        CHECK(!ApplyPatch(base, p, out));
    }
    CHECK(!ApplyPatch(base, std::vector<u8>(8, 0), out));

    // The whole extractor on a fake game folder: a patched lump, an unpatched one, a patch whose
    // .core is missing, and a broken patch (the .core is then read as it is).
    const fs::path root = fs::temp_directory_path() / ("kz_texextract_test_" + std::to_string(std::rand()));
    const fs::path lumps = root / "localcachepink" / "lumps";
    fs::create_directories(lumps);
    fs::create_directories(root / "localcachepink" / "streams");
    WriteBytes(lumps / "a.core", base);
    WriteBytes(lumps / "a.core.patch", patch);
    const auto other = Pack(MakeUnpacked(3));
    WriteBytes(lumps / "b.core", other);
    WriteBytes(lumps / "c.core.patch", whole);  // add-on lump: its .core is in another folder
    WriteBytes(lumps / "d.core", Pack(MakeUnpacked(4)));
    WriteBytes(lumps / "d.core.patch", std::vector<u8>(16, 0xAB));
    const u64 key_other = Key0Of(other), key_d = Key0Of(Pack(MakeUnpacked(4)));

    auto run = [&](std::vector<std::string> extra, const fs::path& dst) {
        std::vector<std::string> args{"kz_texextract", root.string(), dst.string()};
        args.insert(args.end(), extra.begin(), extra.end());
        std::vector<char*> argv;
        for (auto& a : args) argv.push_back(a.data());
        return Run(int(argv.size()), argv.data());
    };
    CHECK(run({"--keys"}, root / "after") == 0);
    const std::string after = Slurp(root / "after" / "keys.txt");
    CHECK(after.find(Hex(key_new) + " ") != std::string::npos);
    CHECK(after.find(Hex(key_base)) == std::string::npos);
    CHECK(after.find(" patched a.core\n") != std::string::npos);
    CHECK(after.find(Hex(key_other) + " ") != std::string::npos);
    CHECK(after.find(" core b.core\n") != std::string::npos);
    CHECK(after.find(Hex(key_d) + " ") != std::string::npos);  // broken patch: old .core read
    CHECK(after.find("c.core") == std::string::npos);

    CHECK(run({"--keys", "--no-patches"}, root / "before") == 0);
    const std::string before = Slurp(root / "before" / "keys.txt");
    CHECK(before.find(Hex(key_base) + " ") != std::string::npos);
    CHECK(before.find(Hex(key_new)) == std::string::npos);

    // Normal mode writes the patched texture's .dds and index line, at the min size given.
    CHECK(run({"--min-size", "16"}, root / "dump") == 0);
    const std::string index = Slurp(root / "dump" / "dump-index.txt");
    CHECK(index.find(Hex(key_new) + " 32 32 134 1 ") != std::string::npos);
    CHECK(index.find(Hex(key_base)) == std::string::npos);
    CHECK(fs::exists(root / "dump" / (Hex(key_new) + ".dds")));

    std::error_code ec;
    fs::remove_all(root, ec);
    if (failures) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "texextract test: all checks passed\n";
    return 0;
}
