#pragma once

#include <vulkan/vulkan_raii.hpp>

#include "Allocator.hpp"
#include "Device.hpp"
#include "vma.hpp"

class DynamicBuffer
{
  public:
    DynamicBuffer(
        Device const&              device,
        Allocator const&           allocator,
        vk::DeviceSize             initialByteCount,
        vk::BufferUsageFlags2      usage,
        vma::MemoryUsage           memoryUsage,
        vma::AllocationCreateFlags flags);

    // Growing discards the contents; call only when the GPU is done with the buffer.
    auto reserve(vk::DeviceSize byteCount) -> void;

    [[nodiscard]]
    auto buffer() const -> vma::raii::Buffer const&;

    [[nodiscard]]
    auto address() const -> vk::DeviceAddress;

  private:
    Device const&    device;
    Allocator const& allocator;

    vk::BufferUsageFlags2      usage;
    vma::MemoryUsage           memoryUsage;
    vma::AllocationCreateFlags flags;

    vma::raii::Buffer handle;
    vk::DeviceSize    capacity;
};
