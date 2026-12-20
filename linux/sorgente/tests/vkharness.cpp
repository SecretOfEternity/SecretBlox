// Test bench for the motion blur shaders (developers only, not part of SecretBlox): runs the Vulkan layer's own
// processing on a sequence of picture files, without a window or a game, and saves what it would have shown.
//   vkharness IN_DIR OUT_DIR COUNT [AMOUNT]
// IN_DIR holds f000.ppm, f001.ppm, ... (all the same size); OUT_DIR gets the processed frames with the same names.
// Runs anywhere Vulkan runs, including lavapipe (VK_ICD_FILENAMES=.../lvp_icd.json).
#include "../vklayer.cpp"

static bool ReadPpm(const char* p, int& w, int& h, std::vector<uint8_t>& rgba) {
    FILE* f = fopen(p, "rb");
    if (!f) return false;
    int mx;
    if (fscanf(f, "P6 %d %d %d", &w, &h, &mx) != 3) { fclose(f); return false; }
    fgetc(f);
    std::vector<uint8_t> rgb((size_t)w * h * 3);
    size_t n = fread(rgb.data(), 1, rgb.size(), f);
    fclose(f);
    if (n != rgb.size()) return false;
    rgba.resize((size_t)w * h * 4);
    for (size_t i = 0; i < (size_t)w * h; i++) {
        rgba[i * 4] = rgb[i * 3]; rgba[i * 4 + 1] = rgb[i * 3 + 1]; rgba[i * 4 + 2] = rgb[i * 3 + 2]; rgba[i * 4 + 3] = 255;
    }
    return true;
}

