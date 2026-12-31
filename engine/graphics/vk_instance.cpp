module;
#include <version>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>
module dnc.engine.graphics.vk_instance;
import std;
import dnc.vendor.sdl;
import dnc.engine.core.type;

namespace ranges = std::ranges;

namespace engine::graphics::vk {
Instance::~Instance() {
  if (surface) destroy_surface(instance, surface, nullptr);
  if (messenger) destroy_messenger(instance, messenger, nullptr);
  if (instance && destroy) destroy(instance, nullptr);
  if (library) SDL_UnloadObject(library);
  if (loaded) SDL_Vulkan_UnloadLibrary();
}

auto Instance::layers() const -> bool {
  PFN_vkEnumerateInstanceLayerProperties enumerate{};
  std::uint32_t                          count{};
  if (!load(enumerate, "vkEnumerateInstanceLayerProperties") || enumerate(&count, nullptr) != VK_SUCCESS) return false;
  std::vector<VkLayerProperties> list(count);
  return enumerate(&count, list.data()) == VK_SUCCESS && ranges::any_of(list, [](auto const& layer) {
    return std::string_view{layer.layerName} == "VK_LAYER_KHRONOS_validation";
  });
}

auto Instance::supports_extension(std::string_view name) const -> bool {
  PFN_vkEnumerateInstanceExtensionProperties enumerate{};
  std::uint32_t                              count{};
  if (!load(enumerate, "vkEnumerateInstanceExtensionProperties") || enumerate(nullptr, &count, nullptr) != VK_SUCCESS)
    return false;
  std::vector<VkExtensionProperties> extensions(count);
  return enumerate(nullptr, &count, extensions.data()) == VK_SUCCESS
      && ranges::any_of(extensions, [&](auto const& ext) { return std::string_view{ext.extensionName} == name; });
}

static VKAPI_ATTR auto VKAPI_CALL report(
  VkDebugUtilsMessageSeverityFlagBitsEXT,
  VkDebugUtilsMessageTypeFlagsEXT,
  VkDebugUtilsMessengerCallbackDataEXT const* data,
  void*                                       owner
) noexcept -> VkBool32 {
  static_cast<Instance*>(owner)->errors.fetch_add(1, std::memory_order_relaxed);
  io::diagnostic(std::string("Vulkan validation: ") + data->pMessage + '\n');
  return VK_FALSE;
}

auto Instance::listen() -> bool {
  PFN_vkCreateDebugUtilsMessengerEXT make{};
  if (!load(make, "vkCreateDebugUtilsMessengerEXT") || !load(destroy_messenger, "vkDestroyDebugUtilsMessengerEXT"))
    return false;
  VkDebugUtilsMessengerCreateInfoEXT ci{};
  ci.sType           = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
  ci.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
  ci.messageType     = VkDebugUtilsMessageTypeFlagsEXT{VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT}
                     | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT
                     | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
  ci.pfnUserCallback = report;
  ci.pUserData       = this;
  return make(instance, &ci, nullptr, &messenger) == VK_SUCCESS;
}

auto Instance::start(SDL_Window* window, bool debug, Preference preference) -> bool {
  // SDL's Vulkan loader needs a video driver. Offscreen tests must also run
  // before SDL video initialization and without an X11 or Wayland connection.
  auto const path = loader_path();
  if (path.empty()) return false;
  if (window) {
    loaded = SDL_Vulkan_LoadLibrary(nullptr);
    if (!loaded) return false;
    address = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
  } else {
    library = SDL_LoadObject(path.c_str());
    if (!library) return false;
    address = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_LoadFunction(library, "vkGetInstanceProcAddr"));
  }
  PFN_vkEnumerateInstanceVersion version{};
  PFN_vkCreateInstance           create{};
  std::uint32_t                  api{};
  if (
    !address
    || !load(version, "vkEnumerateInstanceVersion")
    || version(&api) != VK_SUCCESS
    || api < VK_API_VERSION_1_1
    || !load(create, "vkCreateInstance")
  )
    return false;
  VkApplicationInfo app{};
  app.sType            = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  app.pApplicationName = "danmakufu-nc";
  app.apiVersion       = VK_API_VERSION_1_1;
  std::vector<char const*> extensions;
  if (window) {
    std::uint32_t count{};
    auto const    names = SDL_Vulkan_GetInstanceExtensions(&count);
    if (!names || !count) return false;
    extensions.assign(names, names + count);
    if (supports_extension(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME))
      extensions.push_back(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME);
  }
  constexpr auto layer = "VK_LAYER_KHRONOS_validation";
  validation           = debug && layers();
  VkInstanceCreateInfo ci{};
  ci.sType            = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  ci.pApplicationInfo = &app;
  auto const messages = validation && supports_extension(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
  if (messages) extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
  ci.enabledExtensionCount   = static_cast<unsigned>(extensions.size());
  ci.ppEnabledExtensionNames = extensions.data();
  ci.enabledLayerCount       = validation ? 1u : 0u;
  ci.ppEnabledLayerNames     = &layer;
  if (create(&ci, nullptr, &instance) != VK_SUCCESS || !load(destroy, "vkDestroyInstance")) return false;
  if (messages && !listen()) return false;
  if (window) {
    if (!load(destroy_surface, "vkDestroySurfaceKHR") || !SDL_Vulkan_CreateSurface(window, instance, nullptr, &surface))
      return false;
  }
  return select_device(preference);
}

auto Instance::select_device(Preference preference) -> bool {
  PFN_vkEnumeratePhysicalDevices               devices{};
  PFN_vkGetPhysicalDeviceProperties            describe{};
  PFN_vkGetPhysicalDeviceQueueFamilyProperties queues{};
  PFN_vkEnumerateDeviceExtensionProperties     extensions{};
  PFN_vkGetPhysicalDeviceSurfaceSupportKHR     present{};
  if (
    !load(devices, "vkEnumeratePhysicalDevices")
    || !load(describe, "vkGetPhysicalDeviceProperties")
    || !load(queues, "vkGetPhysicalDeviceQueueFamilyProperties")
    || !load(extensions, "vkEnumerateDeviceExtensionProperties")
    || (surface && !load(present, "vkGetPhysicalDeviceSurfaceSupportKHR"))
  )
    return false;
  std::uint32_t count{};
  if (devices(instance, &count, nullptr) != VK_SUCCESS || !count) return false;
  std::vector<VkPhysicalDevice> list(count);
  if (devices(instance, &count, list.data()) != VK_SUCCESS) return false;
  int best{};
  for (auto const gpu: list) {
    VkPhysicalDeviceProperties props{};
    describe(gpu, &props);
    if (props.apiVersion < VK_API_VERSION_1_1) continue;
    bool const integrated = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    bool const discrete   = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
    auto const score      = preference == Preference::software && props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ? 4
                          : integrated || discrete ? (integrated == (preference == Preference::integrated) ? 3 : 2)
                                                   : 1;
    if (score <= best && surface) continue;
    if (surface) {
      if (extensions(gpu, nullptr, &count, nullptr) != VK_SUCCESS) continue;
      std::vector<VkExtensionProperties> available(count);
      if (
        extensions(gpu, nullptr, &count, available.data()) != VK_SUCCESS
        || !ranges::any_of(available, [](auto const& ext) {
        return std::string_view{ext.extensionName} == VK_KHR_SWAPCHAIN_EXTENSION_NAME;
      })
      )
        continue;
    }
    queues(gpu, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    queues(gpu, &count, families.data());
    for (std::uint32_t i = 0; i < count; ++i) {
      VkBool32 supported{};
      if (!(families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) || !families[i].queueCount) continue;
      if (surface && (present(gpu, i, surface, &supported) != VK_SUCCESS || !supported)) continue;
      has_integrated |= integrated;
      has_discrete   |= discrete;
      if (score <= best) break;
      family     = i;
      physical   = gpu;
      properties = props;
      best       = score;
      break;
    }
  }
  return physical != nullptr;
}
}  // namespace engine::graphics::vk
