#include "DeviceEnvironment.hpp"

#include "Allocator.hpp"
#include "Command.hpp"
#include "DescriptorHeap.hpp"
#include "Device.hpp"
#include "Environment.hpp"

#include <algorithm>
#include <ranges>
#include <utility>
#include <vector>

namespace
{

auto uploadCubeMap(
    CubeMap const&  cubeMap,
    std::uint32_t   samplerSlot,
    Command&        command,
    Allocator&      allocator,
    DescriptorHeap& heap) -> DeviceCubeMap
{
    constexpr auto kFaceCount = 6u;

    auto const mipLevels = static_cast<std::uint32_t>(cubeMap.mipOffsets.size());

    auto const makeRegion = [&cubeMap](std::uint32_t level) -> vk::BufferImageCopy {
        auto const mipSize = std::max(cubeMap.size >> level, 1u);

        return {
            .bufferOffset = cubeMap.mipOffsets[level],
            .imageSubresource =
                vk::ImageSubresourceLayers{
                    .aspectMask     = vk::ImageAspectFlagBits::eColor,
                    .mipLevel       = level,
                    .baseArrayLayer = 0u,
                    .layerCount     = kFaceCount},
            .imageExtent =
                vk::Extent3D{.width = mipSize, .height = mipSize, .depth = 1u}};
    };

    auto const regions = std::views::iota(0u, mipLevels)
                       | std::views::transform(makeRegion)
                       | std::ranges::to<std::vector>();

    auto image = allocator.createImageAndUploadRegions(
        command,
        cubeMap.data,
        vk::ImageCreateInfo{
            .flags     = vk::ImageCreateFlagBits::eCubeCompatible,
            .imageType = vk::ImageType::e2D,
            .format    = cubeMap.format,
            .extent =
                vk::Extent3D{
                    .width  = cubeMap.size,
                    .height = cubeMap.size,
                    .depth  = 1u},
            .mipLevels   = mipLevels,
            .arrayLayers = kFaceCount,
            .samples     = vk::SampleCountFlagBits::e1,
            .tiling      = vk::ImageTiling::eOptimal,
            .usage       = vk::ImageUsageFlagBits::eSampled},
        regions);

    auto const range = vk::ImageSubresourceRange{
        .aspectMask     = vk::ImageAspectFlagBits::eColor,
        .baseMipLevel   = 0u,
        .levelCount     = mipLevels,
        .baseArrayLayer = 0u,
        .layerCount     = kFaceCount};

    auto const barrier = vk::ImageMemoryBarrier2{
        .srcStageMask        = vk::PipelineStageFlagBits2::eTransfer,
        .srcAccessMask       = vk::AccessFlagBits2::eTransferWrite,
        .dstStageMask        = vk::PipelineStageFlagBits2::eFragmentShader,
        .dstAccessMask       = vk::AccessFlagBits2::eShaderSampledRead,
        .oldLayout           = vk::ImageLayout::eGeneral,
        .newLayout           = vk::ImageLayout::eGeneral,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image               = *image,
        .subresourceRange    = range};

    command.buffer.pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(barrier));

    auto const imageSlot = heap.addImage(
        vk::ImageViewCreateInfo{
            .image            = *image,
            .viewType         = vk::ImageViewType::eCube,
            .format           = cubeMap.format,
            .subresourceRange = range},
        vk::DescriptorType::eSampledImage);

    return {
        .image       = std::move(image),
        .imageSlot   = imageSlot,
        .samplerSlot = samplerSlot,
        .mipCount    = mipLevels,
    };
}

} // namespace

DeviceEnvironment::DeviceEnvironment(
    Environment const& environment,
    Device&            device,
    Command&           command,
    Allocator&         allocator,
    DescriptorHeap&    heap)
{
    auto const samplerSlot = heap.addSampler(
        vk::SamplerCreateInfo{
            .magFilter    = vk::Filter::eLinear,
            .minFilter    = vk::Filter::eLinear,
            .mipmapMode   = vk::SamplerMipmapMode::eLinear,
            .addressModeU = vk::SamplerAddressMode::eClampToEdge,
            .addressModeV = vk::SamplerAddressMode::eClampToEdge,
            .addressModeW = vk::SamplerAddressMode::eClampToEdge,
            .maxLod       = vk::LodClampNone});

    command.beginSingleTime();

    specular =
        uploadCubeMap(environment.specular, samplerSlot, command, allocator, heap);
    diffuse = uploadCubeMap(environment.diffuse, samplerSlot, command, allocator, heap);

    command.endSingleTime(device);
    allocator.freeStagingBuffers();
}
