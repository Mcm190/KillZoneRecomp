// SPDX-License-Identifier: GPL-2.0-or-later
// OWL 1.4 (B25, B62): runs the real post-process shader (post_process.frag) on the GPU, off screen.
// 1. With the picture options at their defaults (adjust 0) every one of the 16.7 million 8-bit
//    colours comes out byte for byte as from the shader given as argv[1] (the owl-1.4 one, compiled
//    by tests/post_process_ab.sh), in the SDR pass (sRGB view and 10-bit style UNORM input) and the
//    HDR10 expansion (hdr 2). Without argv[1] this part is skipped.
// 2. Brightness / contrast / saturation / gamma, the colour-vision filter and CAS give what
//    Gow3Graphics::PicturePixel / CasPixel (gow3_graphics.h) compute on the CPU, within 2/255
//    (colour vision: or within 0.006 in linear light; nearest sampling, one texel exactly).
// No Vulkan device: prints SKIP and exits 0.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>
#include <vulkan/vulkan.h>
#include "gow3_graphics.h"
#include "video_core/host_shaders/fs_tri_vert.h"
#include "video_core/host_shaders/post_process_frag.h"

namespace {

constexpr uint32_t Size = 4096; // 4096 x 4096 = every 8-bit RGB colour once
VkInstance instance;
VkPhysicalDevice gpu;
VkDevice device;
VkQueue queue;
uint32_t family = 0;
VkCommandPool pool;

#define CHECK(call)                                                                                \
    do {                                                                                           \
        const VkResult r_ = (call);                                                                \
        if (r_ != VK_SUCCESS) {                                                                    \
            std::fprintf(stderr, "%s failed: %d (line %d)\n", #call, int(r_), __LINE__);          \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (0)

// The pass's push constants (PostProcessingPass::Settings, pp_pass.h).
struct Settings {
    float gamma = 1.0f;
    uint32_t hdr = 0, srgb_input = 0;
    float paper_white = 200.0f, peak = 1000.0f;
    uint32_t hud_split = 0;
    uint32_t adjust = 0;
    float brightness = 0.0f, contrast = 1.0f, saturation = 1.0f, picture_gamma = 1.0f, cas = 0.0f;
    float vision[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
};
static_assert(sizeof(Settings) == 96);

uint32_t MemoryType(uint32_t bits, VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties(gpu, &props);
    for (uint32_t i = 0; i < props.memoryTypeCount; ++i) {
        if ((bits >> i & 1) && (props.memoryTypes[i].propertyFlags & want) == want) return i;
    }
    std::fprintf(stderr, "no memory type\n");
    std::exit(1);
}

struct Image {
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
};
Image MakeImage(VkFormat format, VkImageUsageFlags usage) {
    Image out;
    const VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D, format,
                               {Size, Size, 1}, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL, usage,
                               VK_SHARING_MODE_EXCLUSIVE, 0, nullptr, VK_IMAGE_LAYOUT_UNDEFINED};
    CHECK(vkCreateImage(device, &ci, nullptr, &out.image));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(device, out.image, &req);
    const VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, req.size,
                                  MemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
    CHECK(vkAllocateMemory(device, &ai, nullptr, &out.memory));
    CHECK(vkBindImageMemory(device, out.image, out.memory, 0));
    const VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, out.image,
                                   VK_IMAGE_VIEW_TYPE_2D, format, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    CHECK(vkCreateImageView(device, &vi, nullptr, &out.view));
    return out;
}

struct Buffer {
    VkBuffer buffer{};
    VkDeviceMemory memory{};
    void* data = nullptr;
};
Buffer MakeBuffer(VkDeviceSize size) {
    Buffer out;
    const VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, size,
                                VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                VK_SHARING_MODE_EXCLUSIVE, 0, nullptr};
    CHECK(vkCreateBuffer(device, &ci, nullptr, &out.buffer));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device, out.buffer, &req);
    const VkMemoryAllocateInfo ai{
        VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, req.size,
        MemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
    CHECK(vkAllocateMemory(device, &ai, nullptr, &out.memory));
    CHECK(vkBindBufferMemory(device, out.buffer, out.memory, 0));
    CHECK(vkMapMemory(device, out.memory, 0, VK_WHOLE_SIZE, 0, &out.data));
    return out;
}

void Barrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to) {
    const VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_WRITE_BIT,
                                 VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, from, to,
                                 VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image,
                                 {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr,
                         0, nullptr, 1, &b);
}

template <typename F>
void Submit(F record) {
    VkCommandBuffer cmd;
    const VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool,
                                         VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    CHECK(vkAllocateCommandBuffers(device, &ai, &cmd));
    const VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr,
                                      VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
    CHECK(vkBeginCommandBuffer(cmd, &bi));
    record(cmd);
    CHECK(vkEndCommandBuffer(cmd));
    const VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr, 1, &cmd, 0, nullptr};
    CHECK(vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE));
    CHECK(vkQueueWaitIdle(queue));
    vkFreeCommandBuffers(device, pool, 1, &cmd);
}

