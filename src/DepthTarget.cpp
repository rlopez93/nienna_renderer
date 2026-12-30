#include "DepthTarget.hpp"

#include "Allocator.hpp"
#include "Device.hpp"

namespace
{

[[nodiscard]]
auto depthAspectMask(vk::Format fmt) -> vk::ImageAspectFlags
{
    if (fmt == vk::Format::eD32SfloatS8Uint || fmt == vk::Format::eD24UnormS8Uint) {
        return vk::ImageAspectFlagBits::eDepth | vk::ImageAspectFlagBits::eStencil;
    }

    return vk::ImageAspectFlagBits::eDepth;
}

} // namespace

auto DepthTarget::recreate(
    Device&          device,
    Allocator const& allocator,
    vk::Extent2D     extent,
    vk::Format       depthFormat) -> void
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

    image =
        allocator.createImage(info, vma::AllocationCreateFlagBits::eDedicatedMemory);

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
