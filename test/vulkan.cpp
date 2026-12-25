#include <cstdint>
#include <cstdio>
#include <SDL3/SDL_vulkan.h>
#include <vulkan/vulkan_core.h>

import std;
import dnc.test.fixture;
import dnc.engine.session.render_session;
import dnc.test.dxbc;
import dnc.engine.graphics.shader;
import dnc.engine.platform;
import dnc.engine.graphics;
import dnc.engine.core.type;

namespace {
constexpr auto unavailable = 77;

auto sdr_formats() -> bool {
  using engine::graphics::select_vulkan_sdr_surface_format;
  using engine::graphics::VulkanSurfaceFormat;
  constexpr auto       rgba = VK_FORMAT_R8G8B8A8_UNORM;
  constexpr auto       bgra = VK_FORMAT_B8G8R8A8_UNORM;
  constexpr auto       srgb = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
  constexpr std::array mixed{
    VulkanSurfaceFormat{rgba, VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT},
    VulkanSurfaceFormat{bgra, VK_COLOR_SPACE_DISPLAY_P3_NONLINEAR_EXT},
    VulkanSurfaceFormat{rgba,         VK_COLOR_SPACE_HDR10_ST2084_EXT},
    VulkanSurfaceFormat{bgra,                                    srgb},
    VulkanSurfaceFormat{rgba,                                    srgb}
  };
  auto const supported = [](std::uint32_t) { return true; };
  using engine::graphics::select_vulkan_hdr_surface_format;
  constexpr auto hdr = std::to_array<VulkanSurfaceFormat>({
    {VK_FORMAT_A2B10G10R10_UNORM_PACK32,         VK_COLOR_SPACE_HDR10_ST2084_EXT},
    {     VK_FORMAT_R16G16B16A16_SFLOAT, VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT}
  });
  auto best = select_vulkan_hdr_surface_format(hdr, supported);
  auto pq   = select_vulkan_hdr_surface_format(hdr, [](unsigned f) { return f == VK_FORMAT_A2B10G10R10_UNORM_PACK32; });
  if (
    !best
    || best->format != hdr[1].format
    || !pq
    || pq->format != hdr[0].format
    || select_vulkan_hdr_surface_format(mixed, supported)
    || select_vulkan_hdr_surface_format(hdr, [](unsigned) { return false; })
  )
    return false;
  auto const first = select_vulkan_sdr_surface_format(mixed, supported);
  if (!first || first->format != bgra || first->color_space != srgb) return false;
  if (select_vulkan_sdr_surface_format(std::span(mixed).first<3>(), supported)) return false;
  constexpr std::array any{
    VulkanSurfaceFormat{VK_FORMAT_UNDEFINED, VK_COLOR_SPACE_DISPLAY_P3_NONLINEAR_EXT}
  };
  auto const fallback = select_vulkan_sdr_surface_format(any, supported);
  if (!fallback || fallback->format != rgba || fallback->color_space != srgb) return false;
  auto const only_rgba = [](std::uint32_t format) { return format == rgba; };
  auto const next      = select_vulkan_sdr_surface_format(mixed, only_rgba);
  if (!next || next->format != rgba || next->color_space != srgb) return false;
  auto const none = [](std::uint32_t) { return false; };
  return !select_vulkan_sdr_surface_format(any, none)
      && !select_vulkan_sdr_surface_format(mixed, none)
      && !select_vulkan_sdr_surface_format({}, supported);
}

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

namespace fx  = engine::shader;
using Modules = std::vector<fx::SpirvModule>;

struct Device {
  Surface const&              surface;
  VkDevice                    handle{};
  VkDescriptorSetLayout       descriptors{};
  VkPipelineLayout            layout{};
  VkRenderPass                render{};
  std::vector<VkShaderModule> shaders;
  unsigned                    pipelines{};

  explicit Device(Surface const& owner): surface(owner) {}

  ~Device() {
    if (!handle) return;
    for (auto shader: shaders)
      surface.load<PFN_vkDestroyShaderModule>("vkDestroyShaderModule")(handle, shader, nullptr);
    if (render) surface.load<PFN_vkDestroyRenderPass>("vkDestroyRenderPass")(handle, render, nullptr);
    if (layout) surface.load<PFN_vkDestroyPipelineLayout>("vkDestroyPipelineLayout")(handle, layout, nullptr);
    if (descriptors)
      surface.load<PFN_vkDestroyDescriptorSetLayout>("vkDestroyDescriptorSetLayout")(handle, descriptors, nullptr);
    surface.load<PFN_vkDestroyDevice>("vkDestroyDevice")(handle, nullptr);
  }

