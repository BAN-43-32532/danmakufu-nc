#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <SDL3/SDL_vulkan.h>
#include <string_view>
#include <vector>
#include <vulkan/vulkan_core.h>

import dnh.engine.platform;

namespace {
constexpr auto unavailable = 77;

struct Surface {
  VkInstance                instance{};
  VkSurfaceKHR              handle{};
  PFN_vkGetInstanceProcAddr lookup{};

  template<class proc>
  [[nodiscard]] auto load(char const* name) const -> proc {
    return reinterpret_cast<proc>(lookup(instance, name));
  }

  ~Surface() {
    if (handle) SDL_Vulkan_DestroySurface(instance, handle, nullptr);
    if (instance) load<PFN_vkDestroyInstance>("vkDestroyInstance")(instance, nullptr);
  }
};

auto check_queues(Surface const& surface, VkPhysicalDevice device) -> int {
  auto const families =
    surface.load<PFN_vkGetPhysicalDeviceQueueFamilyProperties>("vkGetPhysicalDeviceQueueFamilyProperties");
  auto const supports = surface.load<PFN_vkGetPhysicalDeviceSurfaceSupportKHR>("vkGetPhysicalDeviceSurfaceSupportKHR");
  auto const formats  = surface.load<PFN_vkGetPhysicalDeviceSurfaceFormatsKHR>("vkGetPhysicalDeviceSurfaceFormatsKHR");
  auto const extensions =
    surface.load<PFN_vkEnumerateDeviceExtensionProperties>("vkEnumerateDeviceExtensionProperties");
  if (!families || !supports || !formats || !extensions) return 1;

  std::uint32_t count{};
  if (extensions(device, nullptr, &count, nullptr) != VK_SUCCESS) return 1;
  auto names = std::vector<VkExtensionProperties>(count);
  if (extensions(device, nullptr, &count, names.data()) != VK_SUCCESS) return 1;
  if (std::ranges::none_of(names, [](auto const& item) {
    return std::string_view{item.extensionName} == VK_KHR_SWAPCHAIN_EXTENSION_NAME;
  }))
    return unavailable;

  families(device, &count, nullptr);
  auto queues = std::vector<VkQueueFamilyProperties>(count);
  families(device, &count, queues.data());
  for (std::uint32_t i = 0; i < count; ++i) {
    if (!(queues[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) || !queues[i].queueCount) continue;
    VkBool32 present{};
    if (supports(device, i, surface.handle, &present) != VK_SUCCESS) return 1;
    if (!present) continue;
    std::uint32_t format_count{};
    if (formats(device, surface.handle, &format_count, nullptr) != VK_SUCCESS || !format_count) return 1;
    std::printf("Vulkan SDL surface graphics_present_queue=%u formats=%u swapchain_extension=1\n", i, format_count);
    return 0;
  }
  return unavailable;
}

auto check_surface(SDL_Window* window) -> int {
  Surface surface;
  surface.lookup = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
  if (!surface.lookup) return 1;
  auto const           create = surface.load<PFN_vkCreateInstance>("vkCreateInstance");
  VkInstanceCreateInfo info{};
  info.sType                   = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  info.ppEnabledExtensionNames = SDL_Vulkan_GetInstanceExtensions(&info.enabledExtensionCount);
  if (!create || !info.ppEnabledExtensionNames || !info.enabledExtensionCount) return 1;
  VkInstance instance{};
  auto const result = create(&info, nullptr, &instance);
  if (result == VK_ERROR_INCOMPATIBLE_DRIVER) return unavailable;
  if (result != VK_SUCCESS) return 1;
  surface.instance = instance;
  VkSurfaceKHR handle{};
  if (!SDL_Vulkan_CreateSurface(window, instance, nullptr, &handle)) return 1;
  surface.handle = handle;

  auto const    enumerate = surface.load<PFN_vkEnumeratePhysicalDevices>("vkEnumeratePhysicalDevices");
  std::uint32_t count{};
  if (!enumerate || enumerate(surface.instance, &count, nullptr) != VK_SUCCESS) return 1;
  if (!count) return unavailable;
  auto devices = std::vector<VkPhysicalDevice>(count);
  if (enumerate(surface.instance, &count, devices.data()) != VK_SUCCESS) return 1;
  devices.resize(count);
  for (auto device: devices) {
    auto const status = check_queues(surface, device);
    if (status != unavailable) return status;
  }
  return unavailable;
}
}  // namespace

auto main() -> int {
  engine::platform::Window window;
  if (!window.open({"Vulkan surface test", 320, 240, false, SDL_WINDOW_VULKAN})) {
    std::fprintf(stderr, "SDL Vulkan window unavailable: %s\n", SDL_GetError());
    return unavailable;
  }
  int    count{};
  auto** windows = SDL_GetWindows(&count);
  auto*  handle  = windows && count == 1 ? windows[0] : nullptr;
  SDL_free(windows);
  if (!handle) return 1;
  constexpr auto required = SDL_WINDOW_HIDDEN | SDL_WINDOW_VULKAN;
  if ((SDL_GetWindowFlags(handle) & required) != required) return 1;
  auto const result = check_surface(handle);
  if (result == unavailable) std::puts("No Vulkan device with graphics and presentation support");
  if (result == 1) std::fputs("Vulkan surface check failed\n", stderr);
  return result;
}
