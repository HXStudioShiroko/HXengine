#include "HXRender/ForwardRenderer.h"

#include "HXCore/FileSystem.h"
#include "HXCore/Log.h"
#include "HXRHI/Buffer.h"
#include "HXRHI/Shader.h"
#include "HXRHI/VulkanContext.h"
#include "HXRender/Image.h"
#include "HXRender/Model.h"
#include "HXRender/SpineInstance.h"

#include "HXShaders.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace hx {
namespace {

bool SphereInsideFrustum(const Mat4& viewProjection, const Vec3& center, float radius) {
    const auto row = [&](int r) {
        return Vec4{viewProjection.m[r], viewProjection.m[4 + r], viewProjection.m[8 + r], viewProjection.m[12 + r]};
    };
    const Vec4 planes[6] = {
        row(3) + row(0), row(3) - row(0), row(3) + row(1),
        row(3) - row(1), row(3) + row(2), row(3) - row(2),
    };
    for (const Vec4& plane : planes) {
        const float length = std::sqrt(plane.x * plane.x + plane.y * plane.y + plane.z * plane.z);
        if (length < 1e-5f) continue;
        if ((plane.x * center.x + plane.y * center.y + plane.z * center.z + plane.w) / length < -radius) {
            return false;
        }
    }
    return true;
}

struct FrameUniforms {
    Mat4 ViewProjection;
    Vec4 LightDirection;
    Vec4 CameraPosition;
    Vec4 AmbientTime;
    Vec4 LightCount;
    struct GpuLight {
        Vec4 Position;
        Vec4 Color;
        Vec4 Params;
    } Lights[8];
    Mat4 LightSpace[3];
    Vec4 CascadeSplits;
    Vec4 ShadowParams;
};

struct PushConstants {
    Mat4 Model;
    Vec4 Color;
    Vec4 Material;
};

static_assert(sizeof(FrameUniforms) == 736, "FrameUniforms must match the GLSL std140 layout");
static_assert(sizeof(PushConstants) == 96, "PushConstants must match the GLSL push constant layout");

} // namespace