VkShaderModule Module(const uint32_t* code, size_t bytes) {
    const VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, bytes, code};
    VkShaderModule m;
    CHECK(vkCreateShaderModule(device, &ci, nullptr, &m));
    return m;
}

VkDescriptorSetLayout set_layout;
VkPipelineLayout layout;
VkSampler sampler;         // as pp_pass.cpp: linear (the default A/B)
VkSampler sampler_nearest; // the maths checks: one texel exactly (no blend with the next row)

VkPipeline MakePipeline(VkShaderModule vs, VkShaderModule fs, VkFormat format) {
    const VkPipelineShaderStageCreateInfo stages[] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", nullptr},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", nullptr}};
    const VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    const VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
                                                          nullptr, 0, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE};
    const VkViewport viewport{0, 0, float(Size), float(Size), 0, 1};
    const VkRect2D scissor{{0, 0}, {Size, Size}};
    const VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, nullptr, 0, 1,
                                               &viewport, 1, &scissor};
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState blend{};
    blend.colorWriteMask = 0xf;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 1;
    cb.pAttachments = &blend;
    const VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, nullptr, 0, 1,
                                                  &format, VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED};
    VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rendering};
    ci.stageCount = 2;
    ci.pStages = stages;
    ci.pVertexInputState = &vertex;
    ci.pInputAssemblyState = &assembly;
    ci.pViewportState = &vp;
    ci.pRasterizationState = &raster;
    ci.pMultisampleState = &ms;
    ci.pColorBlendState = &cb;
    ci.layout = layout;
    VkPipeline p;
    CHECK(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr, &p));
    return p;
}

// Draws `input` through `pipeline` into `output` and reads it back into `out` (Size*Size words).
void Run(VkPipeline pipeline, const Image& input, const Image& output, const Settings& s, Buffer& readback,
         std::vector<uint32_t>& out, VkSampler with = sampler) {
    VkDescriptorPool dpool;
    const VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 3};
    const VkDescriptorPoolCreateInfo pci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 1, 1, &ps};
    CHECK(vkCreateDescriptorPool(device, &pci, nullptr, &dpool));
    VkDescriptorSet set;
    const VkDescriptorSetAllocateInfo sai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, dpool, 1, &set_layout};
    CHECK(vkAllocateDescriptorSets(device, &sai, &set));
    const VkDescriptorImageInfo info{with, input.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet writes[3];
    for (uint32_t b = 0; b < 3; ++b) {
        writes[b] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, b, 0, 1,
                     VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &info, nullptr, nullptr};
    }
    vkUpdateDescriptorSets(device, 3, writes, 0, nullptr);
    Submit([&](VkCommandBuffer cmd) {
        Barrier(cmd, output.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        color.imageView = output.view;
        color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = {{0, 0}, {Size, Size}};
        ri.layerCount = 1;
        ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &color;
        vkCmdBeginRendering(cmd, &ri);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, nullptr);
        vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Settings), &s);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
        Barrier(cmd, output.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        const VkBufferImageCopy copy{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {Size, Size, 1}};
        vkCmdCopyImageToBuffer(cmd, output.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback.buffer, 1, &copy);
    });
    out.resize(size_t(Size) * Size);
    std::memcpy(out.data(), readback.data, out.size() * 4);
    vkDestroyDescriptorPool(device, dpool, nullptr);
}

