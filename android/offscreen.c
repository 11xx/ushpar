#include "offscreen.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __ANDROID__
#include <android/log.h>
#endif

#include "scene.h"
#include "swapchain.h"

static const uint32_t vertex[] = {
#include "glass_vert.inc"
};
static const uint32_t fragment[] = {
#include "glass_frag.inc"
};

static_assert(GW_PARAMS == 192 && GW_FINS == 190 && GW_LAYERS == 3, "player shader ABI");
static_assert(sizeof(((gw_uniforms *)0)->params) == 192u * 16u, "scene std140 size");
static_assert(sizeof(((gw_uniforms *)0)->fins[0]) == 190u * 16u, "fin bank std140 size");

typedef struct image {
    VkImage handle;
    VkDeviceMemory memory;
    VkImageView view;
} image;

enum { UNIFORMS = 4, ATLAS_BYTES = GW_ART_W * GW_ART_H * 4 };

struct demo_gpu {
    VkInstance instance;
    VkPhysicalDevice physical;
    VkDevice device;
    VkQueue queue;
    VkFence complete;
    demo_swapchain swap;
    VkCommandPool pool;
    VkCommandBuffer command;
    VkRenderPass pass;
    VkDescriptorSetLayout empty, textures, uniforms;
    VkPipelineLayout layout;
    VkPipeline pipeline;
    VkDescriptorPool descriptors;
    VkDescriptorSet sets[2];
    VkSampler sampler;
    VkFramebuffer framebuffer;
    image letters, covers, output;
    VkExtent2D extent;
    VkBuffer buffer;
    VkDeviceMemory memory;
    VkDeviceSize offsets[UNIFORMS], upload, readback;
    uint8_t *mapped;
    uint64_t revision;
    bool resident;
};

static bool stage(bool ok, const char *name) {
    if (!ok) {
#ifdef __ANDROID__
        __android_log_print(ANDROID_LOG_WARN, "Ushpar", "Vulkan failed at %s", name);
#else
        fprintf(stderr, "Ushpar Vulkan failed at %s\n", name);
#endif
    }
    return ok;
}

static bool allocate(demo_gpu *g, VkMemoryRequirements req, VkMemoryPropertyFlags flags, VkDeviceMemory *out) {
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties(g->physical, &props);
    for (uint32_t i = 0; i < props.memoryTypeCount; i++) {
        if ((req.memoryTypeBits & (1u << i)) && (props.memoryTypes[i].propertyFlags & flags) == flags) {
            VkMemoryAllocateInfo info = {
                .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                .allocationSize = req.size,
                .memoryTypeIndex = i,
            };
            return vkAllocateMemory(g->device, &info, NULL, out) == VK_SUCCESS;
        }
    }
    return false;
}

static bool make_image(demo_gpu *g, image *out, uint32_t w, uint32_t h, VkImageUsageFlags usage) {
    VkImageCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = {w, h, 1},
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = usage,
    };
    if (vkCreateImage(g->device, &info, NULL, &out->handle) != VK_SUCCESS) {
        return false;
    }
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(g->device, out->handle, &req);
    if (!allocate(g, req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &out->memory) ||
        vkBindImageMemory(g->device, out->handle, out->memory, 0) != VK_SUCCESS) {
        return false;
    }
    VkImageViewCreateInfo view = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = out->handle,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = info.format,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    return vkCreateImageView(g->device, &view, NULL, &out->view) == VK_SUCCESS;
}

static void free_image(demo_gpu *g, image img) {
    vkDestroyImageView(g->device, img.view, NULL);
    vkDestroyImage(g->device, img.handle, NULL);
    vkFreeMemory(g->device, img.memory, NULL);
}

