"""Makes DirectXTex's BC7 compute shader (DirectXTex/Shaders/BC7Encode.hlsl, MIT) compile for Vulkan
with glslang, without changing what it computes. Used by CMakeLists.txt at build time:

    python3 -I bc7_hlsl_for_vulkan.py <DirectXTex>/DirectXTex/Shaders/BC7Encode.hlsl <out.hlsl>

Changes (checked on BuserMachine with glslang 15.1 + spirv-val, 2026-12-26):
- for (i = 0; ...) with i declared by an earlier loop (fxc's old scoping) -> for (uint i = 0; ...).
- uint2x4: SPIR-V for Vulkan has no integer matrices (spirv-val rejects them, glslang crashed on a
  shift of a whole one) -> uint4[2] arrays; compress_endpointsN return their result through a first
  out parameter instead.
- Registers: u0 -> u2, b0 -> b3, so the bindings are t0 = 0 (image), t1 = 1, u2 = 2, b3 = 3.
"""
import re
import sys


def convert(text):
    out = re.sub(r"for \(([a-z]) = ", r"for (uint \1 = ", text)
    # compress_endpointsN: prototypes and definitions.
    out = re.sub(r"uint2x4 (compress_endpoints\d)\(inout uint2x4 endPoint",
                 r"void \1(out uint4 quantized_out[2], inout uint4 endPoint[2]", out)
    # Whole-matrix shift at the end of compress_endpoints7.
    out = out.replace("    return quantized << 2;\n",
                      "    quantized[0] <<= 2;\n    quantized[1] <<= 2;\n    quantized_out = quantized;\n    return;\n")
    out = out.replace("    return quantized;\n", "    quantized_out = quantized;\n    return;\n")
    # Declarations: uint2x4 NAME[k]; -> uint4 NAME[k][2];  uint2x4 NAME; -> uint4 NAME[2];
    out = re.sub(r"uint2x4 (\w+)\[(\d+)\];", r"uint4 \1[\2][2];", out)
    out = re.sub(r"uint2x4 (\w+);", r"uint4 \1[2];", out)
    # Calls that use the result, then calls that discard it.
    out = re.sub(r"(\w+) = (compress_endpoints\d)\(", r"\2(/*result*/\1, ", out)
    out = re.sub(r"^(\s*)(compress_endpoints\d)\((?!/\*result\*/)(.*)\);[ \t]*$",
                 r"\1{ uint4 owl_q[2]; \2(owl_q, \3); }", out, flags=re.M)
    out = out.replace("register(u0)", "register(u2)").replace("register(b0)", "register(b3)")
    if "uint2x4" in out.split("candidateRotation", 1)[-1]:
        raise SystemExit("bc7_hlsl_for_vulkan: a uint2x4 is left")
    return out


def main():
    src, dst = sys.argv[1:3]
    with open(src, encoding="utf-8") as f:
        text = f.read()
    with open(dst, "w", encoding="utf-8", newline="\n") as f:
        f.write(convert(text))


if __name__ == "__main__":
    main()
