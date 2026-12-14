#pragma once

#include <concepts>
#include <cstdint>
#include <span>

#include <vulkan/vulkan_raii.hpp>

#include "Allocator.hpp"
#include "Device.hpp"
#include "ShaderInterfaceTypes.hpp"
#include "vma.hpp"

template <typename T>
concept FrameSlotElement =
    std::same_as<T, FrameUniforms> || std::same_as<T, MeshInstanceData>;

// A host-written array of shader-layout structs that the GPU reads by address; one per
// frame slot per kind of per-frame data.
template <FrameSlotElement T> class FrameSlotBuffer
{
  public:
    FrameSlotBuffer(
        Device const&    device_,
        Allocator const& allocator_)
        : device{device_},
          allocator{allocator_},
          handle{allocate(1u)}
    {
    }

    // Call only after the ring has waited on this frame slot.
    auto write(std::span<T const> elements) -> vk::DeviceAddress
    {
        if (elements.size() > capacity) {
            capacity = static_cast<std::uint32_t>(elements.size());
            handle   = allocate(capacity);
        }

        if (!elements.empty()) {
            handle.getAllocation().copyFromMemory(
                elements.data(),
                0,
                elements.size_bytes());
        }

        return device.handle.getBufferAddress(
            vk::BufferDeviceAddressInfo{.buffer = *handle});
    }

  private:
    auto allocate(std::uint32_t const elementCount) const -> vma::raii::Buffer
    {
        return allocator.createBuffer(
            sizeof(T) * elementCount,
            vk::BufferUsageFlags2{},
            vma::MemoryUsage::eAuto,
            vma::AllocationCreateFlagBits::eHostAccessSequentialWrite
                | vma::AllocationCreateFlagBits::eMapped);
    }

    Device const&    device;
    Allocator const& allocator;

    vma::raii::Buffer handle;
    std::uint32_t     capacity = 1u;
};