static bool start_device(demo_gpu *g, uint32_t family) {
    float priority = 1;
    VkDeviceQueueCreateInfo queue = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = family,
        .queueCount = 1,
        .pQueuePriorities = &priority,
    };
    const char *swapchain = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    VkDeviceCreateInfo device = {
        .enabledExtensionCount = g->swap.surface ? 1 : 0,
        .ppEnabledExtensionNames = &swapchain,
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &queue,
    };
    if (vkCreateDevice(g->physical, &device, NULL, &g->device) != VK_SUCCESS) {
        return false;
    }
    vkGetDeviceQueue(g->device, family, 0, &g->queue);
    VkCommandPoolCreateInfo pool = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
        .queueFamilyIndex = family,
    };
    if (vkCreateCommandPool(g->device, &pool, NULL, &g->pool) != VK_SUCCESS) {
        return false;
    }
    VkCommandBufferAllocateInfo commands = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = g->pool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1,
    };
    VkFenceCreateInfo fence = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    return vkAllocateCommandBuffers(g->device, &commands, &g->command) == VK_SUCCESS &&
           vkCreateFence(g->device, &fence, NULL, &g->complete) == VK_SUCCESS;
}

static bool start(demo_gpu *g, bool direct, struct ANativeWindow *window, bool *cpu) {
    VkApplicationInfo app = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "Ushpar", .apiVersion = VK_API_VERSION_1_0};
    const char *extensions[] = {VK_KHR_SURFACE_EXTENSION_NAME, demo_surface_extension()};
    VkInstanceCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app,
        .enabledExtensionCount = direct ? 2 : 0,
        .ppEnabledExtensionNames = extensions,
    };
    if (!stage(vkCreateInstance(&info, NULL, &g->instance) == VK_SUCCESS, "instance creation")) {
        return false;
    }
    if (direct && !stage(demo_surface_create(&g->swap, g->instance, window), "surface creation")) {
        return false;
    }
    uint32_t count = 0;
    VkResult status = vkEnumeratePhysicalDevices(g->instance, &count, NULL);
    if (!stage(status == VK_SUCCESS && count > 0, "physical device count")) {
        return false;
    }
    count = 1;
    status = vkEnumeratePhysicalDevices(g->instance, &count, &g->physical);
    if (!stage((status == VK_SUCCESS || status == VK_INCOMPLETE) && count != 0, "physical device discovery")) {
        return false;
    }
    if (cpu) {
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(g->physical, &props);
        *cpu = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU || strstr(props.deviceName, "SwiftShader") ||
               strstr(props.deviceName, "llvmpipe") || strstr(props.deviceName, "lavapipe");
        if (*cpu) {
            return false;
        }
    }
    vkGetPhysicalDeviceQueueFamilyProperties(g->physical, &count, NULL);
    VkQueueFamilyProperties *families = calloc(count, sizeof *families);
    if (!stage(families != NULL, "queue family allocation")) {
        return false;
    }
    vkGetPhysicalDeviceQueueFamilyProperties(g->physical, &count, families);
    uint32_t family = 0;
    for (; family < count; family++) {
        VkBool32 supported = VK_FALSE;
        if ((families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT) &&
            (!direct ||
             (vkGetPhysicalDeviceSurfaceSupportKHR(g->physical, family, g->swap.surface, &supported) == VK_SUCCESS &&
              supported))) {
            break;
        }
    }
    free(families);
    return stage(family < count, "graphics queue discovery") &&
           (!direct || stage(demo_surface_select_format(&g->swap, g->physical), "surface format")) &&
           stage(start_device(g, family), "device initialization");
}

static bool make_buffer(demo_gpu *g) {
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(g->physical, &props);
    VkDeviceSize align = props.limits.minUniformBufferOffsetAlignment;
    VkDeviceSize offset = 0;
    for (int i = 0; i < UNIFORMS; i++) {
        g->offsets[i] = offset;
        offset += i ? sizeof(((gw_uniforms *)0)->fins[0]) : sizeof(((gw_uniforms *)0)->params);
        offset = (offset + align - 1) & ~(align - 1);
    }
    g->upload = offset;
    g->readback = offset + ATLAS_BYTES + 4;
    VkBufferCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = g->readback,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
    };
    if (!g->swap.surface) {
        info.size += (VkDeviceSize)g->extent.width * g->extent.height * 4;
        info.usage |= VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    }
    if (vkCreateBuffer(g->device, &info, NULL, &g->buffer) != VK_SUCCESS) {
        return false;
    }
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(g->device, g->buffer, &req);
    VkMemoryPropertyFlags flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    void *mapped = NULL;
    if (!allocate(g, req, flags, &g->memory) || vkBindBufferMemory(g->device, g->buffer, g->memory, 0) != VK_SUCCESS ||
        vkMapMemory(g->device, g->memory, 0, info.size, 0, &mapped) != VK_SUCCESS) {
        return false;
    }
    g->mapped = mapped;
    memset(g->mapped + g->upload + ATLAS_BYTES, 0, 4);
    return true;
}

