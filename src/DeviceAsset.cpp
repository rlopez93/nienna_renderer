#include "DeviceAsset.hpp"

#include "Asset.hpp"
#include "MaterialPacking.hpp"
#include "Scene.hpp"

#include "ShaderInterfaceTypes.hpp"
#include <tracy/Tracy.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <ranges>
#include <vector>

namespace
{

using SamplerCache = std::unordered_map<vk::SamplerCreateInfo, std::uint32_t>;

using UniqueSamplers = std::vector<vk::raii::Sampler>;

[[nodiscard]]
auto makeHashable(vk::SamplerCreateInfo samplerCreateInfo) -> vk::SamplerCreateInfo
{
    samplerCreateInfo.pNext = nullptr;

    if (!samplerCreateInfo.anisotropyEnable) {
        samplerCreateInfo.maxAnisotropy = 1.0f;
    }

    if (!samplerCreateInfo.compareEnable) {
        samplerCreateInfo.compareOp = vk::CompareOp::eNever;
    }

    if (samplerCreateInfo.unnormalizedCoordinates) {
        samplerCreateInfo.addressModeW = vk::SamplerAddressMode::eRepeat;
    }

    return samplerCreateInfo;
}

[[nodiscard]]
auto getOrCreateSamplerIndex(
    Device&               device,
    vk::SamplerCreateInfo samplerCreateInfo,
    SamplerCache&         samplerCache,
    UniqueSamplers&       uniqueSamplers) -> std::uint32_t
{
    samplerCreateInfo = makeHashable(samplerCreateInfo);

    auto const samplerCacheIterator = samplerCache.find(samplerCreateInfo);

    if (samplerCacheIterator != samplerCache.end()) {
        return samplerCacheIterator->second;
    }

    auto const uniqueSamplerIndex = static_cast<std::uint32_t>(uniqueSamplers.size());

    uniqueSamplers.emplace_back(device.handle, samplerCreateInfo);

    samplerCache.emplace(samplerCreateInfo, uniqueSamplerIndex);

    return uniqueSamplerIndex;
}

auto generateMipmaps(
    vk::raii::CommandBuffer const& cmd,
    vk::Image                      image,
    vk::ImageCreateInfo const&     imageInfo) -> void
{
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
            .image               = image,
            .subresourceRange    = mipRange(level - 1u, 1u)};

        cmd.pipelineBarrier2(
            vk::DependencyInfo{}.setImageMemoryBarriers(blitSrcBarrier));

