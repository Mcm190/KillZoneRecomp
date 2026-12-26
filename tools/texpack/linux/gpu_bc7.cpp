// OWL texconv for Linux: BC7 on the GPU through Vulkan (see gpu_bc7.h).
//
// DirectXTex's BCDirectCompute.cpp (D3D11) in Vulkan terms: per image, TryMode456 -> err1; unless
// "quick", TryMode137 for modes 1 (err1 -> err2), 3 (err2 -> err1), 7 (err1 -> err2); with 3 subsets,
// TryMode02 for modes 0 (err2 -> err1) and 2 (err1 -> err2); EncodeBlock from err2 (err1 when quick) to
// the output. The error buffers are indexed by the absolute block number, as there. D3D reads past the
// texture's edge as 0: the input image here is padded with zeros to whole 4x4 blocks, which gives the
// shader the same values. libvulkan.so.1 is opened at run time, so texconv also runs without Vulkan.

#include "gpu_bc7.h"
#include "bc7_spirv.h"

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include <dlfcn.h>

#include <algorithm>
#include <cstring>
#include <vector>

using namespace DirectX;

namespace OwlGpuBC7 {
namespace {

#define OWL_VK_INSTANCE_FUNCS(X) \
    X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties) \
    X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkGetPhysicalDeviceMemoryProperties) X(vkCreateDevice) \
    X(vkGetDeviceProcAddr)
#define OWL_VK_DEVICE_FUNCS(X) \
    X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) \
    X(vkAllocateMemory) X(vkFreeMemory) X(vkBindBufferMemory) X(vkMapMemory) X(vkUnmapMemory) X(vkCreateImage) \
    X(vkDestroyImage) X(vkGetImageMemoryRequirements) X(vkBindImageMemory) X(vkCreateImageView) \
    X(vkDestroyImageView) X(vkCreateShaderModule) X(vkDestroyShaderModule) X(vkCreateDescriptorSetLayout) \
    X(vkDestroyDescriptorSetLayout) X(vkCreatePipelineLayout) X(vkDestroyPipelineLayout) \
    X(vkCreateComputePipelines) X(vkDestroyPipeline) X(vkCreateDescriptorPool) X(vkDestroyDescriptorPool) \
    X(vkAllocateDescriptorSets) X(vkFreeDescriptorSets) X(vkUpdateDescriptorSets) X(vkCreateCommandPool) X(vkDestroyCommandPool) \
    X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkResetCommandBuffer) \
    X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) X(vkCmdDispatch) X(vkCmdPipelineBarrier) \
    X(vkCmdCopyBufferToImage) X(vkCreateFence) X(vkDestroyFence) X(vkWaitForFences) X(vkResetFences) \
    X(vkQueueSubmit) X(vkDeviceWaitIdle)

constexpr uint32_t kBC7Format = 98;        // DXGI_FORMAT_BC7_UNORM, the shader's g_format
constexpr uint32_t kBatchBlocks = 16384;   // blocks per pass (TryMode137/02: one workgroup per block)
constexpr uint32_t kBatchesPerSubmit = 4;  // ~65k blocks per submit: well inside the GPU job timeout
constexpr uint32_t kPassesPerBatch = 7;    // 456, 137 x3, 02 x2, encode
constexpr VkDescriptorType kTypes[4] = {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                                        VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC};

struct Constants {  // cbCS, as ConstantsBC6HBC7
    uint32_t tex_width, num_block_x, format, mode_id, start_block_id, num_total_blocks;
    float alpha_weight;
    uint32_t reserved;
};
static_assert(sizeof(Constants) == 32, "cbCS layout");

struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize size = 0;
    void* mapped = nullptr;
};

} // namespace

