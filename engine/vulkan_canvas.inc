uint32_t VulkanRenderer::memoryType(uint32_t bits, VkMemoryPropertyFlags flags) const {
    VkPhysicalDeviceMemoryProperties properties{};
    inst_.vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &properties);
    for (uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
        if ((bits & (1u << i)) && (properties.memoryTypes[i].propertyFlags & flags) == flags) {
            return i;
        }
    }
    throw std::runtime_error("No suitable Vulkan memory type for canvas");
}

void VulkanRenderer::createCanvasBuffer(CanvasBuffer& buffer, VkDeviceSize size, VkBufferUsageFlags usage) {
    auto create = info<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    create.size = size;
    create.usage = usage;
    create.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    check(dev_.vkCreateBuffer(device_, &create, nullptr, &buffer.handle), "Create canvas buffer");
    VkMemoryRequirements requirements{};
    dev_.vkGetBufferMemoryRequirements(device_, buffer.handle, &requirements);
    auto allocation = info<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = memoryType(requirements.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    check(dev_.vkAllocateMemory(device_, &allocation, nullptr, &buffer.memory), "Allocate canvas buffer memory");
    canvasAllocationBytes_ += requirements.size;
    check(dev_.vkBindBufferMemory(device_, buffer.handle, buffer.memory, 0), "Bind canvas buffer memory");
    check(dev_.vkMapMemory(device_, buffer.memory, 0, VK_WHOLE_SIZE, 0, &buffer.mapped), "Map canvas buffer");
}

void VulkanRenderer::destroyCanvasBuffer(CanvasBuffer& buffer) noexcept {
    if (buffer.mapped) {
        dev_.vkUnmapMemory(device_, buffer.memory);
    }
    if (buffer.handle) {
        dev_.vkDestroyBuffer(device_, buffer.handle, nullptr);
    }
    if (buffer.memory) {
        dev_.vkFreeMemory(device_, buffer.memory, nullptr);
    }
    buffer = {};
}

void VulkanRenderer::createCanvasResources() {
    constexpr std::array<std::uint8_t, 4 * 2 * 4> pixels{
        255,255,255,255, 255,255,255,255, 185,154,112,255, 226,224,218,180,
        255,255,255,255, 255,255,255,255, 226,224,218,180, 185,154,112,255,
    };
    createCanvasBuffer(atlasUpload_, pixels.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    std::memcpy(atlasUpload_.mapped, pixels.data(), pixels.size());
    for (auto& frame : frames_) {
        createCanvasBuffer(frame.vertices, sizeof(ui::Vertex) * ui::Canvas::maxVertices, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    }

    auto image = info<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
    image.imageType = VK_IMAGE_TYPE_2D;
    image.format = VK_FORMAT_R8G8B8A8_SRGB;
    image.extent = {4, 2, 1};
    image.mipLevels = image.arrayLayers = 1;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    check(dev_.vkCreateImage(device_, &image, nullptr, &atlas_), "Create canvas atlas");
    VkMemoryRequirements requirements{};
    dev_.vkGetImageMemoryRequirements(device_, atlas_, &requirements);
    auto allocation = info<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = memoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    check(dev_.vkAllocateMemory(device_, &allocation, nullptr, &atlasMemory_), "Allocate canvas atlas");
    canvasAllocationBytes_ += requirements.size;
    check(dev_.vkBindImageMemory(device_, atlas_, atlasMemory_, 0), "Bind canvas atlas");

    auto view = info<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
    view.image = atlas_;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = image.format;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    check(dev_.vkCreateImageView(device_, &view, nullptr, &atlasView_), "Create canvas atlas view");

    auto sampler = info<VkSamplerCreateInfo>(VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO);
    sampler.magFilter = sampler.minFilter = VK_FILTER_NEAREST;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    check(dev_.vkCreateSampler(device_, &sampler, nullptr, &atlasSampler_), "Create canvas sampler");

    const VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    auto set = info<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
    set.bindingCount = 1;
    set.pBindings = &binding;
    check(dev_.vkCreateDescriptorSetLayout(device_, &set, nullptr, &canvasSetLayout_), "Create canvas set layout");
    auto layout = info<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &canvasSetLayout_;
    check(dev_.vkCreatePipelineLayout(device_, &layout, nullptr, &canvasLayout_), "Create canvas pipeline layout");

    const VkDescriptorPoolSize quantity{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
    auto pool = info<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
    pool.maxSets = pool.poolSizeCount = 1;
    pool.pPoolSizes = &quantity;
    check(dev_.vkCreateDescriptorPool(device_, &pool, nullptr, &canvasPool_), "Create canvas descriptor pool");
    auto sets = info<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
    sets.descriptorPool = canvasPool_;
    sets.descriptorSetCount = 1;
    sets.pSetLayouts = &canvasSetLayout_;
    check(dev_.vkAllocateDescriptorSets(device_, &sets, &canvasSet_), "Allocate canvas descriptor set");
    const VkDescriptorImageInfo source{atlasSampler_, atlasView_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    auto write = info<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET);
    write.dstSet = canvasSet_;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &source;
    dev_.vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
    log_(LogLevel::info, "Canvas allocation: " + std::to_string(canvasAllocationBytes_) + " Vulkan bytes");
}

void VulkanRenderer::createCanvasPipeline(VkFormat format) {
    std::array<VkShaderModule, 2> shaders{};
    const auto releaseShaders = [&] {
        for (auto shader : shaders) {
            if (shader) {
                dev_.vkDestroyShaderModule(device_, shader, nullptr);
            }
        }
    };
    try {
        auto module = info<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
        module.codeSize = sizeof(ui::canvas_vert);
        module.pCode = ui::canvas_vert;
        check(dev_.vkCreateShaderModule(device_, &module, nullptr, &shaders[0]), "Create canvas vertex shader");
        module.codeSize = sizeof(ui::canvas_frag);
        module.pCode = ui::canvas_frag;
        check(dev_.vkCreateShaderModule(device_, &module, nullptr, &shaders[1]), "Create canvas fragment shader");

        const VkBool32 encode = format == VK_FORMAT_B8G8R8A8_UNORM || format == VK_FORMAT_R8G8B8A8_UNORM
                                || format == VK_FORMAT_A8B8G8R8_UNORM_PACK32;
        const VkSpecializationMapEntry encodeEntry{0, 0, sizeof(encode)};
        const VkSpecializationInfo specialization{1, &encodeEntry, sizeof(encode), &encode};
        std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
        stages[0] = info<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO);
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = shaders[0];
        stages[0].pName = "main";
        stages[1] = stages[0];
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = shaders[1];
        stages[1].pSpecializationInfo = &specialization;

        const VkVertexInputBindingDescription binding{0, sizeof(ui::Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
        const std::array<VkVertexInputAttributeDescription, 3> attributes{{
            {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(ui::Vertex, x)},
            {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(ui::Vertex, u)},
            {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(ui::Vertex, tint)},
        }};
        auto inputs = info<VkPipelineVertexInputStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO);
        inputs.vertexBindingDescriptionCount = 1;
        inputs.pVertexBindingDescriptions = &binding;
        inputs.vertexAttributeDescriptionCount = static_cast<uint32_t>(attributes.size());
        inputs.pVertexAttributeDescriptions = attributes.data();

        auto assembly = info<VkPipelineInputAssemblyStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO);
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        auto viewport = info<VkPipelineViewportStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO);
        viewport.viewportCount = viewport.scissorCount = 1;
        auto raster = info<VkPipelineRasterizationStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO);
        raster.polygonMode = VK_POLYGON_MODE_FILL;
        raster.lineWidth = 1;
        auto samples = info<VkPipelineMultisampleStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO);
        samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkPipelineColorBlendAttachmentState color{};
        color.blendEnable = VK_TRUE;
        color.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        color.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        color.dstColorBlendFactor = color.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        color.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        auto blend = info<VkPipelineColorBlendStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO);
        blend.attachmentCount = 1;
        blend.pAttachments = &color;
        constexpr std::array states{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        auto dynamic = info<VkPipelineDynamicStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO);
        dynamic.dynamicStateCount = static_cast<uint32_t>(states.size());
        dynamic.pDynamicStates = states.data();

        auto create = info<VkGraphicsPipelineCreateInfo>(VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO);
        create.stageCount = static_cast<uint32_t>(stages.size());
        create.pStages = stages.data();
        create.pVertexInputState = &inputs;
        create.pInputAssemblyState = &assembly;
        create.pViewportState = &viewport;
        create.pRasterizationState = &raster;
        create.pMultisampleState = &samples;
        create.pColorBlendState = &blend;
        create.pDynamicState = &dynamic;
        create.layout = canvasLayout_;
        create.renderPass = renderPass_;
        check(dev_.vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &create, nullptr, &canvasPipeline_),
              "Create canvas pipeline");
    } catch (...) {
        releaseShaders();
        throw;
    }
    releaseShaders();
}