        cmd.blitImage(
            image,
            vk::ImageLayout::eTransferSrcOptimal,
            image,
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
                .image               = image,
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
            .image               = image,
            .subresourceRange    = mipRange(lastLevel, 1u)});

    cmd.pipelineBarrier2(vk::DependencyInfo{}.setImageMemoryBarriers(finalBarriers));
}

} // namespace
auto DeviceAsset::create(
    Asset const& asset,
    Scene const& scene,
    Device&      device,
    Command&     command,
    Allocator&   allocator) -> void
{
    opaqueDraws      = scene.opaqueDraws;
    transparentDraws = scene.transparentDraws;

    meshes.clear();
    meshes.reserve(asset.meshes.size());

    textureImages.clear();
    srgbTextureImageViews.clear();
    linearTextureImageViews.clear();

    textureImages.reserve(asset.textures.size());
    srgbTextureImageViews.reserve(asset.textures.size());
    linearTextureImageViews.reserve(asset.textures.size());

    samplerHandles.clear();
    uniqueSamplers.clear();
    samplerCache.clear();

    samplerHandles.resize(asset.textures.size());

    command.beginSingleTime();

    // TODO: create large geometry buffers to "flatten out" vertex/indexBuffers
    for (auto const& mesh : asset.meshes) {
        auto deviceMesh = DeviceMesh{};
        deviceMesh.primitives.reserve(mesh.primitives.size());

        for (auto const& primitive : mesh.primitives) {
            deviceMesh.primitives.push_back(
                DevicePrimitive{
                    .vertexBuffer = allocator.createBufferAndUploadData(
                        command,
                        primitive.vertices,
                        vk::BufferUsageFlagBits2::eVertexBuffer),
                    .indexBuffer = allocator.createBufferAndUploadData(
                        command,
                        primitive.indices,
                        vk::BufferUsageFlagBits2::eIndexBuffer),
                    .indexCount = static_cast<std::uint32_t>(primitive.indices.size()),
                });
        }

        meshes.push_back(std::move(deviceMesh));
    }

    std::vector<MaterialData> packedMaterials{};
    packedMaterials.reserve(asset.materials.size());

    if (asset.materials.empty()) {
        packedMaterials.push_back(packMaterialData(Material{}));
    } else {
        for (Material const& material : asset.materials) {
            packedMaterials.push_back(packMaterialData(material));
        }
    }

    materialsSSBO = allocator.createBufferAndUploadData(
        command,
        packedMaterials,
        vk::BufferUsageFlagBits2::eStorageBuffer);

    for (auto const& texture : asset.textures) {
        auto const mipLevels =
            static_cast<std::uint32_t>(std::floor(
                std::log2(std::max(texture.extent.width, texture.extent.height))))
            + 1u;

        auto const imageInfo = vk::ImageCreateInfo{
            .flags     = vk::ImageCreateFlagBits::eMutableFormat,
            .imageType = vk::ImageType::e2D,
            .format    = vk::Format::eR8G8B8A8Unorm,
            .extent =
                vk::Extent3D{
                    .width  = texture.extent.width,
                    .height = texture.extent.height,
                    .depth  = 1u},
            .mipLevels   = mipLevels,
            .arrayLayers = 1u,
            .samples     = vk::SampleCountFlagBits::e1,
            .tiling      = vk::ImageTiling::eOptimal,
            .usage       = vk::ImageUsageFlagBits::eSampled
                         | vk::ImageUsageFlagBits::eTransferSrc};

        auto image =
            allocator.createImageAndUploadData(command, texture.rgba8, imageInfo);

        generateMipmaps(command.buffer, *image, imageInfo);

        textureImages.push_back(std::move(image));

        auto const range = vk::ImageSubresourceRange{
            .aspectMask     = vk::ImageAspectFlagBits::eColor,
            .baseMipLevel   = 0u,
            .levelCount     = mipLevels,
            .baseArrayLayer = 0u,
            .layerCount     = 1u};

        srgbTextureImageViews.push_back(device.handle.createImageView(
            vk::ImageViewCreateInfo{
                .image            = *textureImages.back(),
                .viewType         = vk::ImageViewType::e2D,
                .format           = vk::Format::eR8G8B8A8Srgb,
                .subresourceRange = range}));

        linearTextureImageViews.push_back(device.handle.createImageView(
            vk::ImageViewCreateInfo{
                .image            = *textureImages.back(),
                .viewType         = vk::ImageViewType::e2D,
                .format           = vk::Format::eR8G8B8A8Unorm,
                .subresourceRange = range}));
    }

    command.endSingleTime(device);
    allocator.freeStagingBuffers();

    for (auto const& [textureIndex, texture] : std::views::enumerate(asset.textures)) {

        std::uint32_t const uniqueSamplerIndex = getOrCreateSamplerIndex(
            device,
            texture.samplerInfo,
            samplerCache,
            uniqueSamplers);

        samplerHandles[textureIndex] = *uniqueSamplers[uniqueSamplerIndex];
    }
}

