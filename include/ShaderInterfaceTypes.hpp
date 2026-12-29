#ifndef SHADER_INTERFACE_TYPES_H
#define SHADER_INTERFACE_TYPES_H

// clang-format off

// This header is shared between C++ and Slang: #included by shaders/mesh_basepass.slang.

// Scalar layout on both sides: no implicit padding (a compile error) and no bool.

#if defined(__SLANG__)

typealias u32     = uint;
typealias u64     = uint64_t;
typealias u16vec4 = uint16_t4;
typealias vec2    = float2;
typealias vec3    = float3;
typealias vec4    = float4;
typealias mat3    = float3x3;
typealias mat4    = float4x4;

typealias DevicePointer<T> = T*;

#define NIENNA_CONST static const
#define NIENNA_INIT(...)

#else

#include <cstdint>
#include <limits>

#include <glm/ext/vector_uint4_sized.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <glm/mat3x3.hpp>
#include <glm/mat4x4.hpp>

using u32     = std::uint32_t;
using u64     = std::uint64_t;
using u16vec4 = glm::u16vec4;
using vec2    = glm::vec2;
using vec3    = glm::vec3;
using vec4    = glm::vec4;
using mat3    = glm::mat3;
using mat4    = glm::mat4;

template <typename T>
using DevicePointer = u64;

static_assert(std::numeric_limits<float>::is_iec559 && sizeof(float) == sizeof(u32));
static_assert(sizeof(u16vec4) == 4 * sizeof(std::uint16_t) && alignof(u16vec4) == alignof(std::uint16_t));
static_assert(sizeof(vec2) == vec2::length() * sizeof(float) && alignof(vec2) == alignof(float));
static_assert(sizeof(vec3) == vec3::length() * sizeof(float) && alignof(vec3) == alignof(float));
static_assert(sizeof(vec4) == vec4::length() * sizeof(float) && alignof(vec4) == alignof(float));
static_assert(sizeof(mat3) == mat3::length() * sizeof(vec3) && alignof(mat3) == alignof(float));
static_assert(sizeof(mat4) == mat4::length() * sizeof(vec4) && alignof(mat4) == alignof(float));

#define NIENNA_CONST inline constexpr
#define NIENNA_INIT(...) {__VA_ARGS__}

#pragma GCC diagnostic push
#pragma GCC diagnostic error "-Wpadded"

#endif

NIENNA_CONST u32 kTexWhiteSrgb   = 0u;
NIENNA_CONST u32 kTexWhiteLinear = 1u;
NIENNA_CONST u32 kTexFlatNormals = 2u;

NIENNA_CONST u32 kDefaultTextureCount = 3u;

NIENNA_CONST u32 kBackgroundVertexCount = 36u;
NIENNA_CONST u32 kBrdfTableSize         = 1024u;

struct VertexData {
    vec3    position NIENNA_INIT(0.0f);
    vec3    normal   NIENNA_INIT(0.0f);
    vec4    tangent  NIENNA_INIT(0.0f, 0.0f, 0.0f, 1.0f);
    vec2    uvs[2]   NIENNA_INIT();
    vec4    color    NIENNA_INIT(1.0f);
    u16vec4 joints0  NIENNA_INIT(0u, 0u, 0u, 0u);
    vec4    weights0 NIENNA_INIT(0.0f);
    u16vec4 joints1  NIENNA_INIT(0u, 0u, 0u, 0u);
    vec4    weights1 NIENNA_INIT(0.0f);
};

enum class LightType : u32 { Directional, Point, Spot };

struct LightInstanceData {
    vec3      position         NIENNA_INIT(0.0f, 0.0f, 0.0f);
    float     range            NIENNA_INIT(std::numeric_limits<float>::infinity());
    vec3      direction        NIENNA_INIT(0.0f, 0.0f, -1.0f);
    float     intensity        NIENNA_INIT(1.0f);
    vec3      color            NIENNA_INIT(1.0f, 1.0f, 1.0f);
    float     lightAngleScale  NIENNA_INIT(0.0f);
    float     lightAngleOffset NIENNA_INIT(0.0f);
    LightType type             NIENNA_INIT(LightType::Directional);
};

struct FrameUniforms {
    DevicePointer<LightInstanceData> lightInstances                 NIENNA_INIT(0u);
    mat4                             viewProjectionMatrix           NIENNA_INIT(1.0f);
    mat4                             backgroundViewProjectionMatrix NIENNA_INIT(1.0f);
    vec3                             viewPosition                   NIENNA_INIT(0.0f, 0.0f, 0.0f);
    float                            exposure                       NIENNA_INIT(1.0f);
    float                            backgroundBlur                 NIENNA_INIT(0.0f);
    u32                              lightCount                     NIENNA_INIT(0u);
    u32                              environmentSpecularImageSlot   NIENNA_INIT(0u);
    u32                              environmentDiffuseImageSlot    NIENNA_INIT(0u);
    u32                              environmentSamplerSlot         NIENNA_INIT(0u);
    u32                              environmentMipCount            NIENNA_INIT(0u);
    u32                              brdfTableImageSlot             NIENNA_INIT(0u);
    u32                              pad                            NIENNA_INIT(0u);
};

