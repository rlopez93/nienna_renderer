#include "DescriptorHeap.hpp"

#include "Allocator.hpp"
#include "Device.hpp"
#include "PhysicalDevice.hpp"

#include <cstddef>
#include <ranges>
#include <stdexcept>
#include <utility>
#include <vector>

auto DescriptorHeap::createHeap(
    Device const&         device,
    Allocator const&      allocator,
    HeapCreateInfo const& createInfo) -> Heap
{
    auto const reservedRangeOffset = createInfo.capacity * createInfo.descriptorSize;

    auto const size = reservedRangeOffset + createInfo.reservedRangeSize;

    auto buffer = allocator.createAlignedBuffer(
        size,
        vk::BufferUsageFlagBits2::eDescriptorHeapEXT,
        vma::MemoryUsage::eAuto,
        vma::AllocationCreateFlagBits::eHostAccessSequentialWrite
            | vma::AllocationCreateFlagBits::eMapped,
        createInfo.alignment);

    auto const address =
        device.handle.getBufferAddress(vk::BufferDeviceAddressInfo{.buffer = *buffer});

    return {
        .buffer         = std::move(buffer),
        .descriptorSize = createInfo.descriptorSize,
        .capacity       = createInfo.capacity,
        .bindInfo       = vk::BindHeapInfoEXT{
            .heapRange = vk::DeviceAddressRangeEXT{.address = address, .size = size},
            .reservedRangeOffset = reservedRangeOffset,
            .reservedRangeSize   = createInfo.reservedRangeSize}};
}

auto DescriptorHeap::takeSlot(Heap& heap) -> std::uint32_t
{
    if (heap.nextFreeSlot == heap.capacity) {
        throw std::runtime_error{"descriptor heap is full"};
    }

    return heap.nextFreeSlot++;
}

DescriptorHeap::DescriptorHeap(
    Device const&         device_,
    PhysicalDevice const& physicalDevice,
    Allocator const&      allocator)
    : device{device_}
{
    auto const properties = physicalDevice.handle
                                .getProperties2<
                                    vk::PhysicalDeviceProperties2,
                                    vk::PhysicalDeviceDescriptorHeapPropertiesEXT>()
                                .get<vk::PhysicalDeviceDescriptorHeapPropertiesEXT>();

    resources = createHeap(
        device,
        allocator,
        HeapCreateInfo{
            .capacity          = kResourceHeapCapacity,
            .descriptorSize    = properties.imageDescriptorSize,
            .reservedRangeSize = properties.minResourceHeapReservedRange,
            .alignment         = properties.resourceHeapAlignment});

    samplers = createHeap(
        device,
        allocator,
        HeapCreateInfo{
            .capacity          = kSamplerHeapCapacity,
            .descriptorSize    = properties.samplerDescriptorSize,
            .reservedRangeSize = properties.minSamplerHeapReservedRange,
            .alignment         = properties.samplerHeapAlignment});
}

auto DescriptorHeap::addImage(
    vk::ImageViewCreateInfo const& view,
    vk::DescriptorType             type) -> std::uint32_t
{
    auto const slot = takeSlot(resources);

    auto const imageInfo =
        vk::ImageDescriptorInfoEXT{.pView = &view, .layout = vk::ImageLayout::eGeneral};

    auto const resourceInfo = vk::ResourceDescriptorInfoEXT{
        .type = type,
        .data = vk::ResourceDescriptorDataEXT{.pImage = &imageInfo}};

    auto descriptor = std::views::repeat(std::byte{0}, resources.descriptorSize)
                    | std::ranges::to<std::vector>();

    device.handle.writeResourceDescriptorsEXT(
        resourceInfo,
        vk::HostAddressRangeEXT{
            .address = descriptor.data(),
            .size    = descriptor.size()});

    resources.buffer.getAllocation().copyFromMemory(
        descriptor.data(),
        static_cast<vk::DeviceSize>(slot) * resources.descriptorSize,
        descriptor.size());

    return slot;
}

auto DescriptorHeap::addSampler(vk::SamplerCreateInfo const& sampler) -> std::uint32_t
{
    auto const slot = takeSlot(samplers);

    auto descriptor = std::views::repeat(std::byte{0}, samplers.descriptorSize)
                    | std::ranges::to<std::vector>();

    device.handle.writeSamplerDescriptorsEXT(
        sampler,
        vk::HostAddressRangeEXT{
            .address = descriptor.data(),
            .size    = descriptor.size()});

    samplers.buffer.getAllocation().copyFromMemory(
        descriptor.data(),
        static_cast<vk::DeviceSize>(slot) * samplers.descriptorSize,
        descriptor.size());

    return slot;
}

auto DescriptorHeap::bind(vk::raii::CommandBuffer const& cmd) const -> void
{
    cmd.bindResourceHeapEXT(resources.bindInfo);
    cmd.bindSamplerHeapEXT(samplers.bindInfo);
}