static bool make_pass(demo_gpu *g) {
    bool direct = g->swap.surface != VK_NULL_HANDLE;
    VkAttachmentDescription attachment = {
        .format = direct ? g->swap.format : VK_FORMAT_R8G8B8A8_UNORM,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .finalLayout = direct ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
    };
    VkAttachmentReference ref = {.attachment = 0, .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass = {
        .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
        .colorAttachmentCount = 1,
        .pColorAttachments = &ref,
    };
    VkSubpassDependency dep = {
        .srcSubpass = 0,
        .dstSubpass = VK_SUBPASS_EXTERNAL,
        .srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        .dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT,
        .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
    };
    if (direct) {
        // Chain the acquire wait to the first layout transition.
        dep = (VkSubpassDependency){
            .srcSubpass = VK_SUBPASS_EXTERNAL,
            .dstSubpass = 0,
            .srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            .dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        };
    }
    VkRenderPassCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .attachmentCount = 1,
        .pAttachments = &attachment,
        .subpassCount = 1,
        .pSubpasses = &subpass,
        .dependencyCount = 1,
        .pDependencies = &dep,
    };
    if (vkCreateRenderPass(g->device, &info, NULL, &g->pass) != VK_SUCCESS) {
        return false;
    }
    if (direct) {
        return demo_swapchain_create(&g->swap, g->physical, g->device, g->pass, g->extent);
    }
    VkFramebufferCreateInfo fb = {
        .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
        .renderPass = g->pass,
        .attachmentCount = 1,
        .pAttachments = &g->output.view,
        .width = g->extent.width,
        .height = g->extent.height,
        .layers = 1,
    };
    return vkCreateFramebuffer(g->device, &fb, NULL, &g->framebuffer) == VK_SUCCESS;
}

static bool set_layout(demo_gpu *g, VkDescriptorSetLayout *dest, VkDescriptorType type, uint32_t count) {
    VkDescriptorSetLayoutBinding bindings[UNIFORMS] = {0};
    for (uint32_t i = 0; i < count; i++) {
        bindings[i] = (VkDescriptorSetLayoutBinding){
            .binding = i,
            .descriptorType = type,
            .descriptorCount = 1,
            .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
        };
    }
    VkDescriptorSetLayoutCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = count,
        .pBindings = bindings,
    };
    return vkCreateDescriptorSetLayout(g->device, &info, NULL, dest) == VK_SUCCESS;
}

static bool make_layout(demo_gpu *g) {
    if (!set_layout(g, &g->empty, VK_DESCRIPTOR_TYPE_SAMPLER, 0) ||
        !set_layout(g, &g->textures, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2) ||
        !set_layout(g, &g->uniforms, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, UNIFORMS)) {
        return false;
    }
    VkDescriptorSetLayout sets[] = {g->empty, g->empty, g->textures, g->uniforms};
    VkPipelineLayoutCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 4,
        .pSetLayouts = sets,
    };
    if (vkCreatePipelineLayout(g->device, &info, NULL, &g->layout) != VK_SUCCESS) {
        return false;
    }
    VkDescriptorPoolSize sizes[] = {
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2},
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, UNIFORMS},
    };
    VkDescriptorPoolCreateInfo pool = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 2,
        .poolSizeCount = 2,
        .pPoolSizes = sizes,
    };
    if (vkCreateDescriptorPool(g->device, &pool, NULL, &g->descriptors) != VK_SUCCESS) {
        return false;
    }
    VkDescriptorSetAllocateInfo alloc = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = g->descriptors,
        .descriptorSetCount = 2,
        .pSetLayouts = sets + 2,
    };
    return vkAllocateDescriptorSets(g->device, &alloc, g->sets) == VK_SUCCESS;
}