class Encoder {
public:
    void* lib = nullptr;
    PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr = nullptr;
    PFN_vkCreateInstance vkCreateInstance = nullptr;
#define OWL_DECLARE(name) PFN_##name name = nullptr;
    OWL_VK_INSTANCE_FUNCS(OWL_DECLARE)
    OWL_VK_DEVICE_FUNCS(OWL_DECLARE)
#undef OWL_DECLARE
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties props{};
    VkPhysicalDeviceMemoryProperties memprops{};
    VkDevice device = VK_NULL_HANDLE;
    uint32_t family = 0;
    VkQueue queue = VK_NULL_HANDLE;
    VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
    VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
    VkPipeline p456 = VK_NULL_HANDLE, p137 = VK_NULL_HANDLE, p02 = VK_NULL_HANDLE, pencode = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkCommandPool cmd_pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    uint32_t ubo_stride = 256;

    ~Encoder();
    bool Init(std::string& name, std::string& why);
    int FindMemory(uint32_t bits, VkMemoryPropertyFlags want) const;
    bool MakeBuffer(Buffer& b, VkDeviceSize size, VkBufferUsageFlags usage, bool host);
    void FreeBuffer(Buffer& b);
    VkPipeline MakePipeline(const uint32_t* code, size_t bytes);
    HRESULT CompressImage(const Image& src, const Image& dst, TEX_COMPRESS_FLAGS flags, float alpha_weight);
    bool Submit();
};

void EncoderDeleter::operator()(Encoder* e) const { delete e; }

Encoder::~Encoder() {
    if (device) {
        vkDeviceWaitIdle(device);
        if (fence) vkDestroyFence(device, fence, nullptr);
        if (cmd_pool) vkDestroyCommandPool(device, cmd_pool, nullptr);
        if (pool) vkDestroyDescriptorPool(device, pool, nullptr);
        for (VkPipeline p : {p456, p137, p02, pencode})
            if (p) vkDestroyPipeline(device, p, nullptr);
        if (pipeline_layout) vkDestroyPipelineLayout(device, pipeline_layout, nullptr);
        if (set_layout) vkDestroyDescriptorSetLayout(device, set_layout, nullptr);
        vkDestroyDevice(device, nullptr);
    }
    if (instance) vkDestroyInstance(instance, nullptr);
    if (lib) dlclose(lib);
}

int Encoder::FindMemory(uint32_t bits, VkMemoryPropertyFlags want) const {
    for (uint32_t i = 0; i < memprops.memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (memprops.memoryTypes[i].propertyFlags & want) == want) return static_cast<int>(i);
    return -1;
}

bool Encoder::MakeBuffer(Buffer& b, VkDeviceSize size, VkBufferUsageFlags usage, bool host) {
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = size;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(device, &info, nullptr, &b.buffer) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device, b.buffer, &req);
    int type = host ? FindMemory(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT |
                                                         VK_MEMORY_PROPERTY_HOST_CACHED_BIT)
                    : FindMemory(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (host && type < 0)
        type = FindMemory(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (type < 0) return false;
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = static_cast<uint32_t>(type);
    if (vkAllocateMemory(device, &alloc, nullptr, &b.memory) != VK_SUCCESS) return false;
    if (vkBindBufferMemory(device, b.buffer, b.memory, 0) != VK_SUCCESS) return false;
    if (host && vkMapMemory(device, b.memory, 0, VK_WHOLE_SIZE, 0, &b.mapped) != VK_SUCCESS) return false;
    b.size = size;
    return true;
}

void Encoder::FreeBuffer(Buffer& b) {
    if (b.buffer) vkDestroyBuffer(device, b.buffer, nullptr);
    if (b.memory) vkFreeMemory(device, b.memory, nullptr);
    b = Buffer{};
}

VkPipeline Encoder::MakePipeline(const uint32_t* code, size_t bytes) {
    VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    sm.codeSize = bytes;
    sm.pCode = code;
    VkShaderModule module;
    if (vkCreateShaderModule(device, &sm, nullptr, &module) != VK_SUCCESS) return VK_NULL_HANDLE;
    VkComputePipelineCreateInfo info{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    info.stage.module = module;
    // The entry point keeps its HLSL name (glslang -e).
    static const char* names[] = {"TryMode456CS", "TryMode137CS", "TryMode02CS", "EncodeBlockCS"};
    const char* name = code == kBC7_TryMode456CS ? names[0] : code == kBC7_TryMode137CS ? names[1]
                     : code == kBC7_TryMode02CS ? names[2] : names[3];
    info.stage.pName = name;
    info.layout = pipeline_layout;
    VkPipeline pipeline = VK_NULL_HANDLE;
    if (vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline) != VK_SUCCESS)
        pipeline = VK_NULL_HANDLE;
    vkDestroyShaderModule(device, module, nullptr);
    return pipeline;
}

bool Encoder::Init(std::string& name, std::string& why) {
    lib = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!lib) { why = "no Vulkan loader (libvulkan.so.1)"; return false; }
    vkGetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(lib, "vkGetInstanceProcAddr"));
    if (!vkGetInstanceProcAddr) { why = "libvulkan.so.1 without vkGetInstanceProcAddr"; return false; }
    vkCreateInstance = reinterpret_cast<PFN_vkCreateInstance>(vkGetInstanceProcAddr(nullptr, "vkCreateInstance"));
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "OWL texconv";
    app.apiVersion = VK_API_VERSION_1_2;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    if (!vkCreateInstance || vkCreateInstance(&ici, nullptr, &instance) != VK_SUCCESS) {
        why = "vkCreateInstance failed"; return false;
    }
