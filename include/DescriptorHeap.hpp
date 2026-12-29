#pragma once

#include <cstdint>

#include <vulkan/vulkan_raii.hpp>

#include "vma.hpp"

struct Allocator;
struct Device;
struct PhysicalDevice;

// Slot counts, not bytes
inline constexpr std::uint32_t kResourceHeapCapacity = 65536u;
inline constexpr std::uint32_t kSamplerHeapCapacity  = 2048u;

// The reserved range follows the last slot and must be aligned to
// bufferDescriptorAlignment, which the spec limits to 128 bytes.
static_assert(kResourceHeapCapacity % 128u == 0u);

struct DescriptorHeap {
    DescriptorHeap(
        Device const&         device,
        PhysicalDevice const& physicalDevice,
        Allocator const&      allocator);

    [[nodiscard]]
    auto addImage(
        vk::ImageViewCreateInfo const& view,
        vk::DescriptorType             type) -> std::uint32_t;

    [[nodiscard]]
    auto addSampler(vk::SamplerCreateInfo const& sampler) -> std::uint32_t;

    auto bind(vk::raii::CommandBuffer const& cmd) const -> void;

  private:
    struct Heap {
        vma::raii::Buffer   buffer         = nullptr;
        vk::DeviceSize      descriptorSize = 0u;
        std::uint32_t       capacity       = 0u;
        std::uint32_t       nextFreeSlot   = 0u;
        vk::BindHeapInfoEXT bindInfo;
    };

    struct HeapCreateInfo {
        std::uint32_t  capacity;
        vk::DeviceSize descriptorSize;
        vk::DeviceSize reservedRangeSize;
        vk::DeviceSize alignment;
    };

    [[nodiscard]]
    static auto createHeap(
        Device const&         device,
        Allocator const&      allocator,
        HeapCreateInfo const& createInfo) -> Heap;

    [[nodiscard]]
    static auto takeSlot(Heap& heap) -> std::uint32_t;

    Device const& device;
    Heap          resources;
    Heap          samplers;
};