static bool bind(demo_gpu *g) {
    VkSamplerCreateInfo sampler = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_LINEAR,
        .minFilter = VK_FILTER_LINEAR,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
    };
    if (vkCreateSampler(g->device, &sampler, NULL, &g->sampler) != VK_SUCCESS) {
        return false;
    }
    VkDescriptorImageInfo images[] = {
        {g->sampler, g->letters.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {g->sampler, g->covers.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
    };
    VkDescriptorBufferInfo buffers[UNIFORMS] = {0};
    VkWriteDescriptorSet writes[2 + UNIFORMS] = {0};
    for (uint32_t i = 0; i < 2; i++) {
        writes[i] = (VkWriteDescriptorSet){
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = g->sets[0],
            .dstBinding = i,
            .descriptorCount = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            .pImageInfo = images + i,
        };
    }
    for (uint32_t i = 0; i < UNIFORMS; i++) {
        buffers[i] = (VkDescriptorBufferInfo){
            .buffer = g->buffer,
            .offset = g->offsets[i],
            .range = i ? sizeof(((gw_uniforms *)0)->fins[0]) : sizeof(((gw_uniforms *)0)->params),
        };
        writes[2 + i] = (VkWriteDescriptorSet){
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = g->sets[1],
            .dstBinding = i,
            .descriptorCount = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
            .pBufferInfo = buffers + i,
        };
    }
    vkUpdateDescriptorSets(g->device, 2 + UNIFORMS, writes, 0, NULL);
    return true;
}

static bool make_shader(demo_gpu *g, const uint32_t *code, size_t bytes, VkShaderModule *module) {
    VkShaderModuleCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = bytes,
        .pCode = code,
    };
    return vkCreateShaderModule(g->device, &info, NULL, module) == VK_SUCCESS;
}

static bool make_pipeline(demo_gpu *g) {
    VkPipelineShaderStageCreateInfo stages[] = {
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
         .stage = VK_SHADER_STAGE_VERTEX_BIT,
         .pName = "main"},
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
         .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
         .pName = "main"},
    };
    if (!make_shader(g, vertex, sizeof vertex, &stages[0].module)) {
        return false;
    }
    if (!make_shader(g, fragment, sizeof fragment, &stages[1].module)) {
        vkDestroyShaderModule(g->device, stages[0].module, NULL);
        return false;
    }
    VkDynamicState dynamic[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineColorBlendAttachmentState blend = {.colorWriteMask = 15};
    VkGraphicsPipelineCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .stageCount = 2,
        .pStages = stages,
        .pVertexInputState =
            &(VkPipelineVertexInputStateCreateInfo){
                .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
            },
        .pInputAssemblyState =
            &(VkPipelineInputAssemblyStateCreateInfo){
                .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
                .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
            },
        .pViewportState =
            &(VkPipelineViewportStateCreateInfo){
                .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
                .viewportCount = 1,
                .scissorCount = 1,
            },
        .pDynamicState =
            &(VkPipelineDynamicStateCreateInfo){
                .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
                .dynamicStateCount = 2,
                .pDynamicStates = dynamic,
            },
        .pRasterizationState =
            &(VkPipelineRasterizationStateCreateInfo){
                .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
                .polygonMode = VK_POLYGON_MODE_FILL,
                .cullMode = VK_CULL_MODE_NONE,
                .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,
                .lineWidth = 1,
            },
        .pMultisampleState =
            &(VkPipelineMultisampleStateCreateInfo){
                .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
                .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
            },
        .pColorBlendState =
            &(VkPipelineColorBlendStateCreateInfo){
                .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
                .attachmentCount = 1,
                .pAttachments = &blend,
            },
        .layout = g->layout,
        .renderPass = g->pass,
    };
    VkResult status = vkCreateGraphicsPipelines(g->device, VK_NULL_HANDLE, 1, &info, NULL, &g->pipeline);
    vkDestroyShaderModule(g->device, stages[1].module, NULL);
    vkDestroyShaderModule(g->device, stages[0].module, NULL);
    return status == VK_SUCCESS;
}

