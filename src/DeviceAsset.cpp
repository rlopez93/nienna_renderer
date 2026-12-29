#include "DeviceAsset.hpp"

#include "Asset.hpp"
#include "VertexPacking.hpp"

#include "ShaderInterfaceTypes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <ranges>
#include <unordered_map>
#include <vector>

#include <vulkan/vulkan_hash.hpp>

namespace
{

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
            .oldLayout           = vk::ImageLayout::eGeneral,
            .newLayout           = vk::ImageLayout::eGeneral,
            .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
            .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
            .image               = image,
            .subresourceRange    = mipRange(level - 1u, 1u)};

        cmd.pipelineBarrier2(
            vk::DependencyInfo{}.setImageMemoryBarriers(blitSrcBarrier));

        cmd.blitImage(
            image,
            vk::ImageLayout::eGeneral,
            image,
            vk::ImageLayout::eGeneral,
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
                .oldLayout           = vk::ImageLayout::eGeneral,
                .newLayout           = vk::ImageLayout::eGeneral,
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
            .oldLayout           = vk::ImageLayout::eGeneral,
            .newLayout           = vk::ImageLayout::eGeneral,
            .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
            .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
            .image               = image,
            .subresourceRange    = mipRange(lastLevel, 1u)});

    cmd.pipelineBarrier2(vk::DependencyInfo{}.setImageMemoryBarriers(finalBarriers));
}

enum class ColorSpace { Srgb, Linear };

[[nodiscard]]
auto packTextureInfoData(
    TextureInfo const&                textureInfo,
    ColorSpace                        colorSpace,
    std::vector<DeviceTexture> const& textures) -> TextureInfoData
{
    auto const& texture = textures[textureInfo.textureIndex];

    return {
        .imageSlot =
            colorSpace == ColorSpace::Srgb ? texture.srgbSlot : texture.linearSlot,
        .samplerSlot = texture.samplerSlot,
        .texCoord    = textureInfo.texCoord,
        .transform =
            TextureTransformData{
                .offset   = textureInfo.transform.offset,
                .scale    = textureInfo.transform.scale,
                .rotation = textureInfo.transform.rotation,
            },
    };
}

[[nodiscard]]
auto packMaterialFlags(Material const& material) -> u32
{
    auto flags = u32{0u};

    if (material.core.alphaMaskEnable) {
        flags |= kMaterialFlagAlphaMask;
    }

    if (material.core.alphaBlendEnable) {
        flags |= kMaterialFlagAlphaBlend;
    }

    if (material.core.doubleSided) {
        flags |= kMaterialFlagDoubleSided;
    }

    if (material.unlit.enabled) {
        flags |= kMaterialFlagUnlit;
    }

    if (material.clearcoat.enabled) {
        flags |= kMaterialFlagClearcoat;
    }

    if (material.core.normalTexture.textureIndex != kTexFlatNormals) {
        flags |= kMaterialFlagNormalTexture;
    }

    return flags;
}

[[nodiscard]]
auto packMaterialData(
    Material const&                   material,
    std::vector<DeviceTexture> const& textures) -> MaterialData
{
    return {
        .baseColorFactor = material.core.baseColorFactor,
        .emissiveFactor =
            material.core.emissiveFactor * material.emissiveStrength.emissiveStrength,
        .metallicFactor           = material.core.metallicFactor,
        .roughnessFactor          = material.core.roughnessFactor,
        .normalScale              = material.core.normalScale,
        .occlusionStrength        = material.core.occlusionStrength,
        .alphaCutoff              = material.core.alphaCutoff,
        .flags                    = packMaterialFlags(material),
        .ior                      = material.ior.ior,
        .specularFactor           = material.specular.specularFactor,
        .clearcoatFactor          = material.clearcoat.clearcoatFactor,
        .clearcoatRoughnessFactor = material.clearcoat.clearcoatRoughnessFactor,
        .specularColorFactor      = material.specular.specularColorFactor,
        .baseColorTexture         = packTextureInfoData(
            material.core.baseColorTexture,
            ColorSpace::Srgb,
            textures),
        .metallicRoughnessTexture = packTextureInfoData(
            material.core.metallicRoughnessTexture,
            ColorSpace::Linear,
            textures),
        .normalTexture = packTextureInfoData(
            material.core.normalTexture,
            ColorSpace::Linear,
            textures),
        .occlusionTexture = packTextureInfoData(
            material.core.occlusionTexture,
            ColorSpace::Linear,
            textures),
        .emissiveTexture = packTextureInfoData(
            material.core.emissiveTexture,
            ColorSpace::Srgb,
            textures),
        .specularTexture = packTextureInfoData(
            material.specular.specularTexture,
            ColorSpace::Linear,
            textures),
        .specularColorTexture = packTextureInfoData(
            material.specular.specularColorTexture,
            ColorSpace::Srgb,
            textures),
        .clearcoatTexture = packTextureInfoData(
            material.clearcoat.clearcoatTexture,
            ColorSpace::Linear,
            textures),
        .clearcoatRoughnessTexture = packTextureInfoData(
            material.clearcoat.clearcoatRoughnessTexture,
            ColorSpace::Linear,
            textures),
        .clearcoatNormalTexture = packTextureInfoData(
            material.clearcoat.clearcoatNormalTexture,
            ColorSpace::Linear,
            textures),
    };
}

} // namespace

