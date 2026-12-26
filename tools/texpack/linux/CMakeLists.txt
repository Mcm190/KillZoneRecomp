# OWL texconv for Linux (owl_texconv.cpp) on Microsoft's DirectXTex library (MIT), CPU encoders.
#   cmake -S tools/texpack/linux -B out/texconv -DDIRECTXTEX_DIR=<DirectXTex source>
#         -DCMAKE_PREFIX_PATH=<prefix with DirectXMath and sal.h>   (DirectX-Headers: distro package)
cmake_minimum_required(VERSION 3.20)
project(owl_texconv LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(DIRECTXTEX_DIR "" CACHE PATH "DirectXTex source tree (tag may2026, as the Windows texconv.exe)")
if(NOT EXISTS "${DIRECTXTEX_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "Set DIRECTXTEX_DIR to a DirectXTex source tree")
endif()
# One self-contained file for every distro (and the Steam Deck): static libpng, zlib, libstdc++, OpenMP
# (GCC's libgomp: LLVM's libomp ships no static library on Ubuntu) and glibc. Before DirectXTex: its
# FindOpenMP must find libgomp.a.
option(OWL_TEXCONV_STATIC "Link texconv statically" ON)
if(OWL_TEXCONV_STATIC)
    set(CMAKE_FIND_LIBRARY_SUFFIXES .a)
endif()
set(BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(BUILD_SAMPLE OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
add_subdirectory("${DIRECTXTEX_DIR}" directxtex EXCLUDE_FROM_ALL)
find_package(PNG REQUIRED)
add_executable(texconv owl_texconv.cpp)
target_link_libraries(texconv PRIVATE DirectXTex PNG::PNG)
if(OWL_TEXCONV_STATIC)
    target_link_options(texconv PRIVATE -static)
endif()
