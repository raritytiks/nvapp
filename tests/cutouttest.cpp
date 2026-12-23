// Draws a fence with holes that the shader cuts out, with 4x multisampling, and
// counts the pixels whose edge is smooth. Shows whether transparency
// antialiasing of the layer works. Needs no window.
#include <cstdio>
#include <cstdlib>
#include <vulkan/vulkan.h>

#define VK(call) do { VkResult r_ = (call); if (r_ < 0) { printf("%s = %d (line %d)\n", #call, r_, __LINE__); exit(1); } } while (0)

static const uint32_t kVertex[] =
#include "cutout.vert.inc"
;
static const uint32_t kFragment[] =
#include "cutout.frag.inc"
;

int main(int argc, char **)
{
    constexpr uint32_t kSize = 256;
    const VkApplicationInfo app {VK_STRUCTURE_TYPE_APPLICATION_INFO, nullptr, nullptr, 0, nullptr, 0, VK_API_VERSION_1_1};
    VkInstanceCreateInfo ici {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    VkInstance instance;
    VK(vkCreateInstance(&ici, nullptr, &instance));
    uint32_t n = 1;
    VkPhysicalDevice physical;
    VK(vkEnumeratePhysicalDevices(instance, &n, &physical));
    const float priority = 1;
    VkDeviceQueueCreateInfo qci {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, 0, 1, &priority};
    // The two ways to ask for features. The layer has to extend both.
    VkPhysicalDeviceFeatures features {};
    VkPhysicalDeviceFeatures2 features2 {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    VkDeviceCreateInfo dci {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    if (argc > 1)
        dci.pNext = &features2;
    else
        dci.pEnabledFeatures = &features;
    VkDevice device;
    VK(vkCreateDevice(physical, &dci, nullptr, &device));
    if (features.sampleRateShading || features2.features.sampleRateShading) {
        printf("the request was not restored\n");
        return 1;
    }
    VkQueue queue;
    vkGetDeviceQueue(device, 0, 0, &queue);

    VkPhysicalDeviceMemoryProperties memory;
    vkGetPhysicalDeviceMemoryProperties(physical, &memory);
    const auto allocate = [&](const VkMemoryRequirements &need, VkMemoryPropertyFlags flags) {
        VkMemoryAllocateInfo info {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, need.size, 0};
        while ((memory.memoryTypes[info.memoryTypeIndex].propertyFlags & flags) != flags
               || !(need.memoryTypeBits >> info.memoryTypeIndex & 1))
            ++info.memoryTypeIndex;
        VkDeviceMemory result;
        VK(vkAllocateMemory(device, &info, nullptr, &result));
        return result;
    };
    VkImage images[2];
    VkImageView views[2];
    VkDeviceMemory memories[3];
    for (int i = 0; i < 2; ++i) {
        VkImageCreateInfo info {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = VK_FORMAT_R8G8B8A8_UNORM;
        info.extent = {kSize, kSize, 1};
        info.mipLevels = info.arrayLayers = 1;
        info.samples = i ? VK_SAMPLE_COUNT_1_BIT : VK_SAMPLE_COUNT_4_BIT;
        info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | (i ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0);
        VK(vkCreateImage(device, &info, nullptr, &images[i]));
        VkMemoryRequirements need;
        vkGetImageMemoryRequirements(device, images[i], &need);
        memories[i] = allocate(need, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        VK(vkBindImageMemory(device, images[i], memories[i], 0));
        VkImageViewCreateInfo view {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = images[i];
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = info.format;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VK(vkCreateImageView(device, &view, nullptr, &views[i]));
    }
    VkBufferCreateInfo bci {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = kSize * kSize * 4;
    bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkBuffer buffer;
    VK(vkCreateBuffer(device, &bci, nullptr, &buffer));
    VkMemoryRequirements need;
    vkGetBufferMemoryRequirements(device, buffer, &need);
    memories[2] = allocate(need, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VK(vkBindBufferMemory(device, buffer, memories[2], 0));

    VkAttachmentDescription attachments[2] {};
    for (int i = 0; i < 2; ++i) {
        attachments[i].format = VK_FORMAT_R8G8B8A8_UNORM;
        attachments[i].samples = i ? VK_SAMPLE_COUNT_1_BIT : VK_SAMPLE_COUNT_4_BIT;
        attachments[i].loadOp = i ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[i].storeOp = i ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[i].finalLayout = i ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    const VkAttachmentReference color {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    const VkAttachmentReference resolve {1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass {};
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color;
    subpass.pResolveAttachments = &resolve;
    const VkSubpassDependency after {0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                     VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                     VK_ACCESS_TRANSFER_READ_BIT, 0};
    const VkRenderPassCreateInfo rpci {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, nullptr, 0, 2, attachments, 1, &subpass, 1, &after};
    VkRenderPass pass;
    VK(vkCreateRenderPass(device, &rpci, nullptr, &pass));
    const VkFramebufferCreateInfo fbci {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, nullptr, 0, pass, 2, views, kSize, kSize, 1};
    VkFramebuffer framebuffer;
    VK(vkCreateFramebuffer(device, &fbci, nullptr, &framebuffer));

    VkShaderModule shaders[2];
    VkShaderModuleCreateInfo smci {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, sizeof(kVertex), kVertex};
    VK(vkCreateShaderModule(device, &smci, nullptr, &shaders[0]));
    smci.codeSize = sizeof(kFragment);
    smci.pCode = kFragment;
    VK(vkCreateShaderModule(device, &smci, nullptr, &shaders[1]));
    const VkPipelineLayoutCreateInfo plci {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    VkPipelineLayout layout;
    VK(vkCreatePipelineLayout(device, &plci, nullptr, &layout));
    VkPipelineShaderStageCreateInfo stages[2] {};
    for (int i = 0; i < 2; ++i) {
        stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
        stages[i].module = shaders[i];
        stages[i].pName = "main";
    }
    const VkPipelineVertexInputStateCreateInfo input {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo assembly {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    const VkViewport viewport {0, 0, kSize, kSize, 0, 1};
    const VkRect2D scissor {{}, {kSize, kSize}};
    const VkPipelineViewportStateCreateInfo view {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, nullptr, 0, 1, &viewport, 1, &scissor};
    VkPipelineRasterizationStateCreateInfo raster {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo samples {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    samples.rasterizationSamples = VK_SAMPLE_COUNT_4_BIT;
    VkPipelineColorBlendAttachmentState blendAttachment {};
    blendAttachment.colorWriteMask = 15;
    VkPipelineColorBlendStateCreateInfo blend {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = 1;
    blend.pAttachments = &blendAttachment;
    VkGraphicsPipelineCreateInfo pci {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    pci.stageCount = 2;
    pci.pStages = stages;
    pci.pVertexInputState = &input;
    pci.pInputAssemblyState = &assembly;
    pci.pViewportState = &view;
    pci.pRasterizationState = &raster;
    pci.pMultisampleState = &samples;
    pci.pColorBlendState = &blend;
    pci.layout = layout;
    pci.renderPass = pass;
    VkPipeline pipeline;
    VK(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pci, nullptr, &pipeline));

    const VkCommandPoolCreateInfo cpci {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    VkCommandPool pool;
    VK(vkCreateCommandPool(device, &cpci, nullptr, &pool));
    const VkCommandBufferAllocateInfo cbai {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    VkCommandBuffer cmd;
    VK(vkAllocateCommandBuffers(device, &cbai, &cmd));
    const VkCommandBufferBeginInfo begin {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK(vkBeginCommandBuffer(cmd, &begin));
    const VkClearValue clear {};
    const VkRenderPassBeginInfo rpbi {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, nullptr, pass, framebuffer, scissor, 1, &clear};
    vkCmdBeginRenderPass(cmd, &rpbi, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRenderPass(cmd);
    const VkBufferImageCopy copy {0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {kSize, kSize, 1}};
    vkCmdCopyImageToBuffer(cmd, images[1], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &copy);
    const VkMemoryBarrier host {VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, nullptr, 0, nullptr);
    VK(vkEndCommandBuffer(cmd));
    VkSubmitInfo submit {VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    VK(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
    VK(vkQueueWaitIdle(queue));

    const unsigned char *pixels;
    VK(vkMapMemory(device, memories[2], 0, VK_WHOLE_SIZE, 0, reinterpret_cast<void **>(const_cast<unsigned char **>(&pixels))));
    int full = 0, empty = 0, smooth = 0;
    for (uint32_t i = 0; i < kSize * kSize; ++i)
        ++(pixels[i * 4] == 0 ? empty : pixels[i * 4] == 255 ? full : smooth);
    printf("%d full, %d empty, %d smooth\n", full, empty, smooth);

    vkDestroyCommandPool(device, pool, nullptr);
    vkDestroyPipeline(device, pipeline, nullptr);
    vkDestroyPipelineLayout(device, layout, nullptr);
    for (int i = 0; i < 2; ++i) {
        vkDestroyShaderModule(device, shaders[i], nullptr);
        vkDestroyImageView(device, views[i], nullptr);
        vkDestroyImage(device, images[i], nullptr);
    }
    vkDestroyFramebuffer(device, framebuffer, nullptr);
    vkDestroyRenderPass(device, pass, nullptr);
    vkDestroyBuffer(device, buffer, nullptr);
    for (const VkDeviceMemory m : memories)
        vkFreeMemory(device, m, nullptr);
    vkDestroyDevice(device, nullptr);
    vkDestroyInstance(instance, nullptr);
}