void VulkanRenderer::uploadCanvasAtlas(VkCommandBuffer commands) {
    auto barrier = info<VkImageMemoryBarrier>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER);
    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = atlas_;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    dev_.vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        0, 0, nullptr, 0, nullptr, 1, &barrier);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {4, 2, 1};
    dev_.vkCmdCopyBufferToImage(commands, atlasUpload_.handle, atlas_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    dev_.vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
        0, 0, nullptr, 0, nullptr, 1, &barrier);
}

void VulkanRenderer::recordCanvas(Frame& frame) {
    const auto start = Clock::now();
    const float w = static_cast<float>(extent_.width);
    const float h = static_cast<float>(extent_.height);
    const ui::Rect surface{0, 0, w, h};
    canvas_.begin(surface);
    (void)canvas_.quad({w * 0.18f, h * 0.25f, w * 0.64f, h * 0.5f}, {0.06f, 0.08f, 0.10f, 1}, surface);
    (void)canvas_.quad({w * 0.27f, h * 0.42f, w * 0.46f, h * 0.16f}, {0.68f, 0.50f, 0.32f, 0.55f}, surface);
    (void)canvas_.quad({w * 0.45f, h * 0.36f, w * 0.25f, h * 0.28f}, {1, 1, 1, 0.9f},
                       {w * 0.41f, h * 0.38f, w * 0.23f, h * 0.24f}, ui::Texture::testPattern);
    const auto vertices = canvas_.vertices();
    const VkDeviceSize offset = 0;
    std::memcpy(frame.vertices.mapped, vertices.data(), vertices.size_bytes());

    const VkViewport viewport{0, 0, w, h, 0, 1};
    const VkRect2D scissor{{0, 0}, extent_};
    dev_.vkCmdBindPipeline(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, canvasPipeline_);
    dev_.vkCmdSetViewport(frame.commands, 0, 1, &viewport);
    dev_.vkCmdSetScissor(frame.commands, 0, 1, &scissor);
    dev_.vkCmdBindVertexBuffers(frame.commands, 0, 1, &frame.vertices.handle, &offset);
    dev_.vkCmdBindDescriptorSets(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, canvasLayout_, 0, 1, &canvasSet_, 0, nullptr);
    dev_.vkCmdDraw(frame.commands, static_cast<uint32_t>(vertices.size()), 1, 0, 0);
    if (++canvasFrames_ % 300 == 0) {
        const auto microseconds = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
        log_(LogLevel::info, "Canvas: 1 draw, " + std::to_string(vertices.size_bytes()) +
             " vertex bytes, " + std::to_string(microseconds) + " us CPU recording sample");
    }
}