#define OWL_LOAD_I(fn) fn = reinterpret_cast<PFN_##fn>(vkGetInstanceProcAddr(instance, #fn)); if (!fn) { why = #fn; return false; }
    OWL_VK_INSTANCE_FUNCS(OWL_LOAD_I)
#undef OWL_LOAD_I
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(instance, &n, nullptr);
    std::vector<VkPhysicalDevice> devices(n);
    if (n) vkEnumeratePhysicalDevices(instance, &n, devices.data());
    // A discrete GPU first, then an integrated one (the Steam Deck); never a CPU (llvmpipe) device,
    // which is slower than the CPU encoder.
    int best = -1, best_rank = 0;
    for (uint32_t i = 0; i < n; ++i) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(devices[i], &p);
        const int rank = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3
                       : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2
                       : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU ? 1 : 0;
        if (rank > best_rank && p.apiVersion >= VK_API_VERSION_1_1) { best = static_cast<int>(i); best_rank = rank; }
    }
    if (best < 0) { why = "no Vulkan GPU"; return false; }
    physical = devices[static_cast<size_t>(best)];
    vkGetPhysicalDeviceProperties(physical, &props);
    vkGetPhysicalDeviceMemoryProperties(physical, &memprops);
    name = props.deviceName;
    // A compute-only queue when there is one (AMD: a longer GPU job timeout than the graphics queue).
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &n, nullptr);
    std::vector<VkQueueFamilyProperties> families(n);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &n, families.data());
    int chosen = -1;
    for (uint32_t i = 0; i < n; ++i) {
        const VkQueueFlags f = families[i].queueFlags;
        if ((f & VK_QUEUE_COMPUTE_BIT) && !(f & VK_QUEUE_GRAPHICS_BIT)) { chosen = static_cast<int>(i); break; }
    }
    for (uint32_t i = 0; chosen < 0 && i < n; ++i)
        if (families[i].queueFlags & VK_QUEUE_COMPUTE_BIT) chosen = static_cast<int>(i);
    if (chosen < 0) { why = "no compute queue"; return false; }
    family = static_cast<uint32_t>(chosen);
    const float priority = 1.0f;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = family;
    qci.queueCount = 1;
    qci.pQueuePriorities = &priority;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    if (vkCreateDevice(physical, &dci, nullptr, &device) != VK_SUCCESS) { why = "vkCreateDevice failed"; return false; }
#define OWL_LOAD_D(fn) fn = reinterpret_cast<PFN_##fn>(vkGetDeviceProcAddr(device, #fn)); if (!fn) { why = #fn; return false; }
    OWL_VK_DEVICE_FUNCS(OWL_LOAD_D)
