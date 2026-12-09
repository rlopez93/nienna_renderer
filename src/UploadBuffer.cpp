#include "UploadBuffer.hpp"

#include "Allocator.hpp"
#include "Device.hpp"
#include "Utility.hpp"

#include <bit>
#include <stdexcept>

auto UploadBuffer::reserve(
    Device const&    device,
    Allocator const& allocator,
    vk::DeviceSize   bytes) -> void
{
    offset = 0u;

    if (bytes <= capacity) {
        return;
    }

    capacity = std::bit_ceil(bytes);
    handle   = allocator.createBuffer(
        capacity,
        vk::BufferUsageFlagBits2::eVertexBuffer,
        vma::MemoryUsage::eAuto,
        vma::AllocationCreateFlagBits::eHostAccessSequentialWrite
            | vma::AllocationCreateFlagBits::eMapped);
    address =
        device.handle.getBufferAddress(vk::BufferDeviceAddressInfo{.buffer = *handle});
}

auto UploadBuffer::upload(std::span<std::byte const> bytes) -> UploadRange
{
    auto const start = alignUp(offset, kAlignment);

    if (start + bytes.size() > capacity) {
        throw std::runtime_error{"upload buffer overflow"};
    }

    if (!bytes.empty()) {
        handle.getAllocation().copyFromMemory(bytes.data(), start, bytes.size());
    }

    offset = start + bytes.size();

    return UploadRange{.address = address + start, .offset = start};
}

auto UploadBuffer::buffer() const -> vk::Buffer
{
    return *handle;
}
