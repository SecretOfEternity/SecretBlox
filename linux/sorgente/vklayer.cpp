// SecretBlox Vulkan layer (Linux, Sober): motion blur computed inside the game's own frames, right before they are
// shown. No window on top of the game, no screen capture, no delay: every frame is blurred where it moves, the HUD and
// the still parts stay sharp. Loaded by the Vulkan loader as an implicit layer (installed only in Sober's own data
// folder, so no other program ever loads it). Settings come from a small text file written by the secretblox program.
//
// Per presented frame: copy the swapchain image -> estimate the motion against the previous frame on a luma pyramid
// (the same shaders as the Windows version) -> blur the moving pixels along their motion -> copy back -> present.

#include <vulkan/vk_layer.h>
#include <vulkan/vulkan.h>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>

#include "vkshaders.h"

#define EXPORT extern "C" __attribute__((visibility("default")))
#define LAYER_NAME "VK_LAYER_SECRETBLOX_motion_blur"

// ---------------------------------------------------------------- settings and log

// (not atoi: with new glibc headers it needs glibc 2.38, older than many game runtimes allow)
static int ToInt(const char* s) { return (int)atof(s); }

static std::string DataDir() {
    const char* x = getenv("XDG_DATA_HOME");
    if (x && *x) return std::string(x) + "/secretblox";
    const char* h = getenv("HOME");
    return std::string(h ? h : "/tmp") + "/.local/share/secretblox";
}

static void Log(const char* fmt, ...) {
    static std::mutex m;
    std::lock_guard<std::mutex> g(m);
    std::string p = DataDir() + "/layer.log";
    struct stat st;
    if (stat(p.c_str(), &st) == 0 && st.st_size > 256 * 1024) unlink(p.c_str());
    FILE* f = fopen(p.c_str(), "a");
    if (!f) return;
    time_t t = time(nullptr);
    char ts[32];
    strftime(ts, sizeof(ts), "%H:%M:%S", localtime(&t));
    fprintf(f, "%s ", ts);
    va_list a;
    va_start(a, fmt);
    vfprintf(f, fmt, a);
    va_end(a);
    fputc('\n', f);
    fclose(f);
}

struct Settings {
    bool enabled = true;
    int amountPct = 200, maxBlurPx = 120;
    long long mtime = 0;
    double lastCheck = 0;
};
static Settings g_set;

static double Now() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static void CheckSettings() {
    double now = Now();
    if (now - g_set.lastCheck < 0.5) return;
    g_set.lastCheck = now;
    std::string p = DataDir() + "/settings.ini";
    struct stat st;
    if (stat(p.c_str(), &st) != 0) return;
    long long mt = (long long)st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec + st.st_ino;
    if (mt == g_set.mtime) return;
    g_set.mtime = mt;
    FILE* f = fopen(p.c_str(), "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char* eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        int v = ToInt(eq + 1);
        if (!strcmp(line, "enabled")) g_set.enabled = v != 0;
        else if (!strcmp(line, "blur_amount")) g_set.amountPct = v < 25 ? 25 : v > 400 ? 400 : v;
        else if (!strcmp(line, "max_blur_px")) g_set.maxBlurPx = v < 8 ? 8 : v > 400 ? 400 : v;
    }
    fclose(f);
    Log("settings: motion blur %s, amount %d%%", g_set.enabled ? "on" : "off", g_set.amountPct);
}

// ---------------------------------------------------------------- dispatch tables

static void* Key(const void* dispatchable) { return *(void**)dispatchable; }

struct InstanceData {
    VkInstance instance;
    PFN_vkGetInstanceProcAddr gipa;
    PFN_vkDestroyInstance DestroyInstance;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties GetPhysicalDeviceQueueFamilyProperties;
    PFN_vkGetPhysicalDeviceMemoryProperties GetPhysicalDeviceMemoryProperties;
    PFN_vkGetPhysicalDeviceFormatProperties GetPhysicalDeviceFormatProperties;
    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR GetPhysicalDeviceSurfaceCapabilitiesKHR;
    PFN_vkGetPhysicalDeviceProperties GetPhysicalDeviceProperties;
};

struct Swapchain;

struct DeviceData {
    VkDevice device;
    VkPhysicalDevice phys;
    InstanceData* inst;
    PFN_vkSetDeviceLoaderData setLoaderData;
    VkPhysicalDeviceMemoryProperties mem;
    std::vector<VkQueueFamilyProperties> families;
    std::unordered_map<VkQueue, uint32_t> queueFamily;
    std::unordered_map<uint32_t, VkCommandPool> pools;
    // shared objects (created on first use)
    bool shared = false;
    VkSampler nearest = VK_NULL_HANDLE, linear = VK_NULL_HANDLE;
    VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
    VkPipelineLayout pl = VK_NULL_HANDLE;
    VkPipeline pipes[14] = {};
#define F(n) PFN_vk##n n
    F(GetDeviceProcAddr); F(DestroyDevice); F(GetDeviceQueue); F(GetDeviceQueue2);
    F(CreateSwapchainKHR); F(DestroySwapchainKHR); F(GetSwapchainImagesKHR); F(QueuePresentKHR);
    F(CreateImage); F(DestroyImage); F(GetImageMemoryRequirements); F(AllocateMemory); F(FreeMemory);
    F(BindImageMemory); F(CreateImageView); F(DestroyImageView); F(CreateSampler); F(DestroySampler);
    F(CreateShaderModule); F(DestroyShaderModule); F(CreateDescriptorSetLayout); F(DestroyDescriptorSetLayout);
    F(CreatePipelineLayout); F(DestroyPipelineLayout); F(CreateComputePipelines); F(DestroyPipeline);
    F(CreateDescriptorPool); F(DestroyDescriptorPool); F(AllocateDescriptorSets); F(UpdateDescriptorSets);
    F(CreateCommandPool); F(DestroyCommandPool); F(AllocateCommandBuffers); F(FreeCommandBuffers);
    F(BeginCommandBuffer); F(EndCommandBuffer); F(ResetCommandBuffer); F(CmdPipelineBarrier); F(CmdCopyImage);
    F(CmdBindPipeline); F(CmdBindDescriptorSets); F(CmdPushConstants); F(CmdDispatch); F(CmdClearColorImage);
    F(CmdCopyImageToBuffer); F(QueueSubmit); F(CreateFence); F(DestroyFence); F(WaitForFences); F(ResetFences);
    F(CreateSemaphore); F(DestroySemaphore); F(DeviceWaitIdle); F(QueueWaitIdle); F(CreateBuffer); F(DestroyBuffer);
    F(GetBufferMemoryRequirements); F(BindBufferMemory); F(MapMemory); F(UnmapMemory);
#undef F
};

