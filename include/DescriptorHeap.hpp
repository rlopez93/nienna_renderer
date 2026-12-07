#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include <vulkan/vulkan_raii.hpp>

#include "vma.hpp"

struct Allocator;
struct Device;
struct PhysicalDevice;

inline constexpr std::uint32_t kResourceHeapCapacity = 65536u;
inline constexpr std::uint32_t kSamplerHeapCapacity  = 2048u;

struct DescriptorHeap {
    DescriptorHeap(
        Device&               device,
        PhysicalDevice const& physicalDevice,
        Allocator const&      allocator);

    [[nodiscard]]
    auto addImage(vk::ImageViewCreateInfo const& view) -> std::uint32_t;

    [[nodiscard]]
    auto addSampler(vk::SamplerCreateInfo const& sampler) -> std::uint32_t;

    auto bind(vk::raii::CommandBuffer const& cmd) const -> void;

  private:
    struct Heap {
        vma::raii::Buffer   buffer         = nullptr;
        vk::DeviceSize      descriptorSize = 0u;
        std::uint32_t       capacity       = 0u;
        std::uint32_t       next           = 0u;
        vk::BindHeapInfoEXT bindInfo;
    };

    struct HeapLayout {
        std::string_view name;
        std::uint32_t    capacity;
        vk::DeviceSize   descriptorSize;
        vk::DeviceSize   reservedRangeOffset;
        vk::DeviceSize   reservedRangeSize;
        vk::DeviceSize   maxSize;
        vk::DeviceSize   alignment;
    };

    [[nodiscard]]
    static auto createHeap(
        Device const&     device,
        Allocator const&  allocator,
        HeapLayout const& layout) -> Heap;

    [[nodiscard]]
    static auto takeSlot(
        Heap&            heap,
        std::string_view name) -> std::uint32_t;

    static auto copyDescriptor(
        Heap const&                   heap,
        std::uint32_t                 slot,
        std::vector<std::byte> const& descriptor) -> void;

    Device& device;
    Heap    resources;
    Heap    samplers;
};
