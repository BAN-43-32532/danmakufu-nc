module;
#include <cstdlib>  // GCC 16 GMF: keep libstdc++ outside SDK extern C before import std;
#include <guiddef.h>
#include <windows.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>
#include <vulkan/vulkan_win32.h>
export module dnc.engine.graphics.vk_instance;
import std;
import dnc.engine.core.types;

export namespace engine::graphics::vk {
enum class Preference : std::uint8_t { automatic, high_performance, integrated };

struct Instance {
  HMODULE                    library{};
  VkInstance                 instance{};
  VkSurfaceKHR               surface{};
  VkPhysicalDevice           physical{};
  VkPhysicalDeviceProperties properties{};
  std::uint32_t              family{};
  bool                       validation{};
  PFN_vkGetInstanceProcAddr  address{};
  PFN_vkDestroyInstance      destroy{};
  PFN_vkDestroySurfaceKHR    destroy_surface{};

  VkDebugUtilsMessengerEXT            messenger{};
  PFN_vkDestroyDebugUtilsMessengerEXT destroy_messenger{};
  std::atomic<std::uint64_t>          errors{};

  Instance()                                   = default;
  Instance(Instance const&)                    = delete;
  auto operator=(Instance const&) -> Instance& = delete;

  ~Instance() {
    if (surface) destroy_surface(instance, surface, nullptr);
    if (messenger) destroy_messenger(instance, messenger, nullptr);
    if (instance && destroy) destroy(instance, nullptr);
    if (library) FreeLibrary(library);
  }

  template<class T>
  [[nodiscard]] auto load(T& fn, char const* name) const noexcept -> bool {
    fn = reinterpret_cast<T>(address(instance, name));
    return fn != nullptr;
  }

  [[nodiscard]] auto layers() const -> bool {
    PFN_vkEnumerateInstanceLayerProperties enumerate{};
    std::uint32_t                          count{};
    if (!load(enumerate, "vkEnumerateInstanceLayerProperties") || enumerate(&count, nullptr) != VK_SUCCESS)
      return false;
    std::vector<VkLayerProperties> list(count);
    return enumerate(&count, list.data()) == VK_SUCCESS && std::ranges::any_of(list, [](auto const& layer) {
      return std::string_view{layer.layerName} == "VK_LAYER_KHRONOS_validation";
    });
  }

  [[nodiscard]] auto debug_utils() const -> bool {
    PFN_vkEnumerateInstanceExtensionProperties enumerate{};
    std::uint32_t                              count{};
    if (!load(enumerate, "vkEnumerateInstanceExtensionProperties") || enumerate(nullptr, &count, nullptr) != VK_SUCCESS)
      return false;
    std::vector<VkExtensionProperties> extensions(count);
    return enumerate(nullptr, &count, extensions.data()) == VK_SUCCESS
        && std::ranges::any_of(extensions, [](auto const& ext) {
      return std::string_view{ext.extensionName} == VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
    });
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

  [[nodiscard]] auto listen() -> bool {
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

  [[nodiscard]] auto start(HWND window, bool debug, Preference preference = Preference::automatic) -> bool {
    library = LoadLibraryExW(L"vulkan-1.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) return false;
    auto const entry = reinterpret_cast<PFN_vkVoidFunction>(GetProcAddress(library, "vkGetInstanceProcAddr"));
    address          = reinterpret_cast<PFN_vkGetInstanceProcAddr>(entry);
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
    static constexpr char const* extensions[]{
      VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME, VK_EXT_DEBUG_UTILS_EXTENSION_NAME
    };
    constexpr auto layer = "VK_LAYER_KHRONOS_validation";
    validation           = debug && layers();
    VkInstanceCreateInfo ci{};
    ci.sType                   = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ci.pApplicationInfo        = &app;
    auto const messages        = validation && debug_utils();
    ci.enabledExtensionCount   = (window ? 2u : 0u) + unsigned(messages);
    ci.ppEnabledExtensionNames = window ? extensions : extensions + 2;
    ci.enabledLayerCount       = validation ? 1u : 0u;
    ci.ppEnabledLayerNames     = &layer;
    if (create(&ci, nullptr, &instance) != VK_SUCCESS || !load(destroy, "vkDestroyInstance")) return false;
    if (messages && !listen()) return false;
    if (window) {
      PFN_vkCreateWin32SurfaceKHR make{};
      if (!load(make, "vkCreateWin32SurfaceKHR") || !load(destroy_surface, "vkDestroySurfaceKHR")) return false;
      VkWin32SurfaceCreateInfoKHR info{};
      info.sType     = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
      info.hwnd      = window;
      info.hinstance = GetModuleHandleW(nullptr);
      if (make(instance, &info, nullptr, &surface) != VK_SUCCESS) return false;
    }
    return select_device(preference);
  }

  [[nodiscard]] auto select_device(Preference preference) -> bool {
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
      auto const score = preference == Preference::integrated
                         ? (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 4
                            : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3
                                                                                       : 1)
                       : preference == Preference::high_performance
                         ? (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU     ? 4
                            : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 3
                                                                                         : 1)
                         : (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU
                                || props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU
                                || props.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU
                              ? 2
                              : 1);
      if (score <= best) continue;
      if (surface) {
        if (extensions(gpu, nullptr, &count, nullptr) != VK_SUCCESS) continue;
        std::vector<VkExtensionProperties> available(count);
        if (
          extensions(gpu, nullptr, &count, available.data()) != VK_SUCCESS
          || !std::ranges::any_of(available, [](auto const& ext) {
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
        family     = i;
        physical   = gpu;
        properties = props;
        best       = score;
        break;
      }
    }
    return physical != nullptr;
  }
};
}  // namespace engine::graphics::vk
