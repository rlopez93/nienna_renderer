#include "MaterialPacking.hpp"
#include "DeviceAsset.hpp"
#include "Material.hpp"

namespace
{

[[nodiscard]]
auto packTextureTransformData(TextureTransform const& transform) -> TextureTransformData
{
    return TextureTransformData{
        .offset   = transform.offset,
        .scale    = transform.scale,
        .rotation = transform.rotation,
        .enabled  = transform.enabled,
    };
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
        .transform   = packTextureTransformData(textureInfo.transform),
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

} // namespace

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
