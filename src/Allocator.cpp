#include "Allocator.hpp"

#include "Command.hpp"
#include "Device.hpp"
#include "Instance.hpp"
#include "PhysicalDevice.hpp"

namespace
{

auto createAllocator(
    Instance&       instance,
    PhysicalDevice& physicalDevice,
    Device&         device) -> vma::raii::Allocator
{
    return vma::raii::Allocator{
        instance.handle,
        device.handle,
        vma::AllocatorCreateInfo{
            .flags            = vma::AllocatorCreateFlagBits::eBufferDeviceAddress
                              | vma::AllocatorCreateFlagBits::eKhrMaintenance4
                              | vma::AllocatorCreateFlagBits::eKhrMaintenance5,
            .physicalDevice   = *physicalDevice.handle,
            .vulkanApiVersion = vk::ApiVersion14}};
}

} // namespace

Allocator::Allocator(
    Instance&       instance,
    PhysicalDevice& physicalDevice,
    Device&         device)
    : allocator(createAllocator(
          instance,
          physicalDevice,
          device))
{
}

auto Allocator::createBuffer(
    vk::DeviceSize             bufferSize,
    vk::BufferUsageFlags2      usageFlags,
    vma::MemoryUsage           memoryUsage,
    vma::AllocationCreateFlags allocationFlags) const -> vma::raii::Buffer
{
    auto const bufferUsageFlags2CreateInfo = vk::BufferUsageFlags2CreateInfo{
        .usage = usageFlags | vk::BufferUsageFlagBits2::eShaderDeviceAddress};

    return allocator.createBuffer(
        vk::BufferCreateInfo{.pNext = &bufferUsageFlags2CreateInfo, .size = bufferSize},
        vma::AllocationCreateInfo{.flags = allocationFlags, .usage = memoryUsage});
}

auto Allocator::createAlignedBuffer(
    vk::DeviceSize             bufferSize,
    vk::BufferUsageFlags2      usageFlags,
    vma::MemoryUsage           memoryUsage,
    vma::AllocationCreateFlags allocationFlags,
    vk::DeviceSize             alignment) const -> vma::raii::Buffer
{
    auto const bufferUsageFlags2CreateInfo = vk::BufferUsageFlags2CreateInfo{
        .usage = usageFlags | vk::BufferUsageFlagBits2::eShaderDeviceAddress};

    return allocator.createBufferWithAlignment(
        vk::BufferCreateInfo{.pNext = &bufferUsageFlags2CreateInfo, .size = bufferSize},
        vma::AllocationCreateInfo{.flags = allocationFlags, .usage = memoryUsage},
        alignment);
}

auto Allocator::createImage(
    vk::ImageCreateInfo const& imageInfo,
    vma::AllocationCreateFlags flags) const -> vma::raii::Image
{
    return allocator.createImage(
        imageInfo,
        vma::AllocationCreateInfo{.flags = flags, .usage = vma::MemoryUsage::eAuto});
}

auto Allocator::createStagingBuffer(std::span<std::byte const> data) -> vk::Buffer
{
    auto const bufferSize = vk::DeviceSize{data.size_bytes()};

    auto const& stagingBuffer = stagingBuffers.emplace_back(createBuffer(
        bufferSize,
        vk::BufferUsageFlagBits2::eTransferSrc,
        vma::MemoryUsage::eAuto,
        vma::AllocationCreateFlagBits::eMapped
            | vma::AllocationCreateFlagBits::eHostAccessSequentialWrite));

    stagingBuffer.getAllocation().copyFromMemory(data.data(), 0, bufferSize);

    return *stagingBuffer;
}

auto Allocator::uploadBuffer(
    Command&                   cmd,
    std::span<std::byte const> data,
    vk::BufferUsageFlags2      usageFlags) -> vma::raii::Buffer
{
    auto const stagingBuffer = createStagingBuffer(data);

    auto const bufferSize = vk::DeviceSize{data.size_bytes()};

    auto buffer = createBuffer(
        bufferSize,
        usageFlags | vk::BufferUsageFlagBits2::eTransferDst,
        vma::MemoryUsage::eAuto,
        vma::AllocationCreateFlags{});

    cmd.buffer.copyBuffer(stagingBuffer, *buffer, vk::BufferCopy{.size = bufferSize});

    return buffer;
}

auto Allocator::uploadImage(
    Command&                             cmd,
    std::span<std::byte const>           data,
    vk::ImageCreateInfo                  imageInfo,
    std::span<vk::BufferImageCopy const> regions) -> vma::raii::Image
{
    auto staging = createStagingBuffer(data);

    imageInfo.usage |= vk::ImageUsageFlagBits::eTransferDst;

    auto image = createImage(imageInfo, vma::AllocationCreateFlags{});

    vk::ImageSubresourceRange range{
        .aspectMask     = vk::ImageAspectFlagBits::eColor,
        .baseMipLevel   = 0,
        .levelCount     = imageInfo.mipLevels,
        .baseArrayLayer = 0,
        .layerCount     = imageInfo.arrayLayers};

    auto const preCopyBarrier = vk::ImageMemoryBarrier2{
        .srcStageMask        = vk::PipelineStageFlagBits2::eNone,
        .srcAccessMask       = vk::AccessFlagBits2::eNone,
        .dstStageMask        = vk::PipelineStageFlagBits2::eTransfer,
        .dstAccessMask       = vk::AccessFlagBits2::eTransferWrite,
        .oldLayout           = vk::ImageLayout::eUndefined,
        .newLayout           = vk::ImageLayout::eGeneral,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image               = *image,
        .subresourceRange    = range};

    cmd.buffer.pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(preCopyBarrier));

    cmd.buffer.copyBufferToImage(staging, *image, vk::ImageLayout::eGeneral, regions);

    return image;
}

// Cannot be freed until data is transferred and command buffer is completed
void Allocator::freeStagingBuffers()
{
    stagingBuffers.clear();
}
