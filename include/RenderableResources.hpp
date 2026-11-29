#pragma once

#include "Allocator.hpp"
#include "Command.hpp"
#include "Device.hpp"
#include "DrawItem.hpp"
#include "RenderAsset.hpp"

#include <unordered_map>
#include <vector>

#include <vulkan/vulkan_hash.hpp>
#include <vulkan/vulkan_raii.hpp>

struct SceneView;

struct RenderableResources {
    void create(
        RenderAsset const& asset,
        SceneView const&   sceneView,
        Device&            device,
        Command&           command,
        Allocator&         allocator);

    void updateDescriptorSet(
        Device&                  device,
        vk::DescriptorSet        descriptorSet,
        vma::raii::Buffer const& frameUBO,
        vma::raii::Buffer const& nodeInstancesSSBO) const;

    std::vector<DrawItem> opaqueDraws;
    std::vector<DrawItem> transparentDraws;

    std::vector<vma::raii::Buffer> indexBuffers;
    std::vector<vma::raii::Buffer> vertexBuffers;

    std::vector<vma::raii::Image>    textureImages;
    std::vector<vk::raii::ImageView> srgbTextureImageViews;
    std::vector<vk::raii::ImageView> linearTextureImageViews;

    vma::raii::Buffer materialsSSBO = nullptr;

    std::vector<vk::Sampler>       samplerHandles;
    std::vector<vk::raii::Sampler> uniqueSamplers;

    std::unordered_map<vk::SamplerCreateInfo, std::uint32_t> samplerCache;
};