static std::mutex g_lock;
static std::unordered_map<void*, InstanceData*> g_instances;   // by dispatch key
static std::unordered_map<void*, DeviceData*> g_devices;       // by dispatch key (device, queues)
static std::unordered_map<VkSwapchainKHR, Swapchain*> g_swapchains;

static InstanceData* GetInstance(const void* h) {
    auto it = g_instances.find(Key(h));
    return it == g_instances.end() ? nullptr : it->second;
}
static DeviceData* GetDevice(const void* h) {
    auto it = g_devices.find(Key(h));
    return it == g_devices.end() ? nullptr : it->second;
}

// ---------------------------------------------------------------- per-swapchain processing

enum { P_LUMA_COLOR, P_LUMA_DOWN, P_LUMA_SOFT, P_GLOBAL, P_GLOBAL_PICK, P_GLOBAL_FIT, P_COARSE, P_REFINE, P_FINE, P_MEDIAN, P_SMOOTH, P_STEADY,
       P_DILATE, P_COMPOSITE, P_COUNT };
#define LEVELS 4

struct Img {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint32_t w = 0, h = 0;
};

struct PassRec {   // one compute dispatch
    int prog;
    VkDescriptorSet set;
    uint32_t dw, dh;     // output size
    float sw, sh;        // t0 size
    float level;
};

struct Swapchain {
    DeviceData* dev;
    VkSwapchainKHR handle;
    VkFormat format;
    VkExtent2D extent;
    bool usable = false;   // format and usage allow processing
    bool bgr = false;
    std::vector<VkImage> images;
    std::vector<VkCommandBuffer> cmd;
    std::vector<VkFence> fence;
    std::vector<bool> fenceUsed;
    std::vector<VkSemaphore> sem;
    uint32_t family = UINT32_MAX;
    // working images
    bool resources = false;
    Img frame[2], out, luma[2][LEVELS], motion[LEVELS], med, smooth, fin[2], dil, glob, gfit, gmv[2], soft[2];
    VkDescriptorPool pool = VK_NULL_HANDLE;
    std::vector<PassRec> passes[2];   // per frame parity
    int lumaPasses = 1 + (LEVELS - 1);
    uint64_t frameNo = 0;
    // The trail follows the camera's speed, not the frame rate: the motion between two frames is scaled to the time
    // between them (a 1/120 s "shutter" at 100%), so the blur looks the same at 60, 144 or 240 FPS and does not get
    // long and smeary when the game slows down.
    double lastT = 0, dtAvg = 1.0 / 120;
    float amountScale = 1.0f;
    bool havePrev = false;
    bool failed = false;
    // stats
    double since = 0;
    int frames = 0;
    double lastStatus = 0;
};

static uint32_t MemType(DeviceData* d, uint32_t bits, VkMemoryPropertyFlags want) {
    for (uint32_t i = 0; i < d->mem.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (d->mem.memoryTypes[i].propertyFlags & want) == want) return i;
    for (uint32_t i = 0; i < d->mem.memoryTypeCount; i++)
        if (bits & (1u << i)) return i;
    return 0;
}