static bool valid_size(uint32_t width, uint32_t height) {
    return width && height && width <= 16384 && height <= 16384;
}

static demo_gpu *open_target(uint32_t width, uint32_t height, bool direct, struct ANativeWindow *window, bool *cpu) {
    if (!valid_size(width, height)) {
        return NULL;
    }
    demo_gpu *g = calloc(1, sizeof *g);
    if (!g) {
        return NULL;
    }
    g->extent = (VkExtent2D){width, height};
    VkImageUsageFlags sampled = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    VkImageUsageFlags output = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (!start(g, direct, window, cpu) || !stage(make_buffer(g), "buffer allocation") ||
        !stage(make_image(g, &g->letters, 1, 1, sampled) && make_image(g, &g->covers, GW_ART_W, GW_ART_H, sampled) &&
                   (direct || make_image(g, &g->output, width, height, output)),
               "image allocation") ||
        !stage(make_pass(g), direct ? "swapchain setup" : "render pass") ||
        !stage(make_layout(g) && bind(g), "descriptor setup") || !stage(make_pipeline(g), "shader pipeline")) {
        demo_gpu_close(g);
        return NULL;
    }
    return g;
}

demo_gpu *demo_gpu_open(uint32_t width, uint32_t height, bool *cpu) {
    return open_target(width, height, false, NULL, cpu);
}

demo_gpu *demo_gpu_open_surface(uint32_t width, uint32_t height, struct ANativeWindow *window, bool *cpu) {
    return open_target(width, height, true, window, cpu);
}

bool demo_gpu_resize_surface(demo_gpu *g, uint32_t width, uint32_t height) {
    if (!g || !g->swap.surface || !valid_size(width, height) || vkDeviceWaitIdle(g->device) != VK_SUCCESS) {
        return false;
    }
    demo_swapchain_destroy(&g->swap, g->device);
    g->extent = (VkExtent2D){width, height};
    return stage(demo_swapchain_create(&g->swap, g->physical, g->device, g->pass, g->extent), "swapchain resize");
}

void demo_gpu_close(demo_gpu *g) {
    if (!g) {
        return;
    }
    VkDevice device = g->device;
    if (device) {
        vkDeviceWaitIdle(device);
        vkDestroyCommandPool(device, g->pool, NULL);
        vkDestroyFence(device, g->complete, NULL);
        if (g->swap.surface) {
            demo_swapchain_destroy(&g->swap, device);
        }
        vkDestroyPipeline(device, g->pipeline, NULL);
        vkDestroyDescriptorPool(device, g->descriptors, NULL);
        vkDestroyPipelineLayout(device, g->layout, NULL);
        vkDestroyDescriptorSetLayout(device, g->uniforms, NULL);
        vkDestroyDescriptorSetLayout(device, g->textures, NULL);
        vkDestroyDescriptorSetLayout(device, g->empty, NULL);
        vkDestroyFramebuffer(device, g->framebuffer, NULL);
        vkDestroyRenderPass(device, g->pass, NULL);
        vkDestroySampler(device, g->sampler, NULL);
        free_image(g, g->output);
        free_image(g, g->covers);
        free_image(g, g->letters);
        if (g->mapped) {
            vkUnmapMemory(device, g->memory);
        }
        vkDestroyBuffer(device, g->buffer, NULL);
        vkFreeMemory(device, g->memory, NULL);
        vkDestroyDevice(device, NULL);
    }
    if (g->swap.surface) {
        vkDestroySurfaceKHR(g->instance, g->swap.surface, NULL);
    }
    if (g->instance) {
        vkDestroyInstance(g->instance, NULL);
    }
    free(g);
}

