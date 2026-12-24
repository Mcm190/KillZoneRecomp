// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: preload of the object-motion vertex shader variants (issue #22).
//
// A motion vertex shader (emit_spirv_special.cpp EmitVertexMotion) reaches its two buffers
// by device address, and the addresses are constants in its SPIR-V. They change from one
// process to the next, so the pipeline warm-up refused these records and every one of them
// (about 250 in a played cache) was compiled again in game, most on the first camera turn
// of a level (110-122 compile waits, 0.5-1 s, at any FOV). The warm-up now loads them and
// moves the three constants (params, params + 16, positions) to this session's addresses:
// the code the driver gets is the one an in-game compile would have produced.
// GOW3_MOTION_PRELOAD=0 restores the old refusal (for A/B tests).
#pragma once

#include <atomic>
#include <cstdlib>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "common/types.h"
#include "shader_recompiler/runtime_info.h"

namespace Vulkan::MotionPreload {

// Set by the warm-up loader around one stage: LoadShaderMeta then accepts a motion vertex
// shader, and the loader rebases its binary (Rebase) before making a module of it.
inline thread_local bool accept = false;
inline std::atomic<u32> rebased{0};
inline std::atomic<u32> refused{0};

inline bool Enabled() {
    static const bool on = [] {
        const char* env = std::getenv("GOW3_MOTION_PRELOAD");
        return !(env && env[0] == '0');
    }();
    return on && Shader::MotionVectors::params_address != 0 &&
           Shader::MotionVectors::positions_address != 0;
}

// The base addresses are the first operand of a 64-bit OpIAdd whose second operand is an
// OpIMul (base + index * stride). Exactly three distinct ones are expected, two of them 16
// apart (params, params + 16); anything else is left alone and the caller refuses the record.
inline bool Rebase(std::vector<u32>& spv) {
    constexpr u32 OpTypeInt = 21, OpConstant = 43, OpIAdd = 128, OpIMul = 132;
    if (spv.size() < 5 || spv[0] != 0x07230203u) {
        return false;
    }
    std::unordered_set<u32> u64_types;
    std::unordered_map<u32, std::pair<size_t, u64>> constants; // id -> (word, value)
    std::unordered_set<u32> products;
    std::vector<std::pair<u32, u32>> adds; // 64-bit OpIAdd operands
    for (size_t i = 5; i < spv.size();) {
        const u32 words = spv[i] >> 16;
        const u32 op = spv[i] & 0xffff;
        if (words == 0 || i + words > spv.size()) {
            return false;
        }
        if (op == OpTypeInt && words == 4 && spv[i + 2] == 64) {
            u64_types.insert(spv[i + 1]);
        } else if (op == OpConstant && words == 5 && u64_types.contains(spv[i + 1])) {
            constants[spv[i + 2]] = {i + 3, u64(spv[i + 3]) | (u64(spv[i + 4]) << 32)};
        } else if (op == OpIMul && words == 5) {
            products.insert(spv[i + 2]);
        } else if (op == OpIAdd && words == 5 && u64_types.contains(spv[i + 1])) {
            adds.emplace_back(spv[i + 3], spv[i + 4]);
        }
        i += words;
    }
    std::set<u64> bases;
    for (const auto& [base, product] : adds) {
        const auto it = constants.find(base);
        if (it != constants.end() && products.contains(product)) {
            bases.insert(it->second.second);
        }
    }
    if (bases.size() != 3) {
        return false;
    }
    u64 params = 0;
    u32 pairs = 0;
    for (const u64 value : bases) {
        if (bases.contains(value + 16)) {
            params = value;
            ++pairs;
        }
    }
    if (pairs != 1) {
        return false;
    }
    u64 positions = 0;
    for (const u64 value : bases) {
        if (value != params && value != params + 16) {
            positions = value;
        }
    }
    const u64 new_params = Shader::MotionVectors::params_address;
    const u64 new_positions = Shader::MotionVectors::positions_address;
    for (const auto& [id, constant] : constants) {
        const auto [word, value] = constant;
        u64 to;
        if (value == params) {
            to = new_params;
        } else if (value == params + 16) {
            to = new_params + 16;
        } else if (value == positions) {
            to = new_positions;
        } else {
            continue;
        }
        spv[word] = u32(to);
        spv[word + 1] = u32(to >> 32);
    }
    return true;
}

} // namespace Vulkan::MotionPreload