#undef OWL_LOAD_D
    vkGetDeviceQueue(device, family, 0, &queue);

    VkDescriptorSetLayoutBinding bindings[4]{};
    for (uint32_t i = 0; i < 4; ++i) {
        bindings[i].binding = i;
        bindings[i].descriptorType = kTypes[i];
        bindings[i].descriptorCount = 1;
        bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    }
    VkDescriptorSetLayoutCreateInfo dsl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dsl.bindingCount = 4;
    dsl.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(device, &dsl, nullptr, &set_layout) != VK_SUCCESS) { why = "set layout"; return false; }
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &set_layout;
    if (vkCreatePipelineLayout(device, &pl, nullptr, &pipeline_layout) != VK_SUCCESS) { why = "pipeline layout"; return false; }
    p456 = MakePipeline(kBC7_TryMode456CS, sizeof(kBC7_TryMode456CS));
    p137 = MakePipeline(kBC7_TryMode137CS, sizeof(kBC7_TryMode137CS));
    p02 = MakePipeline(kBC7_TryMode02CS, sizeof(kBC7_TryMode02CS));
    pencode = MakePipeline(kBC7_EncodeBlockCS, sizeof(kBC7_EncodeBlockCS));
    if (!p456 || !p137 || !p02 || !pencode) { why = "compute pipelines"; return false; }

    VkDescriptorPoolSize sizes[3] = {{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 8}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 16},
                                     {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 8}};
    VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dp.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    dp.maxSets = 8;
    dp.poolSizeCount = 3;
    dp.pPoolSizes = sizes;
    if (vkCreateDescriptorPool(device, &dp, nullptr, &pool) != VK_SUCCESS) { why = "descriptor pool"; return false; }
    VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cp.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cp.queueFamilyIndex = family;
    if (vkCreateCommandPool(device, &cp, nullptr, &cmd_pool) != VK_SUCCESS) { why = "command pool"; return false; }
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ca.commandPool = cmd_pool;
    ca.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ca.commandBufferCount = 1;
    if (vkAllocateCommandBuffers(device, &ca, &cmd) != VK_SUCCESS) { why = "command buffer"; return false; }
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    if (vkCreateFence(device, &fi, nullptr, &fence) != VK_SUCCESS) { why = "fence"; return false; }
    ubo_stride = static_cast<uint32_t>(std::max<VkDeviceSize>(sizeof(Constants), props.limits.minUniformBufferOffsetAlignment));
    return true;
}

bool Encoder::Submit() {
    if (vkEndCommandBuffer(cmd) != VK_SUCCESS) return false;
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    if (vkQueueSubmit(queue, 1, &si, fence) != VK_SUCCESS) return false;
    const bool ok = vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX) == VK_SUCCESS;
    vkResetFences(device, 1, &fence);
    vkResetCommandBuffer(cmd, 0);
    return ok;
}

