// Draws on the graphics card with Vulkan 1.3. No window: pictures are read back or, later, shown by whoever owns one.
//
// Work is collected in one command buffer and handed over when somebody needs the result or a buffer is full.
// Vertices, uniforms and indices of every draw are copied into one large buffer, because the game reuses its memory as
// soon as a command is written down. Shaders find them through a small table: see latte_spirv.h.
// SPDX-License-Identifier: GPL-3.0-or-later
#define VK_NO_PROTOTYPES
#include "../../third_party/vulkan/vulkan_core.h"
#include "vulkan_draw.h"
#include "latte_spirv.h"
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace gfx {
namespace {
#define S4_VK_INSTANCE(X) X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties) X(vkGetPhysicalDeviceFeatures2) \
  X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkGetPhysicalDeviceMemoryProperties) X(vkGetPhysicalDeviceFormatProperties) X(vkCreateDevice) X(vkGetDeviceProcAddr)
#define S4_VK_DEVICE(X) X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkDeviceWaitIdle) X(vkQueueSubmit) X(vkCreateFence) X(vkDestroyFence) X(vkWaitForFences) X(vkResetFences) \
  X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkAllocateCommandBuffers) X(vkResetCommandPool) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) \
  X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) X(vkBindBufferMemory) X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements) X(vkBindImageMemory) \
  X(vkAllocateMemory) X(vkFreeMemory) X(vkMapMemory) X(vkCreateImageView) X(vkDestroyImageView) X(vkCreateSampler) X(vkDestroySampler) X(vkCreateShaderModule) X(vkDestroyShaderModule) \
  X(vkCreateDescriptorSetLayout) X(vkDestroyDescriptorSetLayout) X(vkCreateDescriptorPool) X(vkDestroyDescriptorPool) X(vkResetDescriptorPool) X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) \
  X(vkCreatePipelineLayout) X(vkDestroyPipelineLayout) X(vkCreateGraphicsPipelines) X(vkDestroyPipeline) \
  X(vkCmdPipelineBarrier) X(vkCmdCopyBufferToImage) X(vkCmdCopyImageToBuffer) X(vkCmdBeginRendering) X(vkCmdEndRendering) X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) \
  X(vkCmdPushConstants) X(vkCmdSetViewport) X(vkCmdSetScissor) X(vkCmdSetBlendConstants) X(vkCmdSetStencilReference) X(vkCmdSetStencilCompareMask) X(vkCmdSetStencilWriteMask) \
  X(vkCmdBindIndexBuffer) X(vkCmdDrawIndexed)

uint64_t mix(uint64_t h, const void* data, size_t n) {
  const auto* p = static_cast<const uint8_t*>(data);
  for (; n >= 8; p += 8, n -= 8) { uint64_t v; std::memcpy(&v, p, 8); h = (h ^ v) * 0x9E3779B97F4A7C15ull; h ^= h >> 32; }
  for (; n; ++p, --n) h = (h ^ *p) * 0x100000001B3ull;
  return h;
}
}  // namespace

class VulkanDraw final : public Card {
public:
  bool check_shaders = false;
  ~VulkanDraw() override { close(); }

  bool open(std::string& why) {
    if (!load(why)) return false;
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo = &app;
    if (create_instance_(&info, nullptr, &instance_) != VK_SUCCESS) { why = "Vulkan 1.3 could not be started"; return false; }
#define X(name) if (!(name = (PFN_##name)get_instance_(instance_, #name))) { why = "missing " #name; return false; }
    S4_VK_INSTANCE(X)
#undef X
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(instance_, &n, nullptr);
    std::vector<VkPhysicalDevice> cards(n);
    vkEnumeratePhysicalDevices(instance_, &n, cards.data());
    int best = -1;
    for (const auto c : cards) {
      VkPhysicalDeviceProperties p;
      vkGetPhysicalDeviceProperties(c, &p);
      const int score = p.apiVersion < VK_API_VERSION_1_3 ? -1 : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 1;
      if (score > best) { best = score; physical_ = c; limits_ = p.limits; name_ = p.deviceName; }
    }
    if (best < 0) { why = "no graphics card with Vulkan 1.3"; return false; }
    VkPhysicalDeviceVulkan13Features have13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceVulkan12Features have12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &have13};
    VkPhysicalDeviceFeatures2 have{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &have12};
    vkGetPhysicalDeviceFeatures2(physical_, &have);
    if (!have13.dynamicRendering || !have.features.textureCompressionBC || !have.features.depthClamp || !have.features.independentBlend) { why = "the graphics card lacks a needed feature"; return false; }
    VkPhysicalDeviceVulkan13Features want13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    want13.dynamicRendering = VK_TRUE;
    VkPhysicalDeviceVulkan12Features want12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &want13};
    want12.samplerMirrorClampToEdge = have12.samplerMirrorClampToEdge;
    VkPhysicalDeviceFeatures2 want{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &want12};
    want.features.textureCompressionBC = want.features.depthClamp = want.features.independentBlend = VK_TRUE;
    want.features.robustBufferAccess = have.features.robustBufferAccess;
    want.features.samplerAnisotropy = anisotropy_ = have.features.samplerAnisotropy;
    mirror_once_ = have12.samplerMirrorClampToEdge;

    vkGetPhysicalDeviceQueueFamilyProperties(physical_, &n, nullptr);
    std::vector<VkQueueFamilyProperties> families(n);
    vkGetPhysicalDeviceQueueFamilyProperties(physical_, &n, families.data());
    family_ = 0;
    while (family_ < n && !(families[family_].queueFlags & VK_QUEUE_GRAPHICS_BIT)) ++family_;
    if (family_ == n) { why = "the graphics card cannot draw"; return false; }
    const float priority = 1;
    VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queue.queueFamilyIndex = family_; queue.queueCount = 1; queue.pQueuePriorities = &priority;
    VkDeviceCreateInfo device{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &want};
    device.queueCreateInfoCount = 1; device.pQueueCreateInfos = &queue;
    if (vkCreateDevice(physical_, &device, nullptr, &device_) != VK_SUCCESS) { why = "the graphics card could not be opened"; return false; }
#define X(name) if (!(name = (PFN_##name)vkGetDeviceProcAddr(device_, #name))) { why = "missing " #name; return false; }
    S4_VK_DEVICE(X)