static void upload(demo_gpu *g, image dest, VkDeviceSize offset, uint32_t w, uint32_t h) {
    VkImageMemoryBarrier barrier = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = dest.handle,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    vkCmdPipelineBarrier(g->command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0,
                         NULL, 1, &barrier);
    VkBufferImageCopy region = {
        .bufferOffset = offset,
        .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .imageExtent = {w, h, 1},
    };
    vkCmdCopyBufferToImage(g->command, g->buffer, dest.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(g->command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL,
                         0, NULL, 1, &barrier);
}

static void draw(demo_gpu *g) {
    VkRenderPassBeginInfo begin = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass = g->pass,
        .framebuffer = g->swap.surface ? g->swap.targets[g->swap.index].framebuffer : g->framebuffer,
        .renderArea = {.extent = g->extent},
    };
    vkCmdBeginRenderPass(g->command, &begin, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(g->command, VK_PIPELINE_BIND_POINT_GRAPHICS, g->pipeline);
    VkViewport viewport = {0, 0, (float)g->extent.width, (float)g->extent.height, 0, 1};
    vkCmdSetViewport(g->command, 0, 1, &viewport);
    vkCmdSetScissor(g->command, 0, 1, &begin.renderArea);
    vkCmdBindDescriptorSets(g->command, VK_PIPELINE_BIND_POINT_GRAPHICS, g->layout, 2, 2, g->sets, 0, NULL);
    vkCmdDraw(g->command, 3, 1, 0, 0);
    vkCmdEndRenderPass(g->command);
    if (g->swap.surface) {
        return;
    }
    VkBufferImageCopy region = {
        .bufferOffset = g->readback,
        .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .imageExtent = {g->extent.width, g->extent.height, 1},
    };
    vkCmdCopyImageToBuffer(g->command, g->output.handle, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, g->buffer, 1, &region);
    VkMemoryBarrier barrier = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
    };
    vkCmdPipelineBarrier(g->command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &barrier, 0,
                         NULL, 0, NULL);
}

bool demo_gpu_draw(demo_gpu *g, const gw_uniforms *scene, const uint8_t *atlas, uint64_t revision, uint8_t *rgba) {
    if (!g || !scene || !atlas || ((rgba == NULL) != (g->swap.surface != VK_NULL_HANDLE)) ||
        scene->params[GW_SIZE][0] != (float)g->extent.width || scene->params[GW_SIZE][1] != (float)g->extent.height) {
        return false;
    }
    bool acquire = g->swap.surface && !g->swap.acquired;
    if (acquire && !stage(demo_swapchain_acquire(&g->swap, g->device), "swapchain acquire")) {
        return false;
    }
    memcpy(g->mapped, scene->params, sizeof scene->params);
    for (int i = 0; i < GW_LAYERS; i++) {
        memcpy(g->mapped + g->offsets[i + 1], scene->fins[i], sizeof scene->fins[i]);
    }
    VkCommandBufferBeginInfo begin = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    if (!stage(vkResetCommandBuffer(g->command, 0) == VK_SUCCESS &&
                   vkBeginCommandBuffer(g->command, &begin) == VK_SUCCESS,
               "command recording")) {
        return false;
    }
    if (!g->resident) {
        upload(g, g->letters, g->upload + ATLAS_BYTES, 1, 1);
    }
    if (!g->resident || g->revision != revision) {
        memcpy(g->mapped + g->upload, atlas, ATLAS_BYTES);
        upload(g, g->covers, g->upload, GW_ART_W, GW_ART_H);
    }
    draw(g);
    VkPipelineStageFlags wait = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submit = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .waitSemaphoreCount = acquire ? 1 : 0,
        .pWaitSemaphores = &g->swap.available,
        .pWaitDstStageMask = &wait,
        .commandBufferCount = 1,
        .pCommandBuffers = &g->command,
    };
    if (!stage(vkEndCommandBuffer(g->command) == VK_SUCCESS &&
                   vkResetFences(g->device, 1, &g->complete) == VK_SUCCESS &&
                   vkQueueSubmit(g->queue, 1, &submit, g->complete) == VK_SUCCESS,
               "frame submission") ||
        !stage(vkWaitForFences(g->device, 1, &g->complete, VK_TRUE, UINT64_MAX) == VK_SUCCESS, "frame completion")) {
        return false;
    }
    g->resident = true;
    g->revision = revision;
    if (rgba) {
        memcpy(rgba, g->mapped + g->readback, (size_t)g->extent.width * g->extent.height * 4);
    }
    return true;
}

bool demo_gpu_present(demo_gpu *g) {
    return g && demo_swapchain_present(&g->swap, g->queue);
}