uint32_t Texel(uint32_t i) { return 0xff000000u | i; } // R = i & 255, G = i >> 8 & 255, B = i >> 16
float Channel(uint32_t word, int c) { return float(word >> (8 * c) & 255) / 255.0f; }

} // namespace

int main(int argc, char** argv) {
    namespace G = Gow3Graphics;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    // Device.
    const VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO, nullptr, "post-process-pixels-test", 1, nullptr, 0,
                                VK_API_VERSION_1_3};
    const VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, nullptr, 0, &app};
    if (vkCreateInstance(&ici, nullptr, &instance) != VK_SUCCESS) {
        std::printf("SKIP: no Vulkan\n");
        return 0;
    }
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(instance, &count, nullptr);
    if (!count) {
        std::printf("SKIP: no Vulkan device\n");
        return 0;
    }
    std::vector<VkPhysicalDevice> gpus(count);
    vkEnumeratePhysicalDevices(instance, &count, gpus.data());
    gpu = gpus[0];
    for (auto candidate : gpus) { // a discrete GPU if there is one (the one the game uses)
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(candidate, &p);
        if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
            gpu = candidate;
            break;
        }
    }
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(gpu, &props);
    std::printf("GPU: %s\n", props.deviceName);
    uint32_t families = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &families, nullptr);
    std::vector<VkQueueFamilyProperties> fp(families);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &families, fp.data());
    for (uint32_t i = 0; i < families; ++i) {
        if (fp[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
            family = i;
            break;
        }
    }
    const float priority = 1.0f;
    const VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, family, 1, &priority};
    VkPhysicalDeviceVulkan13Features v13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    v13.dynamicRendering = VK_TRUE;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &v13, 0, 1, &qci};
    CHECK(vkCreateDevice(gpu, &dci, nullptr, &device));
    vkGetDeviceQueue(device, family, 0, &queue);
    const VkCommandPoolCreateInfo cpi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, 0, family};
    CHECK(vkCreateCommandPool(device, &cpi, nullptr, &pool));

    // Layout as pp_pass.cpp: three combined image samplers, 96 bytes of fragment push constants.
    VkDescriptorSetLayoutBinding bindings[3];
    for (uint32_t b = 0; b < 3; ++b) {
        bindings[b] = {b, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    }
    const VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 3, bindings};
    CHECK(vkCreateDescriptorSetLayout(device, &dl, nullptr, &set_layout));
    const VkPushConstantRange range{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Settings)};
    const VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &set_layout, 1, &range};
    CHECK(vkCreatePipelineLayout(device, &pl, nullptr, &layout));
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.maxLod = 0.25f;
    CHECK(vkCreateSampler(device, &si, nullptr, &sampler));
    si.magFilter = si.minFilter = VK_FILTER_NEAREST;
    CHECK(vkCreateSampler(device, &si, nullptr, &sampler_nearest));

    // Inputs: every colour once, through an sRGB view (srgb_input 0) and a UNORM one (srgb_input 1).
    const VkImageUsageFlags in_usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    const VkImageUsageFlags out_usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    Image in_srgb = MakeImage(VK_FORMAT_R8G8B8A8_SRGB, in_usage);
    Image in_unorm = MakeImage(VK_FORMAT_R8G8B8A8_UNORM, in_usage);
    Image out_sdr = MakeImage(VK_FORMAT_R8G8B8A8_UNORM, out_usage);
    Image out_hdr = MakeImage(VK_FORMAT_A2B10G10R10_UNORM_PACK32, out_usage);
    Buffer staging = MakeBuffer(VkDeviceSize(Size) * Size * 4);
    auto* texels = static_cast<uint32_t*>(staging.data);
    for (uint32_t i = 0; i < Size * Size; ++i) texels[i] = Texel(i);
    Submit([&](VkCommandBuffer cmd) {
        const VkBufferImageCopy copy{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {Size, Size, 1}};
        for (const Image* img : {&in_srgb, &in_unorm}) {
            Barrier(cmd, img->image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            vkCmdCopyBufferToImage(cmd, staging.buffer, img->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            Barrier(cmd, img->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
    });
    Buffer readback = MakeBuffer(VkDeviceSize(Size) * Size * 4);

    const VkShaderModule vs = Module(FS_TRI_VERT, sizeof(FS_TRI_VERT));
    const VkShaderModule fs_new = Module(POST_PROCESS_FRAG, sizeof(POST_PROCESS_FRAG));
    const VkPipeline new_sdr = MakePipeline(vs, fs_new, VK_FORMAT_R8G8B8A8_UNORM);
    const VkPipeline new_hdr = MakePipeline(vs, fs_new, VK_FORMAT_A2B10G10R10_UNORM_PACK32);
    std::vector<uint32_t> a, b;

    // 1. Defaults against the old shader.
    if (argc > 1) {
        std::ifstream file(argv[1], std::ios::binary);
        std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        assert(!bytes.empty() && bytes.size() % 4 == 0);
        std::vector<uint32_t> code(bytes.size() / 4);
        std::memcpy(code.data(), bytes.data(), bytes.size());
        const VkShaderModule fs_old = Module(code.data(), bytes.size());
        const VkPipeline old_sdr = MakePipeline(vs, fs_old, VK_FORMAT_R8G8B8A8_UNORM);
        const VkPipeline old_hdr = MakePipeline(vs, fs_old, VK_FORMAT_A2B10G10R10_UNORM_PACK32);
        const G::Picture defaults = G::MakePicture(0, 100, 100, 100, 0.0f, 0, 100);
        assert(defaults.adjust == 0);
        struct Case { const char* name; uint32_t hdr, srgb; bool hdr_out; };
        const Case cases[] = {{"SDR, sRGB view", 0, 0, false}, {"SDR, UNORM input (srgb_input)", 0, 1, false},
                              {"HDR10 expand (hdr 2)", 2, 0, true}, {"HDR10 expand, srgb_input", 2, 1, true}};
        for (const auto& c : cases) {
            Settings s;
            s.hdr = c.hdr;
            s.srgb_input = c.srgb;
            const Image& in = c.srgb ? in_unorm : in_srgb;
            Run(c.hdr_out ? old_hdr : old_sdr, in, c.hdr_out ? out_hdr : out_sdr, s, readback, a);
            Run(c.hdr_out ? new_hdr : new_sdr, in, c.hdr_out ? out_hdr : out_sdr, s, readback, b);
            size_t differ = 0;
            for (size_t i = 0; i < a.size(); ++i) differ += a[i] != b[i];
            std::printf("Defaults, %s: %zu of %zu pixels differ from the owl-1.4 shader\n", c.name, differ, a.size());
            assert(differ == 0);
        }
    } else {
        std::printf("Defaults vs the owl-1.4 shader: skipped (no reference SPIR-V given)\n");
    }

    // 2. The adjustments against the CPU (every 997th colour).
    const auto compare = [&](const char* name, const G::Picture& p, bool cas_on) {
        Settings s;
        s.adjust = p.adjust;
        s.brightness = p.brightness;
        s.contrast = p.contrast;
        s.saturation = p.saturation;
        s.picture_gamma = p.gamma;
        s.cas = p.cas;
        std::memcpy(s.vision, p.vision, sizeof(s.vision));
        Run(new_sdr, in_srgb, out_sdr, s, readback, b, sampler_nearest);
        float worst = 0.0f, worst_got = 0.0f, worst_want = 0.0f;
        uint32_t worst_at = 0;
        int worst_c = 0;
        size_t changed = 0, checked = 0;
        for (uint32_t i = 0; i < Size * Size; i += 997) {
            const uint32_t x = i % Size, y = i / Size;
            if (x == 0 || y == 0 || x == Size - 1 || y == Size - 1) continue;
            std::array<float, 3> e{};
            for (int c = 0; c < 3; ++c) {
                float lin = G::SrgbDecode(Channel(Texel(i), c));
                if (cas_on) {
                    std::array<float, 8> n{};
                    const int dx[] = {-1, 0, 1, -1, 1, -1, 0, 1}, dy[] = {-1, -1, -1, 0, 0, 1, 1, 1};
                    for (int k = 0; k < 8; ++k) {
                        n[size_t(k)] = G::SrgbDecode(Channel(Texel((y + dy[k]) * Size + x + dx[k]), c));
                    }
                    lin = G::CasPixel(p.cas, lin, n);
                }
                e[size_t(c)] = G::SrgbEncode(lin);
            }
            const auto want = G::PicturePixel(p, e);
            for (int c = 0; c < 3; ++c) {
                const float got = Channel(b[i], c);
                // The colour-vision rows partly cancel (0.60 R - 0.69 G + 1.09 B for protanopia's blue): the
                // GPU's own sRGB decode of the 8-bit input (a few 1/1000 off the CPU's) then shows in dark
                // results, where the encode curve is steep. There the difference is taken in linear light.
                const bool dark_vision = (p.adjust & G::PictureVision) &&
                                         std::abs(G::SrgbDecode(got) - G::SrgbDecode(want[size_t(c)])) <= 0.006f;
                if (!dark_vision && std::abs(got - want[size_t(c)]) > worst) {
                    worst = std::abs(got - want[size_t(c)]);
                    worst_at = i;
                    worst_got = got;
                    worst_want = want[size_t(c)];
                    worst_c = c;
                }
                changed += std::abs(got - Channel(Texel(i), c)) > 1.5f / 255.0f;
            }
            ++checked;
        }
        std::printf("%s: worst difference from the CPU %.1f/255 over %zu pixels (%zu channels changed)\n", name,
                    worst * 255.0f, checked, changed);
        if (worst > 2.0f / 255.0f + 1e-4f) {
            std::printf("  worst at colour %06x channel %d: GPU %.1f, CPU %.1f (of 255)\n", Texel(worst_at) & 0xffffff,
                        worst_c, worst_got * 255.0f, worst_want * 255.0f);
        }
        assert(worst <= 2.0f / 255.0f + 1e-4f);
        assert(changed > checked / 4); // it did change the picture
    };
    compare("Brightness +20", G::MakePicture(20, 100, 100, 100, 0.0f, 0, 100), false);
    compare("Contrast 130%", G::MakePicture(0, 130, 100, 100, 0.0f, 0, 100), false);
    compare("Saturation 40%", G::MakePicture(0, 100, 40, 100, 0.0f, 0, 100), false);
    compare("Gamma 140%", G::MakePicture(0, 100, 100, 140, 0.0f, 0, 100), false);
    compare("All four", G::MakePicture(-10, 115, 150, 80, 0.0f, 0, 100), false);
    compare("Protanopia 100%", G::MakePicture(0, 100, 100, 100, 0.0f, 1, 100), false);
    compare("Deuteranopia 60%", G::MakePicture(0, 100, 100, 100, 0.0f, 2, 60), false);
    compare("Tritanopia 100%", G::MakePicture(0, 100, 100, 100, 0.0f, 3, 100), false);
    compare("CAS 75% + contrast", G::MakePicture(0, 120, 100, 100, 0.75f, 0, 100), true);
    std::printf("post-process-pixels-test OK\n");
    vkDeviceWaitIdle(device);
    return 0;
}
