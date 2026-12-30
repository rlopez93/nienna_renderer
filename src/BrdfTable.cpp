#include "BrdfTable.hpp"

#include "Command.hpp"
#include "RenderCore.hpp"
#include "Shader.hpp"
#include "ShaderInterfaceTypes.hpp"

namespace
{

constexpr auto kBrdfTableFormat = vk::Format::eR16G16B16A16Sfloat;

constexpr auto kBrdfTableRange = vk::ImageSubresourceRange{
    .aspectMask     = vk::ImageAspectFlagBits::eColor,
    .baseMipLevel   = 0u,
    .levelCount     = 1u,
    .baseArrayLayer = 0u,
    .layerCount     = 1u};

} // namespace

BrdfTable::BrdfTable(
    RenderCore&                  core,
    std::filesystem::path const& shaderDirectory)
    : image{core.allocator.createImage(
          vk::ImageCreateInfo{
              .imageType = vk::ImageType::e2D,
              .format    = kBrdfTableFormat,
              .extent =
                  vk::Extent3D{
                      .width  = kBrdfTableSize,
                      .height = kBrdfTableSize,
                      .depth  = 1u},
              .mipLevels   = 1u,
              .arrayLayers = 1u,
              .samples     = vk::SampleCountFlagBits::e1,
              .tiling      = vk::ImageTiling::eOptimal,
              .usage =
                  vk::ImageUsageFlagBits::eStorage | vk::ImageUsageFlagBits::eSampled},
          vma::AllocationCreateFlags{})},
      imageSlot{core.descriptorHeap.addImage(
          vk::ImageViewCreateInfo{
              .image            = *image,
              .viewType         = vk::ImageViewType::e2D,
              .format           = kBrdfTableFormat,
              .subresourceRange = kBrdfTableRange},
          vk::DescriptorType::eSampledImage)}
{
    auto const pushData = BrdfTablePushData{
        .imageSlot = core.descriptorHeap.addImage(
            vk::ImageViewCreateInfo{
                .image            = *image,
                .viewType         = vk::ImageViewType::e2D,
                .format           = kBrdfTableFormat,
                .subresourceRange = kBrdfTableRange},
            vk::DescriptorType::eStorageImage)};

    auto const shader = createComputeShader(
        core.device.handle,
        shaderDirectory / "brdf_table.slang.spv");

    auto command = Command{core.device, vk::CommandPoolCreateFlagBits::eTransient};

    command.beginSingleTime();

    auto const writeBarrier = vk::ImageMemoryBarrier2{
        .srcStageMask        = vk::PipelineStageFlagBits2::eNone,
        .srcAccessMask       = vk::AccessFlagBits2::eNone,
        .dstStageMask        = vk::PipelineStageFlagBits2::eComputeShader,
        .dstAccessMask       = vk::AccessFlagBits2::eShaderStorageWrite,
        .oldLayout           = vk::ImageLayout::eUndefined,
        .newLayout           = vk::ImageLayout::eGeneral,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image               = *image,
        .subresourceRange    = kBrdfTableRange};

    command.buffer.pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(writeBarrier));

    core.descriptorHeap.bind(command.buffer);

    command.buffer.bindShadersEXT(vk::ShaderStageFlagBits::eCompute, *shader);

    command.buffer.pushDataEXT(
        vk::PushDataInfoEXT{
            .offset = 0u,
            .data   = vk::HostAddressRangeConstEXT{
                .address = &pushData,
                .size    = sizeof(BrdfTablePushData)}});

    command.buffer.dispatch(kBrdfTableSize / 16u, kBrdfTableSize / 16u, 1u);

    auto const sampleBarrier = vk::ImageMemoryBarrier2{
        .srcStageMask        = vk::PipelineStageFlagBits2::eComputeShader,
        .srcAccessMask       = vk::AccessFlagBits2::eShaderStorageWrite,
        .dstStageMask        = vk::PipelineStageFlagBits2::eFragmentShader,
        .dstAccessMask       = vk::AccessFlagBits2::eShaderSampledRead,
        .oldLayout           = vk::ImageLayout::eGeneral,
        .newLayout           = vk::ImageLayout::eGeneral,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image               = *image,
        .subresourceRange    = kBrdfTableRange};

    command.buffer.pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(sampleBarrier));

    command.endSingleTime(core.device);
}
