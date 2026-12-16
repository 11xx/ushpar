#include "swapchain.h"

#include <stdlib.h>

const char *demo_surface_extension(void) {
#ifdef __ANDROID__
    return VK_KHR_ANDROID_SURFACE_EXTENSION_NAME;
#else
    return VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME;
#endif
}

bool demo_surface_create(demo_swapchain *s, VkInstance instance, struct ANativeWindow *window) {
#ifdef __ANDROID__
    VkAndroidSurfaceCreateInfoKHR info = {
        .sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR,
        .window = window,
    };
    return window && vkCreateAndroidSurfaceKHR(instance, &info, NULL, &s->surface) == VK_SUCCESS;
#else
    (void)window;
    VkHeadlessSurfaceCreateInfoEXT info = {.sType = VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT};
    PFN_vkCreateHeadlessSurfaceEXT create =
        (PFN_vkCreateHeadlessSurfaceEXT)vkGetInstanceProcAddr(instance, "vkCreateHeadlessSurfaceEXT");
    return create && create(instance, &info, NULL, &s->surface) == VK_SUCCESS;
#endif
}

bool demo_surface_select_format(demo_swapchain *s, VkPhysicalDevice gpu) {
    uint32_t count = 0;
    if (vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, s->surface, &count, NULL) != VK_SUCCESS || !count) {
        return false;
    }
    VkSurfaceFormatKHR *formats = calloc(count, sizeof *formats);
    if (!formats) {
        return false;
    }
    if (vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, s->surface, &count, formats) == VK_SUCCESS) {
        for (uint32_t i = 0; i < count; i++) {
            VkFormat f = formats[i].format;
            if (formats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR &&
                (f == VK_FORMAT_R8G8B8A8_UNORM || f == VK_FORMAT_B8G8R8A8_UNORM)) {
                s->format = f;
                break;
            }
        }
    }
    free(formats);
    return s->format != VK_FORMAT_UNDEFINED;
}

static bool make_targets(demo_swapchain *s, VkDevice device, VkRenderPass pass, VkExtent2D size) {
    uint32_t count = 0;
    if (vkGetSwapchainImagesKHR(device, s->handle, &count, NULL) != VK_SUCCESS || !count) {
        return false;
    }
    VkImage *images = calloc(count, sizeof *images);
    s->targets = calloc(count, sizeof *s->targets);
    if (!images || !s->targets || vkGetSwapchainImagesKHR(device, s->handle, &count, images) != VK_SUCCESS) {
        free(images);
        return false;
    }
    s->count = count;
    for (uint32_t i = 0; i < count; i++) {
        demo_target *t = &s->targets[i];
        VkImageViewCreateInfo view = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = images[i],
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = s->format,
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
        };
        VkFramebufferCreateInfo framebuffer = {
            .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
            .renderPass = pass,
            .attachmentCount = 1,
            .pAttachments = &t->view,
            .width = size.width,
            .height = size.height,
            .layers = 1,
        };
        if (vkCreateImageView(device, &view, NULL, &t->view) != VK_SUCCESS ||
            vkCreateFramebuffer(device, &framebuffer, NULL, &t->framebuffer) != VK_SUCCESS) {
            free(images);
            return false;
        }
    }
    free(images);
    return true;
}

bool demo_swapchain_create(demo_swapchain *s, VkPhysicalDevice gpu, VkDevice device, VkRenderPass pass,
                           VkExtent2D size) {
    VkSurfaceCapabilitiesKHR caps;
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, s->surface, &caps) != VK_SUCCESS ||
        !(caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) ||
        !(caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) || size.width < caps.minImageExtent.width ||
        size.height < caps.minImageExtent.height || size.width > caps.maxImageExtent.width ||
        size.height > caps.maxImageExtent.height) {
        return false;
    }
    VkCompositeAlphaFlagBitsKHR alpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
                                            ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                                            : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    if (!(caps.supportedCompositeAlpha & alpha)) {
        return false;
    }
    uint32_t count = caps.minImageCount;
    if (count < 3 && (!caps.maxImageCount || count < caps.maxImageCount)) {
        count++;
    }
    VkSwapchainCreateInfoKHR info = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = s->surface,
        .minImageCount = count,
        .imageFormat = s->format,
        .imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR,
        .imageExtent = size,
        .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR,
        .compositeAlpha = alpha,
        .presentMode = VK_PRESENT_MODE_FIFO_KHR,
        .clipped = VK_TRUE,
    };
    VkSemaphoreCreateInfo available = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    return vkCreateSwapchainKHR(device, &info, NULL, &s->handle) == VK_SUCCESS &&
           vkCreateSemaphore(device, &available, NULL, &s->available) == VK_SUCCESS &&
           make_targets(s, device, pass, size);
}

void demo_swapchain_destroy(demo_swapchain *s, VkDevice device) {
    for (uint32_t i = 0; i < s->count; i++) {
        vkDestroyFramebuffer(device, s->targets[i].framebuffer, NULL);
        vkDestroyImageView(device, s->targets[i].view, NULL);
    }
    free(s->targets);
    vkDestroySemaphore(device, s->available, NULL);
    vkDestroySwapchainKHR(device, s->handle, NULL);
    *s = (demo_swapchain){.surface = s->surface, .format = s->format};
}

bool demo_swapchain_acquire(demo_swapchain *s, VkDevice device) {
    VkResult status =
        vkAcquireNextImageKHR(device, s->handle, UINT64_C(250000000), s->available, VK_NULL_HANDLE, &s->index);
    s->acquired = status == VK_SUCCESS || status == VK_SUBOPTIMAL_KHR;
    return s->acquired;
}

bool demo_swapchain_present(demo_swapchain *s, VkQueue queue) {
    if (!s->acquired) {
        return false;
    }
    // The worker has already observed completion of the submission fence.
    VkPresentInfoKHR present = {
        .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .swapchainCount = 1,
        .pSwapchains = &s->handle,
        .pImageIndices = &s->index,
    };
    VkResult status = vkQueuePresentKHR(queue, &present);
    s->acquired = false;
    return status == VK_SUCCESS || status == VK_SUBOPTIMAL_KHR;
}