HRESULT Encoder::CompressImage(const Image& src, const Image& dst, TEX_COMPRESS_FLAGS flags, float alpha_weight) {
    const uint32_t w = static_cast<uint32_t>(src.width), h = static_cast<uint32_t>(src.height);
    const uint32_t xblocks = std::max(1u, (w + 3) / 4), yblocks = std::max(1u, (h + 3) / 4);
    const uint32_t pw = xblocks * 4, ph = yblocks * 4, total = xblocks * yblocks;
    const bool quick = (flags & TEX_COMPRESS_BC7_QUICK) != 0;
    const bool mode137 = !quick, mode02 = !quick && (flags & TEX_COMPRESS_BC7_USE_3SUBSETS);

    HRESULT result = E_FAIL;
    Buffer staging, err1, err2, output, constants;
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory image_memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDescriptorSet sets[5]{};
    const VkDeviceSize blocks_bytes = VkDeviceSize(total) * 16;
    const uint32_t slots = kBatchesPerSubmit * kPassesPerBatch;
    do {
        // Input: R8G8B8A8_UNORM, zero padded to whole blocks.
        if (!MakeBuffer(staging, VkDeviceSize(pw) * ph * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true)) break;
        std::memset(staging.mapped, 0, staging.size);
        for (uint32_t y = 0; y < h; ++y)
            std::memcpy(static_cast<uint8_t*>(staging.mapped) + size_t(y) * pw * 4, src.pixels + size_t(y) * src.rowPitch, size_t(w) * 4);
        if (!MakeBuffer(err1, blocks_bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false)) break;
        if (!MakeBuffer(err2, blocks_bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false)) break;
        if (!MakeBuffer(output, blocks_bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true)) break;
        if (!MakeBuffer(constants, VkDeviceSize(ubo_stride) * slots, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, true)) break;

        VkImageCreateInfo ic{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ic.imageType = VK_IMAGE_TYPE_2D;
        ic.format = VK_FORMAT_R8G8B8A8_UNORM;
        ic.extent = {pw, ph, 1};
        ic.mipLevels = 1;
        ic.arrayLayers = 1;
        ic.samples = VK_SAMPLE_COUNT_1_BIT;
        ic.tiling = VK_IMAGE_TILING_OPTIMAL;
        ic.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ic.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vkCreateImage(device, &ic, nullptr, &image) != VK_SUCCESS) break;
        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(device, image, &req);
        const int type = FindMemory(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (type < 0) break;
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = req.size;
        alloc.memoryTypeIndex = static_cast<uint32_t>(type);
        if (vkAllocateMemory(device, &alloc, nullptr, &image_memory) != VK_SUCCESS) break;
        if (vkBindImageMemory(device, image, image_memory, 0) != VK_SUCCESS) break;
        VkImageViewCreateInfo vc{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vc.image = image;
        vc.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vc.format = VK_FORMAT_R8G8B8A8_UNORM;
        vc.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (vkCreateImageView(device, &vc, nullptr, &view) != VK_SUCCESS) break;

        // Upload.
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(cmd, &begin);
        VkImageMemoryBarrier ib{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        ib.srcQueueFamilyIndex = ib.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        ib.image = image;
        ib.subresourceRange = vc.subresourceRange;
        ib.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        ib.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        ib.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &ib);
        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {pw, ph, 1};
        vkCmdCopyBufferToImage(cmd, staging.buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        ib.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        ib.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        ib.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        ib.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &ib);
        if (!Submit()) break;

        // Descriptor sets: 0 TryMode456 (-> err1), 1 err1 -> err2, 2 err2 -> err1, 3 encode from err2,
        // 4 encode from err1 (quick).
        VkDescriptorSetLayout layouts[5] = {set_layout, set_layout, set_layout, set_layout, set_layout};
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = pool;
        ai.descriptorSetCount = 5;
        ai.pSetLayouts = layouts;
        if (vkAllocateDescriptorSets(device, &ai, sets) != VK_SUCCESS) break;
        const Buffer* ins[5] = {&err2, &err1, &err2, &err2, &err1};
        const Buffer* outs[5] = {&err1, &err2, &err1, &output, &output};
        VkDescriptorImageInfo ii{VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorBufferInfo cbi{constants.buffer, 0, sizeof(Constants)};
        for (int s = 0; s < 5; ++s) {
            VkDescriptorBufferInfo in{ins[s]->buffer, 0, VK_WHOLE_SIZE}, out{outs[s]->buffer, 0, VK_WHOLE_SIZE};
            VkWriteDescriptorSet wr[4]{};
            for (uint32_t b = 0; b < 4; ++b) {
                wr[b].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                wr[b].dstSet = sets[s];
                wr[b].dstBinding = b;
                wr[b].descriptorCount = 1;
                wr[b].descriptorType = kTypes[b];
            }
            wr[0].pImageInfo = &ii;
            wr[1].pBufferInfo = &in;
            wr[2].pBufferInfo = &out;
            wr[3].pBufferInfo = &cbi;
            vkUpdateDescriptorSets(device, 4, wr, 0, nullptr);
        }

        VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
        mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        bool ok = true;
        uint32_t start = 0;
        while (ok && start < total) {
            vkBeginCommandBuffer(cmd, &begin);
            uint32_t slot = 0;
            for (uint32_t b = 0; b < kBatchesPerSubmit && start < total; ++b) {
                const uint32_t n = std::min(kBatchBlocks, total - start);
                auto pass = [&](VkPipeline p, int set, uint32_t mode, uint32_t groups) {
                    Constants c{w, xblocks, kBC7Format, mode, start, total, alpha_weight, 0};
                    std::memcpy(static_cast<uint8_t*>(constants.mapped) + size_t(slot) * ubo_stride, &c, sizeof(c));
                    const uint32_t offset = slot++ * ubo_stride;
                    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p);
                    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_layout, 0, 1, &sets[set], 1, &offset);
                    vkCmdDispatch(cmd, groups, 1, 1);
                    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0,
                                         1, &mb, 0, nullptr, 0, nullptr);
                };
                const uint32_t quarter = std::max(1u, (n + 3) / 4);
                pass(p456, 0, 0, quarter);
                if (mode137) {
                    pass(p137, 1, 1, n);  // err1 -> err2
                    pass(p137, 2, 3, n);  // err2 -> err1
                    pass(p137, 1, 7, n);  // err1 -> err2
                }
                if (mode02) {
                    pass(p02, 2, 0, n);   // err2 -> err1
                    pass(p02, 1, 2, n);   // err1 -> err2
                }
                pass(pencode, (mode137 || mode02) ? 3 : 4, 0, quarter);
                start += n;
            }
            VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            host.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
            host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, nullptr, 0, nullptr);
            ok = Submit();
        }
        if (!ok) break;
        // Read back: one 16-byte block per 4x4, rows of xblocks blocks (= the BC7 row pitch).
        const size_t pitch = size_t(xblocks) * 16;
        for (uint32_t y = 0; y < yblocks; ++y)
            std::memcpy(dst.pixels + size_t(y) * dst.rowPitch, static_cast<const uint8_t*>(output.mapped) + y * pitch,
                        std::min(pitch, dst.rowPitch));
        result = S_OK;
    } while (false);

    vkDeviceWaitIdle(device);
    for (VkDescriptorSet s : sets)
        if (s) vkFreeDescriptorSets(device, pool, 1, &s);
    if (view) vkDestroyImageView(device, view, nullptr);
    if (image) vkDestroyImage(device, image, nullptr);
    if (image_memory) vkFreeMemory(device, image_memory, nullptr);
    for (Buffer* b : {&staging, &err1, &err2, &output, &constants}) FreeBuffer(*b);
    return result;
}

