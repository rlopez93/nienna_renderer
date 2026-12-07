#include "DescriptorHeap.hpp"

#include "Allocator.hpp"
#include "Device.hpp"
#include "PhysicalDevice.hpp"

#include <fmt/format.h>

#include <cstddef>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace
{

[[nodiscard]]
auto alignUp(
    vk::DeviceSize value,
    vk::DeviceSize alignment) -> vk::DeviceSize
{
    return (value + alignment - 1u) / alignment * alignment;
}

} // namespace

auto DescriptorHeap::createHeap(
    Device const&     device,
    Allocator const&  allocator,
    HeapLayout const& layout) -> Heap
{
    auto const size = layout.reservedRangeOffset + layout.reservedRangeSize;

    if (size > layout.maxSize) {
        throw std::runtime_error{fmt::format(
            "{} heap needs {} bytes, but the device allows at most {}",
            layout.name,
            size,
            layout.maxSize)};
    }

    auto buffer = allocator.createAlignedBuffer(
        size,
        vk::BufferUsageFlagBits2::eDescriptorHeapEXT,
        vma::MemoryUsage::eAuto,
        vma::AllocationCreateFlagBits::eHostAccessSequentialWrite
            | vma::AllocationCreateFlagBits::eMapped,
        layout.alignment);

    auto const address =
        device.handle.getBufferAddress(vk::BufferDeviceAddressInfo{.buffer = *buffer});

    return Heap{
        .buffer         = std::move(buffer),
        .descriptorSize = layout.descriptorSize,
        .capacity       = layout.capacity,
        .next           = 0u,
        .bindInfo       = vk::BindHeapInfoEXT{
            .heapRange = vk::DeviceAddressRangeEXT{.address = address, .size = size},
            .reservedRangeOffset = layout.reservedRangeOffset,
            .reservedRangeSize   = layout.reservedRangeSize}};
}

auto DescriptorHeap::takeSlot(
    Heap&            heap,
    std::string_view name) -> std::uint32_t
{
    if (heap.next == heap.capacity) {
        throw std::runtime_error{
            fmt::format("{} heap is full ({} slots)", name, heap.capacity)};
    }

    return heap.next++;
}

auto DescriptorHeap::copyDescriptor(
    Heap const&                   heap,
    std::uint32_t                 slot,
    std::vector<std::byte> const& descriptor) -> void
{
    heap.buffer.getAllocation().copyFromMemory(
        descriptor.data(),
        static_cast<vk::DeviceSize>(slot) * heap.descriptorSize,
        descriptor.size());
}

DescriptorHeap::DescriptorHeap(
    Device&               device_,
    PhysicalDevice const& physicalDevice,
    Allocator const&      allocator)
    : device{device_}
{
    auto const properties = physicalDevice.handle
                                .getProperties2<
                                    vk::PhysicalDeviceProperties2,
                                    vk::PhysicalDeviceDescriptorHeapPropertiesEXT>()
                                .get<vk::PhysicalDeviceDescriptorHeapPropertiesEXT>();

    auto const resourceDescriptorBytes =
        static_cast<vk::DeviceSize>(kResourceHeapCapacity)
        * properties.imageDescriptorSize;

    resources = createHeap(
        device,
        allocator,
        HeapLayout{
            .name                = "resource",
            .capacity            = kResourceHeapCapacity,
            .descriptorSize      = properties.imageDescriptorSize,
            .reservedRangeOffset = alignUp(
                alignUp(resourceDescriptorBytes, properties.imageDescriptorAlignment),
                properties.bufferDescriptorAlignment),
            .reservedRangeSize = properties.minResourceHeapReservedRange,
            .maxSize           = properties.maxResourceHeapSize,
            .alignment         = properties.resourceHeapAlignment});

    auto const samplerDescriptorBytes =
        static_cast<vk::DeviceSize>(kSamplerHeapCapacity)
        * properties.samplerDescriptorSize;

    samplers = createHeap(
        device,
        allocator,
        HeapLayout{
            .name           = "sampler",
            .capacity       = kSamplerHeapCapacity,
            .descriptorSize = properties.samplerDescriptorSize,
            .reservedRangeOffset =
                alignUp(samplerDescriptorBytes, properties.samplerDescriptorAlignment),
            .reservedRangeSize = properties.minSamplerHeapReservedRange,
            .maxSize           = properties.maxSamplerHeapSize,
            .alignment         = properties.samplerHeapAlignment});
}

auto DescriptorHeap::addImage(vk::ImageViewCreateInfo const& view) -> std::uint32_t
{
    auto const slot = takeSlot(resources, "resource");

    auto const imageInfo =
        vk::ImageDescriptorInfoEXT{.pView = &view, .layout = vk::ImageLayout::eGeneral};

    auto const resourceInfo = vk::ResourceDescriptorInfoEXT{
        .type = vk::DescriptorType::eSampledImage,
        .data = vk::ResourceDescriptorDataEXT{}.setPImage(&imageInfo)};

    auto descriptor = std::vector<std::byte>(resources.descriptorSize);

    device.handle.writeResourceDescriptorsEXT(
        resourceInfo,
        vk::HostAddressRangeEXT{
            .address = descriptor.data(),
            .size    = descriptor.size()});

    copyDescriptor(resources, slot, descriptor);

    return slot;
}

auto DescriptorHeap::addSampler(vk::SamplerCreateInfo const& sampler) -> std::uint32_t
{
    auto const slot = takeSlot(samplers, "sampler");

    auto descriptor = std::vector<std::byte>(samplers.descriptorSize);

    device.handle.writeSamplerDescriptorsEXT(
        sampler,
        vk::HostAddressRangeEXT{
            .address = descriptor.data(),
            .size    = descriptor.size()});

    copyDescriptor(samplers, slot, descriptor);

    return slot;
}

auto DescriptorHeap::bind(vk::raii::CommandBuffer const& cmd) const -> void
{
    cmd.bindResourceHeapEXT(resources.bindInfo);
    cmd.bindSamplerHeapEXT(samplers.bindInfo);
}