void VulkanRenderer::destroyCanvasResources() noexcept {
    for (auto& frame : frames_) {
        destroyCanvasBuffer(frame.vertices);
    }
    destroyCanvasBuffer(atlasUpload_);
    if (canvasPool_) {
        dev_.vkDestroyDescriptorPool(device_, canvasPool_, nullptr);
    }
    if (canvasLayout_) {
        dev_.vkDestroyPipelineLayout(device_, canvasLayout_, nullptr);
    }
    if (canvasSetLayout_) {
        dev_.vkDestroyDescriptorSetLayout(device_, canvasSetLayout_, nullptr);
    }
    if (atlasSampler_) {
        dev_.vkDestroySampler(device_, atlasSampler_, nullptr);
    }
    if (atlasView_) {
        dev_.vkDestroyImageView(device_, atlasView_, nullptr);
    }
    if (atlas_) {
        dev_.vkDestroyImage(device_, atlas_, nullptr);
    }
    if (atlasMemory_) {
        dev_.vkFreeMemory(device_, atlasMemory_, nullptr);
    }
    canvasPool_ = VK_NULL_HANDLE;
    canvasSet_ = VK_NULL_HANDLE;
    canvasLayout_ = VK_NULL_HANDLE;
    canvasSetLayout_ = VK_NULL_HANDLE;
    atlasSampler_ = VK_NULL_HANDLE;
    atlasView_ = VK_NULL_HANDLE;
    atlas_ = VK_NULL_HANDLE;
    atlasMemory_ = VK_NULL_HANDLE;
    atlasUploaded_ = false;
    canvasAllocationBytes_ = 0;
}