static bool MakeImg(DeviceData* d, Img& img, uint32_t w, uint32_t h, VkFormat fmt, VkImageUsageFlags usage) {
    img.w = w < 1 ? 1 : w;
    img.h = h < 1 ? 1 : h;
    img.format = fmt;
    VkImageCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = fmt;
    ci.extent = {img.w, img.h, 1};
    ci.mipLevels = 1;
    ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = usage;
    ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (d->CreateImage(d->device, &ci, nullptr, &img.image) != VK_SUCCESS) return false;
    VkMemoryRequirements mr;
    d->GetImageMemoryRequirements(d->device, img.image, &mr);
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = MemType(d, mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (d->AllocateMemory(d->device, &ai, nullptr, &img.memory) != VK_SUCCESS) return false;
    d->BindImageMemory(d->device, img.image, img.memory, 0);
    VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = img.image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = fmt;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    return d->CreateImageView(d->device, &vi, nullptr, &img.view) == VK_SUCCESS;
}

static void FreeImg(DeviceData* d, Img& img) {
    if (img.view) d->DestroyImageView(d->device, img.view, nullptr);
    if (img.image) d->DestroyImage(d->device, img.image, nullptr);
    if (img.memory) d->FreeMemory(d->device, img.memory, nullptr);
    img = Img();
}

static bool CreateShared(DeviceData* d) {
    if (d->shared) return d->pl != VK_NULL_HANDLE;
    d->shared = true;
    VkSamplerCreateInfo si = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_NEAREST;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.maxLod = 0;
    if (d->CreateSampler(d->device, &si, nullptr, &d->nearest) != VK_SUCCESS) return false;
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    if (d->CreateSampler(d->device, &si, nullptr, &d->linear) != VK_SUCCESS) return false;
    VkDescriptorSetLayoutBinding b[5] = {};
    for (int i = 0; i < 5; i++) {
        b[i].binding = i;
        b[i].descriptorType = i < 4 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        b[i].descriptorCount = 1;
        b[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    }
    VkDescriptorSetLayoutCreateInfo dl = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dl.bindingCount = 5;
    dl.pBindings = b;
    if (d->CreateDescriptorSetLayout(d->device, &dl, nullptr, &d->dsl) != VK_SUCCESS) return false;
    VkPushConstantRange pr = {VK_SHADER_STAGE_COMPUTE_BIT, 0, 48};
    VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &d->dsl;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pr;
    VkPipelineLayout pl;
    if (d->CreatePipelineLayout(d->device, &pli, nullptr, &pl) != VK_SUCCESS) return false;
    struct { const uint32_t* code; size_t size; } spv[P_COUNT] = {
        {kSpv_luma_color, sizeof(kSpv_luma_color)}, {kSpv_luma_down, sizeof(kSpv_luma_down)},
        {kSpv_luma_soft, sizeof(kSpv_luma_soft)},
        {kSpv_global, sizeof(kSpv_global)}, {kSpv_global_pick, sizeof(kSpv_global_pick)},
        {kSpv_global_fit, sizeof(kSpv_global_fit)},
        {kSpv_coarse, sizeof(kSpv_coarse)}, {kSpv_refine, sizeof(kSpv_refine)}, {kSpv_fine, sizeof(kSpv_fine)},
        {kSpv_median, sizeof(kSpv_median)}, {kSpv_smooth, sizeof(kSpv_smooth)}, {kSpv_steady, sizeof(kSpv_steady)},
        {kSpv_dilate, sizeof(kSpv_dilate)}, {kSpv_composite, sizeof(kSpv_composite)}};
    for (int i = 0; i < P_COUNT; i++) {
        VkShaderModuleCreateInfo mi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        mi.codeSize = spv[i].size;
        mi.pCode = spv[i].code;
        VkShaderModule m;
        if (d->CreateShaderModule(d->device, &mi, nullptr, &m) != VK_SUCCESS) return false;
        VkComputePipelineCreateInfo ci = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        ci.stage.module = m;
        ci.stage.pName = "main";
        ci.layout = pl;
        VkResult r = d->CreateComputePipelines(d->device, VK_NULL_HANDLE, 1, &ci, nullptr, &d->pipes[i]);
        d->DestroyShaderModule(d->device, m, nullptr);
        if (r != VK_SUCCESS) { Log("compute pipeline %d failed (%d)", i, r); return false; }
    }
    d->pl = pl;
    Log("shaders ready");
    return true;
}

static void DestroyShared(DeviceData* d) {
    for (auto& p : d->pipes)
        if (p) { d->DestroyPipeline(d->device, p, nullptr); p = VK_NULL_HANDLE; }
    if (d->pl) d->DestroyPipelineLayout(d->device, d->pl, nullptr);
    if (d->dsl) d->DestroyDescriptorSetLayout(d->device, d->dsl, nullptr);
    if (d->nearest) d->DestroySampler(d->device, d->nearest, nullptr);
    if (d->linear) d->DestroySampler(d->device, d->linear, nullptr);
    for (auto& kv : d->pools) d->DestroyCommandPool(d->device, kv.second, nullptr);
    d->pools.clear();
}

static void FreeResources(Swapchain* s) {
    DeviceData* d = s->dev;
    if (!s->resources) return;
    for (auto& f : s->frame) FreeImg(d, f);
    FreeImg(d, s->out);
    for (auto& a : s->luma)
        for (auto& l : a) FreeImg(d, l);
    for (auto& m : s->motion) FreeImg(d, m);
    FreeImg(d, s->med);
    FreeImg(d, s->smooth);
    for (auto& f : s->fin) FreeImg(d, f);
    FreeImg(d, s->dil);
    FreeImg(d, s->glob);
    FreeImg(d, s->gfit);
    FreeImg(d, s->soft[0]);
    FreeImg(d, s->soft[1]);
    FreeImg(d, s->gmv[0]);
    FreeImg(d, s->gmv[1]);
    if (s->pool) d->DestroyDescriptorPool(d->device, s->pool, nullptr);
    s->pool = VK_NULL_HANDLE;
    s->passes[0].clear();
    s->passes[1].clear();
    s->resources = false;
}

static void DestroySwapchainData(Swapchain* s) {
    DeviceData* d = s->dev;
    for (size_t i = 0; i < s->fence.size(); i++)
        if (s->fenceUsed[i]) d->WaitForFences(d->device, 1, &s->fence[i], VK_TRUE, 2000000000ull);
    FreeResources(s);
    for (auto f : s->fence) d->DestroyFence(d->device, f, nullptr);
    for (auto x : s->sem) d->DestroySemaphore(d->device, x, nullptr);
    if (!s->cmd.empty() && d->pools.count(s->family))
        d->FreeCommandBuffers(d->device, d->pools[s->family], (uint32_t)s->cmd.size(), s->cmd.data());
    delete s;
}

static bool CreateResources(Swapchain* s) {
    DeviceData* d = s->dev;
    uint32_t w = s->extent.width, h = s->extent.height;
    const VkImageUsageFlags U = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    bool ok = true;
    for (auto& f : s->frame) ok = ok && MakeImg(d, f, w, h, VK_FORMAT_R8G8B8A8_UNORM, U);
    ok = ok && MakeImg(d, s->out, w, h, VK_FORMAT_R8G8B8A8_UNORM, U);
    uint32_t lw = (w + 3) / 4, lh = (h + 3) / 4;
    for (int l = 0; l < LEVELS; l++) {
        ok = ok && MakeImg(d, s->luma[0][l], lw, lh, VK_FORMAT_R32_SFLOAT, U);
        ok = ok && MakeImg(d, s->luma[1][l], lw, lh, VK_FORMAT_R32_SFLOAT, U);
        ok = ok && MakeImg(d, s->motion[l], lw, lh, VK_FORMAT_R16G16B16A16_SFLOAT, U);
        lw = (lw + 1) / 2;
        lh = (lh + 1) / 2;
    }
    uint32_t mw = s->motion[0].w, mh = s->motion[0].h;
    for (Img* t : {&s->med, &s->smooth, &s->fin[0], &s->fin[1], &s->dil})
        ok = ok && MakeImg(d, *t, mw, mh, VK_FORMAT_R16G16B16A16_SFLOAT, U);
    // the camera's motion in 4 x 3 zones: 25 x 25 shifts each; the zones' picks (this frame, last frame); the fit
    ok = ok && MakeImg(d, s->glob, 25 * 4, 25 * 3, VK_FORMAT_R32_SFLOAT, U);
    ok = ok && MakeImg(d, s->gfit, 4, 3, VK_FORMAT_R16G16B16A16_SFLOAT, U);
    for (auto& t : s->soft) ok = ok && MakeImg(d, t, s->luma[0][1].w, s->luma[0][1].h, VK_FORMAT_R32_SFLOAT, U);
    ok = ok && MakeImg(d, s->gmv[0], 4, 3, VK_FORMAT_R16G16B16A16_SFLOAT, U);
    ok = ok && MakeImg(d, s->gmv[1], 4, 3, VK_FORMAT_R16G16B16A16_SFLOAT, U);
    if (!ok) { Log("could not create working images"); s->resources = true; FreeResources(s); return false; }

    const int setsPerParity = 17;
    VkDescriptorPoolSize ps[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4 * setsPerParity * 2},
                                  {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, setsPerParity * 2}};
    VkDescriptorPoolCreateInfo pi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pi.maxSets = setsPerParity * 2;
    pi.poolSizeCount = 2;
    pi.pPoolSizes = ps;
    if (d->CreateDescriptorPool(d->device, &pi, nullptr, &s->pool) != VK_SUCCESS) { s->resources = true; FreeResources(s); return false; }
    s->resources = true;

    for (int par = 0; par < 2; par++) {
        int cur = par, prev = 1 - par, L = par, P = 1 - par, fw = par, last = 1 - par;
        struct Def { int prog; Img* t[4]; Img* out; float level; };
        std::vector<Def> defs;
        defs.push_back({P_LUMA_COLOR, {&s->frame[cur]}, &s->luma[L][0], 1});
        for (int l = 1; l < LEVELS; l++) defs.push_back({P_LUMA_DOWN, {&s->luma[L][l - 1]}, &s->luma[L][l], 1});
        defs.push_back({P_LUMA_SOFT, {&s->luma[L][0]}, &s->soft[L], 1});
        defs.push_back({P_GLOBAL, {&s->soft[L], &s->soft[P]}, &s->glob, 1});
        defs.push_back({P_GLOBAL_PICK, {&s->glob, &s->gmv[last]}, &s->gmv[fw], 1});
        defs.push_back({P_GLOBAL_FIT, {&s->gmv[fw]}, &s->gfit, 1});
        defs.push_back({P_COARSE, {&s->luma[L][LEVELS - 1], &s->luma[P][LEVELS - 1], &s->gfit, &s->fin[last]},
                        &s->motion[LEVELS - 1], (float)(1 << (LEVELS - 1))});
        for (int l = LEVELS - 2; l >= 1; l--)
            defs.push_back({P_REFINE, {&s->luma[L][l], &s->luma[P][l], &s->motion[l + 1], &s->fin[last]}, &s->motion[l],
                            (float)(1 << l)});
        defs.push_back({P_FINE, {&s->luma[L][0], &s->luma[P][0], &s->motion[1], &s->fin[last]}, &s->motion[0], 1});
        defs.push_back({P_MEDIAN, {&s->motion[0]}, &s->med, 1});
        defs.push_back({P_SMOOTH, {&s->med}, &s->smooth, 1});
        defs.push_back({P_STEADY, {&s->smooth, &s->fin[last]}, &s->fin[fw], 1});
        defs.push_back({P_DILATE, {&s->fin[fw]}, &s->dil, 1});
        defs.push_back({P_COMPOSITE, {&s->frame[cur], &s->frame[prev], &s->dil}, &s->out, 1});
        for (auto& df : defs) {
            VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            ai.descriptorPool = s->pool;
            ai.descriptorSetCount = 1;
            ai.pSetLayouts = &d->dsl;
            VkDescriptorSet set;
            if (d->AllocateDescriptorSets(d->device, &ai, &set) != VK_SUCCESS) { FreeResources(s); return false; }
            VkDescriptorImageInfo ii[5];
            VkWriteDescriptorSet wr[5];
            for (int i = 0; i < 5; i++) {
                Img* im = i < 4 ? (df.t[i] ? df.t[i] : df.t[0]) : df.out;
                bool filterable = im->format != VK_FORMAT_R32_SFLOAT;
                ii[i] = {i < 4 ? (filterable ? d->linear : d->nearest) : VK_NULL_HANDLE, im->view, VK_IMAGE_LAYOUT_GENERAL};
                wr[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                wr[i].dstSet = set;
                wr[i].dstBinding = i;
                wr[i].descriptorCount = 1;
                wr[i].descriptorType = i < 4 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
                wr[i].pImageInfo = &ii[i];
            }
            d->UpdateDescriptorSets(d->device, 5, wr, 0, nullptr);
            s->passes[par].push_back({df.prog, set, df.out->w, df.out->h, (float)df.t[0]->w, (float)df.t[0]->h, df.level});
        }
    }

    // all working images to GENERAL, history cleared (one-off)
    VkCommandBuffer cb = s->cmd[0];
    d->ResetCommandBuffer(cb, 0);
    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    d->BeginCommandBuffer(cb, &bi);
    std::vector<Img*> all = {&s->frame[0], &s->frame[1], &s->out, &s->med, &s->smooth, &s->fin[0], &s->fin[1], &s->dil,
                             &s->glob, &s->gfit, &s->gmv[0], &s->gmv[1], &s->soft[0], &s->soft[1]};
    for (auto& a : s->luma)
        for (auto& l : a) all.push_back(&l);
    for (auto& m : s->motion) all.push_back(&m);
    std::vector<VkImageMemoryBarrier> bars;
    for (Img* im : all) {
        VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.srcAccessMask = 0;
        b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = im->image;
        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        bars.push_back(b);
    }
    d->CmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                          0, 0, nullptr, 0, nullptr, (uint32_t)bars.size(), bars.data());
    VkClearColorValue zero = {};
    VkImageSubresourceRange rr = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    for (Img* im : all) d->CmdClearColorImage(cb, im->image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &rr);
    VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
    d->CmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                          0, 1, &mb, 0, nullptr, 0, nullptr);
    d->EndCommandBuffer(cb);
    return true;   // submitted together with the first frame (it is recorded again from the start there)
}

