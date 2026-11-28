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
        vma::AllocationCreateInfo{}
            .setFlags(vma::AllocationCreateFlagBits::eDedicatedMemory)
            .setUsage(vma::MemoryUsage::eAuto));
}

} // namespace

auto ColorTarget::recreate(
    Device&                     device,
    vma::raii::Allocator const& allocator,
    vk::Extent2D                extent,
    vk::Format                  swapchainFormat) -> void
{
    format = ldrFormatFromSwapchain(swapchainFormat);

    vk::ImageCreateInfo const info{
        {},
        vk::ImageType::e2D,
        format,
        vk::Extent3D{extent.width, extent.height, 1},
        1,
        1,
        vk::SampleCountFlagBits::e1,
        vk::ImageTiling::eOptimal,
        vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eSampled,
    };

    image = createImage(allocator, info);

    view = device.handle.createImageView(
        vk::ImageViewCreateInfo{
            {},
            *image,
            vk::ImageViewType::e2D,
            format,
            {},
            range(),
        });
}

auto ColorTarget::range() const -> vk::ImageSubresourceRange
{
    return vk::ImageSubresourceRange{
        vk::ImageAspectFlagBits::eColor,
        0,
        1,
        0,
        1,
    };
}

auto DepthTarget::recreate(
    Device&                     device,
    vma::raii::Allocator const& allocator,
    vk::Extent2D                extent,
    vk::Format                  depthFormat) -> void
{
    format = depthFormat;

    vk::ImageCreateInfo const info{
        {},
        vk::ImageType::e2D,
        format,
        vk::Extent3D{extent.width, extent.height, 1},
        1,
        1,
        vk::SampleCountFlagBits::e1,
        vk::ImageTiling::eOptimal,
        vk::ImageUsageFlagBits::eDepthStencilAttachment,
    };

    image  = createImage(allocator, info);
    layout = vk::ImageLayout::eUndefined;

    view = device.handle.createImageView(
        vk::ImageViewCreateInfo{
            {},
            *image,
            vk::ImageViewType::e2D,
            format,
            {},
            range(),
        });
}

auto DepthTarget::range() const -> vk::ImageSubresourceRange
{
    auto const aspect = depthAspectMask(format);

    return vk::ImageSubresourceRange{
        aspect,
        0,
        1,
        0,
        1,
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
