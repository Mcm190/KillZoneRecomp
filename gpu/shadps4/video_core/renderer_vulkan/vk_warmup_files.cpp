// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later

#include "common/hash.h"
#include "video_core/renderer_vulkan/vk_warmup_files.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <memory>

#include <miniz.h>

namespace Vulkan::Warmup {
namespace {

constexpr u32 CoreMagic = 0xCB10C183;
constexpr u64 SizeLimit = 1ull << 31;
constexpr size_t FooterSize = 28;
constexpr size_t FooterSearch = 2048;

u32 Read32(const u8* p) {
    u32 v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

u64 Read64(const u8* p) {
    u64 v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

/// The next word of a line; empty at the end.
std::string_view Word(std::string_view& line) {
    const size_t end = std::min(line.find(' '), line.size());
    const std::string_view word = line.substr(0, end);
    line.remove_prefix(std::min(end + 1, line.size()));
    return word;
}

std::string_view Line(std::string_view& text) {
    const size_t end = std::min(text.find('\n'), text.size());
    std::string_view line = text.substr(0, end);
    text.remove_prefix(std::min(end + 1, text.size()));
    if (line.ends_with('\r')) {
        line.remove_suffix(1);
    }
    return line;
}

template <typename T>
bool Number(std::string_view word, T& out, int base = 10) {
    const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), out, base);
    return !word.empty() && error == std::errc{} && end == word.data() + word.size();
}

bool Hex(std::string_view word, std::vector<u8>& out) {
    const auto digit = [](char c) {
        return c >= '0' && c <= '9'   ? c - '0'
               : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                      : -1;
    };
    if (word.empty() || word.size() % 2) {
        return false;
    }
    out.resize(word.size() / 2);
    for (size_t i = 0; i < out.size(); ++i) {
        const int high = digit(word[2 * i]), low = digit(word[2 * i + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        out[i] = u8(high << 4 | low);
    }
    return true;
}

bool Lz4Block(const u8* in, size_t size, const u8* begin, u8* out, size_t want) {
    const u8* const end = in + size;
    u8* const out_end = out + want;
    const auto extend = [&](size_t& length) {
        u8 next;
        do {
            if (in >= end) {
                return false;
            }
            next = *in++;
            length += next;
        } while (next == 255);
        return true;
    };
    while (in < end) {
        const u32 token = *in++;
        size_t literals = token >> 4;
        if (literals == 15 && !extend(literals)) {
            return false;
        }
        if (literals > size_t(out_end - out) || literals > size_t(end - in)) {
            return false;
        }
        std::memcpy(out, in, literals);
        out += literals;
        in += literals;
        if (in >= end) {
            break;
        }
        if (end - in < 2) {
            return false;
        }
        const size_t offset = in[0] | (in[1] << 8);
        in += 2;
        size_t match = token & 15;
        if (match == 15 && !extend(match)) {
            return false;
        }
        match += 4;
        if (offset == 0 || offset > size_t(out - begin) || match > size_t(out_end - out)) {
            return false;
        }
        // Byte by byte: the source may overlap what is being written.
        for (const u8* from = out - offset; match; --match) {
            *out++ = *from++;
        }
    }
    return out == out_end;
}

} // namespace

bool ShaderIndex::Parse(std::string_view text, std::string& error) {
    files.clear();
    shaders.clear();
    for (size_t number = 1; !text.empty(); ++number) {
        std::string_view line = Line(text);
        if (line.empty() || line.starts_with('#')) {
            continue;
        }
        const std::string_view tag = Word(line);
        bool ok = false;
        if (tag == "F") {
            u32 id;
            ok = Number(Word(line), id) && id == files.size() && !line.empty();
            if (ok) {
                files.emplace_back(line); // the rest of the line: paths may hold spaces
            }
        } else if (tag == "S") {
            u64 hash;
            Location location{};
            ok = Number(Word(line), hash, 16) && Number(Word(line), location.type) &&
                 Number(Word(line), location.file) && Number(Word(line), location.offset) &&
                 Number(Word(line), location.length) && location.file < files.size() &&
                 location.length && location.length % 4 == 0;
            if (ok) {
                shaders.emplace(hash, location);
            }
        }
        if (!ok) {
            error = "bad line " + std::to_string(number);
            return false;
        }
    }
    if (shaders.empty()) {
        error = "no shaders";
        return false;
    }
    return true;
}

const Location* ShaderIndex::Find(u64 hash, u32 type) const {
    const auto [first, last] = shaders.equal_range(hash);
    for (auto it = first; it != last; ++it) {
        if (it->second.type == type) {
            return &it->second;
        }
    }
    return nullptr;
}

const Location* ShaderIndex::FindMain(u64 hash) const {
    const auto [first, last] = shaders.equal_range(hash);
    for (auto it = first; it != last; ++it) {
        if (it->second.type != CopyShaderType) {
            return &it->second;
        }
    }
    return nullptr;
}

bool ParseList(std::string_view text, List& out, std::string& error) {
    out = {};
    bool header = false;
    for (size_t number = 1; !text.empty(); ++number) {
        std::string_view line = Line(text);
        if (line.empty() || line.starts_with('#')) {
            continue;
        }
        const std::string_view tag = Word(line);
        bool ok = false;
        if (tag == "H" && !header) {
            ok = Number(Word(line), out.version) && Number(Word(line), out.runtime_info_size) &&
                 Number(Word(line), out.meta_version) && Number(Word(line), out.key_version);
            out.game_version = Word(line);
            ok = ok && !out.game_version.empty() && out.version == 1 &&
                 Number(Word(line), out.binary_version) && Hex(Word(line), out.profile);
            header = ok;
        } else if (tag == "V" && header) {
            Variant& v = out.variants.emplace_back();
            ok = Number(Word(line), v.pgm_hash, 16) && Number(Word(line), v.hw_stage) &&
                 Number(Word(line), v.sw_stage) && Number(Word(line), v.perm) &&
                 Number(Word(line), v.spv_hash, 16) && Hex(Word(line), v.spec);
        } else if (tag == "P" && header) {
            ok = Hex(Word(line), out.pipeline_keys.emplace_back());
        }
        if (!ok) {
            error = "bad line " + std::to_string(number);
            return false;
        }
    }
    if (out.variants.empty()) {
        error = "no variants";
        return false;
    }
    return true;
}

bool ReadWholeFile(const std::filesystem::path& path, std::vector<u8>& out) {
#ifdef _WIN32
    const std::unique_ptr<std::FILE, int (*)(std::FILE*)> file{_wfopen(path.c_str(), L"rb"),
                                                               &std::fclose};
#else
    const std::unique_ptr<std::FILE, int (*)(std::FILE*)> file{std::fopen(path.c_str(), "rb"),
                                                               &std::fclose};
#endif
    if (!file) {
        return false;
    }
    std::error_code ec;
    const u64 size = std::filesystem::file_size(path, ec);
    if (ec || size > SizeLimit) {
        return false;
    }
    out.resize(size);
    return std::fread(out.data(), 1, out.size(), file.get()) == out.size();
}

RecipeUse ClassifyRecipe(bool all_stages_available, bool has_vertex_attributes,
                         bool dynamic_vertex_input) {
    if (!all_stages_available) {
        return RecipeUse::MissingStage;
    }
    return has_vertex_attributes && !dynamic_vertex_input ? RecipeUse::NeedsVertexLayout
                                                          : RecipeUse::Write;
}

bool IsLowCommit(u64 free_commit_mib) {
    return free_commit_mib < LowCommitMiB;
}

WarmupSize SizeForCommit(u64 free_commit_mib) {
    return free_commit_mib < TinyCommitMiB    ? WarmupSize::None
           : free_commit_mib < SmallCommitMiB ? WarmupSize::Tiny
           : free_commit_mib < LowCommitMiB   ? WarmupSize::Small
                                              : WarmupSize::Full;
}

u64 TinyStopFor(u64 free_commit_mib) {
    return free_commit_mib > TinyKeepMiB ? free_commit_mib - TinyKeepMiB : 1;
}

bool SmallPreloadStops(u64 free_commit_mib, u64 stop_mib, bool building) {
    return free_commit_mib + (building ? SmallStopSlackMiB : 0) < stop_mib;
}

bool TinyReaderStops(u32 read, u64 free_commit_mib, u64 stop_mib) {
    return read >= TinyKeepPipelines || SmallPreloadStops(free_commit_mib, stop_mib, true);
}

SmallStep SmallStepFor(bool used_before, u64 free_commit_mib, u64 keep_line_mib, u64 stop_mib) {
    if (SmallPreloadStops(free_commit_mib, stop_mib)) {
        return SmallStep::Leave;
    }
    return used_before && free_commit_mib >= keep_line_mib ? SmallStep::Keep : SmallStep::Fill;
}

std::string FilledHeader(u64 driver_tag) {
    char line[48];
    std::snprintf(line, sizeof(line), "owl-filled 1 driver %016llx",
                  static_cast<unsigned long long>(driver_tag));
    return line;
}

std::vector<std::string> ParseFilled(std::string_view text, u64 driver_tag) {
    std::vector<std::string> names;
    const std::string header = FilledHeader(driver_tag);
    bool first = true;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        if (first) {
            first = false;
            if (line != header) {
                return {};
            }
            continue;
        }
        // A record name: "g_0x..." or "c_0x..." (RegisterPipelineData); anything else is a line
        // that was cut off while it was written.
        if (line.size() >= 4 && line.size() <= 64 && (line[0] == 'g' || line[0] == 'c') &&
            line[1] == '_' &&
            line.find_first_not_of("0123456789abcdefx_gc") == std::string_view::npos) {
            names.emplace_back(line);
        }
    }
    return names;
}

std::string SmallNoteText(u32 kept, u32 on_disk, u32 left) {
    std::vector<std::string> parts;
    if (kept) {
        parts.push_back(std::to_string(kept) + " shaders are ready (the ones you use most first)");
    }
    if (on_disk) {
        parts.push_back(std::to_string(on_disk) + (parts.empty() ? " shaders" : " more") +
                        " are prepared on disk (a few ms each when the game needs them)");
    }
    if (left) {
        parts.push_back(std::to_string(left) + (parts.empty() ? " shaders" : " more") +
                        " are built when the game needs them, which can stutter the first time");
    }
    if (parts.empty()) {
        return "no shader was prepared";
    }
    std::string text = parts[0];
    for (size_t i = 1; i < parts.size(); ++i) {
        text += i + 1 == parts.size() ? " and " : ", ";
        text += parts[i];
    }
    return text;
}

bool PrepareAllowed(WarmupSize size, bool can_restart, bool switched_off) {
    return can_restart && !switched_off &&
           (size == WarmupSize::Tiny || size == WarmupSize::Small);
}

bool PrepareWanted(bool allowed, bool after_prepare, u32 unlisted, u32 floor) {
    return allowed && !after_prepare && unlisted >= u64(floor) + PrepareMinRecords;
}

u32 PrepareFloor(u32 unlisted_after, u32 put_on_disk, bool stopped) {
    return stopped && put_on_disk >= PrepareMinRecords ? 0 : unlisted_after;
}

std::string PrepareState(bool after_prepare, u32 floor) {
    return std::string("owl-prepare 1 after ") + (after_prepare ? "1" : "0") + " floor " +
           std::to_string(floor) + "\n";
}

bool ParsePrepare(std::string_view text, bool& after_prepare, u32& floor) {
    const std::string line{text.substr(0, text.find('\n'))};
    unsigned after = 0, left = 0;
    char extra = 0;
    if (std::sscanf(line.c_str(), "owl-prepare 1 after %u floor %u%c", &after, &left, &extra) != 2 ||
        after > 1) {
        return false;
    }
    after_prepare = after == 1;
    floor = left;
    return true;
}

u64 KeepLineFor(u64 free_commit_mib) {
    const u64 line = free_commit_mib > KeepBudgetMiB ? free_commit_mib - KeepBudgetMiB : 0;
    return std::clamp(line, SmallStopCommitMiB, KeepCommitMiB);
}

u64 KeepRamReserveMiB(u64 total_ram_mib, u64 pack_ram_mib) {
    const u64 base = std::clamp<u64>(total_ram_mib / 4, KeepRamMiB, 8192);
    if (!pack_ram_mib) {
        return base;
    }
    return std::min(base + pack_ram_mib, std::max(base, total_ram_mib / 8 * 5));
}

u64 PackExpectedRamMiB(u64 index_entries) {
    return std::min<u64>(index_entries * PackRamKiBPerEntry / 1024, PackRamMaxMiB);
}

bool KeepPipeline(u64 free_commit_mib, u64 free_ram_mib, u64 ram_reserve_mib, u64 keep_line_mib) {
    return free_commit_mib > keep_line_mib && free_ram_mib > std::max(ram_reserve_mib, KeepRamMiB);
}

bool CommitStoppedKeep(u64 free_commit_mib, u64 free_ram_mib, u64 ram_reserve_mib,
                       u64 keep_line_mib) {
    constexpr u64 Margin = 1024; // the counters move a little between the stop and the note
    return free_commit_mib <= keep_line_mib + Margin &&
           free_ram_mib > std::max(ram_reserve_mib, KeepRamMiB) + Margin;
}

u32 ThreadsForRam(u64 free_ram_mib, u32 wanted) {
    return free_ram_mib < 6000 ? 1u : free_ram_mib < 10000 ? std::min(wanted, 2u) : wanted;
}

bool PackMayLoad(u64 free_ram_mib, bool loading) {
    return free_ram_mib > (loading ? PackStopRamMiB : PackResumeRamMiB);
}

static bool IsRecordName(std::string_view name) {
    if (name.size() != 20 || (name[0] != 'g' && name[0] != 'c') || name.substr(1, 3) != "_0x") {
        return false;
    }
    return std::all_of(name.begin() + 4, name.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

PipelineUses ParseUses(std::string_view text) {
    std::unordered_map<std::string, u32> sessions;
    while (!text.empty()) {
        const auto end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        const auto space = line.find(' ');
        const std::string_view name = line.substr(0, space);
        if (!IsRecordName(name)) {
            continue;
        }
        u32 count = 1;
        if (space != std::string_view::npos) {
            const auto digits = line.substr(space + 1);
            u32 value = 0;
            const auto [ptr, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), value);
            if (ec != std::errc{} || ptr != digits.data() + digits.size() || value == 0) {
                continue;
            }
            count = value;
        }
        u32& total = sessions[std::string(name)];
        total = total > ~0u - count ? ~0u : total + count;
    }
    PipelineUses out(sessions.begin(), sessions.end());
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        return a.second != b.second ? a.second > b.second : a.first < b.first;
    });
    return out;
}

std::string FormatUses(const PipelineUses& uses, size_t max_names) {
    std::string out;
    const size_t count = std::min(uses.size(), max_names);
    out.reserve(count * 24);
    for (size_t i = 0; i < count; ++i) {
        out += uses[i].first;
        out += ' ';
        out += std::to_string(uses[i].second);
        out += '\n';
    }
    return out;
}

bool IsTopUp(std::string_view old_stamp, std::string_view stamp) {
    const auto tail = [](std::string_view text) {
        const auto at = text.find(" binary ");
        return at == std::string_view::npos ? std::string_view{} : text.substr(at);
    };
    return old_stamp != stamp && old_stamp.starts_with("list ") && !tail(stamp).empty() &&
           tail(old_stamp) == tail(stamp);
}

bool IsLateSeed(bool stamped, bool interrupted, bool empty) {
    return !stamped && !interrupted && !empty;
}

bool IsRefill(size_t cached_pipelines, size_t list_pipelines, unsigned attempts) {
    return list_pipelines >= 1000 && cached_pipelines < list_pipelines / 2 && attempts < 2;
}

bool IsOtherShaderVersion(std::string_view old_stamp, std::string_view stamp) {
    const auto version = [](std::string_view text) {
        const auto at = text.find(" binary "), end = text.find(" game ");
        return at == std::string_view::npos || end == std::string_view::npos || end < at
                   ? std::string_view{}
                   : text.substr(at, end - at);
    };
    return old_stamp.starts_with("list ") && !version(old_stamp).empty() &&
           !version(stamp).empty() && version(old_stamp) != version(stamp);
}

TopUpChoice TopUpPlaceFor(u32 list_perm, std::optional<u32> held, bool number_taken, u32 fresh) {
    if (held) {
        return {*held == list_perm ? TopUpPlace::Same : TopUpPlace::Elsewhere, *held};
    }
    return number_taken ? TopUpChoice{TopUpPlace::Fresh, fresh}
                        : TopUpChoice{TopUpPlace::Same, list_perm};
}

TopUpNumbers::TopUpNumbers(std::span<const Variant> list) {
    for (const Variant& v : list) {
        auto& next = list_next[v.pgm_hash];
        next = std::max(next, v.perm + 1);
    }
}

TopUpChoice TopUpNumbers::Place(const Variant& v, const std::vector<u8>* at,
                                std::optional<u32> held, size_t& next) {
    const auto choice = TopUpPlaceFor(v.perm, held, at && *at != v.spec,
                                      u32(std::max<size_t>(next, list_next[v.pgm_hash])));
    if (choice.place == TopUpPlace::Fresh) {
        next = choice.perm + 1; // taken, whether or not the shader can be built
        ++renumbered;
    } else if (choice.place == TopUpPlace::Elsewhere) {
        ++elsewhere;
    }
    if (choice.perm != v.perm) {
        moved.emplace(HashCombine(v.pgm_hash, u64(v.perm)),
                      HashCombine(v.pgm_hash, u64(choice.perm)));
    }
    return choice;
}

bool NeedsMotionTopUp(std::string_view stamp, std::string_view motion_stamp, bool buffers) {
    return buffers && !stamp.empty() && motion_stamp != stamp;
}

bool Gunzip(std::span<const u8> in, std::vector<u8>& out) {
    // 10 bytes of header (RFC 1952), optional fields, deflate data, CRC32 and size.
    if (in.size() < 18 || in[0] != 0x1f || in[1] != 0x8b || in[2] != 8) {
        return false;
    }
    const u8 flags = in[3];
    size_t at = 10;
    if (flags & 4) {
        at += 2 + (in[10] | (in[11] << 8));
    }
    for (const u8 field : {8, 16}) { // name, comment
        if (flags & field) {
            while (at < in.size() && in[at]) {
                ++at;
            }
            ++at;
        }
    }
    if (flags & 2) {
        at += 2;
    }
    if (at + 8 > in.size()) {
        return false;
    }
    const u32 crc = Read32(in.data() + in.size() - 8);
    const u32 size = Read32(in.data() + in.size() - 4);
    if (size > SizeLimit) {
        return false;
    }
    out.resize(size);
    if (tinfl_decompress_mem_to_mem(out.data(), out.size(), in.data() + at, in.size() - 8 - at,
                                    0) != out.size()) {
        return false;
    }
    return u32(mz_crc32(MZ_CRC32_INIT, out.data(), out.size())) == crc;
}

bool ApplyPatch(std::span<const u8> base, std::span<const u8> patch, std::vector<u8>& out) {
    // u32 table size, new-data size, result size; then (position in the result, | 0x80000000 =
    // from the base file; offset in the source) pairs; the new data ends the patch.
    if (patch.size() < 12) {
        return false;
    }
    const u64 literals = Read32(patch.data() + 4), size = Read32(patch.data() + 8);
    if (literals > patch.size() || patch.size() - literals < 12 || size > SizeLimit) {
        return false;
    }
    const size_t start = patch.size() - literals;
    const size_t count = (start - 12) / 8;
    out.resize(size);
    size_t length = 0;
    for (size_t i = 0; i < count; ++i) {
        const u32 position = Read32(patch.data() + 12 + 8 * i);
        const u32 offset = Read32(patch.data() + 16 + 8 * i);
        const u64 end = i + 1 < count ? Read32(patch.data() + 20 + 8 * i) & 0x7fffffffu : size;
        if ((position & 0x7fffffffu) != length || end < length || end > size) {
            return false;
        }
        const bool from_base = position >> 31;
        const std::span<const u8> source =
            from_base ? base : patch.subspan(start, size_t(literals));
        const size_t want = end - length;
        if (offset > source.size() || want > source.size() - offset) {
            return false;
        }
        std::memcpy(out.data() + length, source.data() + offset, want);
        length = end;
    }
    return length == size;
}

bool DecodeCore(std::span<const u8> in, std::vector<u8>& out) {
    // u32 magic, block size, unpacked size (u64), 16 bytes of hash, a size per block, blocks.
    if (in.size() < 32 || Read32(in.data()) != CoreMagic) {
        return false;
    }
    const u64 block = Read32(in.data() + 4), size = Read64(in.data() + 8);
    if (!block || size > SizeLimit) {
        return false;
    }
    const u64 blocks = (size + block - 1) / block;
    if (32 + 4 * blocks > in.size()) {
        return false;
    }
    out.resize(size);
    size_t at = 32 + 4 * blocks, done = 0;
    for (u64 b = 0; b < blocks; ++b) {
        const size_t packed = Read32(in.data() + 32 + 4 * b);
        const size_t want = std::min<size_t>(size - done, block);
        if (packed > in.size() - at) {
            return false;
        }
        if (packed == want) {
            std::memcpy(out.data() + done, in.data() + at, want);
        } else if (!Lz4Block(in.data() + at, packed, out.data(), out.data() + done, want)) {
            return false;
        }
        done += want;
        at += packed;
    }
    return true;
}

bool LoadGameFile(const std::filesystem::path& file, const std::filesystem::path& patch,
                  std::vector<u8>& out) {
    std::vector<u8> data;
    if (file.empty() || !ReadWholeFile(file, data)) {
        return false;
    }
    if (!patch.empty()) {
        std::vector<u8> changes, result;
        if (!ReadWholeFile(patch, changes) || !ApplyPatch(data, changes, result)) {
            return false;
        }
        data = std::move(result);
    }
    if (data.size() >= 4 && Read32(data.data()) == CoreMagic) {
        return DecodeCore(data, out);
    }
    out = std::move(data);
    return true;
}

namespace {

std::FILE* OpenRead(const std::filesystem::path& path) {
#ifdef _WIN32
    return _wfopen(path.c_str(), L"rb");
#else
    return std::fopen(path.c_str(), "rb");
#endif
}

bool SeekTo(std::FILE* file, u64 offset) {
#ifdef _WIN32
    return _fseeki64(file, static_cast<long long>(offset), SEEK_SET) == 0;
#else
    return fseeko(file, static_cast<off_t>(offset), SEEK_SET) == 0;
#endif
}

/// The bytes of a game file as the game reads it (its .patch applied by ApplyPatch's rules), read a
/// piece at a time from the two files instead of building the patched file in memory.
class PatchedSource {
public:
    bool Open(const std::filesystem::path& file, const std::filesystem::path& patch) {
        if (file.empty()) {
            return false;
        }
        base.reset(OpenRead(file));
        std::error_code ec;
        const u64 base_size = std::filesystem::file_size(file, ec);
        if (!base || ec || base_size > SizeLimit) {
            return false;
        }
        if (patch.empty()) {
            size = base_size;
            pieces.push_back({0, true, 0});
            return true;
        }
        if (!ReadWholeFile(patch, changes) || changes.size() < 12) {
            return false;
        }
        read += changes.size();
        const u64 literals = Read32(changes.data() + 4), total = Read32(changes.data() + 8);
        if (literals > changes.size() || changes.size() - literals < 12 || total > SizeLimit) {
            return false;
        }
        literals_at = changes.size() - size_t(literals);
        const size_t count = (literals_at - 12) / 8;
        u64 length = 0;
        for (size_t i = 0; i < count; ++i) {
            const u32 position = Read32(changes.data() + 12 + 8 * i);
            const u32 offset = Read32(changes.data() + 16 + 8 * i);
            const u64 end =
                i + 1 < count ? Read32(changes.data() + 20 + 8 * i) & 0x7fffffffu : total;
            if ((position & 0x7fffffffu) != length || end < length || end > total) {
                return false;
            }
            const bool from_base = position >> 31;
            const u64 source = from_base ? base_size : literals;
            if (offset > source || end - length > source - offset) {
                return false;
            }
            pieces.push_back({length, from_base, offset});
            length = end;
        }
        size = total;
        return length == total;
    }
    u64 Size() const {
        return size;
    }
    u64 BytesRead() const {
        return read;
    }
    bool Read(u64 offset, u8* out, size_t count) {
        if (offset > size || count > size - offset) {
            return false;
        }
        if (!count) {
            return true;
        }
        // The last piece that starts at or before `offset` holds it.
        auto it = std::upper_bound(pieces.begin(), pieces.end(), offset,
                                   [](u64 at, const Piece& piece) { return at < piece.position; });
        if (it == pieces.begin()) {
            return false;
        }
        --it;
        while (count) {
            if (it == pieces.end()) {
                return false;
            }
            const u64 end = std::next(it) == pieces.end() ? size : std::next(it)->position;
            const size_t take = size_t(std::min<u64>(count, end - offset));
            const u64 from = it->offset + (offset - it->position);
            if (!take) {
                // (an empty piece)
            } else if (it->from_base) {
                if (!SeekTo(base.get(), from) || std::fread(out, 1, take, base.get()) != take) {
                    return false;
                }
                read += take;
            } else {
                std::memcpy(out, changes.data() + literals_at + from, take);
            }
            out += take;
            offset += take;
            count -= take;
            ++it;
        }
        return true;
    }

private:
    struct Piece {
        u64 position; ///< in the patched file
        bool from_base;
        u64 offset; ///< in the base file, or in the patch's new data
    };
    struct Close {
        void operator()(std::FILE* file) const {
            std::fclose(file);
        }
    };
    std::unique_ptr<std::FILE, Close> base;
    std::vector<u8> changes;
    std::vector<Piece> pieces;
    size_t literals_at = 0;
    u64 size = 0;
    u64 read = 0;
};

/// LZ4 back references reach at most 65535 bytes: what a block may need of the one before it.
constexpr size_t Lz4History = 65536;

} // namespace

bool ExtractShaders(const std::filesystem::path& file, const std::filesystem::path& patch,
                    std::span<WantedShader> wanted, ExtractStats* stats) {
    for (WantedShader& shader : wanted) {
        shader.found = false;
        shader.code.clear();
    }
    PatchedSource source;
    if (!source.Open(file, patch)) {
        return false;
    }
    u8 head[32]{};
    const bool core =
        source.Size() >= 4 && source.Read(0, head, 4) && Read32(head) == CoreMagic;
    u64 size = source.Size(), block = 0, blocks = 0;
    std::vector<u8> table;
    if (core) {
        if (source.Size() < 32 || !source.Read(0, head, 32)) {
            return false;
        }
        block = Read32(head + 4);
        size = Read64(head + 8);
        if (!block || size > SizeLimit) {
            return false;
        }
        blocks = (size + block - 1) / block;
        if (32 + 4 * blocks > source.Size()) {
            return false;
        }
        table.resize(size_t(4 * blocks));
        if (!source.Read(32, table.data(), table.size())) {
            return false;
        }
    }

    // What ExtractShader looks at for each shader: its code and the footer search after it.
    struct Range {
        u64 begin, end;
        size_t item;
        std::vector<u8> bytes;
    };
    std::vector<Range> ranges;
    for (size_t i = 0; i < wanted.size(); ++i) {
        const Location& at = wanted[i].location;
        if (at.offset > size || at.length > size - at.offset) {
            continue;
        }
        const u64 end = std::min<u64>(size, at.offset + at.length + FooterSearch);
        ranges.push_back({at.offset, end, i, std::vector<u8>(size_t(end - at.offset))});
    }

    if (!core) {
        for (Range& range : ranges) {
            if (!source.Read(range.begin, range.bytes.data(), range.bytes.size())) {
                return false;
            }
        }
    } else if (!ranges.empty()) {
        std::vector<bool> need(size_t(blocks), false);
        u64 last = 0;
        for (const Range& range : ranges) {
            if (range.end == range.begin) {
                continue;
            }
            for (u64 b = range.begin / block; b <= (range.end - 1) / block; ++b) {
                need[size_t(b)] = true;
                last = std::max(last, b);
            }
        }
        // Where each block starts in the packed file.
        std::vector<u64> starts(size_t(blocks) + 1);
        starts[0] = 32 + 4 * blocks;
        for (u64 b = 0; b < blocks; ++b) {
            starts[size_t(b) + 1] = starts[size_t(b)] + Read32(table.data() + 4 * b);
        }
        const size_t room = size_t(std::min(block, size));
        std::vector<u8> window(Lz4History + room), packed_bytes;
        u64 unpacked = 0;
        // `chained`: every block from the start of the file, each with the tail of the one before.
        const auto unpack = [&](bool chained) {
            size_t history = 0;
            u64 previous = ~0ull;
            for (u64 b = 0; b <= last; ++b) {
                if (!chained && !need[size_t(b)]) {
                    continue;
                }
                const u64 done = b * block;
                const size_t want = size_t(std::min<u64>(size - done, block));
                const u64 packed = Read32(table.data() + 4 * b);
                if (starts[size_t(b)] > source.Size() || packed > source.Size() - starts[size_t(b)]) {
                    return false;
                }
                if (previous + 1 != b) {
                    history = 0;
                }
                u8* const out = window.data() + Lz4History;
                if (packed == want) {
                    if (!source.Read(starts[size_t(b)], out, want)) {
                        return false;
                    }
                } else {
                    packed_bytes.resize(size_t(packed));
                    if (!source.Read(starts[size_t(b)], packed_bytes.data(), packed_bytes.size()) ||
                        !Lz4Block(packed_bytes.data(), packed_bytes.size(), out - history, out,
                                  want)) {
                        return false;
                    }
                }
                ++unpacked;
                for (Range& range : ranges) {
                    const u64 from = std::max(range.begin, done);
                    const u64 to = std::min<u64>(range.end, done + want);
                    if (from < to) {
                        std::memcpy(range.bytes.data() + (from - range.begin), out + (from - done),
                                    size_t(to - from));
                    }
                }
                // The tail of what is unpacked so far, for the next block's back references.
                const size_t keep = std::min(Lz4History, history + want);
                std::memmove(window.data() + Lz4History - keep, out + want - keep, keep);
                history = keep;
                previous = b;
            }
            return true;
        };
        if (!unpack(false)) {
            if (!unpack(true)) {
                return false;
            }
            if (stats) {
                stats->chained = true;
            }
        }
        if (stats) {
            stats->blocks += unpacked;
        }
    }
    if (stats) {
        stats->file_bytes += source.BytesRead();
    }
    for (Range& range : ranges) {
        WantedShader& shader = wanted[range.item];
        Location local = shader.location;
        local.offset = 0;
        shader.found = ExtractShader(range.bytes, local, shader.hash, shader.code);
    }
    return true;
}

bool ExtractShader(std::span<const u8> data, const Location& location, u64 hash,
                   std::vector<u32>& code) {
    if (location.offset > data.size() || location.length > data.size() - location.offset) {
        return false;
    }
    const size_t after = location.offset + location.length;
    const size_t limit = std::min(data.size(), after + FooterSearch);
    for (size_t at = after; at + FooterSize <= limit; ++at) {
        const u8* footer = data.data() + at;
        if (std::memcmp(footer, "OrbShdr", 7)) {
            continue;
        }
        const u32 bits = Read32(footer + 8);
        if (((bits >> 2) & 15) != location.type || bits >> 8 != location.length ||
            Read64(footer + 16) != hash) {
            return false;
        }
        // The code is often not 4-byte aligned in the file.
        code.resize(location.length / 4);
        std::memcpy(code.data(), data.data() + location.offset, location.length);
        return true;
    }
    return false;
}

} // namespace Vulkan::Warmup