static void Barrier(DeviceData* d, VkCommandBuffer cb, VkImage img, VkImageLayout from, VkImageLayout to, VkAccessFlags sa,
                    VkAccessFlags da, VkPipelineStageFlags ss, VkPipelineStageFlags ds) {
    VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = sa;
    b.dstAccessMask = da;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    d->CmdPipelineBarrier(cb, ss, ds, 0, 0, nullptr, 0, nullptr, 1, &b);
}

static void ComputeBarrier(DeviceData* d, VkCommandBuffer cb) {
    VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    d->CmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb, 0,
                          nullptr, 0, nullptr);
}

static void RecordPass(DeviceData* d, Swapchain* s, VkCommandBuffer cb, const PassRec& p) {
    struct { float srcSize[2], dstSize[2], amount, maxLen, lambda, seed, level, bgr, pad0, pad1; } pc;
    pc.srcSize[0] = p.sw; pc.srcSize[1] = p.sh;
    pc.dstSize[0] = (float)p.dw; pc.dstSize[1] = (float)p.dh;
    pc.amount = g_set.amountPct / 100.0f * s->amountScale;
    pc.maxLen = (float)g_set.maxBlurPx * (s->extent.height > 1200 ? s->extent.height / 1080.0f : 1.0f);
    pc.lambda = 0.004f;
    pc.seed = (float)(s->frameNo % 64) * 7.31f;
    pc.level = p.level;
    pc.bgr = s->bgr ? 1.0f : 0.0f;
    pc.pad0 = pc.pad1 = 0;
    d->CmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, d->pipes[p.prog]);
    d->CmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, d->pl, 0, 1, &p.set, 0, nullptr);
    d->CmdPushConstants(cb, d->pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
    d->CmdDispatch(cb, (p.dw + 7) / 8, (p.dh + 7) / 8, 1);
}

