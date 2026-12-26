# OWL texconv for Linux (owl_texconv.cpp) on Microsoft's DirectXTex library (MIT): CPU encoders, and BC7 on
# the GPU through Vulkan with DirectXTex's BC7 compute shader (gpu_bc7.cpp; needs glslang and Vulkan headers).
#   cmake -S tools/texpack/linux -B out/texconv -DDIRECTXTEX_DIR=<DirectXTex source>
#         -DCMAKE_PREFIX_PATH=<prefix with DirectXMath and sal.h>   (DirectX-Headers: distro package)
cmake_minimum_required(VERSION 3.20)
project(owl_texconv LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(DIRECTXTEX_DIR "" CACHE PATH "DirectXTex source tree (tag may2026, as the Windows texconv.exe)")
if(NOT EXISTS "${DIRECTXTEX_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "Set DIRECTXTEX_DIR to a DirectXTex source tree")
endif()
# One file for every distro (and the Steam Deck): static libpng, zlib, libstdc++ and OpenMP (GCC's libgomp:
# LLVM's libomp ships no static library on Ubuntu); only glibc (2.39, Ubuntu 24.04) stays dynamic, so that
# libvulkan.so.1 can be opened at run time. Before DirectXTex: its FindOpenMP must find libgomp.a.
option(OWL_TEXCONV_STATIC "Link texconv's libraries statically" ON)
if(OWL_TEXCONV_STATIC)
    set(CMAKE_FIND_LIBRARY_SUFFIXES .a)
endif()
set(BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(BUILD_SAMPLE OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
add_subdirectory("${DIRECTXTEX_DIR}" directxtex EXCLUDE_FROM_ALL)
find_package(PNG REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_program(GLSLANG glslang REQUIRED)
find_path(VULKAN_INCLUDE vulkan/vulkan.h REQUIRED)
set(BC7_HLSL "${DIRECTXTEX_DIR}/DirectXTex/Shaders/BC7Encode.hlsl")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bc7_spirv.h"
    COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/build_bc7_spirv.py" "${BC7_HLSL}" "${GLSLANG}"
            "${CMAKE_CURRENT_BINARY_DIR}/bc7_spirv.h"
    DEPENDS "${BC7_HLSL}" "${CMAKE_CURRENT_SOURCE_DIR}/build_bc7_spirv.py" "${CMAKE_CURRENT_SOURCE_DIR}/bc7_hlsl_for_vulkan.py")
add_executable(texconv owl_texconv.cpp gpu_bc7.cpp wic_cubic.cpp "${CMAKE_CURRENT_BINARY_DIR}/bc7_spirv.h")
target_include_directories(texconv PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${VULKAN_INCLUDE}")
find_package(OpenMP REQUIRED)
target_link_libraries(texconv PRIVATE DirectXTex PNG::PNG OpenMP::OpenMP_CXX ${CMAKE_DL_LIBS})
if(OWL_TEXCONV_STATIC)
    target_link_options(texconv PRIVATE -static-libstdc++ -static-libgcc)
endif()