EncoderPtr Create(std::string& device_name, std::string& why) {
    EncoderPtr e(new Encoder);
    if (!e->Init(device_name, why)) return nullptr;
    return e;
}

HRESULT Compress(Encoder& encoder, const Image* images, size_t count, const TexMetadata& meta, TEX_COMPRESS_FLAGS flags,
                 float alpha_weight, ScratchImage& out) {
    TexMetadata m = meta;
    m.format = DXGI_FORMAT_BC7_UNORM;
    HRESULT hr = out.Initialize(m);
    if (FAILED(hr)) return hr;
    if (out.GetImageCount() != count) return E_UNEXPECTED;
    const Image* dst = out.GetImages();
    for (size_t i = 0; i < count; ++i) {
        // As DirectXTex's GPU path: the shader reads R8G8B8A8_UNORM.
        ScratchImage converted;
        const Image* src = &images[i];
        if (src->format != DXGI_FORMAT_R8G8B8A8_UNORM) {
            hr = Convert(*src, DXGI_FORMAT_R8G8B8A8_UNORM, TEX_FILTER_DEFAULT, TEX_THRESHOLD_DEFAULT, converted);
            if (FAILED(hr)) return hr;
            src = converted.GetImage(0, 0, 0);
        }
        hr = encoder.CompressImage(*src, dst[i], flags, alpha_weight);
        if (FAILED(hr)) return hr;
    }
    return S_OK;
}

} // namespace OwlGpuBC7
