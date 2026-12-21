#pragma once

#include "ShaderInterfaceTypes.hpp"

#include <cstdint>

#include <glm/glm.hpp>
#include <vulkan/vulkan.hpp>

struct TextureTransform {
    glm::vec2 offset{0.0f};
    glm::vec2 scale{1.0f};

    float rotation = 0.0f;
};

struct TextureInfo {
    std::uint32_t textureIndex = kTexWhiteLinear;
    std::uint32_t texCoord     = 0u;

    TextureTransform transform{};
};

struct MaterialCore {
    glm::vec4 baseColorFactor{1.0f};

    float metallicFactor  = 1.0f;
    float roughnessFactor = 1.0f;

    TextureInfo baseColorTexture{.textureIndex = kTexWhiteSrgb};

    TextureInfo metallicRoughnessTexture{.textureIndex = kTexWhiteLinear};

    TextureInfo normalTexture{.textureIndex = kTexFlatNormals};

    float normalScale = 1.0f;

    TextureInfo occlusionTexture{.textureIndex = kTexWhiteLinear};

    float occlusionStrength = 1.0f;

    TextureInfo emissiveTexture{.textureIndex = kTexWhiteSrgb};

    glm::vec3 emissiveFactor{0.0f};

    float alphaCutoff = 0.5f;

    vk::Bool32 alphaMaskEnable  = vk::False;
    vk::Bool32 alphaBlendEnable = vk::False;

    vk::Bool32 doubleSided = vk::False;

    vk::CullModeFlags cullMode = vk::CullModeFlagBits::eBack;
};

struct MaterialExtUnlit {
    vk::Bool32 enabled = vk::False;
};

struct MaterialExtEmissiveStrength {
    float emissiveStrength = 1.0f;
};

struct MaterialExtIor {
    vk::Bool32 enabled = vk::False;
    float      ior     = 1.5f;
};

struct MaterialExtSpecular {
    vk::Bool32 enabled = vk::False;

    float     specularFactor = 1.0f;
    glm::vec3 specularColorFactor{1.0f};

    TextureInfo specularTexture{.textureIndex = kTexWhiteLinear};

    TextureInfo specularColorTexture{.textureIndex = kTexWhiteSrgb};
};

struct MaterialExtClearcoat {
    vk::Bool32 enabled = vk::False;

    float clearcoatFactor = 0.0f;

    TextureInfo clearcoatTexture{.textureIndex = kTexWhiteLinear};

    float clearcoatRoughnessFactor = 0.0f;

    TextureInfo clearcoatRoughnessTexture{.textureIndex = kTexWhiteLinear};

    TextureInfo clearcoatNormalTexture{.textureIndex = kTexFlatNormals};
};

struct Material {
    MaterialCore core{};

    MaterialExtUnlit            unlit{};
    MaterialExtEmissiveStrength emissiveStrength{};
    MaterialExtIor              ior{};
    MaterialExtSpecular         specular{};
    MaterialExtClearcoat        clearcoat{};
};