DeviceAsset::DeviceAsset(
    Asset const&    asset,
    Device&         device,
    Command&        command,
    Allocator&      allocator,
    DescriptorHeap& heap)
{
    meshes.reserve(asset.meshes.size());
    textures.reserve(asset.textures.size());

    auto samplerSlots = std::unordered_map<vk::SamplerCreateInfo, std::uint32_t>{};

    command.beginSingleTime();

    auto const uploadDeltas =
        [&allocator, &command](
            std::vector<std::vector<glm::vec3>> const& deltas) -> vma::raii::Buffer {
        if (deltas.empty()) {
            return nullptr;
        }

        auto const flatDeltas =
            deltas | std::views::join | std::ranges::to<std::vector>();

        return allocator.createBufferAndUploadData(
            command,
            flatDeltas,
            vk::BufferUsageFlags2{});
    };

    for (auto const& mesh : asset.meshes) {
        auto deviceMesh = DeviceMesh{};
        deviceMesh.primitives.reserve(mesh.primitives.size());

        for (auto const& primitive : mesh.primitives) {
            deviceMesh.primitives.push_back(
                DevicePrimitive{
                    .vertexBuffer = allocator.createBufferAndUploadData(
                        command,
                        packVertexData(primitive),
                        vk::BufferUsageFlagBits2::eVertexBuffer),
                    .indexBuffer = allocator.createBufferAndUploadData(
                        command,
                        primitive.indices,
                        vk::BufferUsageFlagBits2::eIndexBuffer),
                    .indexCount = static_cast<std::uint32_t>(primitive.indices.size()),
                    .positionDeltas = uploadDeltas(primitive.positionDeltas),
                    .normalDeltas   = uploadDeltas(primitive.normalDeltas),
                    .tangentDeltas  = uploadDeltas(primitive.tangentDeltas),
                    .vertexCount =
                        static_cast<std::uint32_t>(primitive.positions.size()),
                    .targetCount =
                        static_cast<std::uint32_t>(primitive.positionDeltas.size()),
                });
        }

        meshes.push_back(std::move(deviceMesh));
    }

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

        auto const range = vk::ImageSubresourceRange{
            .aspectMask     = vk::ImageAspectFlagBits::eColor,
            .baseMipLevel   = 0u,
            .levelCount     = mipLevels,
            .baseArrayLayer = 0u,
            .layerCount     = 1u};

        auto const srgbSlot = heap.addImage(
            vk::ImageViewCreateInfo{
                .image            = *image,
                .viewType         = vk::ImageViewType::e2D,
                .format           = vk::Format::eR8G8B8A8Srgb,
                .subresourceRange = range},
            vk::DescriptorType::eSampledImage);

        auto const linearSlot = heap.addImage(
            vk::ImageViewCreateInfo{
                .image            = *image,
                .viewType         = vk::ImageViewType::e2D,
                .format           = vk::Format::eR8G8B8A8Unorm,
                .subresourceRange = range},
            vk::DescriptorType::eSampledImage);

        auto const [samplerEntry, isNewSampler] =
            samplerSlots.try_emplace(texture.samplerInfo);

        if (isNewSampler) {
            samplerEntry->second = heap.addSampler(texture.samplerInfo);
        }

        textures.push_back(
            DeviceTexture{
                .image       = std::move(image),
                .srgbSlot    = srgbSlot,
                .linearSlot  = linearSlot,
                .samplerSlot = samplerEntry->second,
            });
    }

    auto const packMaterial = [&textures =
                                   textures](Material const& material) -> MaterialData {
        return packMaterialData(material, textures);
    };

    auto const packedMaterials = asset.materials | std::views::transform(packMaterial)
                               | std::ranges::to<std::vector>();

    materialsBuffer = allocator.createBufferAndUploadData(
        command,
        packedMaterials,
        vk::BufferUsageFlags2{});

    command.endSingleTime(device);
    allocator.freeStagingBuffers();
}
