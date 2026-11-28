#pragma once

#include <vulkan/vulkan_raii.hpp>

#include "Command.hpp"
#include "vma.hpp"

#include "Buffer.hpp"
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
        return allocator.get();
    }

    [[nodiscard]]
    auto handle() -> VmaAllocator
    {
        return allocator.get();
    }

    [[nodiscard]]
    auto createBuffer(
        vk::DeviceSize           deviceSize,
        vk::BufferUsageFlags2    usage,
        bool                     isStagingBuffer = false,
        VmaMemoryUsage           memoryUsage     = VMA_MEMORY_USAGE_AUTO,
        VmaAllocationCreateFlags flags           = {}) -> Buffer;

    void destroyBuffer(Buffer buffer) const;

    template <typename T>
    [[nodiscard]]
    auto createStagingBuffer(std::vector<T> const& vectorData) -> Buffer;

    template <typename T>
    [[nodiscard]]
    auto createBufferAndUploadData(
        Command&              cmd,
        std::vector<T> const& vectorData,
        vk::BufferUsageFlags2 usageFlags) -> Buffer;

    [[nodiscard]]
    auto createImage(vk::ImageCreateInfo const& imageInfo) -> Image;

    void destroyImage(Image image) const;

    template <typename T>
    [[nodiscard]]
    auto createImageAndUploadData(
        Command&              cmd,
        std::vector<T> const& vectorData,
        vk::ImageCreateInfo   imageInfo,
        vk::ImageLayout       finalLayout) -> Image;

    void freeStagingBuffers();
    void freeBuffers();
    void freeImages();

  private:
    struct VmaAllocatorDeleter {
        VmaAllocatorDeleter() = default;
        auto operator()(VmaAllocator_T* allocator) const -> void
        {
            vmaDestroyAllocator(allocator);
        }
    };

    using UniqueVmaAllocator = std::unique_ptr<VmaAllocator_T, VmaAllocatorDeleter>;

    static auto createUniqueVmaAllocator(
        Instance&       instance,
        PhysicalDevice& physicalDevice,
        Device&         device) -> UniqueVmaAllocator;

    UniqueVmaAllocator  allocator;
    vk::Device          device;
    std::vector<Buffer> stagingBuffers;
    std::vector<Buffer> buffers;
    std::vector<Image>  images;
};

template <typename T>
[[nodiscard]]
auto Allocator::createImageAndUploadData(
    Command&              cmd,
    std::vector<T> const& vectorData,
    vk::ImageCreateInfo   imageInfo,
    vk::ImageLayout       finalLayout) -> Image
{
    assert(finalLayout == vk::ImageLayout::eShaderReadOnlyOptimal);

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
        staging.buffer,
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
    vk::BufferUsageFlags2 usageFlags) -> Buffer
{
    // fmt::print(stderr, "\n\ncalling createStagingBuffer()...\n\n");
    // Create staging buffer and upload data
    auto stagingBuffer = createStagingBuffer(vectorData);

    // Create the final buffer in GPU memory
    auto const bufferSize = static_cast<vk::DeviceSize>(sizeof(T) * vectorData.size());

    // fmt::print(stderr, "\n\ncalling createBuffer()...\n\n");
    auto buffer = createBuffer(
        bufferSize,
        usageFlags | vk::BufferUsageFlagBits2::eTransferDst,
        false,
        VMA_MEMORY_USAGE_AUTO);

    // fmt::print(stderr, "\n\ncalling cmd.copyBuffer()...\n\n");
    cmd.buffer.copyBuffer(
        stagingBuffer.buffer,
        buffer.buffer,
        vk::BufferCopy{}.setSize(bufferSize));

    // fmt::print(stderr, "\n\nexiting...\n\n");
    return buffer;
}

template <typename T>
inline auto Allocator::createStagingBuffer(std::vector<T> const& vectorData) -> Buffer
{
    auto const bufferSize = static_cast<vk::DeviceSize>(sizeof(T) * vectorData.size());

    // fmt::println(stderr, "size {}", vectorData.size() * sizeof(T));

    // fmt::println(stderr, "calling createBuffer()...");
    // Create a staging buffer
    auto stagingBuffer = createBuffer(
        bufferSize,
        vk::BufferUsageFlagBits2::eTransferSrc,
        true,
        VMA_MEMORY_USAGE_CPU_TO_GPU,
        VMA_ALLOCATION_CREATE_MAPPED_BIT
            | VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);

    // fmt::print(stderr, "\n\ncalling vmaCopyMemoryToAllocation()...\n\n");
    vmaCopyMemoryToAllocation(
        allocator.get(),
        vectorData.data(),
        stagingBuffer.allocation,
        0,
        bufferSize);

    return stagingBuffer;
}