struct MeshInstanceData {
    mat4 localToGlobalMatrix NIENNA_INIT(1.0f);
    mat3 normalMatrix        NIENNA_INIT(1.0f);
};

enum class ViewMode : u32 { Shaded, Normals, Tangents, Wireframe, Metallic, Roughness, Bitangents, Emissive, Occlusion };

struct TextureTransformData {
    vec2  offset   NIENNA_INIT(0.0f, 0.0f);
    vec2  scale    NIENNA_INIT(1.0f, 1.0f);
    float rotation NIENNA_INIT(0.0f);
};

struct TextureInfoData {
    u32 imageSlot   NIENNA_INIT(0u);
    u32 samplerSlot NIENNA_INIT(0u);
    u32 texCoord    NIENNA_INIT(0u);

    TextureTransformData transform NIENNA_INIT();
};

NIENNA_CONST u32 kMaterialFlagAlphaMask   = 1u << 0u;
NIENNA_CONST u32 kMaterialFlagAlphaBlend  = 1u << 1u;
NIENNA_CONST u32 kMaterialFlagDoubleSided = 1u << 2u;
NIENNA_CONST u32 kMaterialFlagUnlit       = 1u << 3u;
NIENNA_CONST u32 kMaterialFlagClearcoat   = 1u << 4u;
NIENNA_CONST u32 kMaterialFlagNormalTexture = 1u << 5u;

struct MaterialData {
    vec4 baseColorFactor NIENNA_INIT(1.0f, 1.0f, 1.0f, 1.0f);

    vec3  emissiveFactor    NIENNA_INIT(0.0f, 0.0f, 0.0f);
    float metallicFactor    NIENNA_INIT(1.0f);

    float roughnessFactor   NIENNA_INIT(1.0f);
    float normalScale       NIENNA_INIT(1.0f);
    float occlusionStrength NIENNA_INIT(1.0f);
    float alphaCutoff       NIENNA_INIT(0.5f);

    u32   flags           NIENNA_INIT(0u);
    float ior             NIENNA_INIT(1.5f);
    float specularFactor  NIENNA_INIT(1.0f);
    float clearcoatFactor NIENNA_INIT(0.0f);

    float clearcoatRoughnessFactor NIENNA_INIT(0.0f);

    vec3 specularColorFactor NIENNA_INIT(1.0f, 1.0f, 1.0f);

    TextureInfoData baseColorTexture          NIENNA_INIT();
    TextureInfoData metallicRoughnessTexture  NIENNA_INIT();
    TextureInfoData normalTexture             NIENNA_INIT();
    TextureInfoData occlusionTexture          NIENNA_INIT();
    TextureInfoData emissiveTexture           NIENNA_INIT();
    TextureInfoData specularTexture           NIENNA_INIT();
    TextureInfoData specularColorTexture      NIENNA_INIT();
    TextureInfoData clearcoatTexture          NIENNA_INIT();
    TextureInfoData clearcoatRoughnessTexture NIENNA_INIT();
    TextureInfoData clearcoatNormalTexture    NIENNA_INIT();
};

struct PushData {
    DevicePointer<FrameUniforms>    frameUniforms     NIENNA_INIT(0u);
    DevicePointer<MeshInstanceData> meshInstances     NIENNA_INIT(0u);
    DevicePointer<MaterialData>     materials         NIENNA_INIT(0u);
    u32                             meshInstanceIndex NIENNA_INIT(0u);
    u32                             materialIndex     NIENNA_INIT(0u);
    ViewMode                        viewMode          NIENNA_INIT(ViewMode::Shaded);
    u32                             pad               NIENNA_INIT(0u);
};

struct MorphSkinPushData {
    DevicePointer<VertexData> originalVertices NIENNA_INIT(0u);
    DevicePointer<vec3>       positionDeltas   NIENNA_INIT(0u);
    DevicePointer<vec3>       normalDeltas     NIENNA_INIT(0u);
    DevicePointer<vec3>       tangentDeltas    NIENNA_INIT(0u);
    DevicePointer<float>      morphWeights     NIENNA_INIT(0u);
    DevicePointer<mat4>       jointMatrices    NIENNA_INIT(0u);
    DevicePointer<VertexData> morphSkinVertices NIENNA_INIT(0u);
    u32                       vertexCount      NIENNA_INIT(0u);
    u32                       targetCount      NIENNA_INIT(0u);
    u32                       jointCount       NIENNA_INIT(0u);
    u32                       pad              NIENNA_INIT(0u);
};

struct BrdfTablePushData {
    u32 imageSlot NIENNA_INIT(0u);
};

#if !defined(__SLANG__)
#pragma GCC diagnostic pop
#endif

#undef NIENNA_CONST
#undef NIENNA_INIT

// clang-format on
#endif // SHADER_INTERFACE_TYPES_H
