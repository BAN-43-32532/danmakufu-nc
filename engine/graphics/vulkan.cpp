module;
#include <version>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>

module dnc.engine.graphics;
import std;
import dnc.engine.platform.target;
import dnc.engine.core.callback;
import dnc.engine.core.pacing;
import dnc.engine.platform;
import dnc.vendor.sdl;
import dnc.engine.graphics.builtin;
import dnc.engine.graphics.vk_instance;
import dnc.engine.core.type;
import dnc.engine.graphics.shader;

namespace engine::graphics {
using namespace detail;

auto builtin_stage(unsigned index, std::vector<shader::ShaderInterface>& fields) -> std::span<std::uint32_t const>;

auto select_vulkan_hdr_surface_format(
  std::span<VulkanSurfaceFormat const>     formats,
  engine::FunctionRef<bool(std::uint32_t)> supports_transfer_dst
) -> std::optional<VulkanSurfaceFormat> {
  constexpr auto preferred = std::to_array<VulkanSurfaceFormat>({
    {     VK_FORMAT_R16G16B16A16_SFLOAT, VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT},
    {VK_FORMAT_A2B10G10R10_UNORM_PACK32,         VK_COLOR_SPACE_HDR10_ST2084_EXT}
  });
  for (auto want: preferred)
    for (auto f: formats)
      if (f.format == want.format && f.color_space == want.color_space && supports_transfer_dst(f.format)) return f;
  return std::nullopt;
}

auto select_vulkan_sdr_surface_format(
  std::span<VulkanSurfaceFormat const>     formats,
  engine::FunctionRef<bool(std::uint32_t)> supports_blit_dst
) -> std::optional<VulkanSurfaceFormat> {
  for (auto candidate: formats) {
    if (candidate.format == VK_FORMAT_UNDEFINED)
      candidate = {VK_FORMAT_R8G8B8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
    if (
      candidate.color_space == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR
      && (candidate.format == VK_FORMAT_R8G8B8A8_UNORM || candidate.format == VK_FORMAT_B8G8R8A8_UNORM)
      && supports_blit_dst(candidate.format)
    )
      return candidate;
  }
  return std::nullopt;
}

namespace {
constexpr auto unavailable  = std::unexpected(error::platform_unavailable);
constexpr auto bad_handle   = std::unexpected(error::invalid_handle);
constexpr auto bad_argument = std::unexpected(error::invalid_argument);
constexpr auto rgba         = VK_FORMAT_R8G8B8A8_UNORM;

constexpr auto vk_format(pixel_format format) noexcept -> VkFormat {
  return format == pixel_format::rgba16_float  ? VK_FORMAT_R16G16B16A16_SFLOAT
       : format == pixel_format::rgb10a2_unorm ? VK_FORMAT_A2B10G10R10_UNORM_PACK32
                                               : rgba;
}

constexpr auto bind_graphics = VK_PIPELINE_BIND_POINT_GRAPHICS;
constexpr auto color         = VK_IMAGE_ASPECT_COLOR_BIT;
constexpr auto sampled       = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
constexpr auto transfer_src  = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
constexpr auto transfer_dst  = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
using Clock                  = std::chrono::steady_clock;
using Size                   = VkDeviceSize;

template<class T>
[[nodiscard]] constexpr auto info(VkStructureType tag) noexcept -> T {
  T value     = T();
  value.sType = tag;
  return value;
}

struct Device: vk::Instance {
  VkDevice                                      device{};
  VkQueue                                       queue{};
  VkPhysicalDeviceMemoryProperties              memory{};
  VkPhysicalDeviceFeatures                      features{};
  VkFormat                                      depth_format{};
  FrameTelemetry                                stats{};
  PFN_vkCreateDevice                            create_device{};
  PFN_vkGetDeviceProcAddr                       get_device_proc_addr{};
  PFN_vkGetPhysicalDeviceMemoryProperties       get_physical_device_memory_properties{};
  PFN_vkGetPhysicalDeviceFormatProperties       get_physical_device_format_properties{};
  PFN_vkGetPhysicalDeviceFeatures               get_physical_device_features{};
  PFN_vkGetPhysicalDeviceImageFormatProperties  get_physical_device_image_format_properties{};
  PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR get_physical_device_surface_capabilities_khr{};
  PFN_vkGetPhysicalDeviceSurfaceFormatsKHR      get_physical_device_surface_formats_khr{};
  PFN_vkGetPhysicalDeviceSurfacePresentModesKHR get_physical_device_surface_present_modes_khr{};
  PFN_vkDestroyDevice                           destroy_device{};
  PFN_vkDeviceWaitIdle                          device_wait_idle{};
  PFN_vkGetDeviceQueue                          get_device_queue{};
  PFN_vkCreateCommandPool                       create_command_pool{};
  PFN_vkDestroyCommandPool                      destroy_command_pool{};
  PFN_vkAllocateCommandBuffers                  allocate_command_buffers{};
  PFN_vkResetCommandBuffer                      reset_command_buffer{};
  PFN_vkBeginCommandBuffer                      begin_command_buffer{};
  PFN_vkEndCommandBuffer                        end_command_buffer{};
  PFN_vkQueueSubmit                             queue_submit{};
  PFN_vkCreateQueryPool                         create_query_pool{};
  PFN_vkDestroyQueryPool                        destroy_query_pool{};
  PFN_vkGetQueryPoolResults                     get_query_results{};
  PFN_vkCmdResetQueryPool                       reset_queries{};
  PFN_vkCmdWriteTimestamp                       write_timestamp{};
  PFN_vkCreateFence                             create_fence{};
  PFN_vkDestroyFence                            destroy_fence{};
  PFN_vkResetFences                             reset_fences{};
  PFN_vkGetFenceStatus                          get_fence_status{};
  PFN_vkWaitForFences                           wait_for_fences{};
  PFN_vkCreateSemaphore                         create_semaphore{};
  PFN_vkDestroySemaphore                        destroy_semaphore{};
  PFN_vkCreateBuffer                            create_buffer{};
  PFN_vkDestroyBuffer                           destroy_buffer{};
  PFN_vkGetBufferMemoryRequirements             get_buffer_memory_requirements{};
  PFN_vkAllocateMemory                          allocate_memory{};
  PFN_vkFreeMemory                              free_memory{};
  PFN_vkBindBufferMemory                        bind_buffer_memory{};
  PFN_vkMapMemory                               map_memory{};
  PFN_vkUnmapMemory                             unmap_memory{};
  PFN_vkCreateImage                             create_image{};
  PFN_vkDestroyImage                            destroy_image{};
  PFN_vkGetImageMemoryRequirements              get_image_memory_requirements{};
  PFN_vkBindImageMemory                         bind_image_memory{};
  PFN_vkCreateImageView                         create_image_view{};
  PFN_vkDestroyImageView                        destroy_image_view{};
  PFN_vkCreateSampler                           create_sampler{};
  PFN_vkDestroySampler                          destroy_sampler{};
  PFN_vkCreateShaderModule                      create_shader_module{};
  PFN_vkDestroyShaderModule                     destroy_shader_module{};
  PFN_vkCreateDescriptorSetLayout               create_descriptor_set_layout{};
  PFN_vkDestroyDescriptorSetLayout              destroy_descriptor_set_layout{};
  PFN_vkCreateDescriptorPool                    create_descriptor_pool{};
  PFN_vkDestroyDescriptorPool                   destroy_descriptor_pool{};
  PFN_vkAllocateDescriptorSets                  allocate_descriptor_sets{};
  PFN_vkUpdateDescriptorSets                    update_descriptor_sets{};
  PFN_vkCreatePipelineLayout                    create_pipeline_layout{};
  PFN_vkDestroyPipelineLayout                   destroy_pipeline_layout{};
  PFN_vkCreatePipelineCache                     create_cache{};
  PFN_vkDestroyPipelineCache                    destroy_cache{};
  PFN_vkGetPipelineCacheData                    cache_data{};
  PFN_vkCreateGraphicsPipelines                 create_graphics_pipelines{};
  PFN_vkDestroyPipeline                         destroy_pipeline{};
  PFN_vkCreateRenderPass                        create_render_pass{};
  PFN_vkDestroyRenderPass                       destroy_render_pass{};
  PFN_vkCreateFramebuffer                       create_framebuffer{};
  PFN_vkDestroyFramebuffer                      destroy_framebuffer{};
  PFN_vkCmdPipelineBarrier                      cmd_pipeline_barrier{};
  PFN_vkCmdCopyBufferToImage                    cmd_copy_buffer_to_image{};
  PFN_vkCmdCopyImageToBuffer                    cmd_copy_image_to_buffer{};
  PFN_vkCmdCopyImage                            cmd_copy_image{};
  PFN_vkCmdBlitImage                            cmd_blit_image{};
  PFN_vkCmdBeginRenderPass                      cmd_begin_render_pass{};
  PFN_vkCmdEndRenderPass                        cmd_end_render_pass{};
  PFN_vkCmdClearAttachments                     cmd_clear_attachments{};
  PFN_vkCmdSetViewport                          cmd_set_viewport{};
  PFN_vkCmdSetScissor                           cmd_set_scissor{};
  PFN_vkCmdBindPipeline                         cmd_bind_pipeline{};
  PFN_vkCmdBindVertexBuffers                    cmd_bind_vertex_buffers{};
  PFN_vkCmdBindIndexBuffer                      cmd_bind_index_buffer{};
  PFN_vkCmdBindDescriptorSets                   cmd_bind_descriptor_sets{};
  PFN_vkCmdDraw                                 cmd_draw{};
  PFN_vkCmdDrawIndexed                          cmd_draw_indexed{};
  PFN_vkCreateSwapchainKHR                      create_swapchain_khr{};
  PFN_vkDestroySwapchainKHR                     destroy_swapchain_khr{};
  PFN_vkGetSwapchainImagesKHR                   get_swapchain_images_khr{};
  PFN_vkAcquireNextImageKHR                     acquire_next_image_khr{};
  PFN_vkQueuePresentKHR                         queue_present_khr{};

  [[nodiscard]] auto check(VkResult result_code) noexcept -> bool {
    if (result_code == VK_SUCCESS) return true;
    stats.last_hresult = static_cast<std::int32_t>(result_code);
    if (result_code == VK_ERROR_DEVICE_LOST) stats.device_removed = true;
    return false;
  }

  [[nodiscard]] auto connect(DeviceConfig const& config) -> bool {
    auto const preference = config.prefer_warp && !config.require_gpu      ? vk::Preference::software
                          : config.gpu == gpu_preference::integrated       ? vk::Preference::integrated
                          : config.gpu == gpu_preference::high_performance ? vk::Preference::high_performance
                                                                           : vk::Preference::automatic;
    if (!start(config.window, config.enable_debug_layer, preference)) return false;
    if (
      config.require_gpu
      && properties.deviceType
           != (config.gpu == gpu_preference::integrated ? VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU : VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
    )
      return false;
    if (!(load(create_device, "vkCreateDevice")
          && load(get_device_proc_addr, "vkGetDeviceProcAddr")
          && load(get_physical_device_memory_properties, "vkGetPhysicalDeviceMemoryProperties")
          && load(get_physical_device_format_properties, "vkGetPhysicalDeviceFormatProperties")
          && load(get_physical_device_features, "vkGetPhysicalDeviceFeatures")
          && load(get_physical_device_image_format_properties, "vkGetPhysicalDeviceImageFormatProperties")))
      return false;
    if (
      surface
      && !(
        load(get_physical_device_surface_capabilities_khr, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR")
        && load(get_physical_device_surface_formats_khr, "vkGetPhysicalDeviceSurfaceFormatsKHR")
        && load(get_physical_device_surface_present_modes_khr, "vkGetPhysicalDeviceSurfacePresentModesKHR")
      )
    )
      return false;
    stats.adapter_name = properties.deviceName;
    stats.uma          = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    PFN_vkGetPhysicalDeviceProperties2 query{};
    if (load(query, "vkGetPhysicalDeviceProperties2")) {
      auto id     = info<VkPhysicalDeviceIDProperties>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES);
      auto props  = info<VkPhysicalDeviceProperties2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2);
      props.pNext = &id;
      query(physical, &props);
      if (id.deviceLUIDValid) stats.luid = std::bit_cast<decltype(stats.luid)>(id.deviceLUID);
    }
    stats.is_warp            = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
    stats.debug_layer_active = validation;
    get_physical_device_memory_properties(physical, &memory);
    VkPhysicalDeviceFeatures caps{};
    get_physical_device_features(physical, &caps);
    features.textureCompressionBC = caps.textureCompressionBC;
    features.depthClamp           = caps.depthClamp;
    features.fillModeNonSolid     = caps.fillModeNonSolid;
    features.samplerAnisotropy    = caps.samplerAnisotropy;
    for (auto const format: {VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D32_SFLOAT}) {
      VkFormatProperties props{};
      get_physical_device_format_properties(physical, format, &props);
      if (props.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
        depth_format = format;
        break;
      }
    }
    if (!depth_format) return false;
    constexpr float priority = 1;
    auto            q        = info<VkDeviceQueueCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
    q.queueFamilyIndex       = family;
    q.queueCount             = 1;
    q.pQueuePriorities       = &priority;
    // Custom pixel effects can consume a subset of the shared vertex shader outputs.
    std::vector<char const*> extensions;
    if (surface) extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    auto maintenance =
      info<VkPhysicalDeviceMaintenance4Features>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_4_FEATURES);
    PFN_vkEnumerateDeviceExtensionProperties enumerate{};
    PFN_vkGetPhysicalDeviceFeatures2         query_features{};
    std::uint32_t                            count{};
    if (
      load(enumerate, "vkEnumerateDeviceExtensionProperties")
      && load(query_features, "vkGetPhysicalDeviceFeatures2")
      && enumerate(physical, nullptr, &count, nullptr) == VK_SUCCESS
    ) {
      std::vector<VkExtensionProperties> available(count);
      if (enumerate(physical, nullptr, &count, available.data()) != VK_SUCCESS) return false;
      if (std::ranges::any_of(available, [](auto const& ext) {
        return std::string_view{ext.extensionName} == VK_KHR_SAMPLER_MIRROR_CLAMP_TO_EDGE_EXTENSION_NAME;
      }))
        extensions.push_back(VK_KHR_SAMPLER_MIRROR_CLAMP_TO_EDGE_EXTENSION_NAME);
      if (std::ranges::any_of(available, [](auto const& ext) {
        return std::string_view{ext.extensionName} == VK_KHR_MAINTENANCE_4_EXTENSION_NAME;
      })) {
        auto supported  = info<VkPhysicalDeviceFeatures2>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
        supported.pNext = &maintenance;
        query_features(physical, &supported);
        if (maintenance.maintenance4) extensions.push_back(VK_KHR_MAINTENANCE_4_EXTENSION_NAME);
      }
    }
    auto ci                    = info<VkDeviceCreateInfo>(VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
    ci.queueCreateInfoCount    = 1;
    ci.pQueueCreateInfos       = &q;
    ci.pEnabledFeatures        = &features;
    ci.enabledExtensionCount   = static_cast<unsigned>(extensions.size());
    ci.ppEnabledExtensionNames = extensions.data();
    if (maintenance.maintenance4) ci.pNext = &maintenance;
    if (!check(create_device(physical, &ci, nullptr, &device))) return false;
    auto const entry = [&](auto& fn, char const* name) {
      fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(get_device_proc_addr(device, name));
      return fn != nullptr;
    };
    if (!(entry(destroy_device, "vkDestroyDevice")
          && entry(device_wait_idle, "vkDeviceWaitIdle")
          && entry(get_device_queue, "vkGetDeviceQueue")
          && entry(create_command_pool, "vkCreateCommandPool")
          && entry(destroy_command_pool, "vkDestroyCommandPool")
          && entry(allocate_command_buffers, "vkAllocateCommandBuffers")
          && entry(reset_command_buffer, "vkResetCommandBuffer")
          && entry(begin_command_buffer, "vkBeginCommandBuffer")
          && entry(end_command_buffer, "vkEndCommandBuffer")
          && entry(queue_submit, "vkQueueSubmit")
          && entry(create_query_pool, "vkCreateQueryPool")
          && entry(destroy_query_pool, "vkDestroyQueryPool")
          && entry(get_query_results, "vkGetQueryPoolResults")
          && entry(reset_queries, "vkCmdResetQueryPool")
          && entry(write_timestamp, "vkCmdWriteTimestamp")
          && entry(create_fence, "vkCreateFence")
          && entry(destroy_fence, "vkDestroyFence")
          && entry(reset_fences, "vkResetFences")
          && entry(get_fence_status, "vkGetFenceStatus")
          && entry(wait_for_fences, "vkWaitForFences")
          && entry(create_semaphore, "vkCreateSemaphore")
          && entry(destroy_semaphore, "vkDestroySemaphore")
          && entry(create_buffer, "vkCreateBuffer")
          && entry(destroy_buffer, "vkDestroyBuffer")
          && entry(get_buffer_memory_requirements, "vkGetBufferMemoryRequirements")
          && entry(allocate_memory, "vkAllocateMemory")
          && entry(free_memory, "vkFreeMemory")
          && entry(bind_buffer_memory, "vkBindBufferMemory")
          && entry(map_memory, "vkMapMemory")
          && entry(unmap_memory, "vkUnmapMemory")
          && entry(create_image, "vkCreateImage")
          && entry(destroy_image, "vkDestroyImage")
          && entry(get_image_memory_requirements, "vkGetImageMemoryRequirements")
          && entry(bind_image_memory, "vkBindImageMemory")
          && entry(create_image_view, "vkCreateImageView")
          && entry(destroy_image_view, "vkDestroyImageView")
          && entry(create_sampler, "vkCreateSampler")
          && entry(destroy_sampler, "vkDestroySampler")
          && entry(create_shader_module, "vkCreateShaderModule")
          && entry(destroy_shader_module, "vkDestroyShaderModule")
          && entry(create_descriptor_set_layout, "vkCreateDescriptorSetLayout")
          && entry(destroy_descriptor_set_layout, "vkDestroyDescriptorSetLayout")
          && entry(create_descriptor_pool, "vkCreateDescriptorPool")
          && entry(destroy_descriptor_pool, "vkDestroyDescriptorPool")
          && entry(allocate_descriptor_sets, "vkAllocateDescriptorSets")
          && entry(update_descriptor_sets, "vkUpdateDescriptorSets")
          && entry(create_pipeline_layout, "vkCreatePipelineLayout")
          && entry(destroy_pipeline_layout, "vkDestroyPipelineLayout")
          && entry(create_cache, "vkCreatePipelineCache")
          && entry(destroy_cache, "vkDestroyPipelineCache")
          && entry(cache_data, "vkGetPipelineCacheData")
          && entry(create_graphics_pipelines, "vkCreateGraphicsPipelines")
          && entry(destroy_pipeline, "vkDestroyPipeline")
          && entry(create_render_pass, "vkCreateRenderPass")
          && entry(destroy_render_pass, "vkDestroyRenderPass")
          && entry(create_framebuffer, "vkCreateFramebuffer")
          && entry(destroy_framebuffer, "vkDestroyFramebuffer")
          && entry(cmd_pipeline_barrier, "vkCmdPipelineBarrier")
          && entry(cmd_copy_buffer_to_image, "vkCmdCopyBufferToImage")
          && entry(cmd_copy_image_to_buffer, "vkCmdCopyImageToBuffer")
          && entry(cmd_copy_image, "vkCmdCopyImage")
          && entry(cmd_blit_image, "vkCmdBlitImage")
          && entry(cmd_begin_render_pass, "vkCmdBeginRenderPass")
          && entry(cmd_end_render_pass, "vkCmdEndRenderPass")
          && entry(cmd_clear_attachments, "vkCmdClearAttachments")
          && entry(cmd_set_viewport, "vkCmdSetViewport")
          && entry(cmd_set_scissor, "vkCmdSetScissor")
          && entry(cmd_bind_pipeline, "vkCmdBindPipeline")
          && entry(cmd_bind_vertex_buffers, "vkCmdBindVertexBuffers")
          && entry(cmd_bind_index_buffer, "vkCmdBindIndexBuffer")
          && entry(cmd_bind_descriptor_sets, "vkCmdBindDescriptorSets")
          && entry(cmd_draw, "vkCmdDraw")
          && entry(cmd_draw_indexed, "vkCmdDrawIndexed")))
      return false;
    if (
      surface
      && !(
        entry(create_swapchain_khr, "vkCreateSwapchainKHR")
        && entry(destroy_swapchain_khr, "vkDestroySwapchainKHR")
        && entry(get_swapchain_images_khr, "vkGetSwapchainImagesKHR")
        && entry(acquire_next_image_khr, "vkAcquireNextImageKHR")
        && entry(queue_present_khr, "vkQueuePresentKHR")
      )
    )
      return false;
    get_device_queue(device, family, 0, &queue);
    return true;
  }

  ~Device() {
    if (device && destroy_device) destroy_device(device, nullptr);
  }
};

struct Buffer {
  VkBuffer       handle{};
  VkDeviceMemory allocation{};
  Size           size{};
  std::byte*     mapped{};
};

struct Image {
  VkImage        handle{};
  VkDeviceMemory allocation{};
  VkImageView    view{};
  unsigned       levels{1};
  VkImageLayout  layout{};
};

struct Surface {
  pixel_format  format{};
  unsigned      generation{1}, width{}, height{}, samples{1};
  bool          retiring{}, target{};
  Image         image, msaa, z;
  VkImageView   depth{};
  VkFramebuffer framebuffer{};
  VkRenderPass  pass{};

  auto output() const noexcept -> Surface const& { return *this; }
};

struct Mesh {
  unsigned generation{1}, count{};
  bool     retiring{};
  Buffer   data;
  Size     offset{};
};

struct Stage {
  VkShaderModule                       handle{};
  std::vector<shader::ShaderInterface> fields;
};

struct Pair {
  Stage vertex, pixel;
};

struct Key {
  PipelineKey pipeline;
  bool        depth;
  auto        operator<=>(Key const&) const = default;
};

using Pipelines = std::map<Key, VkPipeline>;

struct Effect {
  unsigned                       generation{1};
  bool                           retiring{};
  shader::Program                program;
  std::array<VkSampler, 8>       samplers{};
  std::vector<std::vector<Pair>> stages;
  Pipelines                      pipelines;
};
enum class Kind : std::uint8_t { image, mesh, effect };

struct Retired {
  Kind          kind;
  unsigned      index;
  std::uint64_t serial;
};

struct Frame {
  VkQueryPool                  timer{};
  GpuSample::Tag               tag{};
  VkCommandBuffer              cmd{};
  VkFence                      fence{};
  VkSemaphore                  acquired{};
  std::uint64_t                serial{};
  bool                         pending{};
  Buffer                       stream;
  Size                         cursor{};
  VkDescriptorPool             pool{};
  std::vector<VkDescriptorSet> sets;
  unsigned                     used{};
};

struct Swap {
  VkSwapchainKHR             chain{};
  VkExtent2D                 extent{};
  std::vector<VkImage>       images;
  std::vector<VkSemaphore>   ready;
  std::vector<std::uint64_t> in_flight;
};

struct DescriptorScratch {
  std::array<VkDescriptorImageInfo, 23> images{};
  std::array<VkDescriptorBufferInfo, 2> buffers{};
  std::array<VkWriteDescriptorSet, 4>   writes{};
  std::array<TextureHandle, 9>          textures{};
  ShaderHandle                          shader{};
  std::array<std::uint32_t, 2>          offsets{};
  VkPipeline                            pipeline{};
  Key                                   state{};
  ShaderHandle                          pipeline_shader{};
  Constants                             constants{};
  bool                                  has_constants{};
  bool                                  has_cbuffer{};
  std::vector<std::byte>                cbuffer;
};

auto insert(auto& slots, auto& item, auto free_slot) -> unsigned {
  auto const found = std::ranges::find_if(slots, free_slot);
  auto const index = static_cast<unsigned>(found - slots.begin());
  if (found == slots.end()) slots.emplace_back();
  item.generation = slots[index].generation;
  slots[index]    = std::move(item);
  return index;
}

auto recycle(auto& item) -> void {
  auto const next = item.generation + 1;
  item            = {};
  item.generation = next ? next : 1;
}

[[nodiscard]] auto range(VkImageAspectFlags aspect, unsigned levels = 1) noexcept -> VkImageSubresourceRange {
  return {aspect, 0, levels, 0, 1};
}

[[nodiscard]] auto region(unsigned width, unsigned height, unsigned level = 0, Size offset = 0) noexcept
  -> VkBufferImageCopy {
  return {
    offset, 0, 0, {color, level, 0, 1},
       {},
       {width, height, 1}
  };
}

[[nodiscard]] auto align_up(Size value, Size alignment) noexcept -> Size {
  return (value + alignment - 1) & ~(alignment - 1);
}

constexpr auto blend_state(blend_mode mode, blend_profile profile, bool fused = false)
  -> VkPipelineColorBlendAttachmentState {
  constexpr auto factors = std::to_array<VkBlendFactor>(
    {VK_BLEND_FACTOR_ZERO,
     VK_BLEND_FACTOR_ONE,
     VK_BLEND_FACTOR_SRC_ALPHA,
     VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
     VK_BLEND_FACTOR_SRC_COLOR,
     VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
     VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR,
     VK_BLEND_FACTOR_DST_ALPHA,
     VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA}
  );
  auto b{blend_spec(mode, profile)};
  if (fused) b.color_src = blend_factor::one;
  return {
    mode != blend_mode::opaque,
    factors[static_cast<unsigned>(b.color_src)],
    factors[static_cast<unsigned>(b.color_dst)],
    static_cast<VkBlendOp>(b.color_op),
    factors[static_cast<unsigned>(b.alpha_src)],
    factors[static_cast<unsigned>(b.alpha_dst)],
    static_cast<VkBlendOp>(b.alpha_op),
    15
  };
}
}  // namespace

struct VulkanBackend::Impl: Device {
  // One previous submission, scene, optional text, swap blit and a free Base entry.
  static constexpr unsigned                              ring_size = 5;
  shader::Cache                                          disk_cache{};
  bool                                                   initialized{}, tearing{}, rebuild{}, preparing_depth{};
  unsigned                                               width{}, height{};
  Size                                                   alignment{};
  VkCommandPool                                          commands{};
  VkDescriptorSetLayout                                  descriptors{};
  VkPipelineLayout                                       layout{};
  std::array<VkDescriptorSetLayout, submission_capacity> layouts{};
  std::array<Frame, ring_size>                           frames{};
  std::uint64_t                                          submitted{}, retired_serial{};
  Frame*                                                 current{};
  VkCommandBuffer                                        cmd{};
  std::array<VkSampler, 6>                               samplers{};
  std::array<Stage, 7 + builtin::Bytecode::path_count>   builtin_stages{};
  SDL_Window*                                            target_window{};
  hdr_mode                                               requested_hdr{};
  bool                                                   prewarm_enabled{true}, defer_effects{};
  std::array<VkRenderPass, 12>                           passes{};
  Pipelines                                              pipelines;
  std::vector<Surface>                                   surfaces;
  std::vector<RenderTargetHandle>                        fresh;
  std::vector<Mesh>                                      meshes;
  std::vector<Effect>                                    effects;
  std::deque<Retired>                                    retired;
  Surface                                                back, black;
  Swap                                                   swap;
  DescriptorScratch                                      scratch;
  std::array<VkVertexInputAttributeDescription, 16>      attributes{};
  std::array<VkClearAttachment, 2>                       clears{};
  static constexpr VkAttachmentDescription               empty_attachment{
    0,
    VK_FORMAT_UNDEFINED,
    VK_SAMPLE_COUNT_1_BIT,
    VK_ATTACHMENT_LOAD_OP_DONT_CARE,
    VK_ATTACHMENT_STORE_OP_DONT_CARE,
    VK_ATTACHMENT_LOAD_OP_DONT_CARE,
    VK_ATTACHMENT_STORE_OP_DONT_CARE,
    VK_IMAGE_LAYOUT_UNDEFINED,
    VK_IMAGE_LAYOUT_UNDEFINED
  };
  std::array<VkAttachmentDescription, 3> attachments{empty_attachment, empty_attachment, empty_attachment};
  std::array<VkImageView, 3>             views{};
  std::array<VkDescriptorPoolSize, 3>    sizes{};

  pacing::FrameIntervals intervals{};
  Clock::time_point      previous{};
  Buffer                 readback;

  [[nodiscard]] auto valid() const noexcept -> bool { return initialized && !stats.device_removed; }

  auto release(Buffer& b) const -> void {
    if (b.mapped) unmap_memory(device, b.allocation);
    if (b.handle) destroy_buffer(device, b.handle, nullptr);
    if (b.allocation) free_memory(device, b.allocation, nullptr);
    b = {};
  }

  auto release(Image& i) const -> void {
    if (i.view) destroy_image_view(device, i.view, nullptr);
    if (i.handle) destroy_image(device, i.handle, nullptr);
    if (i.allocation) free_memory(device, i.allocation, nullptr);
    i = {};
  }

  auto release(Surface& s) const -> void {
    if (s.framebuffer) destroy_framebuffer(device, s.framebuffer, nullptr);
    release(s.image);
    release(s.msaa);
    release(s.z);
    recycle(s);
  }

  auto release(Pipelines& cache) const -> void {
    for (auto const& p: cache) destroy_pipeline(device, p.second, nullptr);
    cache.clear();
  }

  auto release(Stage& s) const -> void {
    if (s.handle) destroy_shader_module(device, s.handle, nullptr);
  }

  auto release(Effect& e) const -> void {
    release(e.pipelines);
    for (auto& tech: e.stages)
      for (auto& pass: tech) {
        release(pass.vertex);
        release(pass.pixel);
      }
    for (auto sampler: e.samplers)
      if (sampler) destroy_sampler(device, sampler, nullptr);
    recycle(e);
  }

  auto release(Swap& s) const -> void {
    for (auto sem: s.ready)
      if (sem) destroy_semaphore(device, sem, nullptr);
    if (s.chain) destroy_swapchain_khr(device, s.chain, nullptr);
    s = {};
  }

  shader::PipelineStore store;
  VkPipelineCache       pipeline_cache{};

  auto open_cache() -> void {
    if (disk_cache.directory.empty()) return;
    store.directory = disk_cache.directory;
    store.identity  = std::format(
      "vk-{}-{}-{}-{}-",
      properties.vendorID,
      properties.deviceID,
      properties.driverVersion,
      shader::detail::effect_wrapper_revision
    );
    for (auto byte: properties.pipelineCacheUUID) store.identity += std::format("{:02x}", byte);
    auto const                      bytes = store.load();
    auto                            ci = info<VkPipelineCacheCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO);
    VkPipelineCacheHeaderVersionOne header{};
    if (bytes.size() >= sizeof header) {
      std::ranges::copy(std::span{bytes}.first(sizeof header), std::as_writable_bytes(std::span{&header, 1}).begin());
      if (
        header.headerSize == sizeof header
        && header.headerVersion == VK_PIPELINE_CACHE_HEADER_VERSION_ONE
        && header.vendorID == properties.vendorID
        && header.deviceID == properties.deviceID
        && std::ranges::equal(header.pipelineCacheUUID, properties.pipelineCacheUUID)
      ) {
        ci.initialDataSize = bytes.size();
        ci.pInitialData    = bytes.data();
      }
    }
    if (create_cache(device, &ci, nullptr, &pipeline_cache) == VK_SUCCESS)
      stats.pipeline_cache_bytes = ci.initialDataSize;
    else {
      ci.initialDataSize = 0;
      ci.pInitialData    = nullptr;
      if (create_cache(device, &ci, nullptr, &pipeline_cache) != VK_SUCCESS) pipeline_cache = {};
    }
  }

  ~Impl() {
    if (!device || !device_wait_idle) return;
    device_wait_idle(device);
    if (pipeline_cache) {
      std::size_t size{};
      if (
        cache_data(device, pipeline_cache, &size, nullptr) == VK_SUCCESS && size && size <= shader::PipelineStore::limit
      ) {
        auto bytes = shader::bytecode(size);
        if (cache_data(device, pipeline_cache, &size, bytes.data()) == VK_SUCCESS) {
          bytes.resize(size);
          store.save(bytes);
        }
      }
      destroy_cache(device, pipeline_cache, nullptr);
    }
    if (commands) destroy_command_pool(device, commands, nullptr);
    for (auto& frame: frames) {
      if (frame.pool) destroy_descriptor_pool(device, frame.pool, nullptr);
      if (frame.timer) destroy_query_pool(device, frame.timer, nullptr);
      if (frame.fence) destroy_fence(device, frame.fence, nullptr);
      if (frame.acquired) destroy_semaphore(device, frame.acquired, nullptr);
      release(frame.stream);
    }
    release(readback);
    release(swap);
    release(back);
    release(black);
    for (auto& item: surfaces) release(item);
    for (auto& item: meshes) release(item.data);
    for (auto& item: effects) release(item);
    release(pipelines);
    for (auto& stage: builtin_stages) release(stage);
    for (auto sampler: samplers)
      if (sampler) destroy_sampler(device, sampler, nullptr);
    for (auto pass: passes)
      if (pass) destroy_render_pass(device, pass, nullptr);
    if (layout) destroy_pipeline_layout(device, layout, nullptr);
    if (descriptors) destroy_descriptor_set_layout(device, descriptors, nullptr);
  }

  [[nodiscard]] auto allocate(VkMemoryRequirements const& req, VkMemoryPropertyFlags flags, VkDeviceMemory& out)
    -> bool {
    for (unsigned n = 0; n < memory.memoryTypeCount; ++n) {
      if ((req.memoryTypeBits & (1u << n)) && (memory.memoryTypes[n].propertyFlags & flags) == flags) {
        auto ci            = info<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
        ci.allocationSize  = req.size;
        ci.memoryTypeIndex = n;
        return check(allocate_memory(device, &ci, nullptr, &out));
      }
    }
    return false;
  }

  [[nodiscard]] auto buffer(Size bytes, Buffer& out, VkBufferUsageFlags usage) -> bool {
    if (out.size >= bytes) return true;
    Size const grown  = out.size <= std::numeric_limits<Size>::max() / 2 ? out.size * 2 : bytes;
    Size const target = std::ranges::max({Size{65536}, bytes, grown});
    release(out);
    auto ci  = info<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    ci.size  = target;
    ci.usage = usage;
    if (!check(create_buffer(device, &ci, nullptr, &out.handle))) return false;
    VkMemoryRequirements req{};
    get_buffer_memory_requirements(device, out.handle, &req);
    void* mapped{};
    if (
      !allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, out.allocation)
      || !check(bind_buffer_memory(device, out.handle, out.allocation, 0))
      || !check(map_memory(device, out.allocation, 0, target, 0, &mapped))
    ) {
      release(out);
      return false;
    }
    out.mapped = static_cast<std::byte*>(mapped);
    out.size   = target;
    return true;
  }

