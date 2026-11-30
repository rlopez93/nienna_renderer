#include "MaterialPacking.hpp"
#include "Material.hpp"

namespace
{

[[nodiscard]]
auto packTextureTransformData(TextureTransform const& transform) -> TextureTransformData
{
    TextureTransformData data{};

    data.offset   = transform.offset;
    data.scale    = transform.scale;
    data.rotation = transform.rotation;
    data.enabled  = (transform.enabled) ? 1u : 0u;

    return data;
}

[[nodiscard]]
auto packTextureInfoData(TextureInfo const& textureInfo) -> TextureInfoData
{
    TextureInfoData data{};

    data.textureIndex = textureInfo.textureIndex;
    data.texCoord     = textureInfo.texCoord;
    data.transform    = packTextureTransformData(textureInfo.uvTransform);

    return data;
}

} // namespace

auto packMaterialData(Material const& material) -> MaterialData
{
    MaterialData packed{};

    packed.baseColorFactor   = material.core.baseColorFactor;
    packed.emissiveFactor    = material.core.emissiveFactor;
    packed.metallicFactor    = material.core.metallicFactor;
    packed.roughnessFactor   = material.core.roughnessFactor;
    packed.normalScale       = material.core.normalScale;
    packed.occlusionStrength = material.core.occlusionStrength;
    packed.alphaCutoff       = material.core.alphaCutoff;

    packed.flags = 0u;

    if (material.core.alphaMaskEnable) {
        packed.flags |= kMaterialFlagAlphaMask;
    }

    if (material.core.alphaBlendEnable) {
        packed.flags |= kMaterialFlagAlphaBlend;
    }

    if (material.core.doubleSided) {
        packed.flags |= kMaterialFlagDoubleSided;
    }

    if (material.unlit.enabled) {
        packed.flags |= kMaterialFlagUnlit;
    }

    packed.ior = material.ior.ior;

    if (material.ior.enabled) {
        packed.flags |= kMaterialFlagIor;
    }

    packed.specularFactor      = material.specular.specularFactor;
    packed.specularColorFactor = material.specular.specularColorFactor;

    if (material.specular.enabled) {
        packed.flags |= kMaterialFlagSpecular;
    }

    packed.clearcoatFactor          = material.clearcoat.clearcoatFactor;
    packed.clearcoatRoughnessFactor = material.clearcoat.clearcoatRoughnessFactor;

    if (material.clearcoat.enabled) {
        packed.flags |= kMaterialFlagClearcoat;
    }

    packed.baseColorTexture = packTextureInfoData(material.core.baseColorTexture);
    packed.metallicRoughnessTexture =
        packTextureInfoData(material.core.metallicRoughnessTexture);
    packed.normalTexture    = packTextureInfoData(material.core.normalTexture);
    packed.occlusionTexture = packTextureInfoData(material.core.occlusionTexture);
    packed.emissiveTexture  = packTextureInfoData(material.core.emissiveTexture);
    packed.specularTexture  = packTextureInfoData(material.specular.specularTexture);
    packed.specularColorTexture =
        packTextureInfoData(material.specular.specularColorTexture);
    packed.clearcoatTexture = packTextureInfoData(material.clearcoat.clearcoatTexture);
    packed.clearcoatRoughnessTexture =
        packTextureInfoData(material.clearcoat.clearcoatRoughnessTexture);
    packed.clearcoatNormalTexture =
        packTextureInfoData(material.clearcoat.clearcoatNormalTexture);

    return packed;
}
