export module dnc.engine.graphics.vk_instance;
import std;
import dnc.vendor.sdl;
import dnc.vendor.vulkan;

export namespace engine::graphics::vk {
enum class Preference : std::uint8_t { automatic, high_performance, integrated, software };

struct Instance {
  SDL_SharedObject*          library{};
  bool                       loaded{};
  VkInstance                 instance{};
  VkSurfaceKHR               surface{};
  VkPhysicalDevice           physical{};
  VkPhysicalDeviceProperties properties{};
  std::uint32_t              family{};
  bool                       validation{};
  bool                       has_integrated{}, has_discrete{};
  PFN_vkGetInstanceProcAddr  address{};
  PFN_vkDestroyInstance      destroy{};
  PFN_vkDestroySurfaceKHR    destroy_surface{};

  VkDebugUtilsMessengerEXT            messenger{};
  PFN_vkDestroyDebugUtilsMessengerEXT destroy_messenger{};
  std::atomic<std::uint64_t>          errors{};

  Instance()                                   = default;
  Instance(Instance const&)                    = delete;
  auto operator=(Instance const&) -> Instance& = delete;

  ~Instance();

  template<class T>
  [[nodiscard]] auto load(T& fn, char const* name) const noexcept -> bool {
    fn = reinterpret_cast<T>(address(instance, name));
    return fn != nullptr;
  }

  [[nodiscard]] auto start(SDL_Window* window, bool debug, Preference preference = Preference::automatic) -> bool;

 private:
  [[nodiscard]] auto layers() const -> bool;
  [[nodiscard]] auto supports_extension(std::string_view name) const -> bool;
  [[nodiscard]] auto listen() -> bool;
  [[nodiscard]] auto select_device(Preference preference) -> bool;
};
}  // namespace engine::graphics::vk

namespace engine::graphics::vk { auto loader_path() -> std::string; }  // namespace engine::graphics::vk