  auto initialize(VkPhysicalDevice gpu, std::uint32_t queue) -> bool {
    auto const              priority = 1.f;
    VkDeviceQueueCreateInfo q{};
    q.sType            = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    q.queueFamilyIndex = queue;
    q.queueCount       = 1;
    q.pQueuePriorities = &priority;
    VkDeviceCreateInfo info{};
    info.sType                = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos    = &q;
    if (surface.load<PFN_vkCreateDevice>("vkCreateDevice")(gpu, &info, nullptr, &handle) != VK_SUCCESS) return false;
    auto bindings = std::vector<VkDescriptorSetLayoutBinding>{};
    for (unsigned slot = 0; slot < 23; ++slot) {
      auto const type = slot < 2  ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                      : slot < 10 ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE
                                  : VK_DESCRIPTOR_TYPE_SAMPLER;
      bindings.push_back({slot, type, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr});
    }
    VkDescriptorSetLayoutCreateInfo set{};
    set.sType        = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set.bindingCount = static_cast<unsigned>(bindings.size());
    set.pBindings    = bindings.data();
    if (
      surface.load<PFN_vkCreateDescriptorSetLayout>("vkCreateDescriptorSetLayout")(handle, &set, nullptr, &descriptors)
      != VK_SUCCESS
    )
      return false;
    VkPipelineLayoutCreateInfo description{};
    description.sType          = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    description.setLayoutCount = 1;
    description.pSetLayouts    = &descriptors;
    if (
      surface.load<PFN_vkCreatePipelineLayout>("vkCreatePipelineLayout")(handle, &description, nullptr, &layout)
      != VK_SUCCESS
    )
      return false;
    VkAttachmentDescription color{};
    color.format        = VK_FORMAT_R8G8B8A8_UNORM;
    color.samples       = VK_SAMPLE_COUNT_1_BIT;
    color.loadOp        = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color.finalLayout   = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkAttachmentReference ref{0, color.finalLayout};
    VkSubpassDescription  sub{};
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments    = &ref;
    VkRenderPassCreateInfo pass{};
    pass.sType           = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    pass.attachmentCount = 1;
    pass.pAttachments    = &color;
    pass.subpassCount    = 1;
    pass.pSubpasses      = &sub;
    return surface.load<PFN_vkCreateRenderPass>("vkCreateRenderPass")(handle, &pass, nullptr, &render) == VK_SUCCESS;
  }

  auto compile(Modules const& modules, std::size_t vertex, std::size_t fragment) -> bool {
    std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
    for (auto& stage: stages) {
      stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
      stage.pName = "main";
    }
    stages[0].module = shaders[vertex];
    stages[0].stage  = VK_SHADER_STAGE_VERTEX_BIT;
    stages[1].module = shaders[fragment];
    stages[1].stage  = VK_SHADER_STAGE_FRAGMENT_BIT;
    std::vector<VkVertexInputAttributeDescription> attributes;
    VkVertexInputBindingDescription                binding{};
    for (auto const& field: modules[vertex].interfaces) {
      if (!field.input || field.builtin != UINT32_MAX) continue;
      auto const format =
        field.type == fx::scalar_type::uint_type ? VK_FORMAT_R32G32B32A32_UINT : VK_FORMAT_R32G32B32A32_SFLOAT;
      attributes.push_back({field.location, 0, format, binding.stride});
      binding.stride += 16;
    }
    VkPipelineVertexInputStateCreateInfo input{};
    input.sType                           = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    input.vertexBindingDescriptionCount   = attributes.empty() ? 0u : 1u;
    input.pVertexBindingDescriptions      = &binding;
    input.vertexAttributeDescriptionCount = static_cast<unsigned>(attributes.size());
    input.pVertexAttributeDescriptions    = attributes.data();
    VkPipelineInputAssemblyStateCreateInfo assembly{};
    assembly.sType    = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkViewport viewport{0, 480, 640, -480, 0, 1};
    VkRect2D   scissor{
      {  0,   0},
      {640, 480}
    };
    VkPipelineViewportStateCreateInfo view{};
    view.sType         = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    view.viewportCount = 1;
    view.pViewports    = &viewport;
    view.scissorCount  = 1;
    view.pScissors     = &scissor;
    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType     = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.lineWidth = 1.f;
    VkPipelineMultisampleStateCreateInfo samples{};
    samples.sType                = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState attachment{};
    attachment.colorWriteMask = 15;
    VkPipelineColorBlendStateCreateInfo blend{};
    blend.sType           = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blend.attachmentCount = 1;
    blend.pAttachments    = &attachment;
    VkGraphicsPipelineCreateInfo pipeline{};
    pipeline.sType               = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipeline.stageCount          = 2;
    pipeline.pStages             = stages.data();
    pipeline.pVertexInputState   = &input;
    pipeline.pInputAssemblyState = &assembly;
    pipeline.pViewportState      = &view;
    pipeline.pRasterizationState = &raster;
    pipeline.pMultisampleState   = &samples;
    pipeline.pColorBlendState    = &blend;
    pipeline.layout              = layout;
    pipeline.renderPass          = render;
    VkPipeline result{};
    auto const rc = surface.load<PFN_vkCreateGraphicsPipelines>("vkCreateGraphicsPipelines")(
      handle, VK_NULL_HANDLE, 1, &pipeline, nullptr, &result
    );
    if (rc != VK_SUCCESS) {
      std::print(stderr, "graphics pipeline {:d}/{:d} failed: {:d}\n", vertex, fragment, static_cast<int>(rc));
      return false;
    }
    surface.load<PFN_vkDestroyPipeline>("vkDestroyPipeline")(handle, result, nullptr);
    ++pipelines;
    return true;
  }

