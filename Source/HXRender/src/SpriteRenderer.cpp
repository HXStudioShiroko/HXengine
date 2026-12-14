#include "HXRender/SpriteRenderer.h"

#include "HXRHI/Buffer.h"
#include "HXRHI/Shader.h"
#include "HXRHI/VulkanContext.h"
#include "HXCore/Log.h"

#include "HXShaders.h"

#include <cstddef>
#include <cstring>
#include <iterator>
#include <vector>

namespace hx {
namespace {

struct SpriteVertex {
    float X;
    float Y;
};

struct SpritePushConstants {
    Mat4 Projection;
    Vec4 Rect;
    Vec4 Color;
};

struct SpriteBatchVertex {
    float X;
    float Y;
    float U;
    float V;
    Vec4 Color;
};

static_assert(sizeof(SpritePushConstants) == 96, "Sprite push constants must match GLSL");

const SpriteVertex kQuadVertices[6] = {
    {-0.5f, -0.5f},
    {0.5f, -0.5f},
    {0.5f, 0.5f},
    {-0.5f, -0.5f},
    {0.5f, 0.5f},
    {-0.5f, 0.5f},
};

Mat4 OrthoPixels(uint32_t width, uint32_t height) {
    Mat4 matrix = Mat4::Identity();
    matrix.m[0] = 2.0f / static_cast<float>(width);
    matrix.m[5] = -2.0f / static_cast<float>(height);
    matrix.m[12] = -1.0f;
    matrix.m[13] = 1.0f;
    return matrix;
}

} // namespace

bool SpriteRenderer::Init(VulkanContext& context, VkRenderPass sceneRenderPass) {
    m_context = &context;
    if (!CreateTextureResources(context)) return false;

    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(SpritePushConstants);

    VkDescriptorSetLayout setLayouts[] = {m_textureSetLayout};
    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = setLayouts;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushRange;
    HX_VK_CHECK(vkCreatePipelineLayout(context.Device, &layoutInfo, nullptr, &m_pipelineLayout));

    VkShaderModule vertex = CreateShaderModule(context.Device, shaders::kSpriteVert, shaders::kSpriteVertSize);
    VkShaderModule fragment = CreateShaderModule(context.Device, shaders::kSpriteFrag, shaders::kSpriteFragSize);
    if (!vertex || !fragment) {
        if (vertex) vkDestroyShaderModule(context.Device, vertex, nullptr);
        if (fragment) vkDestroyShaderModule(context.Device, fragment, nullptr);
        return false;
    }

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment;
    stages[1].pName = "main";

    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = sizeof(SpriteVertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    VkVertexInputAttributeDescription attributes[1]{};
    attributes[0] = {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(SpriteVertex, X)};

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &binding;
    vertexInput.vertexAttributeDescriptionCount = 1;
    vertexInput.pVertexAttributeDescriptions = attributes;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterizer{};
    rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
    rasterizer.cullMode = VK_CULL_MODE_NONE;
    rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterizer.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_FALSE;
    depthStencil.depthWriteEnable = VK_FALSE;

    VkPipelineColorBlendAttachmentState blend{};
    blend.blendEnable = VK_TRUE;
    blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.colorBlendOp = VK_BLEND_OP_ADD;
    blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.alphaBlendOp = VK_BLEND_OP_ADD;
    blend.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    VkPipelineColorBlendStateCreateInfo colorBlend{};
    colorBlend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlend.attachmentCount = 1;
    colorBlend.pAttachments = &blend;

    const VkDynamicState dynamicStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = 2;
    dynamicState.pDynamicStates = dynamicStates;

    VkGraphicsPipelineCreateInfo pipelineInfo{};
    pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipelineInfo.stageCount = 2;
    pipelineInfo.pStages = stages;
    pipelineInfo.pVertexInputState = &vertexInput;
    pipelineInfo.pInputAssemblyState = &inputAssembly;
    pipelineInfo.pViewportState = &viewportState;
    pipelineInfo.pRasterizationState = &rasterizer;
    pipelineInfo.pMultisampleState = &multisampling;
    pipelineInfo.pDepthStencilState = &depthStencil;
    pipelineInfo.pColorBlendState = &colorBlend;
    pipelineInfo.pDynamicState = &dynamicState;
    pipelineInfo.layout = m_pipelineLayout;
    pipelineInfo.renderPass = sceneRenderPass;
    pipelineInfo.subpass = 0;

    const VkResult result =
        vkCreateGraphicsPipelines(context.Device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &m_pipeline);
    vkDestroyShaderModule(context.Device, vertex, nullptr);
    vkDestroyShaderModule(context.Device, fragment, nullptr);
    if (result != VK_SUCCESS) {
        HX_LOG_ERROR("创建精灵管线失败：%s", VkResultName(result));
        return false;
    }

    VkShaderModule batchVertex = CreateShaderModule(context.Device, shaders::kSpriteBatchVert,
                                                     shaders::kSpriteBatchVertSize);
    VkShaderModule batchFragment = CreateShaderModule(context.Device, shaders::kSpriteBatchFrag,
                                                       shaders::kSpriteBatchFragSize);
    if (batchVertex && batchFragment) {
        VkPipelineShaderStageCreateInfo batchStages[2]{};
        batchStages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        batchStages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        batchStages[0].module = batchVertex;
        batchStages[0].pName = "main";
        batchStages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        batchStages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        batchStages[1].module = batchFragment;
        batchStages[1].pName = "main";

        VkVertexInputBindingDescription batchBinding{};
        batchBinding.binding = 0;
        batchBinding.stride = sizeof(SpriteBatchVertex);
        batchBinding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
        VkVertexInputAttributeDescription batchAttributes[3]{};
        batchAttributes[0] = {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(SpriteBatchVertex, X)};
        batchAttributes[1] = {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(SpriteBatchVertex, U)};
        batchAttributes[2] = {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(SpriteBatchVertex, Color)};

        VkPipelineVertexInputStateCreateInfo batchVertexInput{};
        batchVertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        batchVertexInput.vertexBindingDescriptionCount = 1;
        batchVertexInput.pVertexBindingDescriptions = &batchBinding;
        batchVertexInput.vertexAttributeDescriptionCount = 3;
        batchVertexInput.pVertexAttributeDescriptions = batchAttributes;

        VkPipelineInputAssemblyStateCreateInfo batchInput{};
        batchInput.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        batchInput.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo batchViewport{};
        batchViewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        batchViewport.viewportCount = 1;
        batchViewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo batchRaster{};
        batchRaster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        batchRaster.polygonMode = VK_POLYGON_MODE_FILL;
        batchRaster.cullMode = VK_CULL_MODE_NONE;
        batchRaster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        batchRaster.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo batchMultisample{};
        batchMultisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        batchMultisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo batchDepth{};
        batchDepth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        batchDepth.depthTestEnable = VK_FALSE;
        batchDepth.depthWriteEnable = VK_FALSE;
        VkPipelineColorBlendAttachmentState batchBlend{};
        batchBlend.blendEnable = VK_TRUE;
        // Premultiplied alpha: RGB is already multiplied by A in the shader.
        batchBlend.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        batchBlend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        batchBlend.colorBlendOp = VK_BLEND_OP_ADD;
        batchBlend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        batchBlend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        batchBlend.alphaBlendOp = VK_BLEND_OP_ADD;
        batchBlend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                    VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo batchColor{};
        batchColor.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        batchColor.attachmentCount = 1;
        batchColor.pAttachments = &batchBlend;
        const VkDynamicState batchDynamicStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo batchDynamic{};
        batchDynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        batchDynamic.dynamicStateCount = 2;
        batchDynamic.pDynamicStates = batchDynamicStates;
        VkGraphicsPipelineCreateInfo batchInfo{};
        batchInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        batchInfo.stageCount = 2;
        batchInfo.pStages = batchStages;
        batchInfo.pVertexInputState = &batchVertexInput;
        batchInfo.pInputAssemblyState = &batchInput;
        batchInfo.pViewportState = &batchViewport;
        batchInfo.pRasterizationState = &batchRaster;
        batchInfo.pMultisampleState = &batchMultisample;
        batchInfo.pDepthStencilState = &batchDepth;
        batchInfo.pColorBlendState = &batchColor;
        batchInfo.pDynamicState = &batchDynamic;
        batchInfo.layout = m_pipelineLayout;
        batchInfo.renderPass = sceneRenderPass;
        batchInfo.subpass = 0;
        vkCreateGraphicsPipelines(context.Device, VK_NULL_HANDLE, 1, &batchInfo, nullptr, &m_batchPipeline);
    }
    if (batchVertex) vkDestroyShaderModule(context.Device, batchVertex, nullptr);
    if (batchFragment) vkDestroyShaderModule(context.Device, batchFragment, nullptr);
    if (!m_batchPipeline) HX_LOG_WARN("精灵批处理管线创建失败，将回退到逐精灵绘制");
    m_batchCapacity = sizeof(SpriteBatchVertex) * 6 * 4096;
    if (m_batchPipeline) {
        m_batchVertices.Create(context, m_batchCapacity, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                               VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    }

    if (!m_quad.CreateHostVisible(context, kQuadVertices, sizeof(kQuadVertices), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) {
        return false;
    }
    return true;
}

void SpriteRenderer::Render(VkCommandBuffer commandBuffer, uint32_t width, uint32_t height,
                            const std::vector<Sprite>& sprites) {
    if (!m_pipeline || !m_quad.IsValid() || sprites.empty() || width == 0 || height == 0) return;

    VkViewport viewport{};
    viewport.width = static_cast<float>(width);
    viewport.height = static_cast<float>(height);
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

    VkRect2D scissor{};
    scissor.extent = {width, height};
    vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

    const Mat4 projection = OrthoPixels(width, height);
    if (m_batchPipeline && m_batchVertices.IsValid() &&
        sprites.size() * 6 * sizeof(SpriteBatchVertex) <= m_batchCapacity) {
        std::vector<SpriteBatchVertex> vertices;
        vertices.reserve(sprites.size() * 6);
        for (const Sprite& sprite : sprites) {
            const float left = sprite.X;
            const float top = sprite.Y;
            const float right = sprite.X + sprite.Width;
            const float bottom = sprite.Y + sprite.Height;
            const SpriteBatchVertex quad[6] = {
                {left, top, 0.0f, 1.0f, sprite.Color},       {right, top, 1.0f, 1.0f, sprite.Color},
                {right, bottom, 1.0f, 0.0f, sprite.Color},   {left, top, 0.0f, 1.0f, sprite.Color},
                {right, bottom, 1.0f, 0.0f, sprite.Color},   {left, bottom, 0.0f, 0.0f, sprite.Color},
            };
            vertices.insert(vertices.end(), std::begin(quad), std::end(quad));
        }
        void* mapped = m_batchVertices.Map(*m_context);
        if (mapped) {
            std::memcpy(mapped, vertices.data(), vertices.size() * sizeof(SpriteBatchVertex));
            m_batchVertices.Unmap(*m_context);
        }
        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_batchPipeline);
        VkBuffer batchBuffer = m_batchVertices.Handle();
        VkDeviceSize batchOffset = 0;
        vkCmdBindVertexBuffers(commandBuffer, 0, 1, &batchBuffer, &batchOffset);
        vkCmdPushConstants(commandBuffer, m_pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0,
                           sizeof(Mat4), &projection);
        VkDescriptorSet currentSet = VK_NULL_HANDLE;
        uint32_t first = 0;
        uint32_t count = 0;
        for (size_t i = 0; i < sprites.size(); ++i) {
            VkDescriptorSet set = GetDescriptorSet(sprites[i].Texture);
            if (currentSet != VK_NULL_HANDLE && set != currentSet) {
                vkCmdDraw(commandBuffer, count, 1, first, 0);
                first += count;
                count = 0;
            }
            if (currentSet != set) {
                currentSet = set;
                vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineLayout, 0, 1,
                                        &currentSet, 0, nullptr);
            }
            count += 6;
        }
        if (count > 0) vkCmdDraw(commandBuffer, count, 1, first, 0);
        return;
    }

    vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeline);
    const VkDeviceSize offset = 0;
    VkBuffer quad = m_quad.Handle();
    vkCmdBindVertexBuffers(commandBuffer, 0, 1, &quad, &offset);
    for (const Sprite& sprite : sprites) {
        VkDescriptorSet set = GetDescriptorSet(sprite.Texture);
        vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineLayout, 0, 1, &set, 0,
                                nullptr);
        SpritePushConstants push{};
        push.Projection = projection;
        push.Rect = Vec4{sprite.X, sprite.Y, sprite.Width, sprite.Height};
        push.Color = sprite.Color;
        vkCmdPushConstants(commandBuffer, m_pipelineLayout,
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
        vkCmdDraw(commandBuffer, 6, 1, 0, 0);
    }
}

bool SpriteRenderer::CreateTextureResources(VulkanContext& context) {
    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.bindingCount = 1;
    layoutInfo.pBindings = &binding;
    HX_VK_CHECK(vkCreateDescriptorSetLayout(context.Device, &layoutInfo, nullptr, &m_textureSetLayout));

    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSize.descriptorCount = 256;

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    poolInfo.maxSets = 256;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    HX_VK_CHECK(vkCreateDescriptorPool(context.Device, &poolInfo, nullptr, &m_texturePool));

    TexturePixels white;
    white.Width = 1;
    white.Height = 1;
    white.RGBA = {255, 255, 255, 255};
    if (!m_whiteTexture.Create(context, white)) return false;

    VkDescriptorSetAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool = m_texturePool;
    allocInfo.descriptorSetCount = 1;
    allocInfo.pSetLayouts = &m_textureSetLayout;
    if (vkAllocateDescriptorSets(context.Device, &allocInfo, &m_whiteTextureSet) != VK_SUCCESS) return false;

    VkDescriptorImageInfo imageInfo{};
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    imageInfo.imageView = m_whiteTexture.View();
    imageInfo.sampler = m_whiteTexture.Sampler();
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = m_whiteTextureSet;
    write.dstBinding = 0;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.descriptorCount = 1;
    write.pImageInfo = &imageInfo;
    vkUpdateDescriptorSets(context.Device, 1, &write, 0, nullptr);
    return true;
}

VkDescriptorSet SpriteRenderer::GetDescriptorSet(Texture2D* texture) {
    if (!texture || texture == &m_whiteTexture || !m_context) return m_whiteTextureSet;
    const auto found = m_textureSets.find(texture);
    if (found != m_textureSets.end()) return found->second;

    VkDescriptorSet set = VK_NULL_HANDLE;
    VkDescriptorSetAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool = m_texturePool;
    allocInfo.descriptorSetCount = 1;
    allocInfo.pSetLayouts = &m_textureSetLayout;
    if (vkAllocateDescriptorSets(m_context->Device, &allocInfo, &set) != VK_SUCCESS) return m_whiteTextureSet;

    VkDescriptorImageInfo imageInfo{};
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    imageInfo.imageView = texture->View();
    imageInfo.sampler = texture->Sampler();
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set;
    write.dstBinding = 0;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.descriptorCount = 1;
    write.pImageInfo = &imageInfo;
    vkUpdateDescriptorSets(m_context->Device, 1, &write, 0, nullptr);
    m_textureSets.emplace(texture, set);
    return set;
}

void SpriteRenderer::Shutdown() {
    if (!m_context) return;
    m_context->WaitIdle();
    m_textureSets.clear();
    m_whiteTexture.Destroy(*m_context);
    m_quad.Destroy(*m_context);
    m_batchVertices.Destroy(*m_context);
    if (m_pipeline) vkDestroyPipeline(m_context->Device, m_pipeline, nullptr);
    if (m_batchPipeline) vkDestroyPipeline(m_context->Device, m_batchPipeline, nullptr);
    if (m_pipelineLayout) vkDestroyPipelineLayout(m_context->Device, m_pipelineLayout, nullptr);
    if (m_texturePool) vkDestroyDescriptorPool(m_context->Device, m_texturePool, nullptr);
    if (m_textureSetLayout) vkDestroyDescriptorSetLayout(m_context->Device, m_textureSetLayout, nullptr);
    m_pipeline = VK_NULL_HANDLE;
    m_batchPipeline = VK_NULL_HANDLE;
    m_batchCapacity = 0;
    m_pipelineLayout = VK_NULL_HANDLE;
    m_texturePool = VK_NULL_HANDLE;
    m_textureSetLayout = VK_NULL_HANDLE;
    m_whiteTextureSet = VK_NULL_HANDLE;
    m_context = nullptr;
}

} // namespace hx
