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

using SamplerCache = std::unordered_map<vk::SamplerCreateInfo, std::uint32_t>;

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
auto getOrAddSamplerSlot(
    DescriptorHeap&       heap,
    vk::SamplerCreateInfo samplerCreateInfo,
    SamplerCache&         samplerCache) -> std::uint32_t
{
    samplerCreateInfo = makeHashable(samplerCreateInfo);

    auto const samplerCacheIterator = samplerCache.find(samplerCreateInfo);

    if (samplerCacheIterator != samplerCache.end()) {
        return samplerCacheIterator->second;
    }

    auto const samplerSlot = heap.addSampler(samplerCreateInfo);

    samplerCache.emplace(samplerCreateInfo, samplerSlot);

    return samplerSlot;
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

[[nodiscard]]
auto packTextureInfoData(
    TextureInfo const&                textureInfo,
    std::vector<DeviceTexture> const& textures) -> TextureInfoData
{
    auto const& texture = textures[textureInfo.textureIndex];

    return TextureInfoData{
        .srgbSlot    = texture.srgbSlot,
        .linearSlot  = texture.linearSlot,
        .samplerSlot = texture.samplerSlot,
        .texCoord    = textureInfo.texCoord,
        .transform =
            TextureTransformData{
                .offset   = textureInfo.transform.offset,
                .scale    = textureInfo.transform.scale,
                .rotation = textureInfo.transform.rotation,
                .enabled  = textureInfo.transform.enabled,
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

    if (material.ior.enabled) {
        flags |= kMaterialFlagIor;
    }

    if (material.specular.enabled) {
        flags |= kMaterialFlagSpecular;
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
    return MaterialData{
        .baseColorFactor          = material.core.baseColorFactor,
        .emissiveFactor           = material.core.emissiveFactor,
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
        .baseColorTexture =
            packTextureInfoData(material.core.baseColorTexture, textures),
        .metallicRoughnessTexture =
            packTextureInfoData(material.core.metallicRoughnessTexture, textures),
        .normalTexture = packTextureInfoData(material.core.normalTexture, textures),
        .occlusionTexture =
            packTextureInfoData(material.core.occlusionTexture, textures),
        .emissiveTexture = packTextureInfoData(material.core.emissiveTexture, textures),
        .specularTexture =
            packTextureInfoData(material.specular.specularTexture, textures),
        .specularColorTexture =
            packTextureInfoData(material.specular.specularColorTexture, textures),
        .clearcoatTexture =
            packTextureInfoData(material.clearcoat.clearcoatTexture, textures),
        .clearcoatRoughnessTexture =
            packTextureInfoData(material.clearcoat.clearcoatRoughnessTexture, textures),
        .clearcoatNormalTexture =
            packTextureInfoData(material.clearcoat.clearcoatNormalTexture, textures),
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

    auto samplerCache = SamplerCache{};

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
                .subresourceRange = range});

        auto const linearSlot = heap.addImage(
            vk::ImageViewCreateInfo{
                .image            = *image,
                .viewType         = vk::ImageViewType::e2D,
                .format           = vk::Format::eR8G8B8A8Unorm,
                .subresourceRange = range});

        auto const samplerSlot =
            getOrAddSamplerSlot(heap, texture.samplerInfo, samplerCache);

        textures.push_back(
            DeviceTexture{
                .image       = std::move(image),
                .srgbSlot    = srgbSlot,
                .linearSlot  = linearSlot,
                .samplerSlot = samplerSlot,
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