  auto check(Modules const& modules) -> bool {
    auto const create = surface.load<PFN_vkCreateShaderModule>("vkCreateShaderModule");
    if (!create) return false;
    for (auto const& module: modules) {
      VkShaderModuleCreateInfo info{};
      info.sType    = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
      info.codeSize = module.words.size() * sizeof(std::uint32_t);
      info.pCode    = module.words.data();
      VkShaderModule shader{};
      if (create(handle, &info, nullptr, &shader) != VK_SUCCESS) return false;
      shaders.push_back(shader);
    }
    // Built-ins in fixtures::entries order, followed by the Woo skin VS and FX pixels.
    if (
      !compile(modules, 0, 3)
      || !compile(modules, 1, 3)
      || !compile(modules, 2, 3)
      || !compile(modules, 5, 6)
      || !compile(modules, 7, 4)
    )
      return false;
    for (std::size_t n = 8; n < modules.size(); ++n)
      if (!compile(modules, 0, n)) return false;
    std::print("vkCreateShaderModule={:d} vkCreateGraphicsPipelines={:d}\n", shaders.size(), pipelines);
    return true;
  }
};

auto check_queues(Surface const& surface, VkPhysicalDevice device, Modules const& modules) -> int {
  VkPhysicalDeviceProperties properties{};
  surface.load<PFN_vkGetPhysicalDeviceProperties>("vkGetPhysicalDeviceProperties")(device, &properties);
  if (properties.apiVersion < VK_API_VERSION_1_1) return unavailable;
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
    std::print("Vulkan SDL surface graphics_present_queue={:d} formats={:d} swapchain_extension=1\n", i, format_count);
    std::print(
      "Vulkan {} API {:d}.{:d} driver={:d}\n",
      properties.deviceName,
      VK_VERSION_MAJOR(properties.apiVersion),
      VK_VERSION_MINOR(properties.apiVersion),
      properties.driverVersion
    );
    Device logical(surface);
    return logical.initialize(device, i) && logical.check(modules) ? 0 : 1;
  }
  return unavailable;
}

auto check_surface(SDL_Window* window, Modules const& modules) -> int {
  Surface surface;
  surface.lookup = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
  if (!surface.lookup) return 1;
  auto const        create = surface.load<PFN_vkCreateInstance>("vkCreateInstance");
  VkApplicationInfo app{};
  app.sType      = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  app.apiVersion = VK_API_VERSION_1_1;
  VkInstanceCreateInfo info{};
  info.pApplicationInfo        = &app;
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
  auto result_code = unavailable;
  for (auto device: devices) {
    auto const status = check_queues(surface, device, modules);
    if (status == 1) return 1;
    if (!status) result_code = 0;
  }
  return result_code;
}
}  // namespace