  [[nodiscard]] auto image(
    Image&                out,
    Extent                extent,
    VkFormat              format,
    VkImageUsageFlags     usage,
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT
  ) -> bool {
    auto ci        = info<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
    ci.imageType   = VK_IMAGE_TYPE_2D;
    ci.format      = format;
    ci.extent      = {extent.width, extent.height, 1};
    ci.mipLevels   = out.levels;
    ci.arrayLayers = 1;
    ci.samples     = samples;
    ci.usage       = usage;
    VkImageFormatProperties props{};
    if (
      !check(get_physical_device_image_format_properties(physical, format, ci.imageType, ci.tiling, usage, 0, &props))
      || !(props.sampleCounts & samples)
      || extent.width > props.maxExtent.width
      || extent.height > props.maxExtent.height
      || !check(create_image(device, &ci, nullptr, &out.handle))
    )
      return false;
    VkMemoryRequirements req{};
    get_image_memory_requirements(device, out.handle, &req);
    if (
      !allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, out.allocation)
      || !check(bind_image_memory(device, out.handle, out.allocation, 0))
    )
      return false;
    auto view             = info<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
    view.image            = out.handle;
    view.viewType         = VK_IMAGE_VIEW_TYPE_2D;
    view.format           = format;
    view.subresourceRange = range(format == depth_format ? depth_aspect() : VkImageAspectFlags{color}, out.levels);
    return check(create_image_view(device, &view, nullptr, &out.view));
  }

  [[nodiscard]] auto depth_aspect() const noexcept -> VkImageAspectFlags {
    return depth_format == VK_FORMAT_D32_SFLOAT ? VK_IMAGE_ASPECT_DEPTH_BIT
                                                : VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
  }

  auto update_retired_serial() -> void {
    std::uint64_t min_pending = std::numeric_limits<std::uint64_t>::max();
    for (auto& frame: frames) {
      if (!frame.pending) continue;
      auto const fence_status = get_fence_status(device, frame.fence);
      if (fence_status == VK_SUCCESS) {
        frame.pending = false;
        continue;
      }
      if (fence_status != VK_NOT_READY) static_cast<void>(check(fence_status));
      min_pending = std::ranges::min(min_pending, frame.serial);
    }
    auto const water_mark = min_pending == std::numeric_limits<std::uint64_t>::max() ? submitted : min_pending - 1;
    retired_serial        = std::ranges::max(retired_serial, water_mark);
  }

  [[nodiscard]] auto wait(Frame& frame) -> bool {
    if (!frame.pending) return true;
    if (!check(wait_for_fences(device, 1, &frame.fence, VK_TRUE, std::numeric_limits<std::uint64_t>::max())))
      return false;
    frame.pending = false;
    update_retired_serial();
    return true;
  }

  [[nodiscard]] auto idle() -> bool {
    if (!check(device_wait_idle(device))) return false;
    for (auto& frame: frames) frame.pending = false;
    retired_serial = submitted;
    return true;
  }

  [[nodiscard]] auto begin(Size bytes = 0) -> bool {
    current = &frames[submitted % frames.size()];
    auto& f = *current;
    if (!wait(f)) return false;
    if (
      bytes
      && !buffer(
        std::bit_ceil(std::ranges::max(bytes, Size{65536})),
        f.stream,
        VkBufferUsageFlags{VK_BUFFER_USAGE_VERTEX_BUFFER_BIT}
          | VK_BUFFER_USAGE_INDEX_BUFFER_BIT
          | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT
          | VK_BUFFER_USAGE_TRANSFER_SRC_BIT
      )
    )
      return false;
    f.used   = 0;
    f.cursor = 0;
    cmd      = f.cmd;
    last_scissor.reset();
    auto ci  = info<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
    ci.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    return check(reset_command_buffer(cmd, 0)) && check(begin_command_buffer(cmd, &ci));
  }

  [[nodiscard]] auto send(VkSemaphore signal = {}) -> bool {
    auto ci                              = info<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
    ci.commandBufferCount                = 1;
    ci.pCommandBuffers                   = &cmd;
    constexpr VkPipelineStageFlags stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    if (signal) {
      ci.waitSemaphoreCount   = 1;
      ci.pWaitSemaphores      = &current->acquired;
      ci.pWaitDstStageMask    = &stage;
      ci.signalSemaphoreCount = 1;
      ci.pSignalSemaphores    = &signal;
    }
    if (
      !check(end_command_buffer(cmd))
      || !check(reset_fences(device, 1, &current->fence))
      || !check(queue_submit(queue, 1, &ci, current->fence))
    )
      return false;
    current->serial  = ++submitted;
    current->pending = true;
    return true;
  }

  auto transition(
    VkImage                                 handle,
    VkImageSubresourceRange                 sub,
    std::pair<VkImageLayout, VkImageLayout> layouts_change,
    VkPipelineStageFlags                    src_stage_override = 0
  ) const -> void {
    auto const before = layouts_change.first, after = layouts_change.second;
    auto       barrier          = info<VkImageMemoryBarrier>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER);
    barrier.oldLayout           = before;
    barrier.newLayout           = after;
    barrier.image               = handle;
    barrier.subresourceRange    = sub;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;

    struct Scope {
      VkPipelineStageFlags stage;
      VkAccessFlags        access;
    };

    auto const scope = [](VkImageLayout state) -> Scope {
      switch (state) {
      case transfer_dst: return {VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT};
      case transfer_src: return {VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT};
      case sampled:
        return {VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT};
      case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
        return {
          VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
          VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
        };
      case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
        return {
          VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
          VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT
        };
      case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR: return {VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0};
      default                             : return {VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0};
      }
    };
    auto const src = scope(before), dst = scope(after);
    barrier.srcAccessMask = src.access;
    barrier.dstAccessMask = dst.access;
    cmd_pipeline_barrier(
      cmd, src_stage_override ? src_stage_override : src.stage, dst.stage, 0, 0, nullptr, 0, nullptr, 1, &barrier
    );
  }

  struct LayoutChange {
    Image*        image;
    VkImageLayout before;
  };

  std::vector<LayoutChange>  changes;
  std::vector<LayoutChange>* recording{};

  auto move_image(Image& img, VkImageLayout after, VkImageAspectFlags aspect = color) const -> void {
    if (img.layout == after) return;
    if (recording) recording->push_back({&img, img.layout});
    transition(img.handle, range(aspect, img.levels), {img.layout, after});
    img.layout = after;
  }

  auto upload_image(
    Surface&                   out,
    VkFormat                   format,
    std::span<std::byte const> bytes,
    unsigned                   channels,
    bool                       mip,
    unsigned                   supplied = 1
  ) -> bool {
    auto& img  = out.image;
    img.levels = mip ? static_cast<unsigned>(std::bit_width(std::ranges::max(out.width, out.height))) : supplied;
    if (!image(img, {out.width, out.height}, format, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT))
      return false;
    // Each VkBufferImageCopy begins at the next four-byte boundary.
    Size required = bytes.size();
    for (unsigned level = 1; mip && level < img.levels; ++level) {
      Size const level_width  = std::ranges::max(1u, out.width >> level);
      Size const level_height = std::ranges::max(1u, out.height >> level);
      required                = align_up(required, 4) + level_width * level_height * channels;
    }
    if (!begin(required)) return false;
    move_image(img, transfer_dst);
    Extent                 size{out.width, out.height};
    std::vector<std::byte> mip_bytes;
    Size                   offset{};
    for (unsigned i = 0; i < img.levels; ++i) {
      auto const copy  = region(size.width, size.height, i, offset);
      auto const count = mip ? bytes.size() : mip_layout(out.format, size.width, size.height).slice_size;
      std::ranges::copy(bytes.first(count), current->stream.mapped + offset);
      cmd_copy_buffer_to_image(cmd, current->stream.handle, img.handle, transfer_dst, 1, &copy);
      if (i + 1 < img.levels) {
        offset = align_up(offset + count, 4);
        if (mip) {
          mip_bytes = next_level(bytes, size, channels);
          bytes     = mip_bytes;
        } else bytes = bytes.subspan(count);
        size = {std::ranges::max(1u, size.width / 2), std::ranges::max(1u, size.height / 2)};
      }
    }
    move_image(img, sampled);
    return send();
  }

  [[nodiscard]] auto render_pass(unsigned samples, bool depth, pixel_format format) -> VkRenderPass {
    auto& pass =
      passes[4u * std::to_underlying(encoding(format)) + (samples == 1 ? 0u : 2u) + static_cast<unsigned>(depth)];
    if (pass) return pass;
    constexpr auto attachment = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    constexpr auto ds         = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    constexpr auto load_op    = VK_ATTACHMENT_LOAD_OP_LOAD;
    constexpr auto save       = VK_ATTACHMENT_STORE_OP_STORE;
    constexpr auto skip       = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    constexpr auto ignore     = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    auto const     count      = static_cast<VkSampleCountFlagBits>(samples);
    unsigned       n{};
    attachments[n++] = {0, vk_format(format), count, load_op, save, skip, ignore, attachment, attachment};
    VkAttachmentReference const main{0, attachment}, resolve{1, attachment};
    if (samples > 1)
      attachments[n++] = {
        0, vk_format(format), VK_SAMPLE_COUNT_1_BIT, skip, save, skip, ignore, attachment, attachment
      };
    VkAttachmentReference const z{n, ds};
    if (depth) attachments[n++] = {0, depth_format, count, load_op, save, skip, ignore, ds, ds};
    VkSubpassDescription sub{};
    sub.pipelineBindPoint       = bind_graphics;
    sub.colorAttachmentCount    = 1;
    sub.pColorAttachments       = &main;
    sub.pResolveAttachments     = samples > 1 ? &resolve : nullptr;
    sub.pDepthStencilAttachment = depth ? &z : nullptr;
    auto ci                     = info<VkRenderPassCreateInfo>(VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO);
    ci.attachmentCount          = n;
    ci.pAttachments             = attachments.data();
    ci.subpassCount             = 1;
    ci.pSubpasses               = &sub;
    constexpr VkPipelineStageFlags attachment_stages =
      VkPipelineStageFlags{VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT}
      | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT
      | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    constexpr VkAccessFlags writes =
      VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    VkSubpassDependency const reuse{
      VK_SUBPASS_EXTERNAL,
      0,
      attachment_stages,
      attachment_stages,
      writes,
      writes | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT,
      VK_DEPENDENCY_BY_REGION_BIT
    };
    ci.dependencyCount = 1;
    ci.pDependencies   = &reuse;
    if (!check(create_render_pass(device, &ci, nullptr, &pass))) return {};
    return pass;
  }

  [[nodiscard]] auto target(Surface& s, RenderTargetDesc desc) -> bool {
    s.target  = true;
    s.width   = desc.width;
    s.height  = desc.height;
    s.samples = desc.sample_count;
    Extent const extent{s.width, s.height};
    s.format = desc.format;
    s.pass   = render_pass(s.samples, desc.with_depth, s.format);
    if (
      !s.pass
      || !image(
        s.image,
        extent,
        vk_format(s.format),
        VkImageUsageFlags{VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT}
          | VK_IMAGE_USAGE_SAMPLED_BIT
          | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
          | VK_IMAGE_USAGE_TRANSFER_DST_BIT
      )
    )
      return false;
    unsigned n{};
    if (s.samples > 1) {
      if (!image(
            s.msaa,
            extent,
            vk_format(s.format),
            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
            static_cast<VkSampleCountFlagBits>(s.samples)
          ))
        return false;
      views[n++] = s.msaa.view;
    }
    views[n++] = s.image.view;
    if (desc.with_depth) {
      if (!image(
            s.z,
            extent,
            depth_format,
            VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
            static_cast<VkSampleCountFlagBits>(s.samples)
          ))
        return false;
      s.depth    = s.z.view;
      views[n++] = s.depth;
    }
    auto ci            = info<VkFramebufferCreateInfo>(VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO);
    ci.renderPass      = s.pass;
    ci.width           = s.width;
    ci.height          = s.height;
    ci.layers          = 1;
    ci.attachmentCount = n;
    ci.pAttachments    = views.data();
    return check(create_framebuffer(device, &ci, nullptr, &s.framebuffer));
  }

  [[nodiscard]] auto
  make_stage(Stage& stage, std::span<std::byte const> bytes, decltype(shader::translate_dxbc)& translate) -> bool {
    if (bytes.empty()) return true;
    auto result = disk_cache.directory.empty() ? translate(bytes) : disk_cache.translate_dxbc(bytes);
    if (!result) {
      io::diagnostic(std::format("DXBC to SPIR-V: {} (opcode {})\n", result.error().message, result.error().opcode));
      return false;
    }
    stage.fields = std::move(result->interfaces);
    auto ci      = info<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
    ci.codeSize  = result->words.size() * sizeof(std::uint32_t);
    ci.pCode     = result->words.data();
    return check(create_shader_module(device, &ci, nullptr, &stage.handle));
  }

  [[nodiscard]] auto builtins() -> bool {
    if constexpr (target::windows) {
      auto const& code = builtin::optimized(disk_cache.directory);
      if (code.status < 0) return false;
      auto stage = [&](unsigned i, std::span<std::byte const> bytes) {
        return make_stage(builtin_stages[i], bytes, shader::detail::translate_builtin);
      };
      for (unsigned i = 0; i < code.vertices.size(); ++i)
        if (!stage(i, code.vertices[i])) return false;
      for (unsigned i{}; i < code.specialized.size(); ++i)
        if (!stage(7 + i, code.select(i + 1))) return false;
      return stage(4, code.pixel) && stage(5, code.skin) && stage(6, code.present);
    } else {
      for (unsigned i{}; i < builtin_stages.size(); ++i) {
        auto&      stage = builtin_stages[i];
        auto const words = builtin_stage(i, stage.fields);
        if (words.empty()) return false;
        auto ci     = info<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
        ci.codeSize = words.size_bytes();
        ci.pCode    = words.data();
        if (!check(create_shader_module(device, &ci, nullptr, &stage.handle))) return false;
      }
      return true;
    }
  }

  [[nodiscard]] auto sampler(VkSampler& out, shader::Sampler const& s, bool anisotropic = false) -> bool {
    auto const mode = [](shader::address_mode a) {
      if (a == shader::address_mode::border) return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
      if (a == shader::address_mode::mirror_once) return VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE;
      return a == shader::address_mode::wrap   ? VK_SAMPLER_ADDRESS_MODE_REPEAT
           : a == shader::address_mode::mirror ? VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT
                                               : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    };
    auto ci         = info<VkSamplerCreateInfo>(VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO);
    ci.addressModeU = ci.addressModeW = mode(s.u);
    ci.addressModeV                   = mode(s.v);
    ci.minFilter                      = s.min_linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    ci.magFilter                      = s.mag_linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    ci.mipmapMode                     = s.mip_linear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    ci.maxLod                         = s.mip_enabled ? VK_LOD_CLAMP_NONE : 0;
    ci.anisotropyEnable               = (anisotropic || s.anisotropic) && features.samplerAnisotropy;
    ci.maxAnisotropy = ci.anisotropyEnable ? std::ranges::min(16.f, properties.limits.maxSamplerAnisotropy) : 1.f;
    return check(create_sampler(device, &ci, nullptr, &out));
  }

  [[nodiscard]] auto setup_frame(Frame& f) -> bool {
    auto ci               = info<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
    ci.commandPool        = commands;
    ci.commandBufferCount = 1;
    auto fence            = info<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
    auto sem              = info<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
    auto pool             = info<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
    pool.maxSets          = submission_capacity;
    pool.poolSizeCount    = 3;
    pool.pPoolSizes       = sizes.data();
    f.sets.resize(submission_capacity);
    auto alloc               = info<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
    alloc.descriptorSetCount = submission_capacity;
    alloc.pSetLayouts        = layouts.data();
    if (
      !check(allocate_command_buffers(device, &ci, &f.cmd))
      || !check(create_fence(device, &fence, nullptr, &f.fence))
      || !check(create_semaphore(device, &sem, nullptr, &f.acquired))
      || !check(create_descriptor_pool(device, &pool, nullptr, &f.pool))
    )
      return false;
    alloc.descriptorPool = f.pool;
    return check(allocate_descriptor_sets(device, &alloc, f.sets.data()));
  }

  [[nodiscard]] auto setup(DeviceConfig const& config) -> bool {
    defer_effects   = config.defer_effects;
    prewarm_enabled = config.prewarm;
    disk_cache      = config.shader_cache;
    if (!connect(config)) return false;
    open_cache();
    alignment             = std::ranges::max(Size{16}, properties.limits.minUniformBufferOffsetAlignment);
    auto pool             = info<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
    pool.queueFamilyIndex = family;
    pool.flags            = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    if (!check(create_command_pool(device, &pool, nullptr, &commands))) return false;
    std::vector<VkDescriptorSetLayoutBinding> bindings(25);
    for (unsigned i = 0; i < bindings.size(); ++i) {
      auto const type = i < 2             ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC
                      : i < 10 || i == 24 ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE
                                          : VK_DESCRIPTOR_TYPE_SAMPLER;
      bindings[i]     = {i, type, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
      if (i != 0 && i != 2 && i != 10 && i != 24) continue;
      // Consecutive bindings have identical stage flags and descriptor types.
      auto& write           = scratch.writes[i == 0 ? 0 : i == 2 ? 1 : i == 10 ? 2 : 3];
      write.sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
      write.dstBinding      = i;
      write.descriptorType  = type;
      write.descriptorCount = i == 0 ? 2 : i == 2 ? 8 : i == 10 ? 14 : 1;
      if (i == 0) write.pBufferInfo = scratch.buffers.data();
      else write.pImageInfo = &scratch.images[i - 2];
    }
    auto sets         = info<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
    sets.bindingCount = static_cast<unsigned>(bindings.size());
    sets.pBindings    = bindings.data();
    if (!check(create_descriptor_set_layout(device, &sets, nullptr, &descriptors))) return false;
    layouts.fill(descriptors);
    auto pipes           = info<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
    pipes.setLayoutCount = 1;
    pipes.pSetLayouts    = &descriptors;
    if (!check(create_pipeline_layout(device, &pipes, nullptr, &layout))) return false;
    sizes[0] = {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, submission_capacity * 2};
    sizes[1] = {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, submission_capacity * 9};
    sizes[2] = {VK_DESCRIPTOR_TYPE_SAMPLER, submission_capacity * 14};
    for (auto& f: frames)
      if (!setup_frame(f)) return false;
    for (unsigned i = 0; i < samplers.size(); ++i) {
      auto const address_mode = i < 2 ? shader::address_mode::clamp : shader::address_mode::wrap;
      auto const linear       = i != 0 && i != 3;
      if (!sampler(samplers[i], {address_mode, address_mode, linear, linear, linear, i != 5}, i == 2 || i == 5))
        return false;
    }
    black.width = black.height = 1;
    constexpr unsigned empty{};
    if (!builtins() || !upload_image(black, rgba, std::as_bytes(std::span{&empty, 1}), 4, false)) return false;
    target_window = config.window;
    requested_hdr = config.hdr;
    tearing       = config.allow_tearing;
    width         = config.width;
    height        = config.height;
    if (surface && !resize_back({width, height})) return false;
    if (!prewarm_enabled) return true;
    return prewarm_pipelines(pixel_format::rgba8_unorm)
        && (requested_hdr == hdr_mode::off || prewarm_pipelines(pixel_format::rgba16_float));
  }

  auto attribute(shader::ShaderInterface const& field, PipelineKey key, VkVertexInputAttributeDescription& a) const
    -> bool {
    a.location           = field.location;
    auto const&    name  = field.semantic;
    auto const     index = field.index;
    constexpr auto xy = VK_FORMAT_R32G32_SFLOAT, xyz = VK_FORMAT_R32G32B32_SFLOAT, xyzw = VK_FORMAT_R32G32B32A32_SFLOAT;
    if (name == "POSITION" && !index) {
      a.format = xyz;
      a.offset = 0;
    } else if (key.skin) {
      if (name == "BLENDWEIGHT") {
        a.format = xyzw;
        a.offset = 12;
      } else if (name == "BLENDINDICES") {
        a.format = xyzw;
        a.offset = 28;
      } else if (name == "NORMAL") {
        a.format = xyz;
        a.offset = 44;
      } else if (name == "TEXCOORD") {
        a.format = xy;
        a.offset = 56;
      } else return false;
    } else if (key.kind == stream_kind::sprites) {
      if (name == "COLOR" && index <= 1) {
        a.format = VK_FORMAT_B8G8R8A8_UNORM;
        a.offset = index ? 56 : 48;
      } else if (name == "TEXCOORD" && index <= 3) {
        static constexpr auto formats = std::to_array<VkFormat>({xy, xyz, xyzw, VK_FORMAT_R8_UINT});
        static constexpr auto offsets = std::to_array<unsigned>({12, 20, 32, 52});
        a.format                      = formats[index];
        a.offset                      = offsets[index];
      } else return false;
    } else if (name == "COLOR" && !index) {
      a.format = VK_FORMAT_B8G8R8A8_UNORM;
      a.offset = key.kind == stream_kind::mesh ? 32 : 20;
    } else if (name == "TEXCOORD" && !index) {
      a.format = xy;
      a.offset = key.kind == stream_kind::mesh ? 24 : 12;
    } else return false;
    return true;
  }

  [[nodiscard]] auto make_pipeline(Key const& state, Stage const& vs, Stage const& ps) -> VkPipeline {
    auto const& k      = state.pipeline;
    auto const  sprite = k.kind == stream_kind::sprites;
    if (k.blend >= static_cast<blend_mode>(blend_count) || k.cull > cull_mode::back) return {};
    VkVertexInputBindingDescription vb{};
    vb.stride    = sprite                      ? sizeof(SpriteInstance)
                 : k.skin                      ? sizeof(SkinVertex)
                 : k.kind == stream_kind::mesh ? sizeof(Vertex3d)
                                               : sizeof(Vertex2d);
    vb.inputRate = sprite ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX;
    auto vertex = info<VkPipelineVertexInputStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO);
    for (auto const& field: vs.fields) {
      if (!field.input || field.builtin != std::numeric_limits<std::uint32_t>::max()) continue;
      if (
        vertex.vertexAttributeDescriptionCount >= attributes.size()
        || !attribute(field, k, attributes[vertex.vertexAttributeDescriptionCount])
      )
        return {};
      ++vertex.vertexAttributeDescriptionCount;
    }
    vertex.pVertexAttributeDescriptions  = attributes.data();
    vertex.vertexBindingDescriptionCount = vertex.vertexAttributeDescriptionCount ? 1u : 0u;
    vertex.pVertexBindingDescriptions    = &vb;
    auto assembly =
      info<VkPipelineInputAssemblyStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO);
    assembly.topology = k.primitive == topology::triangles      ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST
                      : k.primitive == topology::triangle_strip ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP
                      : k.primitive == topology::lines          ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST
                                                                : VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    auto viewport     = info<VkPipelineViewportStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO);
    viewport.viewportCount = viewport.scissorCount = 1;
    auto raster =
      info<VkPipelineRasterizationStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO);
    raster.depthClampEnable = features.depthClamp && !k.depth_clip();
    raster.polygonMode      = k.wireframe && features.fillModeNonSolid ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
    raster.lineWidth        = 1;
    raster.frontFace        = VK_FRONT_FACE_CLOCKWISE;
    raster.cullMode         = k.cull == cull_mode::front ? VK_CULL_MODE_FRONT_BIT
                            : k.cull == cull_mode::back  ? VK_CULL_MODE_BACK_BIT
                                                         : VK_CULL_MODE_NONE;
    auto ms = info<VkPipelineMultisampleStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO);
    ms.rasterizationSamples = static_cast<VkSampleCountFlagBits>(k.samples);
    auto depth =
      info<VkPipelineDepthStencilStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO);
    depth.depthTestEnable  = k.test || k.write;
    depth.depthWriteEnable = k.write;
    depth.depthCompareOp   = k.test ? VK_COMPARE_OP_LESS_OR_EQUAL : VK_COMPARE_OP_ALWAYS;
    auto blend = info<VkPipelineColorBlendStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO);
    auto attachment       = blend_state(k.blend, k.profile, k.fused);
    blend.attachmentCount = 1;
    blend.pAttachments    = &attachment;
    static constexpr auto dynamic_states =
      std::to_array<VkDynamicState>({VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR});
    auto dynamic = info<VkPipelineDynamicStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO);
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates    = dynamic_states.data();
    auto const stage_info     = [&](bool fragment) {
      return VkPipelineShaderStageCreateInfo{
        VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
        nullptr,
        0,
        fragment ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT,
        fragment ? ps.handle : vs.handle,
        "main",
        nullptr
      };
    };
    std::array const stages{stage_info(false), stage_info(true)};
    auto             ci    = info<VkGraphicsPipelineCreateInfo>(VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO);
    ci.stageCount          = 2;
    ci.pStages             = stages.data();
    ci.pVertexInputState   = &vertex;
    ci.pInputAssemblyState = &assembly;
    ci.pViewportState      = &viewport;
    ci.pRasterizationState = &raster;
    ci.pMultisampleState   = &ms;
    ci.pDepthStencilState  = &depth;
    ci.pColorBlendState    = &blend;
    ci.pDynamicState       = &dynamic;
    ci.layout              = layout;
    ci.renderPass          = render_pass(k.samples, state.depth, k.format);
    VkPipeline out{};
    if (!ci.renderPass || !check(create_graphics_pipelines(device, pipeline_cache, 1, &ci, nullptr, &out))) return {};
    return out;
  }

  auto warm_effect(
    ShaderHandle                          id,
    pixel_format                          format,
    std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::time_point::max()
  ) -> bool {
    return prewarm_effect(id, effects[id.index].program, format, [&](PipelineKey key, ShaderBinding const& b) {
      if (deadline != std::chrono::steady_clock::time_point::max() && std::chrono::steady_clock::now() >= deadline)
        return false;
      auto const& vs   = effects[id.index].stages[b.technique][b.pass].vertex;
      bool        skin = std::ranges::any_of(vs.fields, [](auto const& field) {
        return field.input && field.semantic == "BLENDWEIGHT";
      });
      if (skin) {
        if (key.kind == stream_kind::sprites) return true;
        key.skin = true;
      }
      preparing_depth     = true;
      auto const prepared = prepare(key, b);
      preparing_depth     = false;
      if (!prepared && stats.device_removed) return false;
      return prepare(key, b) || !stats.device_removed;
    });
  }

  auto prewarm_pipelines(pixel_format target_fmt) -> bool {
    if (target_fmt == pixel_format::rgba16_float) {
      for (auto blend: {blend_mode::subtract_rgb, blend_mode::source_minus_dest})
        for (auto kind: {stream_kind::sprites, stream_kind::triangles}) {
          auto key        = PipelineKey{kind, blend}.for_target(target_fmt);
          key.path        = sampling::solid_or_point_linear;
          preparing_depth = true;
          if (!prepare(key)) return false;
          preparing_depth = false;
          if (!prepare(key)) return false;
        }
    }
    if (!prewarm_core(target_fmt, [&](PipelineKey key) {
      preparing_depth = true;
      if (!prepare(key)) return false;
      if (key.test || key.write) return true;
      preparing_depth = false;
      return static_cast<bool>(prepare(key));
    }))
      return false;
    for (unsigned i = 0; i < effects.size(); ++i) {
      ShaderHandle id{i, effects[i].generation};
      if (valid_shader(id) && !warm_effect(id, target_fmt)) return false;
    }
    preparing_depth = false;
    return static_cast<bool>(prepare(PipelineKey{stream_kind::present}.for_target(target_format(stats.active_hdr))));
  }

  [[nodiscard]] auto prepare(PipelineKey key, ShaderBinding const& binding = {}) -> VkPipeline {
    auto* effect  = binding.shader.generation ? &effects[binding.shader.index] : nullptr;
    auto& cache   = effect ? effect->pipelines : pipelines;
    key.technique = binding.technique;
    key.pass      = binding.pass;
    Key const state{key, preparing_depth};
    if (auto it = cache.find(state); it != cache.end()) return it->second;
    auto const* vs = &builtin_stages[static_cast<unsigned>(key.kind)];
    auto const* ps = &builtin_stages
                       [key.skin                           ? 5
                        : key.kind == stream_kind::present ? 6
                        : key.path == sampling::generic    ? 4
                                                           : 6 + std::to_underlying(key.path)];
    if (effect) {
      auto const& pair = effect->stages[key.technique][key.pass];
      if (pair.vertex.handle) vs = &pair.vertex;
      if (pair.pixel.handle) ps = &pair.pixel;
    }
    auto const handle = make_pipeline(state, *vs, *ps);
    if (handle) {
      cache.emplace(state, handle);
      ++stats.pipelines_created;
    }
    return handle;
  }

  template<class T>
  [[nodiscard]] auto find(T h) -> Surface* {
    if (h.index >= surfaces.size()) return nullptr;
    auto& s = surfaces[h.index];
    if (
      !s.image.handle
      || s.retiring
      || s.generation != h.generation
      || (std::same_as<T, RenderTargetHandle> && !s.target)
    )
      return nullptr;
    return &s;
  }

  [[nodiscard]] auto destination(RenderTargetHandle h) -> Surface* {
    auto* s         = h == RenderTargetHandle{} ? (back.framebuffer ? &back : nullptr) : find(h);
    preparing_depth = s && s->depth;
    return s;
  }

  [[nodiscard]] auto valid_mesh(MeshHandle h) const -> bool {
    return h.index < meshes.size()
        && meshes[h.index].data.handle
        && !meshes[h.index].retiring
        && meshes[h.index].generation == h.generation;
  }

  [[nodiscard]] auto valid_shader(ShaderHandle h) const -> bool {
    return h.index < effects.size()
        && !effects[h.index].program.techniques.empty()
        && !effects[h.index].retiring
        && effects[h.index].generation == h.generation;
  }

  [[nodiscard]] auto queue_retirement(Kind kind, unsigned index, bool& retiring) -> status {
    retired.push_back({kind, index, submitted});
    retiring = true;
    return {};
  }

  [[nodiscard]] auto ready() -> bool {
    if (retired.empty()) return false;
    if (retired.front().serial <= retired_serial) return true;
    update_retired_serial();
    return retired.front().serial <= retired_serial;
  }

  [[nodiscard]] auto append(Size align, void const* data, Size size) -> Size {
    auto const offset = align_up(current->cursor, align);
    std::ranges::copy(std::span(static_cast<std::byte const*>(data), size), current->stream.mapped + offset);
    current->cursor = offset + size;
    return offset;
  }

  auto stream(auto const& data, bool screen = false) -> void {
    auto       bytes  = std::as_bytes(std::span(data.data(), data.size()));
    auto const offset = align_up(current->cursor, Size{4});
    current->cursor   = offset + bytes.size();
    auto* dest        = current->stream.mapped + offset;
    if constexpr (requires { data.front().z; }) {
      // Without depthClamp the screen projection requires Z in [0,1].
      // Write each vertex once and leave transformed quads and source data intact.
      if (screen && !features.depthClamp) {
        for (auto vertex: data) {
          bool clamp = true;
          if constexpr (requires { vertex.mode; }) clamp = vertex.mode != sprite_mode::transformed_quad;
          if (clamp) vertex.z = std::ranges::clamp(vertex.z, 0.f, 1.f);
          dest = std::ranges::copy(std::as_bytes(std::span(&vertex, 1)), dest).out;
        }
      } else std::ranges::copy(bytes, dest);
    } else std::ranges::copy(bytes, dest);
    cmd_bind_vertex_buffers(cmd, 0, 1, &current->stream.handle, &offset);
  }

  auto bind(PipelineKey key, TextureHandle texture, Constants& values, ShaderBinding const& binding = {}) -> void {
    bind_atlas(values, key, sampled_texture(binding, texture, 0), surfaces);
    bool const first_in_cmd = !current->used;
    key.technique           = binding.technique;
    key.pass                = binding.pass;
    Key const state{key, preparing_depth};
    if (
      first_in_cmd
      || scratch.pipeline == VK_NULL_HANDLE
      || scratch.state != state
      || scratch.pipeline_shader != binding.shader
    ) {
      auto const pipeline = prepare(key, binding);
      if (first_in_cmd || scratch.pipeline != pipeline) {
        cmd_bind_pipeline(cmd, bind_graphics, pipeline);
        scratch.pipeline = pipeline;
      }
      scratch.state           = state;
      scratch.pipeline_shader = binding.shader;
    }

    bool offsets_changed = first_in_cmd;
    if (
      first_in_cmd
      || !scratch.has_constants
      || std::bit_cast<std::array<unsigned, scene_words>>(values)
           != std::bit_cast<std::array<unsigned, scene_words>>(scratch.constants)
    ) {
      scratch.offsets[0]    = static_cast<unsigned>(append(alignment, &values, sizeof(values)));
      scratch.constants     = values;
      scratch.has_constants = true;
      offsets_changed       = true;
    }

    auto const&   bytes  = binding.cbuffer_bytes;
    auto const    length = bytes.empty() ? sizeof(values) : bytes.size();
    std::uint32_t offset1{};
    if (bytes.empty()) {
      offset1             = scratch.offsets[0];
      scratch.has_cbuffer = false;
    } else if (!first_in_cmd && scratch.has_cbuffer && scratch.cbuffer == bytes) {
      offset1 = scratch.offsets[1];
    } else {
      offset1             = static_cast<unsigned>(append(alignment, bytes.data(), bytes.size()));
      scratch.cbuffer     = bytes;
      scratch.has_cbuffer = true;
    }
    if (first_in_cmd || scratch.offsets[1] != offset1) {
      scratch.offsets[1] = offset1;
      offsets_changed    = true;
    }

    // Sets are immutable until this frame's fence signals. Only reuse within one command buffer.
    bool       changed = first_in_cmd || binding.shader != scratch.shader || scratch.buffers[1].range != length;
    bool const inverse = values.hdr_balance[3] > 0 && key.kind != stream_kind::present;
    bool const custom  = binding.shader.generation
                      && !effects[binding.shader.index].program.techniques[key.technique].passes[key.pass].pixel.empty();
    for (unsigned i = 0; i < scratch.textures.size(); ++i) {
      auto const h        = i == 8                       ? (inverse && custom ? backdrop : TextureHandle{})
                          : i == 1 && inverse && !custom ? backdrop
                                                         : sampled_texture(binding, texture, i);
      changed            |= h != scratch.textures[i];
      scratch.textures[i] = h;
    }
    if (changed) {
      scratch.shader     = binding.shader;
      scratch.buffers[0] = {current->stream.handle, 0, sizeof(values)};
      scratch.buffers[1] = {current->stream.handle, 0, length};
      for (unsigned i = 0; i < 8; ++i) {
        auto const h      = scratch.textures[i];
        scratch.images[i] = {{}, h.generation ? surfaces[h.index].image.view : black.image.view, sampled};
        scratch.images[i + 8].sampler =
          binding.shader.generation ? effects[binding.shader.index].samplers[i] : samplers[0];
      }
      for (unsigned i = 0; i < samplers.size(); ++i) scratch.images[i + 16].sampler = samplers[i];
      auto const snapshot = scratch.textures[8];
      scratch.images[22]  = {{}, snapshot.generation ? surfaces[snapshot.index].image.view : black.image.view, sampled};
      auto const set      = current->sets[current->used++];
      for (auto& write: scratch.writes) write.dstSet = set;
      update_descriptor_sets(device, 4, scratch.writes.data(), 0, nullptr);
    }
    if (changed || offsets_changed) {
      auto const set = current->sets[current->used - 1];
      cmd_bind_descriptor_sets(cmd, bind_graphics, layout, 0, 1, &set, 2, scratch.offsets.data());
    }
  }

  [[nodiscard]] auto rect(Region const& r, Surface const& s) const noexcept -> VkRect2D {
    if (r.right <= r.left || r.bottom <= r.top)
      return {
        {},
        {s.width, s.height}
      };
    auto const x = std::ranges::max(0, r.left), y = std::ranges::max(0, r.top);
    return {
      {x, y},
      {static_cast<unsigned>(std::ranges::max(0, std::ranges::min(r.right, static_cast<int>(s.width)) - x)),
       static_cast<unsigned>(std::ranges::max(0, std::ranges::min(r.bottom, static_cast<int>(s.height)) - y))}
    };
  }

  auto start_pass(Surface& s, ClearTarget clear, ClearDepth clear_depth, Region area, Region viewport) -> void {
    move_image(s.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    if (s.samples > 1) move_image(s.msaa, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    if (s.depth) move_image(s.z, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, depth_aspect());
    auto start_info              = info<VkRenderPassBeginInfo>(VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO);
    start_info.renderPass        = s.pass;
    start_info.framebuffer       = s.framebuffer;
    start_info.renderArea.extent = {s.width, s.height};
    cmd_begin_render_pass(cmd, &start_info, VK_SUBPASS_CONTENTS_INLINE);
    unsigned count{};
    if (clear.enabled) {
      auto& c            = clears[count++];
      c.aspectMask       = color;
      c.clearValue.color = {
        {clear.color.r, clear.color.g, clear.color.b, clear.color.a}
      };
    }
    if (s.depth && clear_depth.enabled) {
      auto& z                   = clears[count++];
      z.aspectMask              = VK_IMAGE_ASPECT_DEPTH_BIT;
      z.clearValue.depthStencil = {clear_depth.depth, 0};
    }
    VkClearRect const box{rect(area, s), 0, 1};
    if (count && box.rect.extent.width && box.rect.extent.height)
      cmd_clear_attachments(cmd, count, clears.data(), 1, &box);
    auto const clip = rect(viewport, s);
    set_scissor(clip);
  }

  auto finish(Surface& s) -> void {
    cmd_end_render_pass(cmd);
    move_image(s.image, sampled);
  }

  std::optional<VkRect2D> last_scissor;

  auto set_scissor(VkRect2D const& next) -> void {
    if (
      last_scissor
      && last_scissor->offset.x == next.offset.x
      && last_scissor->offset.y == next.offset.y
      && last_scissor->extent.width == next.extent.width
      && last_scissor->extent.height == next.extent.height
    )
      return;
    cmd_set_scissor(cmd, 0, 1, &next);
    last_scissor = next;
  }

  TextureHandle backdrop{};

  auto record(RenderPass const& pass) -> void {
    auto& target_surface = *destination(pass.target);
    backdrop             = pass.backdrop;
    if (pass.copy_source.generation) {
      auto& source = *find(pass.copy_source);
      move_image(source.image, transfer_src);
      move_image(target_surface.image, transfer_dst);
      VkImageCopy const copy{
        {color, 0, 0, 1},
        {},
        {color, 0, 0, 1},
        {},
        {source.width, source.height, 1}
      };
      cmd_copy_image(cmd, source.image.handle, transfer_src, target_surface.image.handle, transfer_dst, 1, &copy);
      move_image(source.image, sampled);
      move_image(target_surface.image, sampled);
      return;
    }
    auto const& target  = target_surface;
    auto const  samples = target.samples;
    auto const& r       = pass.viewport;
    start_pass(target_surface, pass.clear, pass.clear_depth, pass.clear_rect, r);
    VkViewport vp{
      0, static_cast<float>(target.height), static_cast<float>(target.width), -static_cast<float>(target.height), 0, 1
    };
    if (r.right > r.left && r.bottom > r.top)
      vp = {
        static_cast<float>(r.left),
        static_cast<float>(r.bottom),
        static_cast<float>(r.right) - static_cast<float>(r.left),
        static_cast<float>(r.top) - static_cast<float>(r.bottom),
        0,
        1
      };
    cmd_set_viewport(cmd, 0, 1, &vp);
    auto const pass_clip   = pass_scissor(pass.viewport, {target.width, target.height});
    auto       active_clip = pass_clip;
    auto       set_clip    = [&](Region desired) {
      if (desired == active_clip) return;
      active_clip        = desired;
      auto const scissor = rect(desired, target);
      set_scissor(scissor);
    };
    SubtractionRun run;
    auto           clamp_before = [&](blend_mode next) {
      if (target.format != pixel_format::rgba16_float || !run.finish_before(next)) return;
      active_clip = pass_clip;  // The full-surface clamp restores the pass scissor.
      Constants zero{};
      zero.pixel_scale[3] = -1;
      VkViewport const full{
        0, static_cast<float>(target.height), static_cast<float>(target.width), -static_cast<float>(target.height), 0, 1
      };
      auto clip = rect({}, target);
      cmd_set_viewport(cmd, 0, 1, &full);
      set_scissor(clip);
      bind(floor_key(samples), {}, zero);
      cmd_draw(cmd, 6, 1, 0, 0);
      clip = rect(r, target);
      cmd_set_viewport(cmd, 0, 1, &vp);
      set_scissor(clip);
    };
    for (auto const& draw: pass.meshes) {
      clamp_before(draw.blend);
      auto const& mesh = meshes[draw.mesh.index];
      Constants   values{pass.camera.projection, math::mul(draw.world, pass.camera.view)};
      set_draw_light(values, pass, target.format, draw.blend);
      values.control = {
        draw.texture.generation != 0,
        static_cast<unsigned>(draw.sampler),
        texture_alpha(draw.blend, draw.profile),
        draw.blend == blend_mode::premultiplied_alpha
      };
      if (draw.fog_enable && pass.fog.enabled) {
        values.fog     = pass.fog.color;
        values.options = pass.fog.options();
      }
      bind(mesh_key(draw, samples).for_target(target.format), draw.texture, values);
      Size const zero{};
      cmd_bind_vertex_buffers(cmd, 0, 1, &mesh.data.handle, &zero);
      cmd_bind_index_buffer(cmd, mesh.data.handle, mesh.offset, VK_INDEX_TYPE_UINT32);
      cmd_draw_indexed(cmd, mesh.count, 1, 0, 0, 0);
      ++stats.mesh_draws;
    }
    auto const projection = math::ortho_off_center_lh(
      0,
      pass.logical_width > 0 ? pass.logical_width : static_cast<float>(target.width),
      pass.logical_height > 0 ? pass.logical_height : static_cast<float>(target.height),
      0,
      0,
      1
    );
    VertexBinding binding;
    for (auto const& draw: pass.draws) {
      auto const desired = draw_scissor(pass_clip, draw.scissor);
      if (!nonempty(desired)) continue;
      clamp_before(draw.blend);
      set_clip(desired);
      bool const reuse = binding.reuse(draw);
      // At near = 0, z and w are identical. Force exact far depth so that
      // clipping different triangles cannot turn a tie into a failed LEQUAL.
      bool const far_plane =
        draw.projected
        && !draw.shader.shader.generation
        && (draw.depth_test || draw.depth_write)
        && std::ranges::all_of(draw.camera.projection.m, [](auto const& row) { return row[2] == row[3]; });
      if (far_plane) {
        auto fixed     = vp;
        fixed.minDepth = 1;
        cmd_set_viewport(cmd, 0, 1, &fixed);
      }
      Constants values{draw.projected ? draw.camera.projection : projection, draw.camera.view};
      set_draw_light(values, pass, target.format, draw.blend, draw.pre_encoded);
      values.pixel_scale = logical_pixel_scale(pass, vp.width, -vp.height);
      values.hdr_params  = vertex_bounds(draw);
      values.control     = {
        draw.glyph ? 2u : static_cast<unsigned>(draw.texture.generation != 0),
        static_cast<unsigned>(draw.sampler),
        texture_alpha(draw.blend, draw.profile, draw.scope),
        draw.blend == blend_mode::premultiplied_alpha ? 1u : 0u
      };
      if (draw.projected && draw.fog.enabled) {
        values.fog     = draw.fog.color;
        values.options = draw.fog.options();
      }
      if (draw.alpha_threshold >= 0) {
        values.options[2]  = draw.alpha_threshold;
        values.control[3] |= static_cast<unsigned>(draw.comparison) << 1u;
      }
      bind(draw_key(draw, samples).for_target(target.format), draw.texture, values, draw.shader);
      if (!draw.instances.empty()) {
        stream(draw.instances, true);
        cmd_draw(cmd, 6, static_cast<unsigned>(draw.instances.size()), 0, 0);
        ++stats.sprite_draws;
        stats.sprite_instances += draw.instances.size();
        continue;
      }
      if (!draw.skin.empty()) stream(draw.skin);
      else if (!reuse) stream(draw.stream(), !draw.projected);
      if (!draw.indices.empty()) {
        auto const offset = append(4, draw.indices.data(), draw.indices.size_bytes());
        cmd_bind_index_buffer(cmd, current->stream.handle, offset, VK_INDEX_TYPE_UINT16);
        cmd_draw_indexed(cmd, static_cast<unsigned>(draw.indices.size()), 1, 0, draw.base_vertex, 0);
      } else cmd_draw(cmd, static_cast<unsigned>(draw.skin.empty() ? draw.stream().size() : draw.skin.size()), 1, 0, 0);
      if (far_plane) cmd_set_viewport(cmd, 0, 1, &vp);
    }
    set_clip(pass_clip);

    for (auto const& draw: pass.sprites) {
      clamp_before(draw.blend);
      Constants values{projection};
      set_draw_light(values, pass, target.format, draw.blend);
      values.pixel_scale = logical_pixel_scale(pass, vp.width, -vp.height);
      values.control     = {
        0,
        static_cast<unsigned>(draw.sampler),
        texture_alpha(draw.blend, draw.profile, draw.scope),
        draw.blend == blend_mode::premultiplied_alpha
      };
      if (draw.alpha_threshold >= 0) {
        values.options[2]  = draw.alpha_threshold;
        values.control[3] |= static_cast<unsigned>(draw.comparison) << 1u;
      }
      bind(sprite_key(draw, samples).for_target(target.format), draw.texture, values, draw.shader);
      stream(draw.instances, true);
      cmd_draw(cmd, 6, static_cast<unsigned>(draw.instances.size()), 0, 0);
      ++stats.sprite_draws;
      stats.sprite_instances += draw.instances.size();
    }
    clamp_before(blend_mode::opaque);
    backdrop = {};
    finish(target_surface);
  }

  auto record(PresentPass const& pass) -> void {
    auto& source = *find(pass.source);
    auto& target = *destination(pass.destination);
    start_pass(
      target,
      {
        {0, 0, 0, 1}
    },
      {.enabled = false},
      {},
      {}
    );
    auto const       w = static_cast<float>(source.width), h = static_cast<float>(source.height);
    auto const       dw = static_cast<float>(target.width), dh = static_cast<float>(target.height);
    Constants        values;
    auto const       rect = present_viewport(pass.config, w, h, dw, dh, values);
    VkViewport const viewport{rect.x, rect.y + rect.height, rect.width, -rect.height, 0.f, 1.f};
    cmd_set_viewport(cmd, 0, 1, &viewport);
    set_hdr(values, pass.config, target.format, stats.display_hdr);
    bind(
      PipelineKey{stream_kind::present, blend_mode::opaque, target.output().samples}.for_target(target.format),
      {pass.source.index, pass.source.generation},
      values
    );
    cmd_draw(cmd, 6, 1, 0, 0);
    finish(target);
  }

  [[nodiscard]] auto recreate() -> bool {
    if (!idle()) return false;
    VkSurfaceCapabilitiesKHR caps;
    if (
      !check(get_physical_device_surface_capabilities_khr(physical, surface, &caps))
      || !(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)
    )
      return false;
    unsigned n{};
    if (!check(get_physical_device_surface_formats_khr(physical, surface, &n, nullptr)) || !n) return false;
    std::vector<VkSurfaceFormatKHR> formats(n);
    if (!check(get_physical_device_surface_formats_khr(physical, surface, &n, formats.data()))) return false;
    std::vector<VulkanSurfaceFormat> candidates;
    candidates.reserve(n);
    for (auto const& f: std::span(formats).first(n))
      candidates.push_back({static_cast<std::uint32_t>(f.format), static_cast<std::uint32_t>(f.colorSpace)});
    auto const sdr      = select_vulkan_sdr_surface_format(candidates, [&](std::uint32_t format) {
      VkFormatProperties props{};
      get_physical_device_format_properties(physical, static_cast<VkFormat>(format), &props);
      return (props.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT) != 0;
    });
    auto       selected = sdr;
    if (requested_hdr != hdr_mode::off && stats.display_hdr.hdr_active) {
      auto preferred = select_vulkan_hdr_surface_format(candidates, [&](std::uint32_t format) {
        VkFormatProperties props{};
        get_physical_device_format_properties(physical, static_cast<VkFormat>(format), &props);
        constexpr VkFormatFeatureFlags required = VkFormatFeatureFlags{VK_FORMAT_FEATURE_TRANSFER_DST_BIT}
                                                | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT
                                                | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT
                                                | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT
                                                | VK_FORMAT_FEATURE_BLIT_SRC_BIT
                                                | VK_FORMAT_FEATURE_BLIT_DST_BIT;
        return (props.optimalTilingFeatures & required) == required;
      });
      if (preferred) selected = preferred;
    }
    if (!selected) return false;
    if (!check(get_physical_device_surface_present_modes_khr(physical, surface, &n, nullptr)) || !n) return false;
    std::vector<VkPresentModeKHR> modes(n);
    if (!check(get_physical_device_surface_present_modes_khr(physical, surface, &n, modes.data()))) return false;
    auto ci          = info<VkSwapchainCreateInfoKHR>(VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR);
    ci.surface       = surface;
    ci.minImageCount = std::ranges::max(2u, caps.minImageCount);
    if (caps.maxImageCount) ci.minImageCount = std::ranges::min(ci.minImageCount, caps.maxImageCount);
    ci.imageFormat     = static_cast<VkFormat>(selected->format);
    ci.imageColorSpace = static_cast<VkColorSpaceKHR>(selected->color_space);
    ci.imageExtent     = caps.currentExtent;
    if (ci.imageExtent.width == std::numeric_limits<std::uint32_t>::max()) {
      ci.imageExtent.width  = std::ranges::clamp(width, caps.minImageExtent.width, caps.maxImageExtent.width);
      ci.imageExtent.height = std::ranges::clamp(height, caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (!ci.imageExtent.width || !ci.imageExtent.height) {
      rebuild = true;
      return true;
    }
    ci.imageArrayLayers = 1;
    ci.imageUsage       = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ci.preTransform     = caps.currentTransform;
    ci.compositeAlpha   = static_cast<VkCompositeAlphaFlagBitsKHR>(
      std::bit_floor(caps.supportedCompositeAlpha & (~caps.supportedCompositeAlpha + 1u))
    );
    ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    if (tearing) {
      if (std::ranges::contains(modes, VK_PRESENT_MODE_IMMEDIATE_KHR)) ci.presentMode = VK_PRESENT_MODE_IMMEDIATE_KHR;
      else if (std::ranges::contains(modes, VK_PRESENT_MODE_MAILBOX_KHR)) ci.presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
    }
    ci.clipped      = VK_TRUE;
    ci.oldSwapchain = swap.chain;
    Swap next;
    next.extent  = ci.imageExtent;
    auto created = create_swapchain_khr(device, &ci, nullptr, &next.chain);
    release(swap);
    if (created != VK_SUCCESS && sdr && ci.imageFormat != static_cast<VkFormat>(sdr->format)) {
      ci.oldSwapchain    = {};
      ci.imageFormat     = static_cast<VkFormat>(sdr->format);
      ci.imageColorSpace = static_cast<VkColorSpaceKHR>(sdr->color_space);
      created            = create_swapchain_khr(device, &ci, nullptr, &next.chain);
    }
    if (!check(created)) return false;
    stats.active_hdr = ci.imageFormat == VK_FORMAT_R16G16B16A16_SFLOAT      ? hdr_output::scrgb
                     : ci.imageFormat == VK_FORMAT_A2B10G10R10_UNORM_PACK32 ? hdr_output::hdr10_pq
                                                                            : hdr_output::sdr;
    swap             = std::move(next);
    if (!check(get_swapchain_images_khr(device, swap.chain, &n, nullptr)) || !n) return false;
    swap.images.resize(n);
    swap.ready.resize(n);
    swap.in_flight.assign(n, 0);
    if (!check(get_swapchain_images_khr(device, swap.chain, &n, swap.images.data()))) return false;
    auto const sem = info<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
    for (auto& ready_sem: swap.ready)
      if (!check(create_semaphore(device, &sem, nullptr, &ready_sem))) return false;
    rebuild = false;
    return true;
  }

  [[nodiscard]] auto resize_back(Extent extent) -> bool {
    if (!idle()) return false;
    width  = extent.width;
    height = extent.height;
    release(back);
    stats.display_hdr = query_display_hdr(target_window);
    if (!recreate()) return false;
    if (target(back, {width, height, false, 1, target_format(stats.active_hdr)})) return true;
    if (stats.active_hdr == hdr_output::sdr) return false;
    release(back);
    auto mode     = std::exchange(requested_hdr, hdr_mode::off);
    bool ok       = recreate() && target(back, {width, height, false});
    requested_hdr = mode;
    return ok;
  }

  [[nodiscard]] auto display(bool* skipped = nullptr) -> bool {
    if (rebuild) {
      stats.display_hdr   = query_display_hdr(target_window);
      auto prior_encoding = stats.active_hdr;
      if (!recreate()) return false;
      if (prior_encoding != stats.active_hdr) {
        release(back);
        return target(back, {width, height, false, 1, target_format(stats.active_hdr)});
      }
    }
    if (rebuild) return true;
    if (!begin()) return false;
    unsigned   i{};
    auto const acquired = acquire_next_image_khr(
      device, swap.chain, skipped ? 0 : std::numeric_limits<std::uint64_t>::max(), current->acquired, {}, &i
    );
    if (skipped && (acquired == VK_TIMEOUT || acquired == VK_NOT_READY || acquired == VK_ERROR_OUT_OF_DATE_KHR)) {
      *skipped = true;
      rebuild  = acquired == VK_ERROR_OUT_OF_DATE_KHR;
      return check(end_command_buffer(cmd));
    }
    if (acquired == VK_ERROR_OUT_OF_DATE_KHR) {
      static_cast<void>(check(end_command_buffer(cmd)));
      rebuild = true;
      return true;
    }
    if (acquired == VK_SUBOPTIMAL_KHR) rebuild = true;
    else if (!check(acquired)) {
      static_cast<void>(check(end_command_buffer(cmd)));
      return false;
    }
    // Extra submits to the same ordered queue and waits on the acquire semaphore.
    // It never needs a host wait on an earlier use of this acquired image.
    if (!skipped && swap.in_flight[i]) {
      for (auto& frame: frames) {
        if (frame.serial == swap.in_flight[i] && !wait(frame)) {
          static_cast<void>(check(end_command_buffer(cmd)));
          return false;
        }
      }
    }
    auto const dest = swap.images[i];
    transition(dest, range(color), {VK_IMAGE_LAYOUT_UNDEFINED, transfer_dst}, VK_PIPELINE_STAGE_TRANSFER_BIT);
    move_image(back.image, transfer_src);
    if (stats.active_hdr != hdr_output::sdr && back.width == swap.extent.width && back.height == swap.extent.height) {
      VkImageCopy copy{
        {color, 0, 0, 1},
        {},
        {color, 0, 0, 1},
        {},
        {back.width, back.height, 1}
      };
      cmd_copy_image(cmd, back.image.handle, transfer_src, dest, transfer_dst, 1, &copy);
    } else {
      VkImageBlit blit{};
      blit.srcSubresource = blit.dstSubresource = {color, 0, 0, 1};
      blit.srcOffsets[1]                        = {static_cast<int>(back.width), static_cast<int>(back.height), 1};
      blit.dstOffsets[1] = {static_cast<int>(swap.extent.width), static_cast<int>(swap.extent.height), 1};
      cmd_blit_image(cmd, back.image.handle, transfer_src, dest, transfer_dst, 1, &blit, VK_FILTER_NEAREST);
    }
    transition(dest, range(color), {transfer_dst, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR});
    move_image(back.image, sampled);
    if (!send(swap.ready[i])) return false;
    swap.in_flight[i]               = current->serial;
    auto present_info               = info<VkPresentInfoKHR>(VK_STRUCTURE_TYPE_PRESENT_INFO_KHR);
    present_info.waitSemaphoreCount = 1;
    present_info.pWaitSemaphores    = &swap.ready[i];
    present_info.swapchainCount     = 1;
    present_info.pSwapchains        = &swap.chain;
    present_info.pImageIndices      = &i;
    auto const result_code          = queue_present_khr(queue, &present_info);
    if (result_code == VK_ERROR_OUT_OF_DATE_KHR || result_code == VK_SUBOPTIMAL_KHR) {
      rebuild = true;
      return true;
    }
    return check(result_code);
  }
};

VulkanBackend::VulkanBackend()                                            = default;
VulkanBackend::~VulkanBackend()                                           = default;
VulkanBackend::VulkanBackend(VulkanBackend&&) noexcept                    = default;
auto VulkanBackend::operator=(VulkanBackend&&) noexcept -> VulkanBackend& = default;

auto VulkanBackend::initialize(DeviceConfig const& config) -> status {
  if ((impl_ && impl_->initialized) || (config.window && (!config.width || !config.height))) return bad_argument;
  impl_ = std::make_unique<Impl>();
  if (!impl_->setup(config)) return unavailable;
  impl_->initialized = true;
  return {};
}

auto VulkanBackend::resize(unsigned width, unsigned height) -> status {
  if (!impl_ || !impl_->valid() || !width || !height) return bad_argument;
  if (impl_->surface && !impl_->resize_back({width, height})) return unavailable;
  if (
    impl_->prewarm_enabled
    && impl_->stats.active_hdr != hdr_output::sdr
    && !impl_->prewarm_pipelines(pixel_format::rgba16_float)
  )
    return unavailable;
  return {};
}

namespace {
constexpr auto sampled_format(pixel_format format) noexcept -> VkFormat {
  switch (format) {
  case pixel_format::rgba8_unorm  : return VK_FORMAT_R8G8B8A8_UNORM;
  case pixel_format::bgra8_unorm  : return VK_FORMAT_B8G8R8A8_UNORM;
  case pixel_format::r8_unorm     : return VK_FORMAT_R8_UNORM;
  case pixel_format::rgba16_float : return VK_FORMAT_R16G16B16A16_SFLOAT;
  case pixel_format::bc1          : return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
  case pixel_format::bc1_srgb     : return VK_FORMAT_BC1_RGBA_SRGB_BLOCK;
  case pixel_format::bc2          : return VK_FORMAT_BC2_UNORM_BLOCK;
  case pixel_format::bc2_srgb     : return VK_FORMAT_BC2_SRGB_BLOCK;
  case pixel_format::bc3          : return VK_FORMAT_BC3_UNORM_BLOCK;
  case pixel_format::bc3_srgb     : return VK_FORMAT_BC3_SRGB_BLOCK;
  case pixel_format::bc4          : return VK_FORMAT_BC4_UNORM_BLOCK;
  case pixel_format::bc5          : return VK_FORMAT_BC5_UNORM_BLOCK;
  case pixel_format::bc6h_unsigned: return VK_FORMAT_BC6H_UFLOAT_BLOCK;
  case pixel_format::bc6h_signed  : return VK_FORMAT_BC6H_SFLOAT_BLOCK;
  case pixel_format::bc7          : return VK_FORMAT_BC7_UNORM_BLOCK;
  case pixel_format::bc7_srgb     : return VK_FORMAT_BC7_SRGB_BLOCK;
  default                         : return {};
  }
}
}  // namespace

auto VulkanBackend::supports_texture(pixel_format format) const -> bool {
  if (
    !impl_
    || !impl_->valid()
    || !sampled_format(format)
    || (compressed(format) && !impl_->features.textureCompressionBC)
  )
    return false;
  VkFormatProperties props{};
  impl_->get_physical_device_format_properties(impl_->physical, sampled_format(format), &props);
  constexpr auto required = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT
                          | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT
                          | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
  return (props.optimalTilingFeatures & required) == required;
}

auto VulkanBackend::create_textures(std::span<TextureUpload const> uploads) -> result<std::vector<TextureHandle>> {
  return upload_sequence(*this, uploads);
}

auto VulkanBackend::create_texture(
  unsigned                   width,
  unsigned                   height,
  pixel_format               format,
  std::span<std::byte const> bytes,
  TextureDesc                desc
) -> result<TextureHandle> {
  if (!impl_ || !impl_->valid()) return unavailable;
  if (!supports_texture(format)) return std::unexpected(error::unsupported_format);
  auto const channels = format == pixel_format::r8_unorm ? 1u : 4u;
  auto const limit    = impl_->properties.limits.maxImageDimension2D;
  if (
    width > limit
    || height > limit
    || !valid_chain(format, width, height, desc.levels, bytes.size(), desc.generate_mipmaps)
  )
    return bad_argument;
  auto const type = sampled_format(format);
  auto&      d    = *impl_;
  Surface    item;
  item.format = format;
  item.width  = width;
  item.height = height;
  if (!d.upload_image(item, type, bytes, channels, desc.generate_mipmaps, desc.levels)) {
    d.release(item);
    return unavailable;
  }
  auto const i = insert(d.surfaces, item, [](auto const& s) { return !s.image.handle; });
  ++d.stats.texture_uploads;
  return TextureHandle{i, d.surfaces[i].generation};
}

auto VulkanBackend::create_render_target(unsigned w, unsigned h) -> result<RenderTargetHandle> {
  return create_render_target({w, h});
}

auto VulkanBackend::create_render_target(RenderTargetDesc desc) -> result<RenderTargetHandle> {
  if (target_format(encoding(desc.format)) != desc.format) return bad_argument;
  if (!impl_ || !impl_->valid()) return unavailable;
  auto const limit = std::ranges::min(16384u, impl_->properties.limits.maxImageDimension2D);
  if (
    !desc.width
    || !desc.height
    || desc.width > limit
    || desc.height > limit
    || (desc.sample_count != 1 && desc.sample_count != 4)
  )
    return bad_argument;
  auto&   d = *impl_;
  Surface item;
  if (!d.target(item, desc)) {
    d.release(item);
    return unavailable;
  }
  auto const               i = insert(d.surfaces, item, [](auto const& s) { return !s.image.handle; });
  RenderTargetHandle const handle{i, d.surfaces[i].generation};
  d.fresh.push_back(handle);
  return handle;
}

auto VulkanBackend::render_target_texture(RenderTargetHandle h) const -> result<TextureHandle> {
  if (!impl_ || !impl_->find(h)) return bad_handle;
  return TextureHandle{h.index, h.generation};
}

auto VulkanBackend::destroy_texture(TextureHandle h) -> status {
  auto* s = impl_ ? impl_->find(h) : nullptr;
  if (!s || s->target) return bad_handle;
  return impl_->queue_retirement(Kind::image, h.index, s->retiring);
}

auto VulkanBackend::destroy_render_target(RenderTargetHandle h) -> status {
  auto* s = impl_ ? impl_->find(h) : nullptr;
  if (!s) return bad_handle;
  return impl_->queue_retirement(Kind::image, h.index, s->retiring);
}

auto VulkanBackend::create_mesh(std::span<Vertex3d const> vertices, std::span<unsigned const> indices)
  -> result<MeshHandle> {
  if (!impl_ || !impl_->valid()) return unavailable;
  if (
    vertices.empty()
    || indices.empty()
    || indices.size() % 3
    || vertices.size_bytes() > std::numeric_limits<unsigned int>::max()
    || indices.size_bytes() > std::numeric_limits<unsigned int>::max()
    || std::ranges::any_of(indices, [&](auto i) { return i >= vertices.size(); })
  )
    return bad_argument;
  Mesh item;
  item.offset = vertices.size_bytes();
  item.count  = static_cast<unsigned>(indices.size());
  auto& d     = *impl_;
  if (!d.buffer(
        item.offset + indices.size_bytes(),
        item.data,
        VkBufferUsageFlags{VK_BUFFER_USAGE_VERTEX_BUFFER_BIT} | VK_BUFFER_USAGE_INDEX_BUFFER_BIT
      ))
    return unavailable;
  std::ranges::copy(std::as_bytes(vertices), item.data.mapped);
  std::ranges::copy(std::as_bytes(indices), item.data.mapped + item.offset);
  auto const i = insert(d.meshes, item, [](auto const& s) { return !s.data.handle; });
  ++d.stats.mesh_uploads;
  return MeshHandle{i, d.meshes[i].generation};
}

auto VulkanBackend::destroy_mesh(MeshHandle h) -> status {
  if (!impl_ || !impl_->valid_mesh(h)) return bad_handle;
  return impl_->queue_retirement(Kind::mesh, h.index, impl_->meshes[h.index].retiring);
}

auto VulkanBackend::create_shader(shader::Program const& program, decltype(shader::translate_dxbc)& translate)
  -> result<ShaderHandle> {
  if (!impl_ || !impl_->valid()) return unavailable;
  if (program.techniques.empty()) return bad_argument;
  for (auto const& tech: program.techniques) {
    if (tech.passes.empty()) return bad_argument;
    for (auto const& pass: tech.passes)
      if ((pass.vertex.empty() && pass.pixel.empty()) || pass.cbuffer_size > 65536 || pass.cbuffer_size % 16)
        return bad_argument;
  }
  auto&  d = *impl_;
  Effect item;
  item.program = program;
  for (auto const& tech: program.techniques) {
    auto& slots = item.stages.emplace_back();
    for (auto const& pass: tech.passes) {
      auto& pair = slots.emplace_back();
      if (!d.make_stage(pair.vertex, pass.vertex, translate) || !d.make_stage(pair.pixel, pass.pixel, translate)) {
        d.release(item);
        return unavailable;
      }
    }
  }
  for (unsigned n = 0; n < 8; ++n)
    if (!d.sampler(item.samplers[n], program.samplers[n])) {
      d.release(item);
      return unavailable;
    }
  auto const i            = insert(d.effects, item, [](auto const& e) { return e.program.techniques.empty(); });
  auto       id           = ShaderHandle{i, d.effects[i].generation};
  auto const warm_formats = [&] {
    if (!impl_->warm_effect(id, pixel_format::rgba8_unorm)) return false;
    return impl_->stats.active_hdr == hdr_output::sdr || impl_->warm_effect(id, pixel_format::rgba16_float);
  };
  if (impl_->prewarm_enabled && !impl_->defer_effects && !warm_formats()) {
    if (auto cleanup = destroy_shader(id); !cleanup) return std::unexpected(cleanup.error());
    return unavailable;
  }
  return id;
}

auto VulkanBackend::warm_shader(ShaderHandle id, std::chrono::steady_clock::time_point deadline) -> bool {
  if (!impl_ || !impl_->valid_shader(id) || !impl_->defer_effects || !impl_->prewarm_enabled) return true;
  return impl_->warm_effect(id, pixel_format::rgba8_unorm, deadline)
      && (impl_->stats.active_hdr == hdr_output::sdr || impl_->warm_effect(id, pixel_format::rgba16_float, deadline));
}

auto VulkanBackend::destroy_shader(ShaderHandle h) -> status {
  if (!impl_ || !impl_->valid_shader(h)) return bad_handle;
  return impl_->queue_retirement(Kind::effect, h.index, impl_->effects[h.index].retiring);
}

auto VulkanBackend::retirement_backlog() -> RetirementBacklog {
  if (!impl_) return {};
  auto& d = *impl_;
  if (!d.retired.empty()) d.update_retired_serial();
  // Entries follow queue submission order. Probe only the completed prefix, without a flush or wait.
  auto const first =
    std::ranges::partition_point(d.retired, [&](auto const& item) { return item.serial <= d.retired_serial; });
  RetirementBacklog result{
    static_cast<std::size_t>(first - d.retired.begin()), static_cast<std::size_t>(d.retired.end() - first)
  };

  return result;
}

auto VulkanBackend::pending_retirements() const noexcept -> std::size_t { return impl_ ? impl_->retired.size() : 0; }

auto VulkanBackend::wait_idle() -> status {
  if (!impl_ || !impl_->valid() || !impl_->idle()) return unavailable;
  return {};
}

auto VulkanBackend::drain_retired_step() -> bool {
  if (!impl_ || !impl_->ready()) return false;
  auto&      d     = *impl_;
  auto const entry = d.retired.front();
  d.retired.pop_front();
  switch (entry.kind) {
  case Kind::image: d.release(d.surfaces[entry.index]); break;
  case Kind::mesh:
    d.release(d.meshes[entry.index].data);
    recycle(d.meshes[entry.index]);
    break;
  case Kind::effect: d.release(d.effects[entry.index]); break;
  }
  ++d.stats.retired_resources;
  return true;
}

auto VulkanBackend::submit(RenderFrame const& frame) -> status {
  if (!impl_ || !impl_->valid()) return unavailable;
  if (auto result = submit_inverse(*this, *impl_, frame)) return *result;
  auto&      d     = *impl_;
  auto const bytes = validate_frame(d, frame);
  if (!bytes) return std::unexpected(bytes.error());
  auto draws = frame.presents.size();
  for (auto const& pass: frame.passes) {
    draws += pass.draws.size() + pass.sprites.size() + pass.meshes.size();
    if (d.destination(pass.target)->format == pixel_format::rgba16_float) draws += floor_count(pass);
  }
  if (
    *bytes + draws * (sizeof(Constants) + 2 * d.alignment) > std::numeric_limits<unsigned int>::max()
    || !d.begin(*bytes + draws * (sizeof(Constants) + 2 * d.alignment))
  )
    return unavailable;
  // A timer belongs to the same fence as its command buffer. Only read retired pairs.
  auto& slot = *d.current;
  if (frame.samples && !frame.tag.extra && d.properties.limits.timestampComputeAndGraphics) {
    auto ci       = info<VkQueryPoolCreateInfo>(VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO);
    ci.queryType  = VK_QUERY_TYPE_TIMESTAMP;
    ci.queryCount = 2;
    for (auto& page: d.frames) {
      if (!page.timer && d.create_query_pool(d.device, &ci, nullptr, &page.timer) != VK_SUCCESS) page.timer = {};
    }
  }
  if (slot.timer && frame.samples) {
    std::array<std::uint64_t, 2> ticks{};
    if (
      slot.tag.serial
      && d.get_query_results(
           d.device, slot.timer, 0, 2, sizeof(ticks), ticks.data(), sizeof(ticks.front()), VK_QUERY_RESULT_64_BIT
         ) == VK_SUCCESS
    )
      frame.samples->receive(slot.tag, static_cast<double>(ticks[1] - ticks[0]) * d.properties.limits.timestampPeriod);
    d.reset_queries(d.cmd, slot.timer, 0, 2);
    d.write_timestamp(d.cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, slot.timer, 0);
  }
  slot.tag = {};
  d.changes.clear();
  d.recording = &d.changes;
  for (auto h: d.fresh)
    if (auto* s = d.find(h)) d.move_image(s->image, sampled);
  for (auto const& pass: frame.passes) d.record(pass);
  for (auto const& pass: frame.presents) d.record(pass);
  d.recording = nullptr;
  if (slot.timer && frame.samples) d.write_timestamp(d.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, slot.timer, 1);
  if (!d.send()) {
    for (auto const& change: d.changes | std::views::reverse) change.image->layout = change.before;
    return unavailable;
  }
  if (slot.timer && frame.samples) slot.tag = frame.tag;
  d.fresh.clear();
  return {};
}

auto VulkanBackend::extra_ready(bool, bool split) noexcept -> bool {
  if (!impl_ || !impl_->valid() || impl_->rebuild) return false;
  impl_->update_retired_serial();
  auto const required = (split ? 2u : 1u) + (impl_->surface ? 1u : 0u);
  return impl_->submitted - impl_->retired_serial + required < impl_->frames.size();
}

auto VulkanBackend::present_extra() noexcept -> result<bool> {
  bool skipped{};
  if (impl_->surface && !impl_->display(&skipped)) return std::unexpected(error::platform_unavailable);
  return !skipped;
}

auto VulkanBackend::wait_for_frame() -> status {
  if (!impl_ || !impl_->valid()) return unavailable;
  if (!impl_->wait(impl_->frames[impl_->submitted % impl_->frames.size()])) return unavailable;
  return {};
}

auto VulkanBackend::present() -> status {
  if (!impl_ || !impl_->valid()) return unavailable;
  auto& d = *impl_;
  if (d.surface && !d.display()) return unavailable;
  auto const now   = Clock::now();
  auto&      stats = d.stats;
  auto const count = stats.frames_presented++;
  if (count) {
    auto const ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now - d.previous).count();
    if (ns > 20'830'000) ++stats.present_spikes_over_20_83ms;
    d.intervals[(count - 1) % d.intervals.size()] = ns;
    stats.present_p99_ns                          = pacing::p99(d.intervals, count);
  }
  d.previous = now;
  return {};
}

auto VulkanBackend::read_pixels(RenderTargetHandle h, ReadbackSize size, std::vector<std::uint8_t>& out) -> status {
  if (!impl_ || !impl_->valid()) return unavailable;
  auto& d = *impl_;
  auto* s = d.find(h);
  if (!s) return bad_handle;
  auto const bytes = Size{s->width} * s->height * (s->format == pixel_format::rgba16_float ? 8u : 4u);
  if (!d.buffer(bytes, d.readback, VK_BUFFER_USAGE_TRANSFER_DST_BIT) || !d.begin()) return unavailable;
  auto const prev_layout = s->image.layout;
  d.move_image(s->image, transfer_src);
  auto const copy = region(s->width, s->height);
  d.cmd_copy_image_to_buffer(d.cmd, s->image.handle, transfer_src, d.readback.handle, 1, &copy);
  d.move_image(s->image, sampled);
  if (!d.send()) {
    s->image.layout = prev_layout;
    return unavailable;
  }
  std::erase(d.fresh, h);
  if (!d.wait(*d.current)) return unavailable;
  size.width  = s->width;
  size.height = s->height;
  out.resize(bytes);
  std::ranges::copy(std::span(d.readback.mapped, bytes), std::as_writable_bytes(std::span(out)).begin());
  return {};
}

auto
VulkanBackend::readback_rgba16f(RenderTargetHandle target, unsigned& width, unsigned& height, std::vector<float>& out)
  -> status {
  auto* s = impl_ ? impl_->find(target) : nullptr;
  if (!s) return bad_handle;
  if (s->format != pixel_format::rgba16_float) return bad_argument;
  std::vector<std::uint8_t> bytes;
  if (auto ok = read_pixels(target, {.width = width, .height = height}, bytes); !ok) return ok;
  unpack_float(bytes, out);
  return {};
}

auto VulkanBackend::readback_rgba(
  RenderTargetHandle         target,
  unsigned&                  width,
  unsigned&                  height,
  std::vector<std::uint8_t>& out
) -> status {
  if (auto ok = read_pixels(target, {.width = width, .height = height}, out); !ok) return ok;
  convert_readback(impl_->find(target)->format, out);
  return {};
}

auto VulkanBackend::telemetry() const -> FrameTelemetry {
  if (!impl_) return {};
  auto stats                = impl_->stats;
  stats.pending_retirements = impl_->retired.size();
  stats.debug_error_count   = impl_->errors.load(std::memory_order_relaxed);
  return stats;
}

auto disable_vulkan_depth_clamp_for_test(VulkanBackend& backend) noexcept -> void {
  if (backend.impl_) backend.impl_->features.depthClamp = VK_FALSE;
}
}  // namespace engine::graphics
