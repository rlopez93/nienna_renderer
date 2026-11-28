#include "Allocator.hpp"
#include "Utility.hpp"

auto Allocator::createAllocator(
    Instance&       instance,
    PhysicalDevice& physicalDevice,
    Device&         device) -> vma::raii::Allocator
{
    // #TODO : VK_EXT_memory_priority ? VMA_ALLOCATOR_CREATE_EXT_MEMORY_PRIORITY_BIT
    return vma::raii::Allocator{
        instance.handle,
        device.handle,
        vma::AllocatorCreateInfo{}
            .setFlags(
                vma::AllocatorCreateFlagBits::eBufferDeviceAddress
                | vma::AllocatorCreateFlagBits::eKhrMaintenance4
                | vma::AllocatorCreateFlagBits::eKhrMaintenance5)
            .setPhysicalDevice(*physicalDevice.handle)
            .setVulkanApiVersion(vk::ApiVersion14)};
}

Allocator::Allocator(
    Instance&       instance,
    PhysicalDevice& physicalDevice,
    Device&         device)
    : allocator(createAllocator(
          instance,
          physicalDevice,
          device)),
      device{device.handle}
{
}

/*-- Create a buffer -*/
[[nodiscard]]
auto Allocator::createBuffer(
    vk::DeviceSize             bufferSize,
    vk::BufferUsageFlags2      usageFlags,
    vma::MemoryUsage           memoryUsage,
    vma::AllocationCreateFlags allocationFlags) const -> vma::raii::Buffer
{
    auto const bufferUsageFlags2CreateInfo = vk::BufferUsageFlags2CreateInfo{
        usageFlags | vk::BufferUsageFlagBits2::eShaderDeviceAddress};

    return allocator.createBuffer(
        vk::BufferCreateInfo{}
            .setSize(bufferSize)
            .setSharingMode(vk::SharingMode::eExclusive)
            .setPNext(&bufferUsageFlags2CreateInfo),
        vma::AllocationCreateInfo{}.setFlags(allocationFlags).setUsage(memoryUsage));
}

/*--
 * Create an image in GPU memory. This does not adding data to the image.
 * This is only creating the image in GPU memory.
 * See createImageAndUploadData for creating an image and uploading data.
-*/
[[nodiscard]]
auto Allocator::createImage(vk::ImageCreateInfo const& imageInfo) -> Image
{
    auto const imageCreateInfo = *imageInfo;

    VmaAllocationCreateInfo const createInfo{.usage = VMA_MEMORY_USAGE_GPU_ONLY};

    Image             image;
    VkImage           vk_image;
    VmaAllocationInfo allocInfo{};
    VK_CHECK(vmaCreateImage(
        handle(),
        &imageCreateInfo,
        &createInfo,
        &vk_image,
        &image.allocation,
        &allocInfo));
    image.image = vk_image;

    images.push_back(image);

    return image;
}

/*-- Destroy image --*/
void Allocator::destroyImage(Image image) const
{
    vmaDestroyImage(handle(), image.image, image.allocation);
}

/*--
 * The staging buffers are buffers that are used to transfer data from the CPU to
the GPU.
 * They cannot be freed until the data is transferred. So the command buffer must be
completed, then the staging buffer can be cleared.
-*/
void Allocator::freeStagingBuffers()
{
    stagingBuffers.clear();
}
Allocator::~Allocator()
{
    freeImages();
}

void Allocator::freeImages()
{
    for (auto const& image : images) {
        destroyImage(image);
    }
    images.clear();
}
