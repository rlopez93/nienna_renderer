#include "DynamicBuffer.hpp"

DynamicBuffer::DynamicBuffer(
    Device const&              device_,
    Allocator const&           allocator_,
    vk::DeviceSize const       initialByteCount,
    vk::BufferUsageFlags2      usage_,
    vma::MemoryUsage const     memoryUsage_,
    vma::AllocationCreateFlags flags_)
    : device{device_},
      allocator{allocator_},
      usage{usage_},
      memoryUsage{memoryUsage_},
      flags{flags_},
      handle{allocator.createBuffer(
          initialByteCount,
          usage,
          memoryUsage,
          flags)},
      capacity{initialByteCount}
{
}

auto DynamicBuffer::reserve(vk::DeviceSize const byteCount) -> void
{
    if (byteCount > capacity) {
        capacity = byteCount;
        handle   = allocator.createBuffer(capacity, usage, memoryUsage, flags);
    }
}

auto DynamicBuffer::buffer() const -> vma::raii::Buffer const&
{
    return handle;
}

auto DynamicBuffer::address() const -> vk::DeviceAddress
{
    return device.handle.getBufferAddress(
        vk::BufferDeviceAddressInfo{.buffer = *handle});
}