bool ForwardRenderer::Init(VulkanContext& context, VkRenderPass sceneRenderPass, VkFormat colorFormat,
                           VkFormat depthFormat, uint32_t framesInFlight) {
    (void)colorFormat;
    (void)depthFormat;
    m_context = &context;
    m_renderPass = sceneRenderPass;
    framesInFlight = framesInFlight < 1 ? 1 : (framesInFlight > 3 ? 3 : framesInFlight);

    const std::string pipelineCachePath = FileSystem::Join(FileSystem::ExecutableDir(), "Cache/pipeline.cache");
    const std::vector<uint8_t> pipelineCacheData = FileSystem::ReadBinary(pipelineCachePath);
    VkPipelineCacheCreateInfo pipelineCacheInfo{};
    pipelineCacheInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
    pipelineCacheInfo.initialDataSize = pipelineCacheData.size();
    pipelineCacheInfo.pInitialData = pipelineCacheData.empty() ? nullptr : pipelineCacheData.data();
    vkCreatePipelineCache(context.Device, &pipelineCacheInfo, nullptr, &m_pipelineCache);

    if (!CreateTextureResources(context)) return false;
    if (!CreateDescriptorResources(context, framesInFlight)) return false;

    m_meshPipeline = BuildPipeline(context, shaders::kMeshVert, shaders::kMeshVertSize, shaders::kMeshFrag,
                                   shaders::kMeshFragSize, false);
    if (!m_meshPipeline) return false;
    m_unlitPipeline = BuildPipeline(context, shaders::kMeshVert, shaders::kMeshVertSize,
                                    shaders::kMeshUnlitFrag, shaders::kMeshUnlitFragSize, false);
    if (!m_unlitPipeline) return false;

    m_gridPipeline = BuildPipeline(context, shaders::kGridVert, shaders::kGridVertSize, shaders::kGridFrag,
                                   shaders::kGridFragSize, true);
    if (!m_gridPipeline) return false;

    if (!m_cube.CreateCube(context)) return false;
    if (!m_grid.CreateGrid(context, 200, 1.0f)) return false;
    if (!m_spineRenderer.Init(context, sceneRenderPass)) {
        HX_LOG_WARN("Spine 渲染器初始化失败，Spine 实体将回退为预览图");
    }

    const Vertex quadVertices[] = {
        {{-0.5f, -0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}},
        {{0.5f, -0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f}},
        {{0.5f, 0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}},
        {{-0.5f, 0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
    };
    const uint32_t quadIndices[] = {0, 1, 2, 2, 3, 0};
    if (!m_quad.CreateFromVertices(context, std::vector<Vertex>(quadVertices, quadVertices + 4),
                                   std::vector<uint32_t>(quadIndices, quadIndices + 6))) {
        return false;
    }
    if (!CreateShadowResources(context)) {
        HX_LOG_MODULE_WARN("Shadow", "方向光阴影资源创建失败，继续使用无阴影渲染");
    }
    for (uint32_t frame = 0; frame < framesInFlight; ++frame) {
        VkCommandPoolCreateInfo poolInfo{};
        poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        poolInfo.queueFamilyIndex = context.GraphicsQueueFamily;
        if (vkCreateCommandPool(context.Device, &poolInfo, nullptr, &m_shadowPools[frame]) == VK_SUCCESS) {
            VkCommandBufferAllocateInfo allocate{};
            allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
            allocate.commandPool = m_shadowPools[frame];
            allocate.level = VK_COMMAND_BUFFER_LEVEL_SECONDARY;
            allocate.commandBufferCount = 3;
            vkAllocateCommandBuffers(context.Device, &allocate, m_shadowCommands[frame]);
        }
    }

    HX_LOG_MODULE_INFO("Renderer", "前向渲染器已就绪：网格/纹理/OBJ + 网格线管线，%u 帧并行", framesInFlight);
    return true;
}

bool ForwardRenderer::CreateDescriptorResources(VulkanContext& context, uint32_t framesInFlight) {
    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.bindingCount = 1;
    layoutInfo.pBindings = &binding;
    HX_VK_CHECK(vkCreateDescriptorSetLayout(context.Device, &layoutInfo, nullptr, &m_setLayout));

    VkDescriptorSetLayoutBinding shadowBinding{};
    shadowBinding.binding = 0;
    shadowBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    shadowBinding.descriptorCount = 1;
    shadowBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo shadowLayoutInfo{};
    shadowLayoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    shadowLayoutInfo.bindingCount = 1;
    shadowLayoutInfo.pBindings = &shadowBinding;
    HX_VK_CHECK(vkCreateDescriptorSetLayout(context.Device, &shadowLayoutInfo, nullptr, &m_shadowSetLayout));

    VkDescriptorSetLayout setLayouts[] = {m_setLayout, m_textureSetLayout, m_shadowSetLayout};
    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(PushConstants);

    VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
    pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipelineLayoutInfo.setLayoutCount = 3;
    pipelineLayoutInfo.pSetLayouts = setLayouts;
    pipelineLayoutInfo.pushConstantRangeCount = 1;
    pipelineLayoutInfo.pPushConstantRanges = &pushRange;
    HX_VK_CHECK(vkCreatePipelineLayout(context.Device, &pipelineLayoutInfo, nullptr, &m_pipelineLayout));

    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    poolSize.descriptorCount = framesInFlight;

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.maxSets = framesInFlight;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    HX_VK_CHECK(vkCreateDescriptorPool(context.Device, &poolInfo, nullptr, &m_descriptorPool));

    std::vector<VkDescriptorSetLayout> layouts(framesInFlight, m_setLayout);
    VkDescriptorSetAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool = m_descriptorPool;
    allocInfo.descriptorSetCount = framesInFlight;
    allocInfo.pSetLayouts = layouts.data();
    m_descriptorSets.resize(framesInFlight);
    HX_VK_CHECK(vkAllocateDescriptorSets(context.Device, &allocInfo, m_descriptorSets.data()));

    for (uint32_t i = 0; i < framesInFlight; ++i) {
        if (!m_frameBuffers[i].Create(context, sizeof(FrameUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                          VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) {
            return false;
        }
        VkDescriptorBufferInfo bufferInfo{};
        bufferInfo.buffer = m_frameBuffers[i].Handle();
        bufferInfo.offset = 0;
        bufferInfo.range = sizeof(FrameUniforms);

        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = m_descriptorSets[i];
        write.dstBinding = 0;
        write.dstArrayElement = 0;
        write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        write.descriptorCount = 1;
        write.pBufferInfo = &bufferInfo;
        vkUpdateDescriptorSets(context.Device, 1, &write, 0, nullptr);
    }
    return true;
}

bool ForwardRenderer::CreateTextureResources(VulkanContext& context) {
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
    poolSize.descriptorCount = 512;

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    poolInfo.maxSets = 512;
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

Texture2D* ForwardRenderer::GetTexture(const std::string& assetPath) {
    if (assetPath.empty() || !m_context) return &m_whiteTexture;
    const auto found = m_textures.find(assetPath);
    if (found != m_textures.end()) return found->second.get();

    const std::string path = FileSystem::Join(m_assetRoot, assetPath);
    TexturePixels pixels;
    if (!LoadBmpFile(path, pixels)) {
        HX_LOG_WARN("纹理加载失败：%s", path.c_str());
        return &m_whiteTexture;
    }
    auto texture = std::make_unique<Texture2D>();
    if (!texture->Create(*m_context, pixels)) {
        HX_LOG_WARN("纹理上传失败：%s", path.c_str());
        return &m_whiteTexture;
    }
    Texture2D* raw = texture.get();
    m_textures.emplace(assetPath, std::move(texture));
    return raw;
}

VkDescriptorSet ForwardRenderer::GetTextureSet(Texture2D* texture) {
    if (!texture || !m_context) return m_whiteTextureSet;
    if (texture == &m_whiteTexture) return m_whiteTextureSet;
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

Mesh* ForwardRenderer::GetMesh(const std::string& assetPath) {    if (assetPath.empty()) return nullptr;
    const auto found = m_meshes.find(assetPath);
    if (found != m_meshes.end()) return found->second.get();

    ModelData model;
    std::string error;
    const std::string fullPath = FileSystem::Join(m_assetRoot, assetPath);
    const bool binaryMesh = assetPath.size() > 7 &&
                            assetPath.substr(assetPath.size() - 7) == ".hxmesh";
    const bool loaded = binaryMesh ? LoadHxMesh(fullPath, model, error) : LoadObj(fullPath, model, error);
    if (!loaded) {
        HX_LOG_WARN("模型加载失败：%s (%s)", assetPath.c_str(), error.c_str());
        return nullptr;
    }

    std::vector<Vertex> vertices;
    vertices.reserve(model.Vertices.size());
    for (const ModelVertex& source : model.Vertices) {
        Vertex vertex;
        vertex.Position = source.Position;
        vertex.Normal = source.Normal;
        vertex.UV = source.UV;
        vertices.push_back(vertex);
    }
    auto mesh = std::make_unique<Mesh>();
    if (!mesh->CreateFromVertices(*m_context, vertices, model.Indices)) return nullptr;
    Mesh* raw = mesh.get();
    m_meshes.emplace(assetPath, std::move(mesh));
    return raw;
}

ForwardRenderer::SkeletalRuntime* ForwardRenderer::GetSkeletal(const std::string& assetPath) {
    if (assetPath.empty() || !m_context) return nullptr;
    const auto found = m_skeletals.find(assetPath);
    if (found != m_skeletals.end()) return found->second.get();

    SkeletalData data;
    if (!LoadSkeletal(FileSystem::Join(m_assetRoot, assetPath), data)) {
        HX_LOG_WARN("骨骼动画加载失败：%s", assetPath.c_str());
        return nullptr;
    }
    auto runtime = std::make_unique<SkeletalRuntime>();
    runtime->Data = std::move(data);
    runtime->GpuMesh = std::make_unique<Mesh>();
    if (!runtime->GpuMesh->CreateFromVertices(*m_context, runtime->Data.Frames.front(), runtime->Data.Indices)) {
        return nullptr;
    }
    runtime->CurrentFrame = 0;
    SkeletalRuntime* raw = runtime.get();
    m_skeletals.emplace(assetPath, std::move(runtime));
    return raw;
}

bool ForwardRenderer::BuildTerrainMesh(VulkanContext& context, const Entity& entity, TerrainRuntime& runtime) {
    const TerrainData& terrain = entity.Terrain;
    if (!std::isfinite(terrain.Width) || !std::isfinite(terrain.Depth) ||
        !std::isfinite(terrain.HeightScale) || terrain.Width < 0.01f || terrain.Depth < 0.01f ||
        terrain.HeightScale < 0.01f) {
        return false;
    }
    const int cells = std::clamp(terrain.Resolution, 2, 256);
    const int row = cells + 1;
    if (terrain.Heights.size() != static_cast<size_t>(row) * row) return false;
    const float cellWidth = terrain.Width / static_cast<float>(cells);
    const float cellDepth = terrain.Depth / static_cast<float>(cells);

    std::vector<Vertex> vertices;
    vertices.reserve(static_cast<size_t>(row) * row);
    for (int z = 0; z < row; ++z) {
        for (int x = 0; x < row; ++x) {
            const int ix = std::clamp(x, 0, cells);
            const int iz = std::clamp(z, 0, cells);
            const float height = terrain.Heights[static_cast<size_t>(iz) * row + ix] * terrain.HeightScale;
            const float left = terrain.Heights[static_cast<size_t>(iz) * row + std::max(0, ix - 1)];
            const float right = terrain.Heights[static_cast<size_t>(iz) * row + std::min(cells, ix + 1)];
            const float back = terrain.Heights[static_cast<size_t>(std::max(0, iz - 1)) * row + ix];
            const float front = terrain.Heights[static_cast<size_t>(std::min(cells, iz + 1)) * row + ix];
            const float dx = (right - left) * terrain.HeightScale / (2.0f * cellWidth);
            const float dz = (front - back) * terrain.HeightScale / (2.0f * cellDepth);
            Vertex vertex;
            vertex.Position = Vec3{-terrain.Width * 0.5f + static_cast<float>(x) * cellWidth, height,
                                   -terrain.Depth * 0.5f + static_cast<float>(z) * cellDepth};
            vertex.Normal = Normalize(Vec3{-dx, 1.0f, -dz});
            vertex.UV = Vec2{static_cast<float>(x) / cells, static_cast<float>(z) / cells};
            vertices.push_back(vertex);
        }
    }

    std::vector<uint32_t> indices;
    indices.reserve(static_cast<size_t>(cells) * cells * 6);
    for (int z = 0; z < cells; ++z) {
        for (int x = 0; x < cells; ++x) {
            const uint32_t i0 = static_cast<uint32_t>(z * row + x);
            const uint32_t i1 = i0 + 1;
            const uint32_t i2 = i0 + static_cast<uint32_t>(row);
            const uint32_t i3 = i2 + 1;
            indices.push_back(i0);
            indices.push_back(i2);
            indices.push_back(i1);
            indices.push_back(i1);
            indices.push_back(i2);
            indices.push_back(i3);
        }
    }
    if (!runtime.GpuMesh.CreateFromVertices(context, vertices, indices)) return false;
    runtime.Revision = terrain.Revision;
    HX_LOG_INFO("地形网格已更新：%d x %d 单元，%u 顶点", cells, cells, static_cast<unsigned>(vertices.size()));
    return true;
}

VkPipeline ForwardRenderer::GetCustomPipeline(const Scene& scene) {
    if (scene.CustomShaderSpv.empty() || !m_context) return m_meshPipeline;
    const std::string key = scene.CustomShaderSpv + "#" + std::to_string(scene.CustomShaderRevision);
    if (const auto found = m_customPipelines.find(key); found != m_customPipelines.end()) return found->second;
    if (m_failedCustomShaders.count(key)) return m_meshPipeline;

    const std::string path = FileSystem::Join(m_assetRoot, scene.CustomShaderSpv);
    const std::vector<uint8_t> data = FileSystem::ReadBinary(path);
    if (data.size() < 4 || data.size() % 4 != 0) {
        HX_LOG_WARN("自定义片元着色器无效：%s", path.c_str());
        m_failedCustomShaders.insert(key);
        return m_meshPipeline;
    }
    std::vector<uint32_t> words(data.size() / 4);
    std::memcpy(words.data(), data.data(), data.size());
    VkPipeline pipeline = BuildPipeline(*m_context, shaders::kMeshVert, shaders::kMeshVertSize, words.data(),
                                        static_cast<uint32_t>(words.size()), false);
    if (pipeline == VK_NULL_HANDLE) {
        HX_LOG_WARN("自定义片元着色器管线创建失败：%s", path.c_str());
        m_failedCustomShaders.insert(key);
        return m_meshPipeline;
    }
    HX_LOG_INFO("已应用场景自定义 GLSL 片元着色器：%s", path.c_str());
    m_customPipelines[key] = pipeline;
    return pipeline;
}

void ForwardRenderer::DestroyCustomPipelines() {
    if (!m_context) return;
    for (auto& entry : m_customPipelines) {
        if (entry.second) vkDestroyPipeline(m_context->Device, entry.second, nullptr);
    }
    m_customPipelines.clear();
    m_failedCustomShaders.clear();
}

void ForwardRenderer::DestroyAssetCaches() {
    if (!m_context) return;
    m_terrains.clear();
    DestroyCustomPipelines();
    m_spineInstances.clear();
    m_skeletals.clear();
    m_meshes.clear();
    m_textures.clear();
    m_textureSets.clear();
    m_whiteTexture.Destroy(*m_context);
}

void ForwardRenderer::ClearAssetCaches() {
    if (!m_context) return;
    m_context->WaitIdle();
    DestroyAssetCaches();
    // Recreate the white fallback so the next frame can always bind set 1.
    TexturePixels white;
    white.Width = 1;
    white.Height = 1;
    white.RGBA = {255, 255, 255, 255};
    if (!m_whiteTexture.Create(*m_context, white)) return;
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
    vkUpdateDescriptorSets(m_context->Device, 1, &write, 0, nullptr);
}

bool ForwardRenderer::CreateShadowResources(VulkanContext& context) {
    constexpr uint32_t kShadowSize = 2048;
    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.extent = {kShadowSize, kShadowSize, 1};
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 3;
    imageInfo.format = VK_FORMAT_D32_SFLOAT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    imageInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateImage(context.Device, &imageInfo, nullptr, &m_shadowImage) != VK_SUCCESS) return false;
    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(context.Device, m_shadowImage, &requirements);
    VkMemoryAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocate.allocationSize = requirements.size;
    allocate.memoryTypeIndex = FindMemoryType(context, requirements.memoryTypeBits,
                                              VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vkAllocateMemory(context.Device, &allocate, nullptr, &m_shadowMemory) != VK_SUCCESS) return false;
    vkBindImageMemory(context.Device, m_shadowImage, m_shadowMemory, 0);

    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = m_shadowImage;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    viewInfo.format = VK_FORMAT_D32_SFLOAT;
    viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    viewInfo.subresourceRange.levelCount = 1;
    viewInfo.subresourceRange.layerCount = 3;
    if (vkCreateImageView(context.Device, &viewInfo, nullptr, &m_shadowView) != VK_SUCCESS) return false;
    for (int layer = 0; layer < 3; ++layer) {
        VkImageViewCreateInfo layerViewInfo = viewInfo;
        layerViewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        layerViewInfo.subresourceRange.baseArrayLayer = static_cast<uint32_t>(layer);
        layerViewInfo.subresourceRange.layerCount = 1;
        if (vkCreateImageView(context.Device, &layerViewInfo, nullptr, &m_shadowLayerViews[layer]) != VK_SUCCESS) {
            return false;
        }
    }

    VkSamplerCreateInfo samplerInfo{};
    samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    samplerInfo.magFilter = VK_FILTER_LINEAR;
    samplerInfo.minFilter = VK_FILTER_LINEAR;
    samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    samplerInfo.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    if (vkCreateSampler(context.Device, &samplerInfo, nullptr, &m_shadowSampler) != VK_SUCCESS) return false;

    VkAttachmentDescription depthAttachment{};
    depthAttachment.format = VK_FORMAT_D32_SFLOAT;
    depthAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
    depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depthAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depthAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    depthAttachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    VkAttachmentReference depthReference{0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 0;
    subpass.pDepthStencilAttachment = &depthReference;
    VkSubpassDependency dependencies[2]{};
    dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[0].dstSubpass = 0;
    dependencies[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    dependencies[0].dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dependencies[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    dependencies[0].dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dependencies[1].srcSubpass = 0;
    dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[1].srcStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                   VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dependencies[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    dependencies[1].srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dependencies[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    VkAttachmentReference unused{};
    (void)unused;
    VkRenderPassCreateInfo renderPassInfo{};
    renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    renderPassInfo.attachmentCount = 1;
    renderPassInfo.pAttachments = &depthAttachment;
    renderPassInfo.subpassCount = 1;
    renderPassInfo.pSubpasses = &subpass;
    renderPassInfo.dependencyCount = 2;
    renderPassInfo.pDependencies = dependencies;
    if (vkCreateRenderPass(context.Device, &renderPassInfo, nullptr, &m_shadowRenderPass) != VK_SUCCESS) return false;

    VkFramebufferCreateInfo framebufferInfo{};
    framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    framebufferInfo.renderPass = m_shadowRenderPass;
    framebufferInfo.attachmentCount = 1;
    framebufferInfo.width = kShadowSize;
    framebufferInfo.height = kShadowSize;
    framebufferInfo.layers = 1;
    for (int layer = 0; layer < 3; ++layer) {
        framebufferInfo.pAttachments = &m_shadowLayerViews[layer];
        if (vkCreateFramebuffer(context.Device, &framebufferInfo, nullptr, &m_shadowFramebuffers[layer]) !=
                VK_SUCCESS ||
            m_shadowFramebuffers[layer] == VK_NULL_HANDLE) {
            return false;
        }
    }

    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    pushRange.size = sizeof(Mat4) * 2;
    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushRange;
    if (vkCreatePipelineLayout(context.Device, &layoutInfo, nullptr, &m_shadowPipelineLayout) != VK_SUCCESS) {
        return false;
    }

    VkShaderModule vertex = CreateShaderModule(context.Device, shaders::kShadowVert, shaders::kShadowVertSize);
    VkShaderModule fragment = CreateShaderModule(context.Device, shaders::kShadowFrag, shaders::kShadowFragSize);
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
    VkVertexInputBindingDescription binding{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attribute{0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, Position)};
    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &binding;
    vertexInput.vertexAttributeDescriptionCount = 1;
    vertexInput.pVertexAttributeDescriptions = &attribute;
    VkPipelineInputAssemblyStateCreateInfo input{};
    input.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    input.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    raster.depthBiasEnable = VK_TRUE;
    raster.depthBiasConstantFactor = 1.5f;
    raster.depthBiasSlopeFactor = 2.0f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depthState{};
    depthState.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthState.depthTestEnable = VK_TRUE;
    depthState.depthWriteEnable = VK_TRUE;
    depthState.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendStateCreateInfo colorBlend{};
    colorBlend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    const VkDynamicState dynamicStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamicStates;
    VkGraphicsPipelineCreateInfo pipelineInfo{};
    pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipelineInfo.stageCount = 2;
    pipelineInfo.pStages = stages;
    pipelineInfo.pVertexInputState = &vertexInput;
    pipelineInfo.pInputAssemblyState = &input;
    pipelineInfo.pViewportState = &viewportState;
    pipelineInfo.pRasterizationState = &raster;
    pipelineInfo.pMultisampleState = &multisample;
    pipelineInfo.pDepthStencilState = &depthState;
    pipelineInfo.pColorBlendState = &colorBlend;
    pipelineInfo.pDynamicState = &dynamic;
    pipelineInfo.layout = m_shadowPipelineLayout;
    pipelineInfo.renderPass = m_shadowRenderPass;
    pipelineInfo.subpass = 0;
    const VkResult result = vkCreateGraphicsPipelines(context.Device, m_pipelineCache, 1, &pipelineInfo, nullptr,
                                                      &m_shadowPipeline);
    vkDestroyShaderModule(context.Device, vertex, nullptr);
    vkDestroyShaderModule(context.Device, fragment, nullptr);
    if (result != VK_SUCCESS) return false;

    VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.maxSets = 1;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    if (vkCreateDescriptorPool(context.Device, &poolInfo, nullptr, &m_shadowDescriptorPool) != VK_SUCCESS) {
        return false;
    }
    VkDescriptorSetAllocateInfo allocateSet{};
    allocateSet.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocateSet.descriptorPool = m_shadowDescriptorPool;
    allocateSet.descriptorSetCount = 1;
    allocateSet.pSetLayouts = &m_shadowSetLayout;
    if (vkAllocateDescriptorSets(context.Device, &allocateSet, &m_shadowSet) != VK_SUCCESS) return false;
    VkDescriptorImageInfo shadowInfo{};
    shadowInfo.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    shadowInfo.imageView = m_shadowView;
    shadowInfo.sampler = m_shadowSampler;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = m_shadowSet;
    write.dstBinding = 0;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.descriptorCount = 1;
    write.pImageInfo = &shadowInfo;
    vkUpdateDescriptorSets(context.Device, 1, &write, 0, nullptr);
    return true;
}

VkPipeline ForwardRenderer::BuildPipeline(VulkanContext& context, const uint32_t* vertexSpirv,
                                          uint32_t vertexWords, const uint32_t* fragmentSpirv,
                                          uint32_t fragmentWords, bool gridPipeline) {
    VkShaderModule vertexModule = CreateShaderModule(context.Device, vertexSpirv, vertexWords);
    VkShaderModule fragmentModule = CreateShaderModule(context.Device, fragmentSpirv, fragmentWords);
    if (!vertexModule || !fragmentModule) {
        if (vertexModule) vkDestroyShaderModule(context.Device, vertexModule, nullptr);
        if (fragmentModule) vkDestroyShaderModule(context.Device, fragmentModule, nullptr);
        return VK_NULL_HANDLE;
    }

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexModule;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragmentModule;
    stages[1].pName = "main";

    VkVertexInputBindingDescription vertexBinding{};
    vertexBinding.binding = 0;
    vertexBinding.stride = sizeof(Vertex);
    vertexBinding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    VkVertexInputAttributeDescription attributes[3]{};
    attributes[0].location = 0;
    attributes[0].binding = 0;
    attributes[0].format = VK_FORMAT_R32G32B32_SFLOAT;
    attributes[0].offset = offsetof(Vertex, Position);
    attributes[1].location = 1;
    attributes[1].binding = 0;
    attributes[1].format = VK_FORMAT_R32G32B32_SFLOAT;
    attributes[1].offset = offsetof(Vertex, Normal);
    attributes[2].location = 2;
    attributes[2].binding = 0;
    attributes[2].format = VK_FORMAT_R32G32_SFLOAT;
    attributes[2].offset = offsetof(Vertex, UV);

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &vertexBinding;
    vertexInput.vertexAttributeDescriptionCount = gridPipeline ? 1u : 3u;
    vertexInput.pVertexAttributeDescriptions = attributes;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = gridPipeline ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    inputAssembly.primitiveRestartEnable = VK_FALSE;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterizer{};
    rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterizer.depthClampEnable = VK_FALSE;
    rasterizer.rasterizerDiscardEnable = VK_FALSE;
    rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
    rasterizer.cullMode = gridPipeline ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT;
    rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterizer.depthBiasEnable = VK_FALSE;
    rasterizer.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    multisampling.sampleShadingEnable = VK_FALSE;

    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_TRUE;
    depthStencil.depthWriteEnable = VK_TRUE;
    depthStencil.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    depthStencil.depthBoundsTestEnable = VK_FALSE;
    depthStencil.stencilTestEnable = VK_FALSE;

    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    blendAttachment.blendEnable = gridPipeline ? VK_TRUE : VK_FALSE;
    blendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
    blendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;

    VkPipelineColorBlendStateCreateInfo colorBlend{};
    colorBlend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlend.logicOpEnable = VK_FALSE;
    colorBlend.attachmentCount = 1;
    colorBlend.pAttachments = &blendAttachment;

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
    pipelineInfo.renderPass = m_renderPass;
    pipelineInfo.subpass = 0;

    VkPipeline pipeline = VK_NULL_HANDLE;
    const VkResult result = vkCreateGraphicsPipelines(context.Device, m_pipelineCache, 1, &pipelineInfo, nullptr, &pipeline);
    vkDestroyShaderModule(context.Device, vertexModule, nullptr);
    vkDestroyShaderModule(context.Device, fragmentModule, nullptr);
    if (result != VK_SUCCESS) {
        HX_LOG_ERROR("创建图形管线失败：%s", VkResultName(result));
        return VK_NULL_HANDLE;
    }
    return pipeline;
}

void ForwardRenderer::UpdateFrame(VulkanContext& context, uint32_t frameIndex, const Camera& camera,
                                  const Scene& scene) {
    if (frameIndex >= m_frameBuffers.size()) return;

    FrameUniforms uniforms{};
    uniforms.ViewProjection = camera.ViewProjection();
    uniforms.LightDirection = Vec4(Normalize(scene.LightDirection), 0.0f);
    uniforms.CameraPosition = Vec4(camera.Position(), 1.0f);
    static const auto start = std::chrono::steady_clock::now();
    const float time = std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
    uniforms.AmbientTime = Vec4{scene.Ambient, scene.Ambient * 0.9f, scene.Ambient * 1.1f, time};
    uniforms.LightCount = Vec4{1.0f + static_cast<float>(std::min<size_t>(7, scene.PointLights.size())), 0.0f, 0.0f, 0.0f};
    uniforms.Lights[0].Position = Vec4(Normalize(scene.LightDirection), 0.0f);
    uniforms.Lights[0].Color = Vec4{1.0f, 1.0f, 1.0f, 1.0f};
    uniforms.Lights[0].Params = Vec4{1.0f, 0.0f, 0.0f, 0.0f};
    for (size_t i = 0; i < std::min<size_t>(7, scene.PointLights.size()); ++i) {
        const PointLight& light = scene.PointLights[i];
        uniforms.Lights[i + 1].Position = Vec4(light.Position, 1.0f);
        uniforms.Lights[i + 1].Color = Vec4(light.Color, 1.0f);
        uniforms.Lights[i + 1].Params = Vec4{light.Intensity, light.Radius, 0.0f, 0.0f};
    }
    uniforms.LightSpace[0] = ComputeLightSpace(scene, 0);
    uniforms.LightSpace[1] = ComputeLightSpace(scene, 1);
    uniforms.LightSpace[2] = ComputeLightSpace(scene, 2);
    m_lightSpaces[0] = uniforms.LightSpace[0];
    m_lightSpaces[1] = uniforms.LightSpace[1];
    m_lightSpaces[2] = uniforms.LightSpace[2];
    uniforms.CascadeSplits = Vec4{m_cascadeSplits[0], m_cascadeSplits[1], m_cascadeSplits[2], 0.0f};
    uniforms.ShadowParams = Vec4{0.0015f, 0.0f, 0.0f, 0.0f};

    void* data = m_frameBuffers[frameIndex].Map(context);
    std::memcpy(data, &uniforms, sizeof(uniforms));
    m_frameBuffers[frameIndex].Unmap(context);
}

Mat4 ForwardRenderer::ComputeLightSpace(const Scene& scene, int cascade) const {
    Vec3 center{0.0f, 0.0f, 0.0f};
    float radius = 8.0f;
    if (!scene.Entities.empty()) {
        Vec3 min = scene.Entities.front().Position;
        Vec3 max = min;
        for (const Entity& entity : scene.Entities) {
            const float extent = std::max({std::abs(entity.Scale.x), std::abs(entity.Scale.y),
                                           std::abs(entity.Scale.z), 0.5f});
            min.x = std::min(min.x, entity.Position.x - extent);
            min.y = std::min(min.y, entity.Position.y - extent);
            min.z = std::min(min.z, entity.Position.z - extent);
            max.x = std::max(max.x, entity.Position.x + extent);
            max.y = std::max(max.y, entity.Position.y + extent);
            max.z = std::max(max.z, entity.Position.z + extent);
        }
        center = (min + max) * 0.5f;
        radius = std::max(6.0f, Length(max - min) * 0.55f);
    }
    const float cascadeScale = cascade == 0 ? 1.0f : (cascade == 1 ? 2.6f : 6.0f);
    radius *= cascadeScale;
    center += Normalize(scene.LightDirection) * (radius * 0.05f);
    const Vec3 lightDirection = Normalize(scene.LightDirection);
    const Vec3 eye = center - lightDirection * (radius * 2.2f);
    Vec3 up{0.0f, 1.0f, 0.0f};
    if (std::abs(Dot(lightDirection, up)) > 0.98f) up = Vec3{0.0f, 0.0f, 1.0f};
    const Mat4 view = Mat4::LookAt(eye, center, up);
    const Mat4 projection = Mat4::Ortho(-radius, radius, -radius, radius, 0.05f, radius * 6.0f);
    return projection * view;
}

void ForwardRenderer::RenderShadowMap(VkCommandBuffer commandBuffer, const Scene& scene, uint32_t frameIndex) {
    if (!m_shadowPipeline || !m_shadowRenderPass) return;
    if (frameIndex >= 3 || m_shadowPools[frameIndex] == VK_NULL_HANDLE) return;
    // Resolve every mesh on the main thread, workers only record Vulkan
    // commands against immutable GPU buffers.
    std::vector<const Mesh*> meshes(scene.Entities.size(), nullptr);
    for (size_t i = 0; i < scene.Entities.size(); ++i) {
        const Entity& entity = scene.Entities[i];
        if (!entity.Visible || entity.Terrain.Enabled) continue;
        if (!entity.ModelAsset.empty() &&
            !(entity.ModelAsset.size() > 7 && entity.ModelAsset.substr(entity.ModelAsset.size() - 7) == ".hxskel")) {
            meshes[i] = GetMesh(entity.ModelAsset);
        } else if (entity.ModelAsset.empty()) {
            meshes[i] = &m_cube;
        }
    }
    vkResetCommandPool(m_context->Device, m_shadowPools[frameIndex], 0);
    Mat4 lightSpaces[3] = {ComputeLightSpace(scene, 0), ComputeLightSpace(scene, 1), ComputeLightSpace(scene, 2)};
    std::thread workers[3];
    for (int cascade = 0; cascade < 3; ++cascade) {
        if (m_shadowFramebuffers[cascade] == VK_NULL_HANDLE) continue;
        workers[cascade] = std::thread([&, cascade]() {
            VkCommandBuffer secondary = m_shadowCommands[frameIndex][cascade];
            VkCommandBufferInheritanceInfo inheritance{};
            inheritance.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO;
            inheritance.renderPass = m_shadowRenderPass;
            inheritance.framebuffer = m_shadowFramebuffers[cascade];
            VkCommandBufferBeginInfo begin{};
            begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
            begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT |
                          VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT;
            begin.pInheritanceInfo = &inheritance;
            if (vkBeginCommandBuffer(secondary, &begin) != VK_SUCCESS) return;
            VkViewport viewport{0.0f, 0.0f, 2048.0f, 2048.0f, 0.0f, 1.0f};
            VkRect2D scissor{{0, 0}, {2048, 2048}};
            vkCmdSetViewport(secondary, 0, 1, &viewport);
            vkCmdSetScissor(secondary, 0, 1, &scissor);
            vkCmdBindPipeline(secondary, VK_PIPELINE_BIND_POINT_GRAPHICS, m_shadowPipeline);
            const VkDeviceSize offset = 0;
            for (size_t i = 0; i < meshes.size(); ++i) {
                const Mesh* mesh = meshes[i];
                if (!mesh || !mesh->VertexBuffer()) continue;
                struct ShadowPush {
                    Mat4 LightSpace;
                    Mat4 Model;
                } push{lightSpaces[cascade], scene.Entities[i].WorldMatrix()};
                VkBuffer vertexBuffer = mesh->VertexBuffer();
                vkCmdBindVertexBuffers(secondary, 0, 1, &vertexBuffer, &offset);
                vkCmdPushConstants(secondary, m_shadowPipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(push),
                                   &push);
                if (mesh->IsIndexed()) {
                    vkCmdBindIndexBuffer(secondary, mesh->IndexBuffer(), 0, VK_INDEX_TYPE_UINT32);
                    vkCmdDrawIndexed(secondary, mesh->IndexCount(), 1, 0, 0, 0);
                } else {
                    vkCmdDraw(secondary, mesh->VertexCount(), 1, 0, 0);
                }
            }
            vkEndCommandBuffer(secondary);
        });
    }
    for (int cascade = 0; cascade < 3; ++cascade) {
        if (workers[cascade].joinable()) workers[cascade].join();
    }
    for (int cascade = 0; cascade < 3; ++cascade) {
        if (m_shadowFramebuffers[cascade] == VK_NULL_HANDLE) continue;
        VkClearValue clear{};
        clear.depthStencil = {1.0f, 0};
        VkRenderPassBeginInfo begin{};
        begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        begin.renderPass = m_shadowRenderPass;
        begin.framebuffer = m_shadowFramebuffers[cascade];
        begin.renderArea.extent = {2048, 2048};
        begin.clearValueCount = 1;
        begin.pClearValues = &clear;
        vkCmdBeginRenderPass(commandBuffer, &begin, VK_SUBPASS_CONTENTS_SECONDARY_COMMAND_BUFFERS);
        VkCommandBuffer secondary = m_shadowCommands[frameIndex][cascade];
        vkCmdExecuteCommands(commandBuffer, 1, &secondary);
        vkCmdEndRenderPass(commandBuffer);
    }
}

void ForwardRenderer::DestroyShadowResources() {
    if (!m_context) return;
    if (m_shadowPipeline) vkDestroyPipeline(m_context->Device, m_shadowPipeline, nullptr);
    if (m_shadowPipelineLayout) vkDestroyPipelineLayout(m_context->Device, m_shadowPipelineLayout, nullptr);
    if (m_shadowDescriptorPool) vkDestroyDescriptorPool(m_context->Device, m_shadowDescriptorPool, nullptr);
    for (VkFramebuffer framebuffer : m_shadowFramebuffers) {
        if (framebuffer) vkDestroyFramebuffer(m_context->Device, framebuffer, nullptr);
    }
    if (m_shadowRenderPass) vkDestroyRenderPass(m_context->Device, m_shadowRenderPass, nullptr);
    if (m_shadowSampler) vkDestroySampler(m_context->Device, m_shadowSampler, nullptr);
    for (VkImageView layerView : m_shadowLayerViews) {
        if (layerView) vkDestroyImageView(m_context->Device, layerView, nullptr);
    }
    if (m_shadowView) vkDestroyImageView(m_context->Device, m_shadowView, nullptr);
    if (m_shadowImage) vkDestroyImage(m_context->Device, m_shadowImage, nullptr);
    if (m_shadowMemory) vkFreeMemory(m_context->Device, m_shadowMemory, nullptr);
    if (m_shadowSetLayout) vkDestroyDescriptorSetLayout(m_context->Device, m_shadowSetLayout, nullptr);
    for (VkCommandPool& pool : m_shadowPools) {
        if (pool) vkDestroyCommandPool(m_context->Device, pool, nullptr);
        pool = VK_NULL_HANDLE;
    }
    m_shadowPipeline = VK_NULL_HANDLE;
    m_shadowPipelineLayout = VK_NULL_HANDLE;
    m_shadowDescriptorPool = VK_NULL_HANDLE;
    m_shadowFramebuffers = {};
    m_shadowRenderPass = VK_NULL_HANDLE;
    m_shadowSampler = VK_NULL_HANDLE;
    m_shadowLayerViews = {};
    m_shadowView = VK_NULL_HANDLE;
    m_shadowImage = VK_NULL_HANDLE;
    m_shadowMemory = VK_NULL_HANDLE;
    m_shadowSetLayout = VK_NULL_HANDLE;
    m_shadowSet = VK_NULL_HANDLE;
}

bool ForwardRenderer::HitTestSpine(const Scene& scene, const Entity& entity, float mouseX, float mouseY,
                                   float imageX, float imageY, float imageWidth, float imageHeight) const {
    if (entity.SpineAsset.empty() || imageWidth <= 0.0f || imageHeight <= 0.0f) return false;
    std::string folder = entity.SpineAsset;
    std::string atlasPath = entity.SpineAtlas;
    std::string skeletonPath = entity.SpineSkeleton;
    const auto resolve = [&](std::string& path) {
        if (!path.empty() && !m_assetRoot.empty() && !(path.size() > 2 && path[1] == ':')) {
            path = FileSystem::Join(m_assetRoot, path);
        }
    };
    resolve(folder);
    resolve(atlasPath);
    resolve(skeletonPath);
    const std::string cacheKey = folder + "|" + atlasPath + "|" + skeletonPath;
    auto found = m_spineInstances.find(cacheKey);
    if (found == m_spineInstances.end()) {
        auto instance = std::make_unique<SpineInstance>();
        if (!instance->Load(*m_context, folder, atlasPath, skeletonPath)) {
            m_spineInstances.emplace(cacheKey, nullptr);
            return false;
        }
        found = m_spineInstances.emplace(cacheKey, std::move(instance)).first;
    }
    if (!found->second || !found->second->IsLoaded()) return false;
    float bx = 0.0f;
    float by = 0.0f;
    float bw = 1.0f;
    float bh = 1.0f;
    found->second->Bounds(bx, by, bw, bh);
    const float viewHeight = std::max(0.5f, scene.OrthoHeight);
    const float aspect = imageWidth / imageHeight;
    const float viewWidth = viewHeight * aspect;
    const float pxX = imageWidth / viewWidth;
    const float pxY = imageHeight / viewHeight;
    const float centerX = (entity.Position.x + viewWidth * 0.5f) * pxX;
    const float centerY = (viewHeight * 0.5f - entity.Position.y) * pxY;
    const float screenW = std::abs(entity.Scale.x) * pxX;
    const float screenH = std::abs(entity.Scale.y) * pxY;
    const float localX = mouseX - imageX;
    const float localY = mouseY - imageY;
    return localX >= centerX - screenW * 0.5f && localX <= centerX + screenW * 0.5f &&
           localY >= centerY - screenH * 0.5f && localY <= centerY + screenH * 0.5f;
}

void ForwardRenderer::RenderScene(VkCommandBuffer commandBuffer, const Scene& scene, VkExtent2D viewport,
                                  uint32_t frameIndex) {
    if (!m_meshPipeline || frameIndex >= m_descriptorSets.size() || viewport.width == 0 || viewport.height == 0) {
        return;
    }

    VkViewport vkViewport{};
    vkViewport.width = static_cast<float>(viewport.width);
    vkViewport.height = static_cast<float>(viewport.height);
    vkViewport.maxDepth = 1.0f;
    vkCmdSetViewport(commandBuffer, 0, 1, &vkViewport);

    VkRect2D scissor{};
    scissor.extent = viewport;
    vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

    VkDescriptorSet frameSet = m_descriptorSets[frameIndex];
    vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineLayout, 0, 1, &frameSet, 0,
                            nullptr);
    vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineLayout, 1, 1,
                            &m_whiteTextureSet, 0, nullptr);
    if (m_shadowSet != VK_NULL_HANDLE) {
        vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineLayout, 2, 1,
                                &m_shadowSet, 0, nullptr);
    }

    m_lastDrawCalls = 0;
    const VkDeviceSize offset = 0;
    vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                      (m_viewMode == 1 && scene.CustomShaderSpv.empty()) ? m_unlitPipeline
                                                                          : GetCustomPipeline(scene));
    if (!scene.Is2D && m_cube.VertexBuffer()) {
        // A subtle ground plane makes directional shadows readable while the
        // line grid remains an editor-only overlay.
        VkBuffer groundVertices = m_cube.VertexBuffer();
        vkCmdBindVertexBuffers(commandBuffer, 0, 1, &groundVertices, &offset);
        PushConstants groundPush{Mat4::FromTRS(Vec3{0.0f, scene.GridHeight - 0.04f, 0.0f}, Vec3{},
                                               Vec3{60.0f, 0.04f, 60.0f}),
                                 Vec4{0.12f, 0.14f, 0.17f, 1.0f},
                                 Vec4{0.0f, 0.85f, 0.5f, 0.0f}};
        vkCmdPushConstants(commandBuffer, m_pipelineLayout,
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(groundPush),
                           &groundPush);
        vkCmdDraw(commandBuffer, m_cube.VertexCount(), 1, 0, 0);
        ++m_lastDrawCalls;
    }

    std::vector<const Entity*> drawOrder;
    drawOrder.reserve(scene.Entities.size());
    for (const Entity& entity : scene.Entities) drawOrder.push_back(&entity);
    if (scene.Is2D) {
        std::stable_sort(drawOrder.begin(), drawOrder.end(), [](const Entity* a, const Entity* b) {
            return a->Layer < b->Layer;
        });
    }
    for (const Entity* entityPtr : drawOrder) {
        const Entity& entity = *entityPtr;
        if (!entity.Visible) continue;
        if (!entity.Terrain.Enabled) {
            const float radius = std::max({std::abs(entity.Scale.x), std::abs(entity.Scale.y),
                                           std::abs(entity.Scale.z), 0.5f}) * 0.9f;
            if (!SphereInsideFrustum(scene.ViewCamera.ViewProjection(), entity.Position, radius)) {
                continue;
            }
        }
        if (entity.Terrain.Enabled) {
            auto& runtimePtr = m_terrains[&entity];
            if (!runtimePtr) runtimePtr = std::make_unique<TerrainRuntime>();
            TerrainRuntime& runtime = *runtimePtr;
            if (runtime.Revision != entity.Terrain.Revision) {
                // Terrain geometry is rebuilt while dragging in the editor.
                // The previous vertex/index buffers may still be referenced by
                // an in-flight frame, so finish them before recreating.
                vkDeviceWaitIdle(m_context->Device);
                if (!BuildTerrainMesh(*m_context, entity, runtime)) {
                    continue;
                }
            }
            if (runtime.GpuMesh.IsIndexed()) {
                VkBuffer vertexBuffer = runtime.GpuMesh.VertexBuffer();
                vkCmdBindVertexBuffers(commandBuffer, 0, 1, &vertexBuffer, &offset);
                vkCmdBindIndexBuffer(commandBuffer, runtime.GpuMesh.IndexBuffer(), 0, VK_INDEX_TYPE_UINT32);
                Texture2D* texture = GetTexture(entity.TextureAsset);
                VkDescriptorSet textureSet = GetTextureSet(texture);
                vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineLayout, 1, 1,
                                        &textureSet, 0, nullptr);
                PushConstants push{entity.WorldMatrix(), entity.Color,
                                   Vec4{entity.Metallic, entity.Roughness, entity.ToonThreshold,
                                        entity.Toon ? 1.0f : 0.0f}};
                vkCmdPushConstants(commandBuffer, m_pipelineLayout,
                                   VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push),
                                   &push);
                vkCmdDrawIndexed(commandBuffer, runtime.GpuMesh.IndexCount(), 1, 0, 0, 0);
                ++m_lastDrawCalls;
            }
            continue;
        }
        if (scene.Is2D && !entity.SpineAsset.empty()) {
            std::string folder = entity.SpineAsset;
            std::string atlasPath = entity.SpineAtlas;
            std::string skeletonPath = entity.SpineSkeleton;
            const auto resolve = [&](std::string& path) {
                if (!path.empty() && !m_assetRoot.empty() && !(path.size() > 2 && path[1] == ':')) {
                    path = FileSystem::Join(m_assetRoot, path);
                }
            };
            resolve(folder);
            resolve(atlasPath);
            resolve(skeletonPath);
            const std::string cacheKey = folder + "|" + atlasPath + "|" + skeletonPath;
            auto found = m_spineInstances.find(cacheKey);
            if (found == m_spineInstances.end()) {
                auto instance = std::make_unique<SpineInstance>();
                if (instance->Load(*m_context, folder, atlasPath, skeletonPath)) {
                    found = m_spineInstances.emplace(cacheKey, std::move(instance)).first;
                } else {
                    HX_LOG_WARN("Spine 实体 %s 加载失败：%s；使用预览图", entity.Name.c_str(),
                                instance->LastError().c_str());
                    found = m_spineInstances.emplace(cacheKey, nullptr).first;
                }
            }
            if (found->second && found->second->IsLoaded()) {
                std::vector<SpineDrawBatch> batches;
                found->second->BuildBatches(scene, entity, viewport.width, viewport.height, batches);
                if (!batches.empty()) {
                    m_spineRenderer.Render(commandBuffer, viewport.width, viewport.height, batches, frameIndex);
                    ++m_lastDrawCalls;
                    continue;
                }
            }
        }
        Mesh* mesh = nullptr;
        if (entity.ModelAsset.size() > 7 && entity.ModelAsset.substr(entity.ModelAsset.size() - 7) == ".hxskel") {
            SkeletalRuntime* skeletal = GetSkeletal(entity.ModelAsset);
            if (skeletal && !skeletal->Data.Frames.empty()) {
                const int frameCount = static_cast<int>(skeletal->Data.Frames.size());
                const float time = std::max(0.0f, entity.SkeletalTime);
                int frame = static_cast<int>(time * skeletal->Data.Fps);
                frame = ((frame % frameCount) + frameCount) % frameCount;
                if (frame != skeletal->CurrentFrame) {
                    skeletal->GpuMesh->UpdateVertices(*m_context, skeletal->Data.Frames[frame]);
                    skeletal->CurrentFrame = frame;
                }
                mesh = skeletal->GpuMesh.get();
            }
        } else if (!entity.ModelAsset.empty()) {
            mesh = GetMesh(entity.ModelAsset);
        } else if (!entity.TextureAsset.empty()) {
            mesh = &m_quad;
        } else {
            mesh = &m_cube;
        }
        if (!mesh) mesh = &m_cube;

        VkBuffer vertexBuffer = mesh->VertexBuffer();
        vkCmdBindVertexBuffers(commandBuffer, 0, 1, &vertexBuffer, &offset);
        if (mesh->IsIndexed()) {
            vkCmdBindIndexBuffer(commandBuffer, mesh->IndexBuffer(), 0, VK_INDEX_TYPE_UINT32);
        }

        std::string texturePath = entity.TextureAsset;
        if (entity.FrameCount > 0 && !entity.FrameDirectory.empty()) {
            int frame = static_cast<int>(entity.FrameTime * std::max(1.0f, entity.FrameFps));
            frame = ((frame % entity.FrameCount) + entity.FrameCount) % entity.FrameCount + 1;
            char frameName[32]{};
            std::snprintf(frameName, sizeof(frameName), "/frame_%05d.bmp", frame);
            texturePath = entity.FrameDirectory + frameName;
        }
        Texture2D* texture = GetTexture(texturePath);
        VkDescriptorSet textureSet = GetTextureSet(texture);
        vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineLayout, 1, 1, &textureSet, 0,
                                nullptr);

        Mat4 model = entity.WorldMatrix();
        if (scene.Is2D) {
            model = model * Mat4::Scale(Vec3{entity.RectSize.x, entity.RectSize.y, 1.0f});
        }
        if (scene.Is2D) model = Mat4::Translation(Vec3{0.0f, 0.0f, static_cast<float>(entity.Layer) * 0.01f}) * model;
        PushConstants push{model, entity.Color,
                           Vec4{entity.Metallic, entity.Roughness, entity.ToonThreshold,
                                entity.Toon ? 1.0f : 0.0f}};
        vkCmdPushConstants(commandBuffer, m_pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                           0, sizeof(push), &push);
        if (mesh->IsIndexed()) {
            vkCmdDrawIndexed(commandBuffer, mesh->IndexCount(), 1, 0, 0, 0);
        } else {
            vkCmdDraw(commandBuffer, mesh->VertexCount(), 1, 0, 0);
        }
        ++m_lastDrawCalls;
    }

    if (scene.Is2D) return;
    vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_gridPipeline);
    VkBuffer gridVertices = m_grid.VertexBuffer();
    vkCmdBindVertexBuffers(commandBuffer, 0, 1, &gridVertices, &offset);
    const Vec3 gridCenter = scene.ViewCamera.Position();
    PushConstants gridPush{Mat4::Translation(Vec3{std::floor(gridCenter.x), scene.GridHeight,
                                                  std::floor(gridCenter.z)}),
                           Vec4{0.55f, 0.62f, 0.72f, scene.GridAlpha}};
    vkCmdPushConstants(commandBuffer, m_pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                       sizeof(gridPush), &gridPush);
    vkCmdDraw(commandBuffer, m_grid.VertexCount(), 1, 0, 0);
    ++m_lastDrawCalls;
}

void ForwardRenderer::Shutdown() {
    if (!m_context) return;
    VulkanContext& context = *m_context;
    context.WaitIdle();
    DestroyAssetCaches();
    m_spineRenderer.Shutdown();
    m_cube.Destroy(context);
    m_quad.Destroy(context);
    DestroyShadowResources();
    m_grid.Destroy(context);
    for (Buffer& buffer : m_frameBuffers) buffer.Destroy(context);
    m_descriptorSets.clear();

    if (m_meshPipeline) vkDestroyPipeline(context.Device, m_meshPipeline, nullptr);
    if (m_unlitPipeline) vkDestroyPipeline(context.Device, m_unlitPipeline, nullptr);
    if (m_gridPipeline) vkDestroyPipeline(context.Device, m_gridPipeline, nullptr);
    if (m_pipelineLayout) vkDestroyPipelineLayout(context.Device, m_pipelineLayout, nullptr);
    if (m_descriptorPool) vkDestroyDescriptorPool(context.Device, m_descriptorPool, nullptr);
    if (m_texturePool) vkDestroyDescriptorPool(context.Device, m_texturePool, nullptr);
    if (m_setLayout) vkDestroyDescriptorSetLayout(context.Device, m_setLayout, nullptr);
    if (m_textureSetLayout) vkDestroyDescriptorSetLayout(context.Device, m_textureSetLayout, nullptr);
    if (m_pipelineCache) {
        size_t cacheSize = 0;
        vkGetPipelineCacheData(context.Device, m_pipelineCache, &cacheSize, nullptr);
        if (cacheSize > 0) {
            std::vector<uint8_t> cacheData(cacheSize);
            vkGetPipelineCacheData(context.Device, m_pipelineCache, &cacheSize, cacheData.data());
            FileSystem::WriteBinary(FileSystem::Join(FileSystem::ExecutableDir(), "Cache/pipeline.cache"),
                                    cacheData.data(), cacheData.size());
        }
        vkDestroyPipelineCache(context.Device, m_pipelineCache, nullptr);
        m_pipelineCache = VK_NULL_HANDLE;
    }

    m_meshPipeline = VK_NULL_HANDLE;
    m_unlitPipeline = VK_NULL_HANDLE;
    m_gridPipeline = VK_NULL_HANDLE;
    m_pipelineLayout = VK_NULL_HANDLE;
    m_descriptorPool = VK_NULL_HANDLE;
    m_texturePool = VK_NULL_HANDLE;
    m_setLayout = VK_NULL_HANDLE;
    m_textureSetLayout = VK_NULL_HANDLE;
    m_whiteTextureSet = VK_NULL_HANDLE;
    m_context = nullptr;
}

} // namespace hx
