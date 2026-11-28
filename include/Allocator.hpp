#pragma once

#include <vulkan/vulkan_raii.hpp>

#include "Command.hpp"
#include "vma.hpp"

#include "Device.hpp"
#include "Image.hpp"
#include "Instance.hpp"
#include "PhysicalDevice.hpp"

struct Allocator {
    Allocator(
        Instance&       instance,
        PhysicalDevice& physicalDevice,
        Device&         device);

    ~Allocator();

    [[nodiscard]]
    auto handle() const -> VmaAllocator
    {
        return static_cast<VmaAllocator>(*allocator);
    }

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
    auto createImage(vk::ImageCreateInfo const& imageInfo) -> Image;

    void destroyImage(Image image) const;

    template <typename T>
    [[nodiscard]]
    auto createImageAndUploadData(
        Command&              cmd,
        std::vector<T> const& vectorData,
        vk::ImageCreateInfo   imageInfo) -> Image;

    void freeStagingBuffers();
    void freeImages();

  private:
    static auto createAllocator(
        Instance&       instance,
        PhysicalDevice& physicalDevice,
        Device&         device) -> vma::raii::Allocator;

    vma::raii::Allocator           allocator;
    vk::Device                     device;
    std::vector<vma::raii::Buffer> stagingBuffers;
    std::vector<Image>             images;
};

template <typename T>
[[nodiscard]]
auto Allocator::createImageAndUploadData(
    Command&              cmd,
    std::vector<T> const& vectorData,
    vk::ImageCreateInfo   imageInfo) -> Image
{
    auto staging = createStagingBuffer(vectorData);

    imageInfo.setUsage(imageInfo.usage | vk::ImageUsageFlagBits::eTransferDst);

    auto image = createImage(imageInfo);

    vk::ImageSubresourceRange range{
        vk::ImageAspectFlagBits::eColor,
        0,
        imageInfo.mipLevels,
        0,
        imageInfo.arrayLayers};

    auto const preCopyBarrier = vk::ImageMemoryBarrier2{
        vk::PipelineStageFlagBits2::eNone,
        vk::AccessFlagBits2::eNone,
        vk::PipelineStageFlagBits2::eTransfer,
        vk::AccessFlagBits2::eTransferWrite,
        vk::ImageLayout::eUndefined,
        vk::ImageLayout::eTransferDstOptimal,
        vk::QueueFamilyIgnored,
        vk::QueueFamilyIgnored,
        image.image,
        range,
    };

    cmd.buffer.pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(preCopyBarrier));

    cmd.buffer.copyBufferToImage(
        staging,
        image.image,
        vk::ImageLayout::eTransferDstOptimal,
        vk::BufferImageCopy{
            {},
            {},
            {},
            vk::ImageSubresourceLayers{vk::ImageAspectFlagBits::eColor, 0, 0, 1},
            {},
            imageInfo.extent});

    auto const postCopyBarrier = vk::ImageMemoryBarrier2{
        vk::PipelineStageFlagBits2::eTransfer,
        vk::AccessFlagBits2::eTransferWrite,
        vk::PipelineStageFlagBits2::eFragmentShader
            | vk::PipelineStageFlagBits2::eComputeShader,
        vk::AccessFlagBits2::eShaderSampledRead,
        vk::ImageLayout::eTransferDstOptimal,
        vk::ImageLayout::eShaderReadOnlyOptimal,
        vk::QueueFamilyIgnored,
        vk::QueueFamilyIgnored,
        image.image,
        range,
    };

    cmd.buffer.pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(postCopyBarrier));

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

    cmd.buffer.copyBuffer(stagingBuffer, *buffer, vk::BufferCopy{}.setSize(bufferSize));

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
