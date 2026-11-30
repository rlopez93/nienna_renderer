#pragma once

#include "Allocator.hpp"
#include "Asset.hpp"
#include "Command.hpp"
#include "Device.hpp"

#include <vector>

#include <vulkan/vulkan_raii.hpp>

struct DevicePrimitive {
    vma::raii::Buffer vertexBuffer = nullptr;
    vma::raii::Buffer indexBuffer  = nullptr;
    std::uint32_t     indexCount   = 0u;
};

struct DeviceMesh {
    std::vector<DevicePrimitive> primitives;
};

struct DeviceTexture {
    vma::raii::Image    image      = nullptr;
    vk::raii::ImageView srgbView   = nullptr;
    vk::raii::ImageView linearView = nullptr;
    vk::Sampler         sampler;
};

struct DeviceAsset {
    void create(
        Asset const& asset,
        Device&      device,
        Command&     command,
        Allocator&   allocator);

    void updateDescriptorSet(
        Device&                  device,
        vk::DescriptorSet        descriptorSet,
        vma::raii::Buffer const& frameUBO,
        vma::raii::Buffer const& meshInstancesSSBO) const;

    std::vector<DeviceMesh>    meshes;
    std::vector<DeviceTexture> textures;

    vma::raii::Buffer materialsSSBO = nullptr;

    std::vector<vk::raii::Sampler> uniqueSamplers;
};
