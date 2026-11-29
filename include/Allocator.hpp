#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <ranges>
#include <vector>

#include <vulkan/vulkan_raii.hpp>

#include "Command.hpp"
#include "vma.hpp"

#include "Device.hpp"
#include "Instance.hpp"
#include "PhysicalDevice.hpp"

struct Allocator {
    Allocator(
        Instance&       instance,
        PhysicalDevice& physicalDevice,
        Device&         device);

    [[nodiscard]]
    auto vmaAllocator() const -> vma::raii::Allocator const&
    {
        return allocator;
    }

    [[nodiscard]]
    auto createBuffer(
        vk::DeviceSize             deviceSize,
        vk::BufferUsageFlags2      usage,
        vma::MemoryUsage           memoryUsage = vma::MemoryUsage::eAuto,
        vma::AllocationCreateFlags flags       = {}) const -> vma::raii::Buffer;

    template <typename T>
    [[nodiscard]]
    auto createStagingBuffer(std::vector<T> const& vectorData) -> vk::Buffer;

    template <typename T>
    [[nodiscard]]
    auto createBufferAndUploadData(
        Command&              cmd,
        std::vector<T> const& vectorData,
        vk::BufferUsageFlags2 usageFlags) -> vma::raii::Buffer;

    [[nodiscard]]
    auto createImage(vk::ImageCreateInfo const& imageInfo) const -> vma::raii::Image;

    template <typename T>
    [[nodiscard]]
    auto createImageAndUploadData(
        Command&              cmd,
        std::vector<T> const& vectorData,
        vk::ImageCreateInfo   imageInfo) -> vma::raii::Image;

    void freeStagingBuffers();

  private:
    static auto createAllocator(
        Instance&       instance,
        PhysicalDevice& physicalDevice,
        Device&         device) -> vma::raii::Allocator;

    vma::raii::Allocator           allocator;
    std::vector<vma::raii::Buffer> stagingBuffers;
};