// testing: SECRETBLOX_DUMP=N saves frame N before and after processing (PPM files in the data folder)
static void DumpImage(DeviceData* d, Swapchain* s, VkQueue q, Img& img, const char* name) {
    VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = (VkDeviceSize)img.w * img.h * 4;
    bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkBuffer buf;
    if (d->CreateBuffer(d->device, &bci, nullptr, &buf) != VK_SUCCESS) return;
    VkMemoryRequirements mr;
    d->GetBufferMemoryRequirements(d->device, buf, &mr);
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = MemType(d, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkDeviceMemory mem;
    d->AllocateMemory(d->device, &ai, nullptr, &mem);
    d->BindBufferMemory(d->device, buf, mem, 0);
    VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.commandPool = d->pools[s->family];
    cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cai.commandBufferCount = 1;
    VkCommandBuffer cb;
    d->AllocateCommandBuffers(d->device, &cai, &cb);
    if (d->setLoaderData) d->setLoaderData(d->device, cb);
    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    d->BeginCommandBuffer(cb, &bi);
    VkBufferImageCopy r = {};
    r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    r.imageExtent = {img.w, img.h, 1};
    d->CmdCopyImageToBuffer(cb, img.image, VK_IMAGE_LAYOUT_GENERAL, buf, 1, &r);
    d->EndCommandBuffer(cb);
    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cb;
    d->QueueSubmit(q, 1, &si, VK_NULL_HANDLE);
    d->QueueWaitIdle(q);
    uint8_t* px = nullptr;
    d->MapMemory(d->device, mem, 0, bci.size, 0, (void**)&px);
    std::string p = DataDir() + "/" + name;
    FILE* f = fopen(p.c_str(), "wb");
    if (f && px) {
        fprintf(f, "P6\n%u %u\n255\n", img.w, img.h);
        for (size_t i = 0; i < (size_t)img.w * img.h; i++) {
            uint8_t rgb[3] = {px[i * 4], px[i * 4 + 1], px[i * 4 + 2]};
            if (s->bgr) std::swap(rgb[0], rgb[2]);
            fwrite(rgb, 1, 3, f);
        }
        fclose(f);
        Log("test: saved %s", p.c_str());
    }
    d->UnmapMemory(d->device, mem);
    d->FreeCommandBuffers(d->device, d->pools[s->family], 1, &cb);
    d->DestroyBuffer(d->device, buf, nullptr);
    d->FreeMemory(d->device, mem, nullptr);
}

static void WriteStatus(Swapchain* s, const char* state) {
    std::string p = DataDir() + "/status";
    FILE* f = fopen((p + ".tmp").c_str(), "w");
    if (!f) return;
    fprintf(f, "%s %ux%u %d\n", state, s->extent.width, s->extent.height, (int)getpid());
    fclose(f);
    rename((p + ".tmp").c_str(), p.c_str());
}

// Processes one swapchain image before it is shown. Returns the semaphore the present must wait for, or
// VK_NULL_HANDLE to present untouched.
static VkSemaphore Process(DeviceData* d, Swapchain* s, VkQueue queue, uint32_t idx, uint32_t waitCount,
                           const VkSemaphore* waits) {
    CheckSettings();
    double now = Now();
    if (now - s->lastStatus > 2) {
        s->lastStatus = now;
        WriteStatus(s, !s->usable ? "unsupported" : s->failed ? "failed" : g_set.enabled ? "running" : "off");
    }
    if (!s->usable || s->failed || idx >= s->images.size()) return VK_NULL_HANDLE;
    if (!g_set.enabled) { s->havePrev = false; return VK_NULL_HANDLE; }
    auto fq = d->queueFamily.find(queue);
    if (fq == d->queueFamily.end()) return VK_NULL_HANDLE;
    uint32_t fam = fq->second;
    if (!(d->families[fam].queueFlags & VK_QUEUE_COMPUTE_BIT)) {
        if (!s->failed) Log("the present queue has no compute: motion blur unavailable");
        s->failed = true;
        return VK_NULL_HANDLE;
    }
    if (s->family != fam) {   // command buffers for this queue family
        if (!d->pools.count(fam)) {
            VkCommandPoolCreateInfo ci = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
            ci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
            ci.queueFamilyIndex = fam;
            VkCommandPool pool;
            if (d->CreateCommandPool(d->device, &ci, nullptr, &pool) != VK_SUCCESS) { s->failed = true; return VK_NULL_HANDLE; }
            d->pools[fam] = pool;
        }
        if (!s->cmd.empty()) {
            d->DeviceWaitIdle(d->device);
            d->FreeCommandBuffers(d->device, d->pools[s->family], (uint32_t)s->cmd.size(), s->cmd.data());
        }
        s->family = fam;
        size_t n = s->images.size();
        s->cmd.resize(n);
        VkCommandBufferAllocateInfo ai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = d->pools[fam];
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = (uint32_t)n;
        if (d->AllocateCommandBuffers(d->device, &ai, s->cmd.data()) != VK_SUCCESS) { s->failed = true; return VK_NULL_HANDLE; }
        for (auto cb : s->cmd)
            if (d->setLoaderData) d->setLoaderData(d->device, cb);
        if (s->fence.empty()) {
            s->fence.resize(n);
            s->fenceUsed.assign(n, false);
            s->sem.resize(n);
            for (size_t i = 0; i < n; i++) {
                VkFenceCreateInfo fi = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
                d->CreateFence(d->device, &fi, nullptr, &s->fence[i]);
                VkSemaphoreCreateInfo si = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
                d->CreateSemaphore(d->device, &si, nullptr, &s->sem[i]);
            }
        }
    }
    if (!CreateShared(d)) { Log("could not set up the shaders"); s->failed = true; return VK_NULL_HANDLE; }
    if (!s->resources) {
        if (!CreateResources(s)) { s->failed = true; return VK_NULL_HANDLE; }
        // run the one-off set-up now
        VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &s->cmd[0];
        d->QueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
        d->QueueWaitIdle(queue);
        s->havePrev = false;
        Log("processing %ux%u (format %d), motion field %ux%u", s->extent.width, s->extent.height, (int)s->format,
            s->motion[0].w, s->motion[0].h);
    }

    if (s->fenceUsed[idx]) {
        d->WaitForFences(d->device, 1, &s->fence[idx], VK_TRUE, UINT64_MAX);
        d->ResetFences(d->device, 1, &s->fence[idx]);
        s->fenceUsed[idx] = false;
    }
    {
        static double testDt = getenv("SECRETBLOX_TEST_DT") ? atof(getenv("SECRETBLOX_TEST_DT")) : 0;   // tests: fixed
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        double now = ts.tv_sec + ts.tv_nsec * 1e-9, dt = testDt > 0 ? testDt : now - s->lastT;
        if (s->lastT > 0 || testDt > 0) s->dtAvg += (std::fmin(std::fmax(dt, 1.0 / 500), 1.0 / 15) - s->dtAvg) * 0.2;
        s->lastT = now;
        // below about 110 FPS the motion between two pictures is large and harder to measure: somewhat shorter trails
        double q = std::fmin(std::fmax((1.0 / s->dtAvg - 40.0) / 70.0, 0.0), 1.0);
        q = q * q * (3 - 2 * q);
        s->amountScale = (float)(std::fmin(std::fmax((1.0 / 120) / s->dtAvg, 0.3), 2.0) * (testDt > 0 ? 1.0 : 0.7 + 0.3 * q));
    }
    int par = (int)(s->frameNo & 1);
    int cur = par;
    VkCommandBuffer cb = s->cmd[idx];
    d->ResetCommandBuffer(cb, 0);
    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    d->BeginCommandBuffer(cb, &bi);
    VkImage sw = s->images[idx];
    const VkPipelineStageFlags T = VK_PIPELINE_STAGE_TRANSFER_BIT, C = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    Barrier(d, cb, sw, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 0, VK_ACCESS_TRANSFER_READ_BIT,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, T);
    // the frame image may still be read by the previous frame's passes: those are earlier in the same queue,
    // ordered by this barrier
    VkMemoryBarrier mb0 = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb0.srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    mb0.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    d->CmdPipelineBarrier(cb, C, T, 0, 1, &mb0, 0, nullptr, 0, nullptr);
    VkImageCopy rg = {};
    rg.srcSubresource = rg.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    rg.extent = {s->extent.width, s->extent.height, 1};
    d->CmdCopyImage(cb, sw, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s->frame[cur].image, VK_IMAGE_LAYOUT_GENERAL, 1, &rg);
    VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    d->CmdPipelineBarrier(cb, T, C, 0, 1, &mb, 0, nullptr, 0, nullptr);

    const std::vector<PassRec>& passes = s->passes[par];
    int n = s->havePrev ? (int)passes.size() : s->lumaPasses;   // first frame: only the luma (for the next one)
    for (int i = 0; i < n; i++) {
        RecordPass(d, s, cb, passes[i]);
        ComputeBarrier(d, cb);
    }
    if (s->havePrev) {
        VkMemoryBarrier mb2 = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mb2.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        mb2.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        d->CmdPipelineBarrier(cb, C, T, 0, 1, &mb2, 0, nullptr, 0, nullptr);
        Barrier(d, cb, sw, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, T, T);
        d->CmdCopyImage(cb, s->out.image, VK_IMAGE_LAYOUT_GENERAL, sw, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &rg);
        Barrier(d, cb, sw, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_WRITE_BIT,
                0, T, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    } else {
        Barrier(d, cb, sw, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_READ_BIT, 0,
                T, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    }
    d->EndCommandBuffer(cb);

    std::vector<VkPipelineStageFlags> stages(waitCount, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.waitSemaphoreCount = waitCount;
    si.pWaitSemaphores = waits;
    si.pWaitDstStageMask = stages.data();
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cb;
    si.signalSemaphoreCount = 1;
    si.pSignalSemaphores = &s->sem[idx];
    VkResult r = d->QueueSubmit(queue, 1, &si, s->fence[idx]);
    if (r != VK_SUCCESS) {
        Log("submit failed (%d): motion blur off", r);
        s->failed = true;
        return VK_NULL_HANDLE;
    }
    s->fenceUsed[idx] = true;

    static long dumpAt = getenv("SECRETBLOX_DUMP") ? (long)atof(getenv("SECRETBLOX_DUMP")) : 0;
    if (dumpAt && (long)s->frameNo == dumpAt) {
        d->QueueWaitIdle(queue);
        DumpImage(d, s, queue, s->frame[cur], "dump-before.ppm");
        DumpImage(d, s, queue, s->out, "dump-after.ppm");
    }

    s->frameNo++;
    s->havePrev = true;
    s->frames++;
    if (!s->since) s->since = now;
    if (now - s->since > 30) {
        Log("running: %.0f frames per second", s->frames / (now - s->since));
        s->frames = 0;
        s->since = now;
    }
    return s->sem[idx];
}

// ---------------------------------------------------------------- intercepted functions

static VKAPI_ATTR VkResult VKAPI_CALL Layer_CreateInstance(const VkInstanceCreateInfo* ci, const VkAllocationCallbacks* alloc,
                                                         VkInstance* out) {
    VkLayerInstanceCreateInfo* li = (VkLayerInstanceCreateInfo*)ci->pNext;
    while (li && !(li->sType == VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO && li->function == VK_LAYER_LINK_INFO))
        li = (VkLayerInstanceCreateInfo*)li->pNext;
    if (!li) return VK_ERROR_INITIALIZATION_FAILED;
    PFN_vkGetInstanceProcAddr gipa = li->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    li->u.pLayerInfo = li->u.pLayerInfo->pNext;
    auto create = (PFN_vkCreateInstance)gipa(VK_NULL_HANDLE, "vkCreateInstance");
    VkResult r = create(ci, alloc, out);
    if (r != VK_SUCCESS) return r;
    InstanceData* id = new InstanceData();
    id->instance = *out;
    id->gipa = gipa;
#define I(n) id->n = (PFN_vk##n)gipa(*out, "vk" #n)
    I(DestroyInstance); I(GetPhysicalDeviceQueueFamilyProperties); I(GetPhysicalDeviceMemoryProperties);
    I(GetPhysicalDeviceFormatProperties); I(GetPhysicalDeviceSurfaceCapabilitiesKHR); I(GetPhysicalDeviceProperties);
#undef I
    std::lock_guard<std::mutex> g(g_lock);
    g_instances[Key(*out)] = id;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL Layer_DestroyInstance(VkInstance inst, const VkAllocationCallbacks* alloc) {
    InstanceData* id;
    {
        std::lock_guard<std::mutex> g(g_lock);
        id = GetInstance(inst);
        if (!id) return;
        g_instances.erase(Key(inst));
    }
    id->DestroyInstance(inst, alloc);
    delete id;
}

static VKAPI_ATTR VkResult VKAPI_CALL Layer_CreateDevice(VkPhysicalDevice phys, const VkDeviceCreateInfo* ci,
                                                       const VkAllocationCallbacks* alloc, VkDevice* out) {
    InstanceData* id;
    {
        std::lock_guard<std::mutex> g(g_lock);
        id = GetInstance(phys);
    }
    if (!id) return VK_ERROR_INITIALIZATION_FAILED;
    VkLayerDeviceCreateInfo* li = (VkLayerDeviceCreateInfo*)ci->pNext;
    while (li && !(li->sType == VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO && li->function == VK_LAYER_LINK_INFO))
        li = (VkLayerDeviceCreateInfo*)li->pNext;
    if (!li) return VK_ERROR_INITIALIZATION_FAILED;
    PFN_vkGetInstanceProcAddr gipa = li->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr gdpa = li->u.pLayerInfo->pfnNextGetDeviceProcAddr;
    li->u.pLayerInfo = li->u.pLayerInfo->pNext;
    PFN_vkSetDeviceLoaderData setData = nullptr;
    for (VkLayerDeviceCreateInfo* p = (VkLayerDeviceCreateInfo*)ci->pNext; p; p = (VkLayerDeviceCreateInfo*)p->pNext)
        if (p->sType == VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO && p->function == VK_LOADER_DATA_CALLBACK)
            setData = p->u.pfnSetDeviceLoaderData;
    auto create = (PFN_vkCreateDevice)gipa(id->instance, "vkCreateDevice");
    VkResult r = create(phys, ci, alloc, out);
    if (r != VK_SUCCESS) return r;
    DeviceData* d = new DeviceData();
    d->device = *out;
    d->phys = phys;
    d->inst = id;
    d->setLoaderData = setData;
    d->GetDeviceProcAddr = gdpa;
#define D(n) d->n = (PFN_vk##n)gdpa(*out, "vk" #n)
    D(DestroyDevice); D(GetDeviceQueue); D(GetDeviceQueue2); D(CreateSwapchainKHR); D(DestroySwapchainKHR);
    D(GetSwapchainImagesKHR); D(QueuePresentKHR); D(CreateImage); D(DestroyImage); D(GetImageMemoryRequirements);
    D(AllocateMemory); D(FreeMemory); D(BindImageMemory); D(CreateImageView); D(DestroyImageView); D(CreateSampler);
    D(DestroySampler); D(CreateShaderModule); D(DestroyShaderModule); D(CreateDescriptorSetLayout);
    D(DestroyDescriptorSetLayout); D(CreatePipelineLayout); D(DestroyPipelineLayout); D(CreateComputePipelines);
    D(DestroyPipeline); D(CreateDescriptorPool); D(DestroyDescriptorPool); D(AllocateDescriptorSets);
    D(UpdateDescriptorSets); D(CreateCommandPool); D(DestroyCommandPool); D(AllocateCommandBuffers);
    D(FreeCommandBuffers); D(BeginCommandBuffer); D(EndCommandBuffer); D(ResetCommandBuffer); D(CmdPipelineBarrier);
    D(CmdCopyImage); D(CmdBindPipeline); D(CmdBindDescriptorSets); D(CmdPushConstants); D(CmdDispatch);
    D(CmdClearColorImage); D(CmdCopyImageToBuffer); D(QueueSubmit); D(CreateFence); D(DestroyFence);
    D(WaitForFences); D(ResetFences); D(CreateSemaphore); D(DestroySemaphore); D(DeviceWaitIdle); D(QueueWaitIdle);
    D(CreateBuffer); D(DestroyBuffer); D(GetBufferMemoryRequirements); D(BindBufferMemory); D(MapMemory); D(UnmapMemory);
#undef D
    id->GetPhysicalDeviceMemoryProperties(phys, &d->mem);
    uint32_t nf = 0;
    id->GetPhysicalDeviceQueueFamilyProperties(phys, &nf, nullptr);
    d->families.resize(nf);
    id->GetPhysicalDeviceQueueFamilyProperties(phys, &nf, d->families.data());
    VkPhysicalDeviceProperties props;
    id->GetPhysicalDeviceProperties(phys, &props);
    Log("SecretBlox layer loaded: %s (Vulkan %u.%u)", props.deviceName, VK_VERSION_MAJOR(props.apiVersion),
        VK_VERSION_MINOR(props.apiVersion));
    std::lock_guard<std::mutex> g(g_lock);
    g_devices[Key(*out)] = d;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL Layer_DestroyDevice(VkDevice dev, const VkAllocationCallbacks* alloc) {
    DeviceData* d;
    std::vector<Swapchain*> mine;
    {
        std::lock_guard<std::mutex> g(g_lock);
        d = GetDevice(dev);
        if (!d) return;
        g_devices.erase(Key(dev));
        for (auto it = g_swapchains.begin(); it != g_swapchains.end();) {
            if (it->second->dev == d) { mine.push_back(it->second); it = g_swapchains.erase(it); }
            else ++it;
        }
    }
    d->DeviceWaitIdle(dev);
    for (auto* s : mine) DestroySwapchainData(s);
    DestroyShared(d);
    d->DestroyDevice(dev, alloc);
    delete d;
}

static void NoteQueue(VkDevice dev, uint32_t family, VkQueue q) {
    std::lock_guard<std::mutex> g(g_lock);
    DeviceData* d = GetDevice(dev);
    if (d && q) d->queueFamily[q] = family;
}

static VKAPI_ATTR void VKAPI_CALL Layer_GetDeviceQueue(VkDevice dev, uint32_t family, uint32_t index, VkQueue* q) {
    DeviceData* d;
    {
        std::lock_guard<std::mutex> g(g_lock);
        d = GetDevice(dev);
    }
    d->GetDeviceQueue(dev, family, index, q);
    NoteQueue(dev, family, *q);
}

static VKAPI_ATTR void VKAPI_CALL Layer_GetDeviceQueue2(VkDevice dev, const VkDeviceQueueInfo2* info, VkQueue* q) {
    DeviceData* d;
    {
        std::lock_guard<std::mutex> g(g_lock);
        d = GetDevice(dev);
    }
    d->GetDeviceQueue2(dev, info, q);
    NoteQueue(dev, info->queueFamilyIndex, *q);
}

static bool SupportedFormat(VkFormat f, bool* bgr) {
    switch (f) {
        case VK_FORMAT_B8G8R8A8_UNORM: case VK_FORMAT_B8G8R8A8_SRGB: *bgr = true; return true;
        case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_R8G8B8A8_SRGB: *bgr = false; return true;
        default: return false;
    }
}

static VKAPI_ATTR VkResult VKAPI_CALL Layer_CreateSwapchainKHR(VkDevice dev, const VkSwapchainCreateInfoKHR* ci,
                                                             const VkAllocationCallbacks* alloc, VkSwapchainKHR* out) {
    DeviceData* d;
    {
        std::lock_guard<std::mutex> g(g_lock);
        d = GetDevice(dev);
    }
    VkSwapchainCreateInfoKHR mod = *ci;
    bool bgr = false;
    bool usable = SupportedFormat(ci->imageFormat, &bgr) && ci->imageArrayLayers == 1;
    if (usable && d->inst->GetPhysicalDeviceSurfaceCapabilitiesKHR) {
        VkSurfaceCapabilitiesKHR caps;
        if (d->inst->GetPhysicalDeviceSurfaceCapabilitiesKHR(d->phys, ci->surface, &caps) == VK_SUCCESS) {
            VkImageUsageFlags need = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            if ((caps.supportedUsageFlags & need) == need) mod.imageUsage |= need;
            else usable = false;
        }
    }
    VkResult r = d->CreateSwapchainKHR(dev, &mod, alloc, out);
    if (r != VK_SUCCESS && usable) {   // never break the game: try again exactly as it asked
        usable = false;
        r = d->CreateSwapchainKHR(dev, ci, alloc, out);
    }
    if (r != VK_SUCCESS) return r;
    Swapchain* s = new Swapchain();
    s->dev = d;
    s->handle = *out;
    s->format = ci->imageFormat;
    s->extent = ci->imageExtent;
    s->usable = usable;
    s->bgr = bgr;
    uint32_t n = 0;
    d->GetSwapchainImagesKHR(dev, *out, &n, nullptr);
    s->images.resize(n);
    d->GetSwapchainImagesKHR(dev, *out, &n, s->images.data());
    Log("swapchain %ux%u, format %d, %u images%s", s->extent.width, s->extent.height, (int)s->format, n,
        usable ? "" : " (format or usage not supported: no motion blur)");
    std::lock_guard<std::mutex> g(g_lock);
    g_swapchains[*out] = s;
    return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL Layer_DestroySwapchainKHR(VkDevice dev, VkSwapchainKHR sc, const VkAllocationCallbacks* alloc) {
    DeviceData* d;
    Swapchain* s = nullptr;
    {
        std::lock_guard<std::mutex> g(g_lock);
        d = GetDevice(dev);
        auto it = g_swapchains.find(sc);
        if (it != g_swapchains.end()) { s = it->second; g_swapchains.erase(it); }
    }
    if (s) DestroySwapchainData(s);
    d->DestroySwapchainKHR(dev, sc, alloc);
}

static VKAPI_ATTR VkResult VKAPI_CALL Layer_QueuePresentKHR(VkQueue queue, const VkPresentInfoKHR* info) {
    DeviceData* d;
    Swapchain* s = nullptr;
    {
        std::lock_guard<std::mutex> g(g_lock);
        d = GetDevice(queue);
        if (info->swapchainCount == 1) {
            auto it = g_swapchains.find(info->pSwapchains[0]);
            if (it != g_swapchains.end()) s = it->second;
        }
    }
    if (!s) return d->QueuePresentKHR(queue, info);
    VkSemaphore done = Process(d, s, queue, info->pImageIndices[0], info->waitSemaphoreCount, info->pWaitSemaphores);
    if (!done) return d->QueuePresentKHR(queue, info);
    VkPresentInfoKHR mod = *info;
    mod.waitSemaphoreCount = 1;
    mod.pWaitSemaphores = &done;
    return d->QueuePresentKHR(queue, &mod);
}

// ---------------------------------------------------------------- entry points

static PFN_vkVoidFunction Intercept(const char* name) {
#define X(n) if (!strcmp(name, "vk" #n)) return (PFN_vkVoidFunction)Layer_##n
    X(CreateInstance); X(DestroyInstance); X(CreateDevice); X(DestroyDevice); X(GetDeviceQueue); X(GetDeviceQueue2);
    X(CreateSwapchainKHR); X(DestroySwapchainKHR); X(QueuePresentKHR);
#undef X
    return nullptr;
}

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL Layer_GetDeviceProcAddr(VkDevice dev, const char* name);

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL Layer_GetInstanceProcAddr(VkInstance inst, const char* name) {
    if (!strcmp(name, "vkGetInstanceProcAddr")) return (PFN_vkVoidFunction)Layer_GetInstanceProcAddr;
    if (!strcmp(name, "vkGetDeviceProcAddr")) return (PFN_vkVoidFunction)Layer_GetDeviceProcAddr;
    if (PFN_vkVoidFunction f = Intercept(name)) return f;
    if (!inst) return nullptr;
    InstanceData* id;
    {
        std::lock_guard<std::mutex> g(g_lock);
        id = GetInstance(inst);
    }
    return id ? id->gipa(inst, name) : nullptr;
}

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL Layer_GetDeviceProcAddr(VkDevice dev, const char* name) {
    if (!strcmp(name, "vkGetDeviceProcAddr")) return (PFN_vkVoidFunction)Layer_GetDeviceProcAddr;
    if (strcmp(name, "vkCreateInstance") && strcmp(name, "vkDestroyInstance") && strcmp(name, "vkCreateDevice"))
        if (PFN_vkVoidFunction f = Intercept(name)) return f;
    DeviceData* d;
    {
        std::lock_guard<std::mutex> g(g_lock);
        d = GetDevice(dev);
    }
    return d ? d->GetDeviceProcAddr(dev, name) : nullptr;
}

EXPORT VKAPI_ATTR VkResult VKAPI_CALL vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface* v) {
    if (!v || v->sType != LAYER_NEGOTIATE_INTERFACE_STRUCT) return VK_ERROR_INITIALIZATION_FAILED;
    if (v->loaderLayerInterfaceVersion > 2) v->loaderLayerInterfaceVersion = 2;
    v->pfnGetInstanceProcAddr = Layer_GetInstanceProcAddr;
    v->pfnGetDeviceProcAddr = Layer_GetDeviceProcAddr;
    v->pfnGetPhysicalDeviceProcAddr = nullptr;
    return VK_SUCCESS;
}

// older loaders look these names up directly
EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL SecretBlox_GetInstanceProcAddr(VkInstance i, const char* n) {
    return Layer_GetInstanceProcAddr(i, n);
}
EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL SecretBlox_GetDeviceProcAddr(VkDevice d, const char* n) {
    return Layer_GetDeviceProcAddr(d, n);
}
