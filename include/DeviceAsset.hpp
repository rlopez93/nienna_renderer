#pragma once

#include "Allocator.hpp"
#include "Asset.hpp"
#include "Command.hpp"
#include "Device.hpp"
#include "DrawItem.hpp"

#include <unordered_map>
#include <vector>

#include <vulkan/vulkan_hash.hpp>
#include <vulkan/vulkan_raii.hpp>

struct Scene;

struct DevicePrimitive {
    vma::raii::Buffer vertexBuffer = nullptr;
    vma::raii::Buffer indexBuffer  = nullptr;
    std::uint32_t     indexCount   = 0u;
};

struct DeviceMesh {
    std::vector<DevicePrimitive> primitives;
};

struct DeviceAsset {
    void create(
        Asset const& asset,
        Scene const& scene,
        Device&      device,
        Command&     command,
        Allocator&   allocator);

    void updateDescriptorSet(
        Device&                  device,
        vk::DescriptorSet        descriptorSet,
        vma::raii::Buffer const& frameUBO,
        vma::raii::Buffer const& meshInstancesSSBO) const;

    std::vector<DrawItem> opaqueDraws;
    std::vector<DrawItem> transparentDraws;

    std::vector<DeviceMesh> meshes;

    std::vector<vma::raii::Image>    textureImages;
    std::vector<vk::raii::ImageView> srgbTextureImageViews;
    std::vector<vk::raii::ImageView> linearTextureImageViews;

    vma::raii::Buffer materialsSSBO = nullptr;

    std::vector<vk::Sampler>       samplerHandles;
    std::vector<vk::raii::Sampler> uniqueSamplers;

    std::unordered_map<vk::SamplerCreateInfo, std::uint32_t> samplerCache;
};