template <typename T>
[[nodiscard]]
auto Allocator::createImageAndUploadData(
    Command&              cmd,
    std::vector<T> const& vectorData,
    vk::ImageCreateInfo   imageInfo) -> vma::raii::Image
{
    auto staging = createStagingBuffer(vectorData);

    imageInfo.usage |=
        vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eTransferSrc;

    auto image = createImage(imageInfo);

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
        .newLayout           = vk::ImageLayout::eTransferDstOptimal,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image               = *image,
        .subresourceRange    = range};

    cmd.buffer.pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(preCopyBarrier));

    cmd.buffer.copyBufferToImage(
        staging,
        *image,
        vk::ImageLayout::eTransferDstOptimal,
        vk::BufferImageCopy{
            .imageSubresource =
                vk::ImageSubresourceLayers{
                    .aspectMask     = vk::ImageAspectFlagBits::eColor,
                    .mipLevel       = 0,
                    .baseArrayLayer = 0,
                    .layerCount     = 1},
            .imageExtent = imageInfo.extent});

    auto const mipRange = [](std::uint32_t baseLevel,
                             std::uint32_t levelCount) -> vk::ImageSubresourceRange {
        return vk::ImageSubresourceRange{
            .aspectMask     = vk::ImageAspectFlagBits::eColor,
            .baseMipLevel   = baseLevel,
            .levelCount     = levelCount,
            .baseArrayLayer = 0,
            .layerCount     = 1};
    };

    auto const mipLayers = [](std::uint32_t level) -> vk::ImageSubresourceLayers {
        return vk::ImageSubresourceLayers{
            .aspectMask     = vk::ImageAspectFlagBits::eColor,
            .mipLevel       = level,
            .baseArrayLayer = 0,
            .layerCount     = 1};
    };

    auto const mipExtent = [&imageInfo](std::uint32_t level) -> vk::Offset3D {
        return vk::Offset3D{
            .x = static_cast<std::int32_t>(
                std::max(imageInfo.extent.width >> level, 1u)),
            .y = static_cast<std::int32_t>(
                std::max(imageInfo.extent.height >> level, 1u)),
            .z = 1};
    };

    for (auto const level : std::views::iota(1u, imageInfo.mipLevels)) {
        auto const blitSrcBarrier = vk::ImageMemoryBarrier2{
            .srcStageMask        = vk::PipelineStageFlagBits2::eTransfer,
            .srcAccessMask       = vk::AccessFlagBits2::eTransferWrite,
            .dstStageMask        = vk::PipelineStageFlagBits2::eTransfer,
            .dstAccessMask       = vk::AccessFlagBits2::eTransferRead,
            .oldLayout           = vk::ImageLayout::eTransferDstOptimal,
            .newLayout           = vk::ImageLayout::eTransferSrcOptimal,
            .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
            .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
            .image               = *image,
            .subresourceRange    = mipRange(level - 1u, 1u)};

        cmd.buffer.pipelineBarrier2(
            vk::DependencyInfo{}.setImageMemoryBarriers(blitSrcBarrier));

        cmd.buffer.blitImage(
            *image,
            vk::ImageLayout::eTransferSrcOptimal,
            *image,
            vk::ImageLayout::eTransferDstOptimal,
            vk::ImageBlit{
                .srcSubresource = mipLayers(level - 1u),
                .srcOffsets     = std::array{vk::Offset3D{}, mipExtent(level - 1u)},
                .dstSubresource = mipLayers(level),
                .dstOffsets     = std::array{vk::Offset3D{}, mipExtent(level)}},
            vk::Filter::eLinear);
    }

    auto const lastLevel = imageInfo.mipLevels - 1u;

    auto finalBarriers = std::vector<vk::ImageMemoryBarrier2>{};

    if (lastLevel > 0u) {
        finalBarriers.push_back(
            vk::ImageMemoryBarrier2{
                .srcStageMask        = vk::PipelineStageFlagBits2::eTransfer,
                .srcAccessMask       = vk::AccessFlagBits2::eNone,
                .dstStageMask        = vk::PipelineStageFlagBits2::eFragmentShader
                                     | vk::PipelineStageFlagBits2::eComputeShader,
                .dstAccessMask       = vk::AccessFlagBits2::eShaderSampledRead,
                .oldLayout           = vk::ImageLayout::eTransferSrcOptimal,
                .newLayout           = vk::ImageLayout::eShaderReadOnlyOptimal,
                .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
                .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
                .image               = *image,
                .subresourceRange    = mipRange(0u, lastLevel)});
    }

    finalBarriers.push_back(
        vk::ImageMemoryBarrier2{
            .srcStageMask        = vk::PipelineStageFlagBits2::eTransfer,
            .srcAccessMask       = vk::AccessFlagBits2::eTransferWrite,
            .dstStageMask        = vk::PipelineStageFlagBits2::eFragmentShader
                                 | vk::PipelineStageFlagBits2::eComputeShader,
            .dstAccessMask       = vk::AccessFlagBits2::eShaderSampledRead,
            .oldLayout           = vk::ImageLayout::eTransferDstOptimal,
            .newLayout           = vk::ImageLayout::eShaderReadOnlyOptimal,
            .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
            .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
            .image               = *image,
            .subresourceRange    = mipRange(lastLevel, 1u)});

    cmd.buffer.pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(finalBarriers));

    return image;
}
template <typename T>
inline auto Allocator::createBufferAndUploadData(
    Command&              cmd,
    std::vector<T> const& vectorData,
    vk::BufferUsageFlags2 usageFlags) -> vma::raii::Buffer
{
    // Create staging buffer and upload data
    auto const stagingBuffer = createStagingBuffer(vectorData);

    // Create the final buffer in GPU memory
    auto const bufferSize = static_cast<vk::DeviceSize>(sizeof(T) * vectorData.size());

    auto buffer = createBuffer(
        bufferSize,
        usageFlags | vk::BufferUsageFlagBits2::eTransferDst,
        vma::MemoryUsage::eAuto);

    cmd.buffer.copyBuffer(stagingBuffer, *buffer, vk::BufferCopy{.size = bufferSize});

    return buffer;
}

template <typename T>
inline auto Allocator::createStagingBuffer(std::vector<T> const& vectorData)
    -> vk::Buffer
{
    auto const bufferSize = static_cast<vk::DeviceSize>(sizeof(T) * vectorData.size());

    // Create a staging buffer
    auto const& stagingBuffer = stagingBuffers.emplace_back(createBuffer(
        bufferSize,
        vk::BufferUsageFlagBits2::eTransferSrc,
        vma::MemoryUsage::eCpuToGpu,
        vma::AllocationCreateFlagBits::eMapped
            | vma::AllocationCreateFlagBits::eHostAccessSequentialWrite));

    stagingBuffer.getAllocation().copyFromMemory(vectorData.data(), 0, bufferSize);

    return *stagingBuffer;
}
