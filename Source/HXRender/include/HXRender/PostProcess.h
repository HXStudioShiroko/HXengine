#pragma once

#include "HXRHI/VulkanCommon.h"

namespace hx {

class VulkanContext;

// Fullscreen 2D post-process pass: chromatic aberration, cheap bloom and
// vignette. Input is the scene color target; output is the caller's target.
class PostProcess {
public:
    bool Init(VulkanContext& context, VkRenderPass renderPass, VkFormat colorFormat);
    void Shutdown();
    void Render(VkCommandBuffer commandBuffer, VkImageView inputView, VkSampler inputSampler,
                VkExtent2D extent, float time, bool enabled);

private:
    bool CreateResources(VulkanContext& context);
    VulkanContext* m_context = nullptr;
    VkDescriptorSetLayout m_setLayout = VK_NULL_HANDLE;
    VkDescriptorPool m_pool = VK_NULL_HANDLE;
    VkDescriptorSet m_set = VK_NULL_HANDLE;
    VkPipelineLayout m_layout = VK_NULL_HANDLE;
    VkPipeline m_pipeline = VK_NULL_HANDLE;
};

} // namespace hx