int main(int argc, char** argv) {
    if (argc < 4) { fprintf(stderr, "vkharness IN_DIR OUT_DIR COUNT [AMOUNT]\n"); return 1; }
    const char* in = argv[1];
    const char* out = argv[2];
    int count = atoi(argv[3]);
    g_set.amountPct = argc > 4 ? atoi(argv[4]) : 200;
    g_set.lastCheck = 1e18;   // no settings file: keep these

    VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ici = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    VkInstance inst;
    if (vkCreateInstance(&ici, nullptr, &inst) != VK_SUCCESS) { fprintf(stderr, "no Vulkan\n"); return 1; }
    uint32_t np = 1;
    VkPhysicalDevice phys;
    vkEnumeratePhysicalDevices(inst, &np, &phys);
    float prio = 1;
    VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = 0;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;
    const char* ext = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = 1;
    dci.ppEnabledExtensionNames = &ext;
    VkDevice dev;
    if (vkCreateDevice(phys, &dci, nullptr, &dev) != VK_SUCCESS) { fprintf(stderr, "no device\n"); return 1; }
    VkQueue queue;
    vkGetDeviceQueue(dev, 0, 0, &queue);

    InstanceData* id = new InstanceData();
    id->instance = inst;
    id->GetPhysicalDeviceMemoryProperties = vkGetPhysicalDeviceMemoryProperties;
    DeviceData* d = new DeviceData();
    d->device = dev;
    d->phys = phys;
    d->inst = id;
#define D(n) d->n = (PFN_vk##n)vkGetDeviceProcAddr(dev, "vk" #n)
    D(DestroyDevice); D(GetDeviceQueue); D(CreateImage); D(DestroyImage); D(GetImageMemoryRequirements);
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
    vkGetPhysicalDeviceMemoryProperties(phys, &d->mem);
    uint32_t nf = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &nf, nullptr);
    d->families.resize(nf);
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &nf, d->families.data());
    d->queueFamily[queue] = 0;

    int w = 0, h = 0;
    std::vector<uint8_t> px;
    char path[1024];
    snprintf(path, sizeof(path), "%s/f000.ppm", in);
    if (!ReadPpm(path, w, h, px)) { fprintf(stderr, "cannot read %s\n", path); return 1; }

    // the "swapchain image" and a host buffer for uploads and read-backs
    Img sw;
    MakeImg(d, sw, w, h, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = (VkDeviceSize)w * h * 4;
    bci.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkBuffer buf;
    d->CreateBuffer(dev, &bci, nullptr, &buf);
    VkMemoryRequirements mr;
    d->GetBufferMemoryRequirements(dev, buf, &mr);
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = MemType(d, mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkDeviceMemory bm;
    d->AllocateMemory(dev, &ai, nullptr, &bm);
    d->BindBufferMemory(dev, buf, bm, 0);
    uint8_t* map;
    d->MapMemory(dev, bm, 0, bci.size, 0, (void**)&map);
    VkCommandPoolCreateInfo pci = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool pool;
    d->CreateCommandPool(dev, &pci, nullptr, &pool);
    VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.commandPool = pool;
    cai.commandBufferCount = 1;
    VkCommandBuffer cb;
    d->AllocateCommandBuffers(dev, &cai, &cb);
    VkSemaphore sem0;
    VkSemaphoreCreateInfo sci = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    d->CreateSemaphore(dev, &sci, nullptr, &sem0);

    Swapchain* s = new Swapchain();
    s->dev = d;
    s->format = VK_FORMAT_R8G8B8A8_UNORM;
    s->extent = {(uint32_t)w, (uint32_t)h};
    s->usable = true;
    s->images = {sw.image};
    VkBufferImageCopy region = {};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {(uint32_t)w, (uint32_t)h, 1};
    bool first = true;
    double total = 0;
    for (int i = 0; i < count; i++) {
        snprintf(path, sizeof(path), "%s/f%03d.ppm", in, i);
        if (!ReadPpm(path, w, h, px)) break;
        memcpy(map, px.data(), px.size());
        VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        d->ResetCommandBuffer(cb, 0);
        d->BeginCommandBuffer(cb, &bi);
        Barrier(d, cb, sw.image, first ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT);
        auto copyIn = (PFN_vkCmdCopyBufferToImage)vkGetDeviceProcAddr(dev, "vkCmdCopyBufferToImage");
        copyIn(cb, buf, sw.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        Barrier(d, cb, sw.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                VK_ACCESS_TRANSFER_WRITE_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
        d->EndCommandBuffer(cb);
        VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cb;
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &sem0;
        d->QueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
        first = false;

        double t0 = Now();
        VkSemaphore done = Process(d, s, queue, 0, 1, &sem0);   // waits for the upload, like a present waits for rendering
        d->QueueWaitIdle(queue);
        total += Now() - t0;

        d->BeginCommandBuffer(cb, &bi);
        Barrier(d, cb, sw.image, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 0,
                VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        d->CmdCopyImageToBuffer(cb, sw.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buf, 1, &region);
        d->EndCommandBuffer(cb);
        VkPipelineStageFlags st = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
        si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.waitSemaphoreCount = done ? 1 : 0;
        si.pWaitSemaphores = &done;
        si.pWaitDstStageMask = &st;
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cb;
        d->QueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
        d->QueueWaitIdle(queue);
        // SBH_MV=N: the motion field of frame N, as floats; SBH_MV=-N: of every frame from N on
        int mvAt = getenv("SBH_MV") ? atoi(getenv("SBH_MV")) : 1 << 30;
        if (mvAt == i || (mvAt < 0 && i >= -mvAt)) {
            int fw = (int)((s->frameNo - 1) & 1);
            Img* mvs[7] = {&s->motion[0], &s->fin[fw], &s->dil, &s->gmv[fw], &s->motion[1], &s->motion[2], &s->motion[3]};
            const char* names[7] = {"mv-fine", "mv-final", "mv-dilated", "mv-global", "mv-l1", "mv-l2", "mv-l3"};
            for (int k = 0; k < 7; k++) {
                Img& m = *mvs[k];
                VkDeviceSize sz = (VkDeviceSize)m.w * m.h * 8;
                VkBufferCreateInfo b2 = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
                b2.size = sz;
                b2.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
                VkBuffer mb;
                d->CreateBuffer(dev, &b2, nullptr, &mb);
                VkMemoryRequirements r2;
                d->GetBufferMemoryRequirements(dev, mb, &r2);
                VkMemoryAllocateInfo a2 = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
                a2.allocationSize = r2.size;
                a2.memoryTypeIndex = MemType(d, r2.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
                VkDeviceMemory mm;
                d->AllocateMemory(dev, &a2, nullptr, &mm);
                d->BindBufferMemory(dev, mb, mm, 0);
                d->BeginCommandBuffer(cb, &bi);
                VkBufferImageCopy rr = {};
                rr.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                rr.imageExtent = {m.w, m.h, 1};
                d->CmdCopyImageToBuffer(cb, m.image, VK_IMAGE_LAYOUT_GENERAL, mb, 1, &rr);
                d->EndCommandBuffer(cb);
                VkSubmitInfo s2 = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
                s2.commandBufferCount = 1;
                s2.pCommandBuffers = &cb;
                d->QueueSubmit(queue, 1, &s2, VK_NULL_HANDLE);
                d->QueueWaitIdle(queue);
                void* pm;
                d->MapMemory(dev, mm, 0, sz, 0, &pm);
                snprintf(path, sizeof(path), "%s/%s-%03d.bin", out, names[k], i);
                FILE* mf = fopen(path, "wb");
                fwrite(&m.w, 4, 1, mf); fwrite(&m.h, 4, 1, mf); fwrite(pm, 1, sz, mf);
                fclose(mf);
                d->UnmapMemory(dev, mm);
                d->DestroyBuffer(dev, mb, nullptr);
                d->FreeMemory(dev, mm, nullptr);
            }
        }
        snprintf(path, sizeof(path), "%s/f%03d.ppm", out, i);
        FILE* f = fopen(path, "wb");
        fprintf(f, "P6\n%d %d\n255\n", w, h);
        for (size_t k = 0; k < (size_t)w * h; k++) fwrite(map + k * 4, 1, 3, f);
        fclose(f);
    }
    printf("processed %d frames, %.1f ms each (on this device)\n", count, total / count * 1000);
    return 0;
}