auto transformed_quad_without_depth_clamp() -> bool {
  using namespace engine::graphics;
  VulkanBackend backend;
  if (!backend.initialize({.enable_debug_layer = true, .hdr = hdr_mode::automatic, .prewarm = false})) return false;
  auto fp = backend.create_render_target({8, 8, true, 1, pixel_format::rgba16_float});
  if (!fp) return false;
  auto       before = backend.telemetry().pipelines_created;
  RenderPass glow{*fp};
  glow.emissive_gain = 2;
  for (auto blend: {blend_mode::add_rgb, blend_mode::inv_destrgb}) {
    auto& item = glow.sprites.emplace_back();
    item.blend = blend;
    item.instances.push_back({.w = 8, .h = 8, .color = blend == blend_mode::add_rgb ? 0xffffffffu : 0xff808080u});
  }
  std::vector<float> hdr;
  unsigned           fw{}, fh{};
  if (before || !backend.submit({{glow}})) return false;
  auto ready = backend.telemetry().pipelines_created;
  if (
    !ready
    || !backend.submit({{glow}})
    || backend.telemetry().pipelines_created != ready
    || !backend.readback_rgba16f(*fp, fw, fh, hdr)
    || hdr.empty()
    || std::abs(hdr[0] - 254.f / 255) > .002f
    || !backend.destroy_render_target(*fp)
  )
    return false;
  disable_vulkan_depth_clamp_for_test(backend);
  auto rt = backend.create_render_target(64, 32);
  if (!rt) return false;
  std::array<SpriteInstance, 2> const quads{
    {{0, 0, 32, 0, 0, 32, 32, 32, 0, 0, 1, 1, 0xff102030u, sprite_mode::transformed_quad},
     {32, 0, 64, 0, 32, 32, 64, 32, 0, 0, 1, 1, 0xff405060u, sprite_mode::transformed_quad}}
  };
  Draw2d draw;
  draw.instances = quads;
  RenderPass pass{*rt, {{0, 0, 0, 1}}, {draw}};
  if (!backend.submit({{pass}})) return false;
  std::uint32_t             w{}, h{};
  std::vector<std::uint8_t> pixels;
  if (!backend.readback_rgba(*rt, w, h, pixels) || w != 64 || h != 32) return false;
  auto const at = [&](unsigned x, unsigned y) {
    auto const i = (std::size_t{y} * w + x) * 4;
    return std::array<std::uint8_t, 4>{pixels[i], pixels[i + 1], pixels[i + 2], pixels[i + 3]};
  };
  if (
    at(16, 16) != std::array<std::uint8_t, 4>{0x10, 0x20, 0x30, 0xff}
    || at(48, 16) != std::array<std::uint8_t, 4>{0x40, 0x50, 0x60, 0xff}
  )
    return false;
  auto texture = backend.render_target_texture(*rt);
  auto scene   = backend.create_render_target(128, 64);
  auto output  = backend.create_render_target(256, 128);
  if (!texture || !scene || !output) return false;
  RenderFrame quality;
  auto&       sample = quality.passes.emplace_back(*scene).sprites.emplace_back();
  sample.texture     = *texture;
  sample.sampler     = sampler_mode::sharp_wrap;
  sample.instances   = {
    {.w = 128, .h = 64, .mode = sprite_mode::texture}
  };
  quality.presents.push_back({*scene, *output, {present_filter::easu}});
  if (
    !backend.submit(quality)
    || !backend.readback_rgba(*output, w, h, pixels)
    || w != 256
    || h != 128
    || at(125, 64)[0] != 0x10
    || at(130, 64)[0] != 0x40
    || at(127, 64)[0] <= 0x10
    || at(128, 64)[0] >= 0x40
  )
    return false;
  if (!backend.destroy_render_target(*output) || !backend.destroy_render_target(*scene)) return false;
  std::puts("Vulkan sharp_wrap -> EASU readback passed");
  RenderPass sprite_pass{*rt, {{0, 0, 0, 1}}};
  auto&      sprites = sprite_pass.sprites.emplace_back();
  sprites.instances  = {
    {.z = -12, .w = 4, .h = 8},
    {.x = 4, .z = 12, .w = 4, .h = 8}
  };
  if (!backend.submit({{sprite_pass}}) || !backend.readback_rgba(*rt, w, h, pixels)) return false;
  if (
    at(2, 4) != std::array<std::uint8_t, 4>{255, 255, 255, 255}
    || at(6, 4) != std::array<std::uint8_t, 4>{255, 255, 255, 255}
  )
    return false;
  if (!backend.destroy_render_target(*rt) || !backend.wait_for_frame()) return false;
  while (backend.drain_retired_step()) {}
  auto const info = backend.telemetry();
  if (info.device_removed || info.debug_error_count) return false;
  std::puts("Vulkan transformed_quad without depthClamp passed");
  return true;
}

