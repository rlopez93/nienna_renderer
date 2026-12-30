#include "RenderTarget.hpp"

#include "Allocator.hpp"
#include "Device.hpp"

RenderTarget::RenderTarget(
    Device const&           device_,
    Allocator const&        allocator_,
    vk::Extent2D            extent,
    vk::Format              format_,
    vk::ImageUsageFlags     usage_,
    vk::SampleCountFlagBits sampleCount_)
    : device{device_},
      allocator{allocator_},
      format{format_},
      usage{usage_},
      samples{sampleCount_},
      subresourceRange{
          .aspectMask     = usage & vk::ImageUsageFlagBits::eDepthStencilAttachment
                              ? vk::ImageAspectFlagBits::eDepth
                              : vk::ImageAspectFlagBits::eColor,
          .baseMipLevel   = 0u,
          .levelCount     = 1u,
          .baseArrayLayer = 0u,
          .layerCount     = 1u}
{
    recreate(extent);
}

auto RenderTarget::recreate(vk::Extent2D extent) -> void
{
    handle = allocator.createImage(
        vk::ImageCreateInfo{
            .imageType = vk::ImageType::e2D,
            .format    = format,
            .extent =
                vk::Extent3D{
                    .width  = extent.width,
                    .height = extent.height,
                    .depth  = 1u},
            .mipLevels   = 1u,
            .arrayLayers = 1u,
            .samples     = samples,
            .tiling      = vk::ImageTiling::eOptimal,
            .usage       = usage},
        vma::AllocationCreateFlagBits::eDedicatedMemory);

    imageView = device.handle.createImageView(
        vk::ImageViewCreateInfo{
            .image            = *handle,
            .viewType         = vk::ImageViewType::e2D,
            .format           = format,
            .subresourceRange = subresourceRange});
}

auto RenderTarget::image() const -> vk::Image
{
    return *handle;
}

auto RenderTarget::view() const -> vk::ImageView
{
    return *imageView;
}

auto RenderTarget::range() const -> vk::ImageSubresourceRange
{
    return subresourceRange;
}

auto RenderTarget::sampleCount() const -> vk::SampleCountFlagBits
{
    return samples;
}
