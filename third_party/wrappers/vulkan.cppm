module;
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>

export module dnc.vendor.vulkan;

export {
using ::PFN_vkDestroyDebugUtilsMessengerEXT;
using ::PFN_vkDestroyInstance;
using ::PFN_vkDestroySurfaceKHR;
using ::PFN_vkGetInstanceProcAddr;
using ::VkDebugUtilsMessengerEXT;
using ::VkInstance;
using ::VkPhysicalDevice;
using ::VkPhysicalDeviceProperties;
using ::VkSurfaceKHR;
}