#undef X
    vkGetDeviceQueue(device_, family_, 0, &queue_);
    vkGetPhysicalDeviceMemoryProperties(physical_, &memory_);
    d24_ = usable(VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT);

    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool.queueFamilyIndex = family_;
    VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    std::vector<VkDescriptorSetLayoutBinding> bindings(1 + DrawPacket::sampler_slots);
    for (uint32_t i = 0; i < bindings.size(); ++i)
      bindings[i] = {i, i ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, i ? VkShaderStageFlags(VK_SHADER_STAGE_FRAGMENT_BIT) : VkShaderStageFlags(VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT), nullptr};
    VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    layout.bindingCount = (uint32_t)bindings.size(); layout.pBindings = bindings.data();
    const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, sets}, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, sets * DrawPacket::sampler_slots}};
    VkDescriptorPoolCreateInfo descriptors{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    descriptors.maxSets = sets; descriptors.poolSizeCount = 2; descriptors.pPoolSizes = sizes;
    if (vkCreateCommandPool(device_, &pool, nullptr, &commands_) || vkCreateFence(device_, &fence, nullptr, &fence_) ||
        vkCreateDescriptorSetLayout(device_, &layout, nullptr, &set_layout_) || vkCreateDescriptorPool(device_, &descriptors, nullptr, &descriptors_)) { why = "Vulkan ran out of memory"; return false; }
    const VkPushConstantRange push{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4};
    VkPipelineLayoutCreateInfo pipe{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pipe.setLayoutCount = 1; pipe.pSetLayouts = &set_layout_; pipe.pushConstantRangeCount = 1; pipe.pPushConstantRanges = &push;
    VkCommandBufferAllocateInfo buffer{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    buffer.commandPool = commands_; buffer.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; buffer.commandBufferCount = 1;
    ring_size_ = std::min<uint64_t>(64u << 20, limits_.maxStorageBufferRange);
    if (vkCreatePipelineLayout(device_, &pipe, nullptr, &layout_) || vkAllocateCommandBuffers(device_, &buffer, &command_) ||
        !make_buffer(ring_, ring_size_, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT)) { why = "Vulkan ran out of memory"; return false; }
    // Pixels for textures the shader names but the game never set would be a mistake: there is no stand-in picture.
    fault_ = name_.c_str();
    return begin() || (why = "Vulkan could not start recording", false);
  }

  const char* fault() const override { return fault_; }

  bool draw(const DrawPacket& packet, const CardDraw& to) override {
    const auto& b = packet.bindings;
    const auto& d = packet.draw;
    if (b.mode > 1 || b.special) return fail("unsupported raster state");
    if (b.inherited) for (unsigned op : {ALPHA_TEST, ALPHA_TO_MASK, DEPTH_STENCIL, POLYGON, CHANNEL_MASKS, CLIP}) if (!b.written[op]) return fail("state left from another context");
    if (b.polygon >> 3 & 3) return fail("polygons drawn as points or lines");
    if (b.polygon >> 11 & 7) return fail("polygon offset");

    // Shaders
    latte::PixelInputs inputs;
    if (!link(packet, inputs)) return false;
    unsigned wanted = 0;
    for (unsigned i = 0; i < 8; ++i) if (to.color[i]) wanted |= 1u << i;
    if ((b.color_control & 2) && wanted & ~1u) return fail("one shader color for several targets");
    if (wanted && (b.color_control >> 16 & 255) != 0xCC) return fail("unsupported logic operation");
    const unsigned alpha = b.alpha_test & 8 ? b.alpha_test & 7 : 8;
    const Shader *vertex = shader(packet, 0, inputs, 0, 8), *pixel = vertex ? shader(packet, 1, inputs, wanted, alpha) : nullptr;
    if (!vertex || !pixel) return false;

    // Indices, always as separate triangles with the first corner first
    if (!triangles(packet)) return false;
    if (indices_.empty()) return true;

    // Textures. The samplers check views and layouts the same way as for drawing on the CPU.
    std::array<VkDescriptorImageInfo, DrawPacket::sampler_slots> views{};
    std::array<Image*, DrawPacket::sampler_slots> sampled{};
    for (unsigned i = 0; i < DrawPacket::sampler_slots; ++i) if (pixel->from.textures[i]) {
      if (!texture(packet, i, pixel->from.samplers[i], pixel->from.compared[i], to, views[i], sampled[i])) return false;
    }

    // Targets
    std::array<Image*, 8> color{};
    Image* depth = nullptr;
    uint32_t width = ~0u, height = ~0u;
    for (unsigned i = 0; i < 8; ++i) if (to.color[i]) {
      if (!(color[i] = target(*to.color[i]))) return false;
      width = std::min(width, color[i]->width); height = std::min(height, color[i]->height);
    }
    if (to.depth) {
      if ((b.depth_control & 1) && !to.depth->pixels.has_stencil()) return fail("no stencil in the depth target");
      if (!(depth = target(*to.depth))) return false;
      width = std::min(width, depth->width); height = std::min(height, depth->height);
    }
    // Data. After the pictures, because sending those can empty the buffer.
    const size_t estimate = need(packet, *vertex, *pixel);
    if (estimate > ring_size_) return fail("a draw with too much data");
    if ((used_ + estimate > ring_size_ || sets_used_ == sets) && !flush()) return false;
    uint32_t base = 0;
    if (!upload(packet, *vertex, *pixel, *to.memory, base)) return false;
    const uint32_t first = place(indices_.data(), indices_.size() * 4);

    const VkPipeline pipeline = make_pipeline(packet, *vertex, *pixel, to, color, depth);
    if (!pipeline) return false;

    // Pictures drawn since the last barrier are finished before they are read
    bool wait = false;
    for (auto* s : sampled) if (s && s->drawn) wait = true;
    const bool same = drawing_ && !to.clear_mask && !wait && !stale_ && color == attached_ && to.srgb == attached_srgb_ && depth == attached_depth_;
    if (!same) {
      end_drawing();
      barrier();
      VkRenderingAttachmentInfo at[8], z{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
      uint32_t count = 0;
      for (unsigned i = 0; i < 8; ++i) {
        at[i] = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        if (!color[i]) continue;
        at[i].imageView = to.srgb[i] ? color[i]->srgb : color[i]->view; at[i].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        at[i].loadOp = (to.clear_mask >> i & 1) ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        at[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        count = i + 1;
      }
      VkRenderingInfo r{VK_STRUCTURE_TYPE_RENDERING_INFO};
      r.renderArea.extent = {width, height}; r.layerCount = 1; r.colorAttachmentCount = count; r.pColorAttachments = at;
      if (depth) {
        z.imageView = depth->view; z.imageLayout = VK_IMAGE_LAYOUT_GENERAL; z.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; z.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        r.pDepthAttachment = &z;
        if (to.depth->pixels.has_stencil()) r.pStencilAttachment = &z;
      }
      vkCmdBeginRendering(command_, &r);
      drawing_ = true; attached_ = color; attached_depth_ = depth; attached_srgb_ = to.srgb;
    }

    VkDescriptorSet set;
    if (!describe(*pixel, views, set)) return false;
    vkCmdBindPipeline(command_, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdBindDescriptorSets(command_, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &set, 0, nullptr);
    vkCmdPushConstants(command_, layout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4, &base);
    if (!dynamic(packet, width, height)) return true;                 // nothing inside the scissor
    vkCmdBindIndexBuffer(command_, ring_.buffer, first, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(command_, (uint32_t)indices_.size(), d.instances, 0, 0, 0);
    for (auto* c : color) if (c) c->drawn = true;
    if (depth) depth->drawn = true;
    ++draws_;
    return true;
  }

  bool read(ColorSurface& c) override {
    auto* image = find(c.card.id);
    if (!image) return fail("a picture is no longer on the graphics card");
    const unsigned each = color::bytes(c.s.format);
    const uint8_t* p = fetch(*image, VK_IMAGE_ASPECT_COLOR_BIT, each);
    if (!p) return false;
    for (size_t i = 0; i < c.pixels.size(); ++i) { uint64_t v = 0; std::memcpy(&v, p + i * each, each); c.pixels[i] = v; }
    return true;
  }
  bool read(DepthSurface& d) override {
    auto* image = find(d.card.id);
    if (!image) return fail("a depth buffer is no longer on the graphics card");
    auto& to = d.pixels;
    const size_t n = size_t(to.width) * to.height;
    const uint8_t* p = fetch(*image, VK_IMAGE_ASPECT_DEPTH_BIT, to.kind == 1 ? 2 : 4);
    if (!p) return false;
    to.depth.resize(n);
    for (size_t i = 0; i < n; ++i) {
      uint32_t v = 0;
      std::memcpy(&v, p + i * (to.kind == 1 ? 2 : 4), to.kind == 1 ? 2 : 4);
      if (to.kind == 3) v = d24_ ? v & 0xFFFFFF : to.encode(std::bit_cast<float>(v));
      to.depth[i] = v;
    }
    if (to.has_stencil() && !to.stencil.empty()) {
      if (!(p = fetch(*image, VK_IMAGE_ASPECT_STENCIL_BIT, 1))) return false;
      std::memcpy(to.stencil.data(), p, n);
    }
    return true;
  }
  void drop(uint64_t id) override {
    const auto it = targets_.find(id);
    if (it == targets_.end()) return;
    retired_.push_back(std::move(it->second));                       // the card may still be drawing to it
    targets_.erase(it);
  }

private:
  static constexpr uint32_t sets = 4096;
#define X(name) PFN_##name name = nullptr;
  S4_VK_INSTANCE(X) S4_VK_DEVICE(X)
#undef X
  struct Buffer { VkBuffer buffer = VK_NULL_HANDLE; VkDeviceMemory memory = VK_NULL_HANDLE; uint8_t* data = nullptr; uint64_t size = 0; };
  struct Image {
    VkImage image = VK_NULL_HANDLE; VkDeviceMemory memory = VK_NULL_HANDLE; VkImageView view = VK_NULL_HANDLE, srgb = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED; VkImageAspectFlags aspects = 0;
    uint32_t width = 0, height = 0, levels = 1;
    bool drawn = false;                          // drawn to since the last barrier
    uint64_t used = 0;
    std::map<uint32_t, VkImageView> views;       // other channel orders
  };
  struct Shader { latte::Translation from; VkShaderModule module = VK_NULL_HANDLE; uint64_t id = 0; };

  void* library_ = nullptr;
  PFN_vkGetInstanceProcAddr get_instance_ = nullptr;
  PFN_vkCreateInstance create_instance_ = nullptr;
  VkInstance instance_ = VK_NULL_HANDLE;
  VkPhysicalDevice physical_ = VK_NULL_HANDLE;
  VkDevice device_ = VK_NULL_HANDLE;
  VkPhysicalDeviceLimits limits_{};
  VkPhysicalDeviceMemoryProperties memory_{};
  uint32_t family_ = 0;
  VkQueue queue_ = VK_NULL_HANDLE;
  VkCommandPool commands_ = VK_NULL_HANDLE;
  VkCommandBuffer command_ = VK_NULL_HANDLE;
  VkFence fence_ = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
  VkDescriptorPool descriptors_ = VK_NULL_HANDLE;
  VkPipelineLayout layout_ = VK_NULL_HANDLE;
  bool anisotropy_ = false, mirror_once_ = false, d24_ = false;
  std::string name_, text_;
  const char* fault_ = "";
  Buffer ring_, back_;                           // back: pictures on their way from the card
  uint64_t ring_size_ = 0, used_ = 0, next_id_ = 1, clock_ = 0, draws_ = 0;
  uint32_t sets_used_ = 0;
  bool drawing_ = false, stale_ = false;          // stale: something was copied into a picture since rendering began
  std::array<Image*, 8> attached_{};
  std::array<bool, 8> attached_srgb_{};
  Image* attached_depth_ = nullptr;
  std::map<uint64_t, Image> targets_, textures_;
  std::vector<Image> retired_;
  std::map<uint64_t, Shader> shaders_;
  std::map<uint64_t, VkPipeline> pipelines_;
  std::map<uint64_t, VkSampler> samplers_;
  std::vector<uint32_t> indices_;
  std::vector<uint8_t> scratch_;

  bool fail(const char* why) { fault_ = why; return false; }

  bool load(std::string& why) {
#ifdef _WIN32
    library_ = (void*)LoadLibraryA("vulkan-1.dll");
    if (library_) get_instance_ = (PFN_vkGetInstanceProcAddr)(void*)GetProcAddress((HMODULE)library_, "vkGetInstanceProcAddr");
#else
    for (const char* name : {"libvulkan.so.1", "libvulkan.so", "libvulkan.1.dylib", "libMoltenVK.dylib"}) if (!library_) library_ = dlopen(name, RTLD_NOW | RTLD_LOCAL);
    if (library_) get_instance_ = (PFN_vkGetInstanceProcAddr)dlsym(library_, "vkGetInstanceProcAddr");
#endif
    if (get_instance_) create_instance_ = (PFN_vkCreateInstance)get_instance_(nullptr, "vkCreateInstance");
    if (!create_instance_) why = "Vulkan is not installed";
    return create_instance_ != nullptr;
  }
  bool usable(VkFormat f, VkFormatFeatureFlags what) const {
    VkFormatProperties p;
    vkGetPhysicalDeviceFormatProperties(physical_, f, &p);
    return (p.optimalTilingFeatures & what) == what;
  }
  void close() {
    if (device_) {
      vkDeviceWaitIdle(device_);
      for (auto& [id, i] : targets_) destroy(i);
      for (auto& [id, i] : textures_) destroy(i);
      for (auto& i : retired_) destroy(i);
      for (auto& [id, s] : shaders_) vkDestroyShaderModule(device_, s.module, nullptr);
      for (auto& [id, p] : pipelines_) vkDestroyPipeline(device_, p, nullptr);
      for (auto& [id, s] : samplers_) vkDestroySampler(device_, s, nullptr);
      for (auto* b : {&ring_, &back_}) { vkDestroyBuffer(device_, b->buffer, nullptr); vkFreeMemory(device_, b->memory, nullptr); }
      vkDestroyPipelineLayout(device_, layout_, nullptr); vkDestroyDescriptorPool(device_, descriptors_, nullptr); vkDestroyDescriptorSetLayout(device_, set_layout_, nullptr);
      vkDestroyFence(device_, fence_, nullptr); vkDestroyCommandPool(device_, commands_, nullptr);
      vkDestroyDevice(device_, nullptr);
      device_ = VK_NULL_HANDLE;
    }
    if (instance_ && vkDestroyInstance) vkDestroyInstance(instance_, nullptr);
    instance_ = VK_NULL_HANDLE;
  }

  // ---- memory and commands ----
  bool allocate(const VkMemoryRequirements& r, VkMemoryPropertyFlags must, VkMemoryPropertyFlags better, VkDeviceMemory& out) {
    for (const auto flags : {must | better, must}) for (uint32_t i = 0; i < memory_.memoryTypeCount; ++i) {
      if (!(r.memoryTypeBits >> i & 1) || (memory_.memoryTypes[i].propertyFlags & flags) != flags) continue;
      VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
      a.allocationSize = r.size; a.memoryTypeIndex = i;
      if (vkAllocateMemory(device_, &a, nullptr, &out) == VK_SUCCESS) return true;
    }
    return fail("the graphics card is out of memory");
  }
  bool make_buffer(Buffer& b, uint64_t size, VkBufferUsageFlags usage) {
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = size; info.usage = usage;
    if (vkCreateBuffer(device_, &info, nullptr, &b.buffer)) return fail("the graphics card is out of memory");
    VkMemoryRequirements r;
    vkGetBufferMemoryRequirements(device_, b.buffer, &r);
    b.size = size;
    return allocate(r, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, VK_MEMORY_PROPERTY_HOST_CACHED_BIT, b.memory) &&
           !vkBindBufferMemory(device_, b.buffer, b.memory, 0) && !vkMapMemory(device_, b.memory, 0, VK_WHOLE_SIZE, 0, (void**)&b.data);
  }
  bool begin() {
    VkCommandBufferBeginInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    return vkBeginCommandBuffer(command_, &info) == VK_SUCCESS;
  }
  // Everything written before is finished and visible to everything after. Pictures always stay in the general layout.
  void barrier() {
    VkMemoryBarrier m{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    m.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT; m.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    vkCmdPipelineBarrier(command_, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &m, 0, nullptr, 0, nullptr);
    for (auto& [id, i] : targets_) i.drawn = false;
    stale_ = false;
  }
  void end_drawing() { if (drawing_) vkCmdEndRendering(command_); drawing_ = false; }
  bool flush() {
    end_drawing();
    barrier();
    VkSubmitInfo info{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    info.commandBufferCount = 1; info.pCommandBuffers = &command_;
    if (vkEndCommandBuffer(command_) || vkQueueSubmit(queue_, 1, &info, fence_) || vkWaitForFences(device_, 1, &fence_, VK_TRUE, UINT64_MAX)) return fail("the graphics card stopped answering");
    vkResetFences(device_, 1, &fence_);
    vkResetCommandPool(device_, commands_, 0);
    vkResetDescriptorPool(device_, descriptors_, 0);
    used_ = 0; sets_used_ = 0;
    for (auto& i : retired_) destroy(i);
    retired_.clear();
    ++clock_;
    // A changing full-size texture can consume gigabytes before 2000 entries.
    // The submission fence has completed. Keep recently reused images.
    if (textures_.size() > 96) std::erase_if(textures_, [&](auto& t) {
      if (t.second.used + 4 > clock_) return false;
      destroy(t.second);
      return true;
    });
    return begin() || fail("the graphics card stopped answering");
  }
  uint32_t place(const void* data, size_t bytes, size_t align = 4) {
    used_ = (used_ + align - 1) / align * align;
    const uint32_t at = (uint32_t)used_;
    std::memcpy(ring_.data + at, data, bytes);
    used_ += bytes;
    return at;
  }

  // ---- pictures ----
  void destroy(Image& i) {
    for (auto& [order, v] : i.views) vkDestroyImageView(device_, v, nullptr);
    vkDestroyImageView(device_, i.srgb, nullptr); vkDestroyImageView(device_, i.view, nullptr);
    vkDestroyImage(device_, i.image, nullptr); vkFreeMemory(device_, i.memory, nullptr);
    i = {};
  }
  VkImageView view_of(const Image& i, VkFormat format, VkImageAspectFlags aspects, VkComponentMapping order = {}) {
    VkImageViewCreateInfo v{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    v.image = i.image; v.viewType = VK_IMAGE_VIEW_TYPE_2D; v.format = format; v.components = order; v.subresourceRange = {aspects, 0, i.levels, 0, 1};
    VkImageView out = VK_NULL_HANDLE;
    vkCreateImageView(device_, &v, nullptr, &out);
    return out;
  }
  static VkFormat format_of(unsigned f) {
    switch (f) {
      case color::R8: return VK_FORMAT_R8_UNORM;
      case color::R16: return VK_FORMAT_R16_UNORM;
      case color::R16F: return VK_FORMAT_R16_SFLOAT;
      case color::RG8: return VK_FORMAT_R8G8_UNORM;
      case color::R32F: return VK_FORMAT_R32_SFLOAT;
      case color::RG16: return VK_FORMAT_R16G16_UNORM;
      case color::RG16F: return VK_FORMAT_R16G16_SFLOAT;
      case color::R11G11B10F: return VK_FORMAT_B10G11R11_UFLOAT_PACK32;
      case color::RGB10A2: return VK_FORMAT_A2B10G10R10_UNORM_PACK32;
      case color::RGBA8: return VK_FORMAT_R8G8B8A8_UNORM;
      case color::RG32F: return VK_FORMAT_R32G32_SFLOAT;
      case color::RGBA16: return VK_FORMAT_R16G16B16A16_UNORM;
      case color::RGBA16F: return VK_FORMAT_R16G16B16A16_SFLOAT;
      case 0x31: return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
      case 0x32: return VK_FORMAT_BC2_UNORM_BLOCK;
      case 0x33: return VK_FORMAT_BC3_UNORM_BLOCK;
      case 0x34: return VK_FORMAT_BC4_UNORM_BLOCK;
      case 0x35: return VK_FORMAT_BC5_UNORM_BLOCK;
      default: return VK_FORMAT_UNDEFINED;
    }
  }
  static VkFormat srgb_of(VkFormat f) {
    switch (f) {
      case VK_FORMAT_R8G8B8A8_UNORM: return VK_FORMAT_R8G8B8A8_SRGB;
      case VK_FORMAT_BC1_RGBA_UNORM_BLOCK: return VK_FORMAT_BC1_RGBA_SRGB_BLOCK;
      case VK_FORMAT_BC2_UNORM_BLOCK: return VK_FORMAT_BC2_SRGB_BLOCK;
      case VK_FORMAT_BC3_UNORM_BLOCK: return VK_FORMAT_BC3_SRGB_BLOCK;
      default: return VK_FORMAT_UNDEFINED;
    }
  }
  bool make_image(Image& i, uint32_t width, uint32_t height, uint32_t levels, VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspects) {
    if (width > limits_.maxImageDimension2D || height > limits_.maxImageDimension2D) return fail("a picture too large for the graphics card");
    const VkFormat other = aspects == VK_IMAGE_ASPECT_COLOR_BIT ? srgb_of(format) : VK_FORMAT_UNDEFINED;
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.flags = other ? VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT : 0;
    info.imageType = VK_IMAGE_TYPE_2D; info.format = format; info.extent = {width, height, 1}; info.mipLevels = levels; info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT; info.tiling = VK_IMAGE_TILING_OPTIMAL; info.usage = usage; info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(device_, &info, nullptr, &i.image)) return fail("the graphics card is out of memory");
    VkMemoryRequirements r;
    vkGetImageMemoryRequirements(device_, i.image, &r);
    if (!allocate(r, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, i.memory) || vkBindImageMemory(device_, i.image, i.memory, 0)) return fail("the graphics card is out of memory");
    i.format = format; i.aspects = aspects; i.width = width; i.height = height; i.levels = levels;
    i.view = view_of(i, format, aspects);
    if (other) i.srgb = view_of(i, other, aspects);
    if (!i.view || (other && !i.srgb)) return fail("the graphics card is out of memory");
    end_drawing();
    VkImageMemoryBarrier m{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    m.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    m.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED; m.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    m.srcQueueFamilyIndex = m.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED; m.image = i.image; m.subresourceRange = {aspects, 0, levels, 0, 1};
    vkCmdPipelineBarrier(command_, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &m);
    return true;
  }
  // Rows of pixels or blocks into one level or aspect. The bytes go through the large buffer.
  uint8_t* into(size_t bytes, uint32_t& at) {
    used_ = (used_ + 15) & ~uint64_t(15);
    if (used_ + bytes > ring_size_) return nullptr;
    at = (uint32_t)used_;
    used_ += bytes;
    return ring_.data + at;
  }
  bool room(size_t bytes) { return bytes + 64 > ring_size_ ? fail("a picture too large to send") : used_ + bytes + 64 <= ring_size_ || flush(); }
  void copy_in(Image& i, uint32_t at, uint32_t row, uint32_t level, VkImageAspectFlags aspect, uint32_t width, uint32_t height) {
    end_drawing();
    barrier();
    VkBufferImageCopy c{};
    c.bufferOffset = at; c.bufferRowLength = row; c.imageSubresource = {aspect, level, 0, 1}; c.imageExtent = {width, height, 1};
    vkCmdCopyBufferToImage(command_, ring_.buffer, i.image, VK_IMAGE_LAYOUT_GENERAL, 1, &c);
    stale_ = true;
  }
  const uint8_t* fetch(Image& i, VkImageAspectFlags aspect, unsigned each) {
    const uint64_t bytes = uint64_t(i.width) * i.height * each;
    if (back_.size < bytes) {
      vkDestroyBuffer(device_, back_.buffer, nullptr); vkFreeMemory(device_, back_.memory, nullptr);
      back_ = {};
      if (!make_buffer(back_, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT)) return nullptr;
    }
    end_drawing();
    barrier();
    VkBufferImageCopy c{};
    c.imageSubresource = {aspect, 0, 0, 1}; c.imageExtent = {i.width, i.height, 1};
    vkCmdCopyImageToBuffer(command_, i.image, VK_IMAGE_LAYOUT_GENERAL, back_.buffer, 1, &c);
    return flush() ? back_.data : nullptr;
  }
  Image* find(uint64_t id) { const auto it = targets_.find(id); return it == targets_.end() ? nullptr : &it->second; }
  Image* target(ColorSurface& c) {
    auto* i = find(c.card.id);
    if (!i) {
      const VkFormat format = format_of(c.s.format);
      if (!usable(format, VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT)) { fail("color format this graphics card cannot draw to"); return nullptr; }
      c.card.id = next_id_++; c.card.stale = true;
      i = &targets_[c.card.id];
      if (!make_image(*i, c.s.pitch, c.s.rows, 1, format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT)) return nullptr;
    }
    if (c.card.stale && !c.card.newer) {
      const unsigned each = color::bytes(c.s.format);
      uint32_t at = 0;
      if (!room(c.pixels.size() * each)) return nullptr;
      auto* p = into(c.pixels.size() * each, at);
      for (size_t k = 0; k < c.pixels.size(); ++k) std::memcpy(p + k * each, &c.pixels[k], each);
      copy_in(*i, at, 0, 0, VK_IMAGE_ASPECT_COLOR_BIT, i->width, i->height);
      c.card.stale = false;
    }
    return i;
  }
  Image* target(DepthSurface& d) {
    auto& from = d.pixels;
    if (from.depth.size() != size_t(from.width) * from.height) { fail("no matching depth target"); return nullptr; }
    auto* i = find(d.card.id);
    const bool stencil = from.has_stencil();
    if (!i) {
      const VkFormat format = from.kind == 1 ? VK_FORMAT_D16_UNORM : from.kind == 6 ? VK_FORMAT_D32_SFLOAT : from.kind == 3 && d24_ ? VK_FORMAT_D24_UNORM_S8_UINT : VK_FORMAT_D32_SFLOAT_S8_UINT;
      d.card.id = next_id_++; d.card.stale = true;
      i = &targets_[d.card.id];
      if (!make_image(*i, from.width, from.height, 1, format, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                      VK_IMAGE_ASPECT_DEPTH_BIT | (stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0u))) return nullptr;
    }
    if (d.card.stale && !d.card.newer) {
      const size_t n = from.depth.size(), each = from.kind == 1 ? 2 : 4;
      uint32_t at = 0, marks = 0;
      if (!room(n * each + n + 64)) return nullptr;
      auto* p = into(n * each, at);
      for (size_t k = 0; k < n; ++k) {
        uint32_t v = from.depth[k];
        if (from.kind == 3 && !d24_) v = std::bit_cast<uint32_t>(float(v / 16777215.0));
        std::memcpy(p + k * each, &v, each);
      }
      copy_in(*i, at, 0, 0, VK_IMAGE_ASPECT_DEPTH_BIT, i->width, i->height);
      if (stencil && !from.stencil.empty()) { std::memcpy(into(n, marks), from.stencil.data(), n); copy_in(*i, marks, 0, 0, VK_IMAGE_ASPECT_STENCIL_BIT, i->width, i->height); }
      d.card.stale = false;
    }
    return i;
  }

  bool texture(const DrawPacket& packet, unsigned slot, unsigned sampler, bool compared, const CardDraw& to, VkDescriptorImageInfo& out, Image*& drawn) {
    latte::Sampler s;
    if (!s.prepare(packet.bindings.stages[1], slot, sampler, *to.textures, to.memory, to.preview)) return fail(s.fault);
    const auto& top = s.levels_[0];
    const VkFormat format = compared && s.format_ == color::R32F ? VK_FORMAT_D32_SFLOAT : compared && s.format_ == color::R16 ? VK_FORMAT_D16_UNORM : format_of(s.format_);
    if (!format || (compared && !(format == VK_FORMAT_D32_SFLOAT || format == VK_FORMAT_D16_UNORM))) return fail("depth comparison with this format");
    Image* image = nullptr;
    if (s.count_ == 1 && top.id && !compared) {
      // A surface that was drawn. The picture on the card has the padding of its rows, so it only fits when there is none.
      auto& c = (*to.surfaces)[top.id - 1];
      if (c.s.pitch == top.width && c.s.rows == top.height) {
        if (!(image = target(c))) return false;
        drawn = image;
      } else if (!crop(c, top.width, top.height, image)) return false;
    } else {
      for (unsigned m = 0; m < s.count_; ++m) if (s.levels_[m].id) return fail("a drawn surface as one of several mipmaps");
      if (!upload_texture(s, format, compared, image)) return false;
    }
    image->used = clock_;
    out.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    out.sampler = sampler_of(s, compared);
    const uint32_t order = s.srgb_ | s.channels_[0] << 1 | s.channels_[1] << 4 | s.channels_[2] << 7 | s.channels_[3] << 10;
    if (compared) { out.imageView = image->view; return out.sampler != VK_NULL_HANDLE; }
    auto& view = image->views[order];
    if (!view) {
      static constexpr VkComponentSwizzle names[] = {VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_G, VK_COMPONENT_SWIZZLE_B, VK_COMPONENT_SWIZZLE_A, VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ONE};
      view = view_of(*image, s.srgb_ ? srgb_of(image->format) : image->format, VK_IMAGE_ASPECT_COLOR_BIT, {names[s.channels_[0]], names[s.channels_[1]], names[s.channels_[2]], names[s.channels_[3]]});
    }
    out.imageView = view;
    return (view && out.sampler) || fail("the graphics card is out of memory");
  }
  // The visible part of a drawn surface as a picture of its own.
  bool crop(ColorSurface& c, uint32_t width, uint32_t height, Image*& image) {
    auto* from = target(c);
    if (!from) return false;
    const uint64_t size[] = {c.card.id, width, height};
    image = &textures_[mix(1, size, sizeof size)];
    if (!image->image && !make_image(*image, width, height, 1, from->format, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT)) return false;
    // Through the large buffer: there and back, in order
    const unsigned each = color::bytes(c.s.format);
    uint32_t at = 0;
    if (!room(size_t(width) * height * each) || !into(size_t(width) * height * each, at)) return fail("a picture too large to send");
    end_drawing();
    barrier();
    VkBufferImageCopy copy{};
    copy.bufferOffset = at; copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; copy.imageExtent = {width, height, 1};
    vkCmdCopyImageToBuffer(command_, from->image, VK_IMAGE_LAYOUT_GENERAL, ring_.buffer, 1, &copy);
    copy_in(*image, at, 0, 0, VK_IMAGE_ASPECT_COLOR_BIT, width, height);
    return true;
  }
  bool upload_texture(const latte::Sampler& s, VkFormat format, bool compared, Image*& image) {
    const bool blocks = surface::compressed(s.format_);
    uint64_t key = mix(2 + compared, &s.format_, sizeof s.format_);
    size_t total = 0;
    for (unsigned m = 0; m < s.count_; ++m) {
      const auto& l = s.levels_[m];
      const uint32_t shape[] = {l.width, l.height, l.slice.pitch, l.slice.rows, l.slice.mode, l.slice.swizzle, l.slice.depth};
      key = mix(mix(key, shape, sizeof shape), l.bytes, l.slice.size());
      total += size_t(l.slice.pitch) * l.slice.rows * l.slice.bytes + 16;
    }
    auto& t = textures_[key];
    image = &t;
    if (t.image) return true;
    const uint32_t width = s.levels_[0].width, height = s.levels_[0].height;
    if (!usable(format, VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) return fail("texture format this graphics card cannot read");
    // The number of levels must fit the size. The game may name more than that; the rest repeat the smallest.
    const uint32_t levels = std::min<uint32_t>(s.count_, (uint32_t)std::bit_width(std::max(width, height)));
    if (!room(total) || !make_image(t, width, height, levels, format, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, compared ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT)) return false;
    for (unsigned m = 0; m < levels; ++m) {
      const auto& l = s.levels_[m];
      const unsigned block = blocks ? 4 : 1, columns = (l.width + block - 1) / block, rows = (l.height + block - 1) / block, each = l.slice.bytes;
      uint32_t at = 0;
      auto* p = into(size_t(columns) * rows * each, at);
      if (!p) return fail("a picture too large to send");
      const aperture::Addressing layout(l.slice);
      for (unsigned y = 0; y < rows; ++y) for (unsigned x = 0; x < columns; ++x) std::memcpy(p + (size_t(y) * columns + x) * each, l.bytes + layout.offset(x, y), each);
      copy_in(t, at, 0, m, t.aspects, std::max(width >> m, 1u), std::max(height >> m, 1u));
    }
    return true;
  }
  VkSampler sampler_of(const latte::Sampler& s, bool compared) {
    const uint32_t ratio = s.approximate && anisotropy_ ? 1u << std::min(s.ratio_, 4u) : 0;
    const uint32_t key[] = {s.wrap_x_, s.wrap_y_, s.border_, s.mag_, s.min_, s.mips_, compared ? 1 + s.compare_ : 0, std::bit_cast<uint32_t>(s.lowest_), std::bit_cast<uint32_t>(s.highest_), std::bit_cast<uint32_t>(s.bias_), s.count_, ratio};
    auto& out = samplers_[mix(3, key, sizeof key)];
    if (out) return out;
    static constexpr VkSamplerAddressMode wraps[] = {VK_SAMPLER_ADDRESS_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE,
                                                     VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER};
    if ((s.wrap_x_ == 3 || s.wrap_y_ == 3) && !mirror_once_) { fail("texture edge mode this graphics card lacks"); return VK_NULL_HANDLE; }
    VkSamplerCreateInfo i{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    i.magFilter = s.mag_ ? VK_FILTER_LINEAR : VK_FILTER_NEAREST; i.minFilter = s.min_ ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    i.mipmapMode = s.mips_ == 2 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    i.addressModeU = wraps[s.wrap_x_]; i.addressModeV = wraps[s.wrap_y_]; i.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    i.mipLodBias = std::clamp(s.bias_, -limits_.maxSamplerLodBias, limits_.maxSamplerLodBias);
    i.anisotropyEnable = ratio > 1; i.maxAnisotropy = std::min(float(ratio), limits_.maxSamplerAnisotropy);
    i.compareEnable = compared; i.compareOp = VkCompareOp(s.compare_);
    i.minLod = s.mips_ ? s.lowest_ : std::min(s.lowest_, .25f); i.maxLod = s.mips_ ? std::max(s.lowest_, s.highest_) : std::min(std::max(s.lowest_, s.highest_), .25f);
    i.borderColor = s.border_ == 2 ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE : s.border_ == 1 ? VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK : VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    if (vkCreateSampler(device_, &i, nullptr, &out)) fail("the graphics card is out of memory");
    return out;
  }

  // ---- shaders and pipelines ----
  static uint32_t word(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return ppc::swapped(v); }
  bool link(const DrawPacket& packet, latte::PixelInputs& to) {
    const auto& s = packet.draw.shaders;
    const auto *v = ppc::span(s[0].descriptor, 0x134, false), *p = ppc::span(s[1].descriptor, 0xE8, false);
    if (!v || !p) return fail("invalid shader descriptor");
    to.count = word(p + 0x10);
    const unsigned outputs = word(v + 0x0C);
    if (to.count > to.parameter.size() || outputs > 10 || (word(p + 0x08) & 0x78100) || (word(p + 0x0C) & 0x1000101)) return fail("unsupported pixel input configuration");
    for (unsigned i = 0; i < to.count; ++i) {
      const uint32_t input = word(p + 0x14 + i * 4);
      if (input & ~0x1FFFu) return fail("unsupported interpolation mode");
      to.how[i] = input >> 10 & 1 ? 1 : input >> 12 & 1 ? 2 : 0;
      if (to.how[i] == 1 && packet.draw.shape != 4 && packet.draw.shape != 6) return fail("flat color in fans or quads");
      bool matched = false;
      for (unsigned j = 0; j < std::min(16u, outputs * 4) && !matched; ++j)
        if ((input & 255) == (word(v + 0x10 + (j / 4) * 4) >> ((j & 3) * 8) & 255)) { to.parameter[i] = uint8_t(j); matched = true; }
      if (!matched) return fail("unmatched pixel semantic");
    }
    return true;
  }
  const Shader* shader(const DrawPacket& packet, unsigned stage, const latte::PixelInputs& inputs, unsigned wanted, unsigned alpha) {
    const auto& program = packet.draw.shaders[stage].program;
    const auto* bytes = ppc::span(program.address, program.bytes, false);
    if (!bytes) { fail("unmapped shader program"); return nullptr; }
    uint64_t key = mix(mix(4 + stage, bytes, program.bytes), &inputs, sizeof inputs);
    const bool half = packet.bindings.clip >> 19 & 1;
    if (stage) { const uint32_t more[] = {wanted, alpha}; key = mix(key, more, sizeof more); }
    else {
      const auto* d = ppc::span(packet.bindings.stages[0].descriptor, 0x134, false);
      if (!d) { fail("unmapped vertex shader descriptor"); return nullptr; }
      key = mix(mix(key, d + 0x40, 0x84), &half, sizeof half);
      for (const auto& a : packet.draw.inputs) if (a.bytes) { key = mix(key, &a, sizeof a); key = mix(key, &packet.bindings.buffers[a.slot].stride, 4); }
    }
    auto& s = shaders_[key];
    if (!s.id) {
      s.id = next_id_++;
      latte::Translator t(packet, stage);
      if (stage) s.from = t.pixel(inputs, wanted, alpha);
      else { t.join(inputs); s.from = t.vertex(half); }
      if (!s.from.fault) {
        if (check_shaders) write_down(s);
        VkShaderModuleCreateInfo m{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        m.codeSize = s.from.code.size() * 4; m.pCode = s.from.code.data();
        if (vkCreateShaderModule(device_, &m, nullptr, &s.module)) s.from.fault = "the graphics driver refused a shader";
      }
    }
    if (s.from.fault) { fail(s.from.fault); return nullptr; }
    return &s;
  }
  // For tests: S4_SHADER_DUMP names a folder that gets every translated shader.
  static void write_down(const Shader& s) {
    const char* folder = std::getenv("S4_SHADER_DUMP");
    if (!folder) return;
    if (FILE* f = std::fopen((std::string(folder) + "/" + std::to_string(s.id) + ".spv").c_str(), "wb")) { std::fwrite(s.from.code.data(), 4, s.from.code.size(), f); std::fclose(f); }
  }
  static VkBlendFactor factor(unsigned f) {
    static constexpr VkBlendFactor all[] = {VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR, VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        VK_BLEND_FACTOR_DST_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA, VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR, VK_BLEND_FACTOR_SRC_ALPHA_SATURATE};
    if (f <= 10) return all[f];
    return f == 13 ? VK_BLEND_FACTOR_CONSTANT_COLOR : f == 14 ? VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR : f == 19 ? VK_BLEND_FACTOR_CONSTANT_ALPHA : f == 20 ? VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA : VK_BLEND_FACTOR_MAX_ENUM;
  }
  VkPipeline make_pipeline(const DrawPacket& packet, const Shader& vertex, const Shader& pixel, const CardDraw& to, const std::array<Image*, 8>& color, const Image* depth) {
    const auto& b = packet.bindings;
    struct Key {
      uint64_t vertex, pixel;
      uint32_t formats[8], depth, control, polygon, clamp, coverage, blend[8], masks;
    } key;
    std::memset(static_cast<void*>(&key), 0, sizeof key);
    key.vertex = vertex.id; key.pixel = pixel.id;
    for (unsigned i = 0; i < 8; ++i) if (color[i]) {
      key.formats[i] = to.srgb[i] ? srgb_of(color[i]->format) : color[i]->format;
      if (b.color_control >> (8 + i) & 1) {
        const uint32_t w = b.blend[i];
        key.blend[i] = w >> 29 & 1 ? w | 1u << 31 : (w & 0xFFFF) | (w & 0xFFFF) << 16 | 1u << 31;
        for (unsigned at : {0u, 16u}) {
          const unsigned src = key.blend[i] >> at & 31, how = key.blend[i] >> (at + 5) & 7, dst = key.blend[i] >> (at + 8) & 31;
          if (how > 4 || factor(src) == VK_BLEND_FACTOR_MAX_ENUM || factor(dst) == VK_BLEND_FACTOR_MAX_ENUM) { fail("unsupported blend equation"); return VK_NULL_HANDLE; }
          if ((how == 2 || how == 3) && (src != 1 || dst != 1)) { fail("minimum or maximum blend with factors"); return VK_NULL_HANDLE; }
          if ((src >= 13 || dst >= 13) && !b.blend_color_set) { fail("blend color never set"); return VK_NULL_HANDLE; }
        }
      }
    }
    if (b.depth_control & 1 && !b.stencil_masks_set) { fail("stencil masks never set"); return VK_NULL_HANDLE; }
    key.masks = b.channel_masks; key.polygon = b.polygon & 7;
    if ((b.clip >> 26 & 1) != (b.clip >> 27 & 1)) { fail("only one depth limit switched off"); return VK_NULL_HANDLE; }
    key.coverage = b.alpha_to_mask;
    key.clamp = b.clip >> 26 & 1;
    if (depth) { key.depth = depth->format; key.control = b.depth_control; }
    auto& out = pipelines_[mix(5, &key, sizeof key)];
    if (out) return out;

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vertex.module, "main", nullptr};
    stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, pixel.module, "main", nullptr};
    VkPipelineVertexInputStateCreateInfo input{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo view{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    view.viewportCount = view.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.depthClampEnable = key.clamp; raster.lineWidth = 1;
    raster.cullMode = (key.polygon & 1 ? VK_CULL_MODE_FRONT_BIT : 0u) | (key.polygon & 2 ? VK_CULL_MODE_BACK_BIT : 0u);
    raster.frontFace = key.polygon & 4 ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE;
    VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    samples.alphaToCoverageEnable = key.coverage;
    samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo tests{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    const uint32_t c = key.control;
    static constexpr VkStencilOp ops[] = {VK_STENCIL_OP_KEEP, VK_STENCIL_OP_ZERO, VK_STENCIL_OP_REPLACE, VK_STENCIL_OP_INCREMENT_AND_CLAMP, VK_STENCIL_OP_DECREMENT_AND_CLAMP, VK_STENCIL_OP_INVERT, VK_STENCIL_OP_INCREMENT_AND_WRAP, VK_STENCIL_OP_DECREMENT_AND_WRAP};
    auto side = [&](unsigned at) { VkStencilOpState s{}; s.compareOp = VkCompareOp(c >> at & 7); s.failOp = ops[c >> (at + 3) & 7]; s.passOp = ops[c >> (at + 6) & 7]; s.depthFailOp = ops[c >> (at + 9) & 7]; return s; };
    tests.depthTestEnable = c >> 1 & 1; tests.depthWriteEnable = (c & 6) == 6; tests.depthCompareOp = VkCompareOp(c >> 4 & 7);
    tests.stencilTestEnable = c & 1; tests.front = side(8); tests.back = side(c >> 7 & 1 ? 20 : 8);
    VkPipelineColorBlendAttachmentState blends[8]{};
    VkFormat formats[8]{};
    uint32_t count = 0;
    for (unsigned i = 0; i < 8; ++i) if (color[i]) {
      static constexpr VkBlendOp how[] = {VK_BLEND_OP_ADD, VK_BLEND_OP_SUBTRACT, VK_BLEND_OP_MIN, VK_BLEND_OP_MAX, VK_BLEND_OP_REVERSE_SUBTRACT};
      const uint32_t w = key.blend[i];
      formats[i] = VkFormat(key.formats[i]);
      blends[i].blendEnable = w >> 31;
      blends[i].srcColorBlendFactor = factor(w & 31); blends[i].colorBlendOp = how[w >> 5 & 7]; blends[i].dstColorBlendFactor = factor(w >> 8 & 31);
      blends[i].srcAlphaBlendFactor = factor(w >> 16 & 31); blends[i].alphaBlendOp = how[w >> 21 & 7]; blends[i].dstAlphaBlendFactor = factor(w >> 24 & 31);
      blends[i].colorWriteMask = key.masks >> (4 * i) & 15;
      if (w >> 31 && !usable(formats[i], VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT)) { fail("blending this format on this graphics card"); return VK_NULL_HANDLE; }
      count = i + 1;
    }
    VkPipelineColorBlendStateCreateInfo merge{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    merge.attachmentCount = count; merge.pAttachments = blends;
    const VkDynamicState changing[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_BLEND_CONSTANTS, VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK, VK_DYNAMIC_STATE_STENCIL_WRITE_MASK};
    VkPipelineDynamicStateCreateInfo dynamics{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamics.dynamicStateCount = (uint32_t)std::size(changing); dynamics.pDynamicStates = changing;
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = count; rendering.pColorAttachmentFormats = formats;
    if (depth) { rendering.depthAttachmentFormat = depth->format; if (depth->aspects & VK_IMAGE_ASPECT_STENCIL_BIT) rendering.stencilAttachmentFormat = depth->format; }
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rendering};
    info.stageCount = 2; info.pStages = stages; info.pVertexInputState = &input; info.pInputAssemblyState = &assembly; info.pViewportState = &view; info.pRasterizationState = &raster;
    info.pMultisampleState = &samples; info.pDepthStencilState = &tests; info.pColorBlendState = &merge; info.pDynamicState = &dynamics; info.layout = layout_;
    if (vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &info, nullptr, &out)) { out = VK_NULL_HANDLE; fail("the graphics driver refused a pipeline"); }
    return out;
  }
  bool describe(const Shader& pixel, const std::array<VkDescriptorImageInfo, DrawPacket::sampler_slots>& views, VkDescriptorSet& set) {
    VkDescriptorSetAllocateInfo a{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    a.descriptorPool = descriptors_; a.descriptorSetCount = 1; a.pSetLayouts = &set_layout_;
    if (vkAllocateDescriptorSets(device_, &a, &set)) return fail("too many draws in one go");
    ++sets_used_;
    const VkDescriptorBufferInfo ring{ring_.buffer, 0, ring_size_};
    std::array<VkWriteDescriptorSet, 1 + DrawPacket::sampler_slots> w;
    uint32_t n = 0;
    w[n] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &ring, nullptr}; ++n;
    for (unsigned i = 0; i < DrawPacket::sampler_slots; ++i) if (pixel.from.textures[i]) { w[n] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, i + 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &views[i], nullptr, nullptr}; ++n; }
    vkUpdateDescriptorSets(device_, n, w.data(), 0, nullptr);
    return true;
  }

  // ---- one draw's data ----
  bool triangles(const DrawPacket& packet) {
    const auto& d = packet.draw;
    const auto& b = packet.bindings;
    indices_.clear();
    if (d.shape != 4 && d.shape != 5 && d.shape != 6 && d.shape != 19) return fail("unsupported primitive type");
    if (d.count < 3 || (d.shape == 4 && d.count % 3) || (d.shape == 19 && d.count % 4) || d.count > 4194304) return fail("invalid or oversized primitive batch");
    const unsigned width = d.index_format & 1 ? 4 : 2;
    const uint8_t* p = nullptr;
    if (d.indexed && !(p = ppc::span(d.indices, d.count * width, false))) return fail("unmapped index");
    uint32_t v[4];
    unsigned used = 0;
    bool odd = false;
    indices_.reserve(size_t(d.count) * 3);
    for (uint32_t i = 0; i < d.count; ++i) {
      uint32_t id = d.first + i;
      if (d.indexed) {
        uint32_t index = 0;
        for (unsigned j = 0; j < width; ++j) index = index << 8 | p[i * width + (d.index_format < 2 ? width - 1 - j : j)];
        if (b.restart_set && index == b.restart) {
          if (d.shape == 4 || d.shape == 19) return fail("restart inside primitive list");
          used = 0; odd = false;
          continue;
        }
        id = index + d.first;
      }
      v[used++] = id;
      if (used < (d.shape == 19 ? 4u : 3u)) continue;
      const bool turned = d.shape == 6 && odd;
      indices_.insert(indices_.end(), {v[0], turned ? v[2] : v[1], turned ? v[1] : v[2]});
      if (d.shape == 19) indices_.insert(indices_.end(), {v[0], v[2], v[3]});
      if (d.shape == 4 || d.shape == 19) used = 0;
      else { if (d.shape == 6) { v[0] = v[1]; odd = !odd; } v[1] = v[2]; used = 2; }
    }
    return true;
  }
  static uint32_t block_bytes(const DrawPacket::Buffer& b) { return std::min(b.bytes, 65536u); }
  size_t need(const DrawPacket& packet, const Shader& vertex, const Shader& pixel) const {
    size_t n = latte::TABLE_WORDS * 4 + indices_.size() * 4 + 2 * 4096 + 256;
    for (unsigned i = 0; i < 16; ++i) {
      if (vertex.from.buffers[i]) n += packet.bindings.buffers[i].bytes + 16;
      if (vertex.from.blocks[i]) n += block_bytes(packet.bindings.stages[0].blocks[i]) + 16;
      if (pixel.from.blocks[i]) n += block_bytes(packet.bindings.stages[1].blocks[i]) + 16;
    }
    return n;
  }
  bool upload(const DrawPacket& packet, const Shader& vertex, const Shader& pixel, const GpuMemory& memory, uint32_t& base) {
    const auto& b = packet.bindings;
    std::array<uint32_t, latte::TABLE_WORDS> table{};
    // Only the vertices the draw uses, from the first to the last
    uint32_t low = ~0u;
    for (const uint32_t i : indices_) low = std::min(low, i);
    for (unsigned i = 0; i < 16; ++i) if (vertex.from.buffers[i]) {
      const auto& v = b.buffers[i];
      uint64_t from = v.bytes, to = 0;
      for (const auto& a : packet.draw.inputs) if (a.bytes && a.slot == i) {
        const uint64_t first = a.divisor ? 0 : low, last = a.divisor ? (packet.draw.instances - 1) / a.divisor : packet.draw.max_vertex;
        from = std::min(from, first * v.stride + a.offset); to = std::max(to, last * v.stride + a.offset + a.bytes);
      }
      if (to > v.bytes || from >= to) return fail("attribute outside vertex buffer");
      from &= ~uint64_t(3);
      const auto* p = memory.read(v.address + (uint32_t)from, uint32_t(to - from), scratch_);
      if (!p) return fail("unmapped vertex element");
      table[latte::VERTEX_BUFFERS + i] = place(p, to - from) - (uint32_t)from;      // may wrap below zero: the shader adds it back
    }
    for (unsigned stage = 0; stage < 2; ++stage) {
      const auto& s = (stage ? pixel : vertex).from;
      const auto& from = b.stages[stage];
      for (unsigned i = 0; i < 16; ++i) if (s.blocks[i]) {
        const uint32_t bytes = block_bytes(from.blocks[i]);
        const auto* p = bytes >= s.block_words[i] * 4 ? memory.read(from.blocks[i].address, bytes, scratch_) : nullptr;
        if (!p) return fail("uniform block missing or too short");
        table[(stage ? latte::PIXEL_BLOCKS : latte::VERTEX_BLOCKS) + i] = place(p, bytes) / 4;
      }
      if (s.registers.any()) {
        if (!s.registers.all() && (s.registers & ~from.register_set).any()) return fail("uniform register never set");
        table[stage ? latte::PIXEL_REGISTERS : latte::VERTEX_REGISTERS] = place(from.registers.data(), sizeof from.registers) / 4;
      }
    }
    table[latte::ALPHA_REFERENCE] = b.alpha_reference;
    base = place(table.data(), sizeof table) / 4;
    return true;
  }
  bool dynamic(const DrawPacket& packet, uint32_t width, uint32_t height) {
    const auto& b = packet.bindings;
    auto real = [](uint32_t v) { return std::bit_cast<float>(v); };
    const float sx = real(b.viewport[0]), x = real(b.viewport[1]), sy = real(b.viewport[2]), y = real(b.viewport[3]), sz = real(b.viewport[4]), z = real(b.viewport[5]);
    VkViewport v{x - sx, y - sy, 2 * sx, 2 * sy, 0, 1};
    if (b.clip >> 19 & 1) { v.minDepth = z; v.maxDepth = z + sz; } else { v.minDepth = z - sz; v.maxDepth = z + sz; }
    v.minDepth = std::clamp(v.minDepth, 0.f, 1.f); v.maxDepth = std::clamp(v.maxDepth, 0.f, 1.f);
    if (!(sx > 0) || sy == 0 || !(b.scissor[0] >> 31)) return false;
    vkCmdSetViewport(command_, 0, 1, &v);
    const uint32_t left = std::min(width, b.scissor[0] & 32767), top = std::min(height, b.scissor[0] >> 16 & 32767), right = std::min(width, b.scissor[1] & 32767), bottom = std::min(height, b.scissor[1] >> 16 & 32767);
    if (right <= left || bottom <= top) return false;
    const VkRect2D s{{(int32_t)left, (int32_t)top}, {right - left, bottom - top}};
    vkCmdSetScissor(command_, 0, 1, &s);
    float fixed[4];
    for (int i = 0; i < 4; ++i) fixed[i] = real(b.blend_color[i]);
    vkCmdSetBlendConstants(command_, fixed);
    const VkStencilFaceFlags faces[] = {VK_STENCIL_FACE_FRONT_BIT, VK_STENCIL_FACE_BACK_BIT};
    for (int i = 0; i < 2; ++i) {
      const uint32_t m = b.stencil_masks[i && (b.depth_control & 128)];
      vkCmdSetStencilReference(command_, faces[i], m & 255); vkCmdSetStencilCompareMask(command_, faces[i], m >> 8 & 255); vkCmdSetStencilWriteMask(command_, faces[i], m >> 16 & 255);
    }
    return true;
  }
};

Card* open_vulkan(std::string& why, bool check_shaders) {
  auto* v = new VulkanDraw;
  v->check_shaders = check_shaders;
  if (v->open(why)) return v;
  delete v;
  return nullptr;
}
}  // namespace gfx
