#pragma once

#include "Allocator.hpp"
#include "Asset.hpp"
#include "Command.hpp"
#include "DescriptorHeap.hpp"
#include "Device.hpp"

#include <vector>

#include <vulkan/vulkan_raii.hpp>

struct DevicePrimitive {
    vma::raii::Buffer vertexBuffer = nullptr;
    vma::raii::Buffer indexBuffer  = nullptr;
    std::uint32_t     indexCount   = 0u;

    // [morph target][vertex], flat
    vma::raii::Buffer positionDeltas = nullptr;
    vma::raii::Buffer normalDeltas   = nullptr;
    vma::raii::Buffer tangentDeltas  = nullptr;
    std::uint32_t     vertexCount    = 0u;
    std::uint32_t     targetCount    = 0u;
};

struct DeviceMesh {
    std::vector<DevicePrimitive> primitives;
};

struct DeviceTexture {
    vma::raii::Image image       = nullptr;
    std::uint32_t    srgbSlot    = 0u;
    std::uint32_t    linearSlot  = 0u;
    std::uint32_t    samplerSlot = 0u;
};

// An Asset uploaded to the GPU; every array keeps the Asset's order.
struct DeviceAsset {
    DeviceAsset(
        Asset const&    asset,
        Device&         device,
        Command&        command,
        Allocator&      allocator,
        DescriptorHeap& heap);

    std::vector<DeviceMesh>    meshes;
    std::vector<DeviceTexture> textures;

    vma::raii::Buffer materialsBuffer = nullptr;
};
