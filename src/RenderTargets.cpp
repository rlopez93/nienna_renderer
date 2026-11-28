#include "RenderTargets.hpp"

#include "Device.hpp"

namespace
{

[[nodiscard]]
auto ldrFormatFromSwapchain(vk::Format fmt) -> vk::Format
{
    switch (fmt) {
    case vk::Format::eB8G8R8A8Srgb:
        return vk::Format::eB8G8R8A8Unorm;
    case vk::Format::eR8G8B8A8Srgb:
        return vk::Format::eR8G8B8A8Unorm;
    default:
        return fmt;
    }
}

[[nodiscard]]
auto depthAspectMask(vk::Format fmt) -> vk::ImageAspectFlags
{
    switch (fmt) {
    case vk::Format::eD32SfloatS8Uint:
    case vk::Format::eD24UnormS8Uint:
        return vk::ImageAspectFlagBits::eDepth | vk::ImageAspectFlagBits::eStencil;
    default:
        return vk::ImageAspectFlagBits::eDepth;
    }
}

[[nodiscard]]
auto createImage(
    vma::raii::Allocator const& allocator,
    vk::ImageCreateInfo const&  info) -> vma::raii::Image
{
    return allocator.createImage(
        info,
        vma::AllocationCreateInfo{
            .flags = vma::AllocationCreateFlagBits::eDedicatedMemory,
            .usage = vma::MemoryUsage::eAuto});
}

} // namespace

auto ColorTarget::recreate(
    Device&                     device,
    vma::raii::Allocator const& allocator,
    vk::Extent2D                extent,
    vk::Format                  swapchainFormat) -> void
{
    format = ldrFormatFromSwapchain(swapchainFormat);

    auto const info = vk::ImageCreateInfo{
        .imageType = vk::ImageType::e2D,
        .format    = format,
        .extent =
            vk::Extent3D{.width = extent.width, .height = extent.height, .depth = 1},
        .mipLevels   = 1,
        .arrayLayers = 1,
        .samples     = vk::SampleCountFlagBits::e1,
        .tiling      = vk::ImageTiling::eOptimal,
        .usage       = vk::ImageUsageFlagBits::eColorAttachment
                     | vk::ImageUsageFlagBits::eSampled};

    image = createImage(allocator, info);

    view = device.handle.createImageView(
        vk::ImageViewCreateInfo{
            .image            = *image,
            .viewType         = vk::ImageViewType::e2D,
            .format           = format,
            .subresourceRange = range()});
}

auto ColorTarget::range() const -> vk::ImageSubresourceRange
{
    return vk::ImageSubresourceRange{
        .aspectMask     = vk::ImageAspectFlagBits::eColor,
        .baseMipLevel   = 0,
        .levelCount     = 1,
        .baseArrayLayer = 0,
        .layerCount     = 1,
    };
}

auto DepthTarget::recreate(
    Device&                     device,
    vma::raii::Allocator const& allocator,
    vk::Extent2D                extent,
    vk::Format                  depthFormat) -> void
{
    format = depthFormat;

    auto const info = vk::ImageCreateInfo{
        .imageType = vk::ImageType::e2D,
        .format    = format,
        .extent =
            vk::Extent3D{.width = extent.width, .height = extent.height, .depth = 1},
        .mipLevels   = 1,
        .arrayLayers = 1,
        .samples     = vk::SampleCountFlagBits::e1,
        .tiling      = vk::ImageTiling::eOptimal,
        .usage       = vk::ImageUsageFlagBits::eDepthStencilAttachment};

    image  = createImage(allocator, info);
    layout = vk::ImageLayout::eUndefined;

    view = device.handle.createImageView(
        vk::ImageViewCreateInfo{
            .image            = *image,
            .viewType         = vk::ImageViewType::e2D,
            .format           = format,
            .subresourceRange = range()});
}

auto DepthTarget::range() const -> vk::ImageSubresourceRange
{
    auto const aspect = depthAspectMask(format);

    return vk::ImageSubresourceRange{
        .aspectMask     = aspect,
        .baseMipLevel   = 0,
        .levelCount     = 1,
        .baseArrayLayer = 0,
        .layerCount     = 1,
    };
}

RenderTargets::RenderTargets(
    Device&                     device,
    vma::raii::Allocator const& allocator,
    vk::Extent2D                extent,
    vk::Format                  swapchainFormat,
    vk::Format                  depthFormat)
{
    recreate(device, allocator, extent, swapchainFormat, depthFormat);
}

auto RenderTargets::recreate(
    Device&                     device,
    vma::raii::Allocator const& allocator,
    vk::Extent2D                extent,
    vk::Format                  swapchainFormat,
    vk::Format                  depthFormat) -> void
{
    sceneColorLdr.recreate(device, allocator, extent, swapchainFormat);

    mainDepth.recreate(device, allocator, extent, depthFormat);
}