void DeviceAsset::updateDescriptorSet(
    Device&                  device,
    vk::DescriptorSet        descriptorSet,
    vma::raii::Buffer const& frameUBO,
    vma::raii::Buffer const& meshInstancesSSBO) const
{
    ZoneScoped;

    auto descriptorWrites = std::vector<vk::WriteDescriptorSet>{};

    auto const frameBufferInfo = vk::DescriptorBufferInfo{
        .buffer = *frameUBO,
        .offset = 0,
        .range  = sizeof(FrameUniforms)};

    descriptorWrites.emplace_back(
        vk::WriteDescriptorSet{
            .dstSet          = descriptorSet,
            .dstBinding      = kBindingFrameUniforms,
            .dstArrayElement = 0,
            .descriptorType  = vk::DescriptorType::eUniformBuffer}
            .setBufferInfo(frameBufferInfo));
    auto const meshInstancesBufferInfo = vk::DescriptorBufferInfo{
        .buffer = *meshInstancesSSBO,
        .offset = 0,
        .range  = vk::WholeSize,
    };

    descriptorWrites.emplace_back(
        vk::WriteDescriptorSet{
            .dstSet          = descriptorSet,
            .dstBinding      = kBindingMeshInstanceData,
            .dstArrayElement = 0,
            .descriptorType  = vk::DescriptorType::eStorageBuffer}
            .setBufferInfo(meshInstancesBufferInfo));

    auto const materialsBufferInfo = vk::DescriptorBufferInfo{
        .buffer = *materialsSSBO,
        .offset = 0,
        .range  = vk::WholeSize,
    };

    descriptorWrites.emplace_back(
        vk::WriteDescriptorSet{
            .dstSet          = descriptorSet,
            .dstBinding      = kBindingMaterialData,
            .dstArrayElement = 0,
            .descriptorType  = vk::DescriptorType::eStorageBuffer}
            .setBufferInfo(materialsBufferInfo));

    std::vector<vk::DescriptorImageInfo> srgbTextureImageViewInfos;
    srgbTextureImageViewInfos.reserve(srgbTextureImageViews.size());

    for (auto const& srgbView : srgbTextureImageViews) {
        srgbTextureImageViewInfos.emplace_back(
            vk::DescriptorImageInfo{
                .sampler     = vk::Sampler{},
                .imageView   = *srgbView,
                .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
            });
    }

    descriptorWrites.emplace_back(
        vk::WriteDescriptorSet{
            .dstSet          = descriptorSet,
            .dstBinding      = kBindingImagesSrgb,
            .dstArrayElement = 0,
            .descriptorType  = vk::DescriptorType::eSampledImage}
            .setImageInfo(srgbTextureImageViewInfos));

    std::vector<vk::DescriptorImageInfo> linearTextureImageViewInfos;
    linearTextureImageViewInfos.reserve(linearTextureImageViews.size());

    for (auto const& linearView : linearTextureImageViews) {
        linearTextureImageViewInfos.emplace_back(
            vk::DescriptorImageInfo{
                .sampler     = vk::Sampler{},
                .imageView   = *linearView,
                .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
            });
    }

    descriptorWrites.emplace_back(
        vk::WriteDescriptorSet{
            .dstSet          = descriptorSet,
            .dstBinding      = kBindingImagesLinear,
            .dstArrayElement = 0,
            .descriptorType  = vk::DescriptorType::eSampledImage}
            .setImageInfo(linearTextureImageViewInfos));

    std::vector<vk::DescriptorImageInfo> samplerDescriptorInfos;
    samplerDescriptorInfos.reserve(samplerHandles.size());

    for (vk::Sampler sampler : samplerHandles) {
        samplerDescriptorInfos.emplace_back(
            vk::DescriptorImageInfo{
                .sampler     = sampler,
                .imageView   = vk::ImageView{},
                .imageLayout = vk::ImageLayout{},
            });
    }

    descriptorWrites.emplace_back(
        vk::WriteDescriptorSet{
            .dstSet          = descriptorSet,
            .dstBinding      = kBindingSamplers,
            .dstArrayElement = 0,
            .descriptorType  = vk::DescriptorType::eSampler}
            .setImageInfo(samplerDescriptorInfos));

    device.handle.updateDescriptorSets(descriptorWrites, {});
}