auto main(int argc, char** argv) -> int {
  auto const arguments = engine::platform::normalize_arguments(argc, argv);
  std::span<std::string_view const> const options{arguments};
  if (!sdr_formats()) return 1;
  Modules modules;
  for (auto const entry: fixtures::entries) modules.push_back(fixtures::translate(fixtures::compile(entry)));
  for (auto const& module: modules)
    if (!fx::validate_spirv(module.words)) return 1;
  auto const& sprite  = modules.at(3);
  auto const& present = modules.at(6);
  // SM5 coarse partial derivatives, texture dimensions and explicit LOD.
  for (auto op: {122u, 124u, 61u, 72u})
    if (!std::ranges::contains(sprite.opcodes, op)) return 1;
  if (std::ranges::count(present.opcodes, 72u) < 12) return 1;
  auto missing_control = sprite.words;
  for (std::size_t i = 5; i < missing_control.size(); i += missing_control[i] >> 16u) {
    if ((missing_control[i] & 65535u) == 17 && missing_control[i + 1] == 51) {
      missing_control.erase(missing_control.begin() + i, missing_control.begin() + i + 2);
      break;
    }
  }
  if (fx::validate_spirv(missing_control)) return 1;
  auto const skin = fx::compile(engine::runtime::skin_source());
  if (!skin) return 1;
  modules.push_back(fixtures::translate(skin->techniques.front().passes.front().vertex));
  auto const add_effect = [&](std::string_view source) {
    auto const program = fx::compile(source);
    if (!program) {
      std::print(stderr, "{}\n", program.error().c_str());
      return false;
    }
    for (auto const& technique: program->techniques)
      for (auto const& pass: technique.passes) {
        if (pass.pixel.empty() || !pass.vertex.empty()) return false;
        modules.push_back(fixtures::translate(pass.pixel));
      }
    return true;
  };
  if (!add_effect(fixtures::effect)) return 1;
  for (std::size_t n{1}; n < options.size(); ++n) {
    auto const source = test_files::try_read(options[n]);
    if (!source || !add_effect(*source)) return 1;
  }
  engine::platform::Window window;
  if (!window.open({"Vulkan surface test", 320, 240, false, SDL_WINDOW_VULKAN})) {
    std::print(stderr, "SDL Vulkan window unavailable: {}\n", SDL_GetError());
    return unavailable;
  }
  int    count{};
  auto** windows = SDL_GetWindows(&count);
  auto*  handle  = windows && count == 1 ? windows[0] : nullptr;
  SDL_free(windows);
  if (!handle) return 1;
  constexpr auto required = SDL_WINDOW_HIDDEN | SDL_WINDOW_VULKAN;
  if ((SDL_GetWindowFlags(handle) & required) != required) return 1;
  auto const result = check_surface(handle, modules);
  if (result == unavailable) std::puts("No Vulkan device with graphics and presentation support");
  if (result == 0) {
    using namespace engine::graphics;
    static_assert(VulkanBackend::sdl_window_flags == SDL_WINDOW_VULKAN);
    for (bool tearing: {true, false}) {
      Renderer<VulkanBackend> renderer;
      if (!renderer.initialize(
            {.window      = window.sdl_window(),
             .width              = 320,
             .height             = 240,
             .enable_debug_layer = true,
             .allow_tearing      = tearing,
             .prewarm            = false}
          ))
        return 1;
      RenderFrame frame;
      frame.passes.emplace_back().clear.color = {0.25f, 0.5f, 1, 1};
      for (unsigned i = 0; i < 6; ++i) {
        if (i == 3 && (!SDL_SetWindowSize(handle, 400, 300) || !renderer.resize(400, 300))) return 1;
        if (!renderer.submit(frame) || !renderer.present()) return 1;
      }
      if (!renderer.wait_for_frame()) return 1;
      auto const info = renderer.telemetry();
      if (info.frames_presented != 6 || info.present_p99_ns <= 0 || info.device_removed || info.debug_error_count)
        return 1;
      std::print(
        "Vulkan HWND {} tearing={:d} frames=6 p99={:d} ns\n",
        info.adapter_name.c_str(),
        tearing,
        static_cast<long long>(info.present_p99_ns)
      );
      if (!SDL_SetWindowSize(handle, 320, 240)) return 1;
    }
    if (!transformed_quad_without_depth_clamp()) return 1;
  }
  if (result == 1) std::fputs("Vulkan surface check failed\n", stderr);
  return result;
}
