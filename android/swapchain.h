#ifndef DEMO_SWAPCHAIN_H
#define DEMO_SWAPCHAIN_H

#include <stdbool.h>

#ifdef __ANDROID__
#define VK_USE_PLATFORM_ANDROID_KHR
#endif
#include <vulkan/vulkan.h>

struct ANativeWindow;

typedef struct demo_target {
    VkImageView view;
    VkFramebuffer framebuffer;
} demo_target;

typedef struct demo_swapchain {
    VkSurfaceKHR surface;
    VkFormat format;
    VkSwapchainKHR handle;
    VkSemaphore available;
    demo_target *targets;
    uint32_t count, index;
    bool acquired;
} demo_swapchain;

const char *demo_surface_extension(void);
bool demo_surface_create(demo_swapchain *s, VkInstance instance, struct ANativeWindow *window);
bool demo_surface_select_format(demo_swapchain *s, VkPhysicalDevice gpu);
bool demo_swapchain_create(demo_swapchain *s, VkPhysicalDevice gpu, VkDevice device, VkRenderPass pass,
                           VkExtent2D size);
void demo_swapchain_destroy(demo_swapchain *s, VkDevice device);
bool demo_swapchain_acquire(demo_swapchain *s, VkDevice device);
bool demo_swapchain_present(demo_swapchain *s, VkQueue queue);

#endif
