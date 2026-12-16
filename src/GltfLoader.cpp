#include "GltfLoader.hpp"

#include "Utility.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <limits>
#include <numbers>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <fastgltf/core.hpp>
#include <fastgltf/glm_element_traits.hpp>
#include <fastgltf/tools.hpp>
#include <fmt/format.h>
#include <glm/gtc/type_ptr.hpp>
#include <meshoptimizer.h>

#include <stb_image.h>

namespace
{

template <typename T>
concept HasBytes = requires(T const& source) {
    source.bytes.data();
    source.bytes.size();
};

constexpr auto toGlm = overloads{
    [](fastgltf::math::fvec3 const& vector) -> glm::vec3 {
        return {vector.x(), vector.y(), vector.z()};
    },
    [](fastgltf::math::fvec4 const& vector) -> glm::vec4 {
        return {vector.x(), vector.y(), vector.z(), vector.w()};
    },
    [](fastgltf::math::fquat const& quat) -> glm::quat {
        return {quat.w(), quat.x(), quat.y(), quat.z()};
    },
};

auto parseGltfAsset(std::filesystem::path const& gltfPath) -> fastgltf::Asset
{
    auto const supportedExtensions =
        fastgltf::Extensions::KHR_materials_unlit
        | fastgltf::Extensions::KHR_materials_dispersion
        | fastgltf::Extensions::KHR_materials_volume
        | fastgltf::Extensions::KHR_materials_emissive_strength
        | fastgltf::Extensions::KHR_materials_transmission
        | fastgltf::Extensions::KHR_lights_punctual
        | fastgltf::Extensions::KHR_materials_specular
        | fastgltf::Extensions::KHR_materials_ior
        | fastgltf::Extensions::KHR_materials_clearcoat;

    auto parser = fastgltf::Parser{supportedExtensions};

    constexpr auto gltfOptions = fastgltf::Options::DontRequireValidAssetMember
                               | fastgltf::Options::LoadExternalBuffers
                               | fastgltf::Options::DecomposeNodeMatrices
                               | fastgltf::Options::GenerateMeshIndices;

    auto gltfFile = fastgltf::GltfDataBuffer::FromPath(gltfPath);

    if (gltfFile.error() != fastgltf::Error::None) {
        throw std::runtime_error{fmt::format(
            "failed to read {}: {}",
            gltfPath.string(),
            fastgltf::getErrorMessage(gltfFile.error()))};
    }

    auto loaded = parser.loadGltf(gltfFile.get(), gltfPath.parent_path(), gltfOptions);

    if (loaded.error() != fastgltf::Error::None) {
        throw std::runtime_error{fmt::format(
            "failed to parse {}: {}",
            gltfPath.string(),
            fastgltf::getErrorMessage(loaded.error()))};
    }

    return std::move(loaded.get());
}

auto makeDefaultSamplerInfo() -> vk::SamplerCreateInfo
{
    return vk::SamplerCreateInfo{
        .magFilter  = vk::Filter::eLinear,
        .minFilter  = vk::Filter::eLinear,
        .mipmapMode = vk::SamplerMipmapMode::eLinear,
        .maxLod     = VK_LOD_CLAMP_NONE};
}

auto makeSamplerInfo(
    fastgltf::Optional<std::size_t> const& samplerIndex,
    fastgltf::Asset const&                 gltfAsset) -> vk::SamplerCreateInfo
{
    auto samplerInfo = makeDefaultSamplerInfo();

    if (!samplerIndex) {
        return samplerInfo;
    }

    auto const& sampler = gltfAsset.samplers[*samplerIndex];

    auto const mapWrap = [](fastgltf::Wrap const wrap) -> vk::SamplerAddressMode {
        switch (wrap) {
        case fastgltf::Wrap::ClampToEdge:
            return vk::SamplerAddressMode::eClampToEdge;
        case fastgltf::Wrap::MirroredRepeat:
            return vk::SamplerAddressMode::eMirroredRepeat;
        case fastgltf::Wrap::Repeat:
            return vk::SamplerAddressMode::eRepeat;
        }

        throw std::runtime_error{"unknown sampler wrap mode"};
    };

    samplerInfo.addressModeU = mapWrap(sampler.wrapS);
    samplerInfo.addressModeV = mapWrap(sampler.wrapT);

    if (sampler.magFilter) {
        samplerInfo.magFilter = *sampler.magFilter == fastgltf::Filter::Nearest
                                  ? vk::Filter::eNearest
                                  : vk::Filter::eLinear;
    }

    if (sampler.minFilter) {
        auto const isMinFilterAnyOf =
            [minFilter = *sampler.minFilter](
                std::initializer_list<fastgltf::Filter> const filters) -> bool {
            return std::ranges::contains(filters, minFilter);
        };

        samplerInfo.minFilter = isMinFilterAnyOf(
                                    {fastgltf::Filter::Nearest,
                                     fastgltf::Filter::NearestMipMapNearest,
                                     fastgltf::Filter::NearestMipMapLinear})
                                  ? vk::Filter::eNearest
                                  : vk::Filter::eLinear;

        samplerInfo.mipmapMode = isMinFilterAnyOf(
                                     {fastgltf::Filter::NearestMipMapLinear,
                                      fastgltf::Filter::LinearMipMapLinear})
                                   ? vk::SamplerMipmapMode::eLinear
                                   : vk::SamplerMipmapMode::eNearest;

        samplerInfo.maxLod =
            isMinFilterAnyOf({fastgltf::Filter::Nearest, fastgltf::Filter::Linear})
                ? 0.25f
                : VK_LOD_CLAMP_NONE;
    }

    return samplerInfo;
}

auto textureFromStbi(
    stbi_uc* const         pixels,
    int const              width,
    int const              height,
    std::string_view const source) -> Texture
{
    if (!pixels) {
        throw std::runtime_error{
            fmt::format("failed to decode {}: {}", source, stbi_failure_reason())};
    }

    auto const* bytes = reinterpret_cast<std::byte const*>(pixels);
    auto const  byteCount =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u;

    auto texture = Texture{
        .rgba8 = std::vector(bytes, bytes + byteCount),
        .extent =
            vk::Extent2D{
                .width  = static_cast<std::uint32_t>(width),
                .height = static_cast<std::uint32_t>(height),
            },
    };

    stbi_image_free(pixels);

    return texture;
}

auto decodeImageFromMemory(std::span<std::byte const> const bytes) -> Texture
{
    auto width    = 0;
    auto height   = 0;
    auto channels = 0;

    auto* pixels = stbi_load_from_memory(
        reinterpret_cast<stbi_uc const*>(bytes.data()),
        static_cast<int>(bytes.size()),
        &width,
        &height,
        &channels,
        4);

    return textureFromStbi(pixels, width, height, "embedded image");
}

auto decodeImage(
    fastgltf::Asset const&       gltfAsset,
    fastgltf::Image const&       image,
    std::filesystem::path const& directory) -> Texture
{
    auto const visitor = overloads{
        [&directory](fastgltf::sources::URI const& uri) -> Texture {
            if (!uri.uri.isLocalPath()) {
                throw std::runtime_error{"image URI unsupported"};
            }

            auto const path = (directory / uri.uri.fspath()).string();

            auto width    = 0;
            auto height   = 0;
            auto channels = 0;

            auto* pixels = stbi_load(path.c_str(), &width, &height, &channels, 4);

            return textureFromStbi(pixels, width, height, path);
        },
        [](HasBytes auto const& source) -> Texture {
            return decodeImageFromMemory({source.bytes.data(), source.bytes.size()});
        },
        [&gltfAsset](fastgltf::sources::BufferView const& view) -> Texture {
            auto const& bufferView = gltfAsset.bufferViews[view.bufferViewIndex];

            auto const bufferBytes =
                gltfAsset.buffers[bufferView.bufferIndex].data.visit(
                    overloads{
                        [](HasBytes auto const& source) -> std::span<std::byte const> {
                            return {source.bytes.data(), source.bytes.size()};
                        },
                        [](auto const&) -> std::span<std::byte const> {
                            throw std::runtime_error{"buffer bytes unsupported"};
                        },
                    });

            return decodeImageFromMemory(
                bufferBytes.subspan(bufferView.byteOffset, bufferView.byteLength));
        },
        [](auto const&) -> Texture {
            throw std::runtime_error{"image source unsupported"};
        },
    };

    return image.data.visit(visitor);
}

auto makeDefaultTextures(Asset& asset) -> void
{
    auto const solid = [](std::uint8_t const r,
                          std::uint8_t const g,
                          std::uint8_t const b) -> Texture {
        return Texture{
            .rgba8       = {std::byte{r}, std::byte{g}, std::byte{b}, std::byte{255u}},
            .extent      = {.width = 1u, .height = 1u},
            .samplerInfo = makeDefaultSamplerInfo(),
        };
    };

    asset.textures.append_range(
        std::array{
            solid(255u, 255u, 255u),
            solid(255u, 255u, 255u),
            solid(128u, 128u, 255u),
        });
}

auto loadTextures(
    Asset&                       asset,
    fastgltf::Asset const&       gltfAsset,
    std::filesystem::path const& directory) -> std::vector<std::uint32_t>
{
    auto const firstTextureIndex = static_cast<std::uint32_t>(asset.textures.size());
    auto const textureCount = static_cast<std::uint32_t>(gltfAsset.textures.size());

    auto const decodeTexture =
        [&gltfAsset, &directory](fastgltf::Texture const& gltfTexture) -> Texture {
        if (!gltfTexture.imageIndex) {
            throw std::runtime_error{"texture missing image"};
        }

        auto const& image = gltfAsset.images[*gltfTexture.imageIndex];

        auto texture        = decodeImage(gltfAsset, image, directory);
        texture.samplerInfo = makeSamplerInfo(gltfTexture.samplerIndex, gltfAsset);

        return texture;
    };

    asset.textures.append_range(
        gltfAsset.textures | std::views::transform(decodeTexture));

    return std::views::iota(firstTextureIndex, firstTextureIndex + textureCount)
         | std::ranges::to<std::vector>();
}

auto loadMaterials(
    Asset&                            asset,
    fastgltf::Asset const&            gltfAsset,
    std::vector<std::uint32_t> const& texRemap) -> std::vector<std::uint32_t>
{
    asset.materials.emplace_back();

    auto const firstMaterialIndex = static_cast<std::uint32_t>(asset.materials.size());
    auto const materialCount = static_cast<std::uint32_t>(gltfAsset.materials.size());

    auto const makeTextureInfo =
        [&texRemap](fastgltf::TextureInfo const& gltfTextureInfo) -> TextureInfo {
        return TextureInfo{
            .textureIndex = texRemap[gltfTextureInfo.textureIndex],
            .texCoord     = static_cast<std::uint32_t>(gltfTextureInfo.texCoordIndex)};
    };

    auto const makeMaterial =
        [&makeTextureInfo](fastgltf::Material const& gltfMaterial) -> Material {
        auto material                 = Material{};
        material.core.baseColorFactor = toGlm(gltfMaterial.pbrData.baseColorFactor);
        material.core.metallicFactor  = gltfMaterial.pbrData.metallicFactor;
        material.core.roughnessFactor = gltfMaterial.pbrData.roughnessFactor;

        if (gltfMaterial.pbrData.baseColorTexture) {
            material.core.baseColorTexture =
                makeTextureInfo(*gltfMaterial.pbrData.baseColorTexture);
        }

        if (gltfMaterial.pbrData.metallicRoughnessTexture) {
            material.core.metallicRoughnessTexture =
                makeTextureInfo(*gltfMaterial.pbrData.metallicRoughnessTexture);
        }

        if (gltfMaterial.normalTexture) {
            auto const& info            = *gltfMaterial.normalTexture;
            material.core.normalTexture = makeTextureInfo(info);
            material.core.normalScale   = info.scale;
        }

        if (gltfMaterial.occlusionTexture) {
            auto const& info                = *gltfMaterial.occlusionTexture;
            material.core.occlusionTexture  = makeTextureInfo(info);
            material.core.occlusionStrength = info.strength;
        }

        if (gltfMaterial.emissiveTexture) {
            material.core.emissiveTexture =
                makeTextureInfo(*gltfMaterial.emissiveTexture);
        }

        material.core.emissiveFactor = toGlm(gltfMaterial.emissiveFactor);

        switch (gltfMaterial.alphaMode) {
        case fastgltf::AlphaMode::Opaque:
            break;
        case fastgltf::AlphaMode::Mask:
            material.core.alphaMaskEnable = vk::True;
            material.core.alphaCutoff     = gltfMaterial.alphaCutoff;
            break;
        case fastgltf::AlphaMode::Blend:
            material.core.alphaBlendEnable = vk::True;
            break;
        }

        material.core.doubleSided = gltfMaterial.doubleSided ? vk::True : vk::False;

        material.core.cullMode = gltfMaterial.doubleSided ? vk::CullModeFlagBits::eNone
                                                          : vk::CullModeFlagBits::eBack;

        material.unlit.enabled = gltfMaterial.unlit ? vk::True : vk::False;

        return material;
    };

    asset.materials.append_range(
        gltfAsset.materials | std::views::transform(makeMaterial));

    return std::views::iota(firstMaterialIndex, firstMaterialIndex + materialCount)
         | std::ranges::to<std::vector>();
}

template <typename T>
auto assembleAttributeValues(
    std::vector<T> const&             attributeValues,
    std::vector<std::uint32_t> const& vertexIndices) -> std::vector<T>
{
    auto const fetchAttributeValue =
        [&attributeValues](std::uint32_t const vertexIndex) -> T {
        auto const attributeValue = attributeValues[vertexIndex];
        return attributeValue;
    };

    auto assembledAttributeValues = vertexIndices
                                  | std::views::transform(fetchAttributeValue)
                                  | std::ranges::to<std::vector>();
    return assembledAttributeValues;
}

template <typename T>
auto assembleMorphTargetDeltas(
    std::vector<std::vector<T>> const& morphTargetDeltas,
    std::vector<std::uint32_t> const&  vertexIndices) -> std::vector<std::vector<T>>
{
    auto const assembleDeltas =
        [&vertexIndices](std::vector<T> const& deltas) -> std::vector<T> {
        auto assembledDeltas = assembleAttributeValues(deltas, vertexIndices);
        return assembledDeltas;
    };

    auto assembledMorphTargetDeltas = morphTargetDeltas
                                    | std::views::transform(assembleDeltas)
                                    | std::ranges::to<std::vector>();
    return assembledMorphTargetDeltas;
}

auto assembleMeshPrimitive(Primitive const& primitive) -> Primitive
{
    auto assembledPositions =
        assembleAttributeValues(primitive.positions, primitive.indices);
    auto assembledNormals =
        assembleAttributeValues(primitive.normals, primitive.indices);
    auto assembledTangents =
        assembleAttributeValues(primitive.tangents, primitive.indices);
    auto assembledUvs0   = assembleAttributeValues(primitive.uvs0, primitive.indices);
    auto assembledUvs1   = assembleAttributeValues(primitive.uvs1, primitive.indices);
    auto assembledColors = assembleAttributeValues(primitive.colors, primitive.indices);
    auto assembledPositionDeltas =
        assembleMorphTargetDeltas(primitive.positionDeltas, primitive.indices);
    auto assembledNormalDeltas =
        assembleMorphTargetDeltas(primitive.normalDeltas, primitive.indices);
    auto assembledTangentDeltas =
        assembleMorphTargetDeltas(primitive.tangentDeltas, primitive.indices);

    auto const vertexCount      = assembledPositions.size();
    auto       assembledIndices = std::views::iota(std::uint32_t{0}, vertexCount)
                                | std::ranges::to<std::vector>();

    auto assembledPrimitive = Primitive{
        .positions      = std::move(assembledPositions),
        .normals        = std::move(assembledNormals),
        .tangents       = std::move(assembledTangents),
        .uvs0           = std::move(assembledUvs0),
        .uvs1           = std::move(assembledUvs1),
        .colors         = std::move(assembledColors),
        .indices        = std::move(assembledIndices),
        .positionDeltas = std::move(assembledPositionDeltas),
        .normalDeltas   = std::move(assembledNormalDeltas),
        .tangentDeltas  = std::move(assembledTangentDeltas),
        .materialIndex  = primitive.materialIndex,
    };
    return assembledPrimitive;
}

auto calculateFlatNormals(std::vector<glm::vec3> const& positions)
    -> std::vector<glm::vec3>
{
    auto const faceNormal =
        [](glm::vec3 const& a, glm::vec3 const& b, glm::vec3 const& c) -> glm::vec3 {
        return glm::normalize(glm::cross(b - a, c - a));
    };

    auto normals = std::views::repeat(glm::vec3{}, positions.size())
                 | std::ranges::to<std::vector>();

    for (auto const triangle : std::views::iota(0uz, positions.size() / 3u)) {
        auto const first = 3u * triangle;
        auto const normal =
            faceNormal(positions[first], positions[first + 1u], positions[first + 2u]);

        normals[first]      = normal;
        normals[first + 1u] = normal;
        normals[first + 2u] = normal;
    }

    return normals;
}

auto generateFlatNormals(Primitive& primitive) -> void
{
    primitive.normals = calculateFlatNormals(primitive.positions);

    auto const calculateTargetNormalDeltas =
        [&primitive](std::vector<glm::vec3> const& targetPositionDeltas)
        -> std::vector<glm::vec3> {
        auto const targetPositions = std::views::zip_transform(
                                         std::plus{},
                                         primitive.positions,
                                         targetPositionDeltas)
                                   | std::ranges::to<std::vector>();

        return std::views::zip_transform(
                   std::minus{},
                   calculateFlatNormals(targetPositions),
                   primitive.normals)
             | std::ranges::to<std::vector>();
    };

    primitive.normalDeltas = primitive.positionDeltas
                           | std::views::transform(calculateTargetNormalDeltas)
                           | std::ranges::to<std::vector>();
}

auto calculateTangents(
    std::vector<glm::vec3> const&     positions,
    std::vector<glm::vec3> const&     normals,
    std::vector<glm::vec2> const&     uvs,
    std::vector<std::uint32_t> const& vertexIndices) -> std::vector<glm::vec4>
{
    auto tangents = std::views::repeat(glm::vec4{}, vertexIndices.size())
                  | std::ranges::to<std::vector>();

    meshopt_generateTangents(
        glm::value_ptr(tangents.front()),
        vertexIndices.data(),
        vertexIndices.size(),
        glm::value_ptr(positions.front()),
        positions.size(),
        sizeof(glm::vec3),
        glm::value_ptr(normals.front()),
        sizeof(glm::vec3),
        glm::value_ptr(uvs.front()),
        sizeof(glm::vec2),
        meshopt_TangentCompatible);

    return tangents;
}

auto calculateTangentDeltas(
    Primitive const&              originalPrimitive,
    std::vector<glm::vec2> const& uvs) -> std::vector<std::vector<glm::vec3>>
{
    auto const calculateTargetTangentDeltas =
        [&originalPrimitive, &uvs](
            std::vector<glm::vec3> const& targetPositionDeltas,
            std::vector<glm::vec3> const& targetNormalDeltas)
        -> std::vector<glm::vec3> {
        auto const targetPositions = std::views::zip_transform(
                                         std::plus{},
                                         originalPrimitive.positions,
                                         targetPositionDeltas)
                                   | std::ranges::to<std::vector>();
        auto const targetNormals =
            std::views::zip_transform(
                std::plus{},
                originalPrimitive.normals,
                targetNormalDeltas)
            | std::views::transform(glm::normalize<3, float, glm::defaultp>)
            | std::ranges::to<std::vector>();

        auto const targetTangents = calculateTangents(
            targetPositions,
            targetNormals,
            uvs,
            originalPrimitive.indices);

        auto targetTangentDeltas = std::vector<glm::vec3>{};
        targetTangentDeltas.reserve(targetTangents.size());

        for (auto const [targetTangent, originalTangent] :
             std::views::zip(targetTangents, originalPrimitive.tangents)) {
            targetTangentDeltas.push_back(
                glm::vec3{targetTangent} - glm::vec3{originalTangent});
        }

        return targetTangentDeltas;
    };

    return std::views::zip_transform(
               calculateTargetTangentDeltas,
               originalPrimitive.positionDeltas,
               originalPrimitive.normalDeltas)
         | std::ranges::to<std::vector>();
}

auto calculateTangents(
    Primitive&                    primitive,
    std::vector<glm::vec2> const& uvs) -> void
{
    // glTF's V grows downward but meshoptimizer assumes upward, so w is negated.
    auto const flipV = [](glm::vec4 const& tangent) -> glm::vec4 {
        return {glm::vec3{tangent}, -tangent.w};
    };

    primitive.tangents = calculateTangents(
                             primitive.positions,
                             primitive.normals,
                             uvs,
                             primitive.indices)
                       | std::views::transform(flipV) | std::ranges::to<std::vector>();

    primitive.tangentDeltas = calculateTangentDeltas(primitive, uvs);
}

auto loadMeshPrimitive(
    fastgltf::Asset const&            gltfAsset,
    fastgltf::Primitive const&        gltfPrimitive,
    std::vector<std::uint32_t> const& matRemap,
    std::vector<Material> const&      materials) -> std::optional<Primitive>
{
    if (gltfPrimitive.type != fastgltf::PrimitiveType::Triangles) {
        throw std::runtime_error{"primitive type not TRIANGLES"};
    }

    auto const positionAttribute = gltfPrimitive.findAttribute("POSITION");

    if (positionAttribute == gltfPrimitive.attributes.end()) {
        return std::nullopt;
    }

    auto primitive = Primitive{};

    if (gltfPrimitive.materialIndex) {
        primitive.materialIndex = matRemap[*gltfPrimitive.materialIndex];
    }

    auto const copyAttribute = [&gltfAsset]<typename T>(
                                   fastgltf::Accessor const& accessor,
                                   std::vector<T>&           destination) -> void {
        fastgltf::iterateAccessorWithIndex<T>(
            gltfAsset,
            accessor,
            [&destination](T const value, std::size_t const element) -> void {
                destination[element] = value;
            });
    };

    auto const& positionAccessor =
        gltfAsset.accessors[positionAttribute->accessorIndex];
    primitive.positions = std::views::repeat(glm::vec3{0.0f}, positionAccessor.count)
                        | std::ranges::to<std::vector>();
    primitive.normals   = std::views::repeat(glm::vec3{0.0f}, positionAccessor.count)
                        | std::ranges::to<std::vector>();
    primitive.tangents =
        std::views::repeat(glm::vec4{0.0f, 0.0f, 0.0f, 1.0f}, positionAccessor.count)
        | std::ranges::to<std::vector>();
    primitive.uvs0   = std::views::repeat(glm::vec2{0.0f}, positionAccessor.count)
                     | std::ranges::to<std::vector>();
    primitive.uvs1   = std::views::repeat(glm::vec2{0.0f}, positionAccessor.count)
                     | std::ranges::to<std::vector>();
    primitive.colors = std::views::repeat(glm::vec4{1.0f}, positionAccessor.count)
                     | std::ranges::to<std::vector>();

    copyAttribute(positionAccessor, primitive.positions);

    // indices assumed present (GenerateMeshIndices)
    auto const& indexAccessor = gltfAsset.accessors[*gltfPrimitive.indicesAccessor];
    primitive.indices = std::views::repeat(std::uint32_t{0}, indexAccessor.count)
                      | std::ranges::to<std::vector>();

    fastgltf::iterateAccessorWithIndex<std::uint32_t>(
        gltfAsset,
        indexAccessor,
        [&primitive](std::uint32_t const index, std::size_t const element) -> void {
            primitive.indices[element] = index;
        });

    auto hasNormals   = false;
    auto hasTangents  = false;
    auto hasTexCoords = std::array{false, false};
    for (auto const& attribute : gltfPrimitive.attributes) {
        auto const& accessor = gltfAsset.accessors[attribute.accessorIndex];

        if (attribute.name == "NORMAL") {
            hasNormals = true;
            copyAttribute(accessor, primitive.normals);
        } else if (attribute.name == "TANGENT") {
            hasTangents = true;
            copyAttribute(accessor, primitive.tangents);
        } else if (attribute.name == "TEXCOORD_0") {
            hasTexCoords[0] = true;
            copyAttribute(accessor, primitive.uvs0);
        } else if (attribute.name == "TEXCOORD_1") {
            hasTexCoords[1] = true;
            copyAttribute(accessor, primitive.uvs1);
        } else if (attribute.name == "COLOR_0") {
            if (accessor.type == fastgltf::AccessorType::Vec3) {
                fastgltf::iterateAccessorWithIndex<glm::vec3>(
                    gltfAsset,
                    accessor,
                    [&primitive](glm::vec3 const color, std::size_t const element)
                        -> void {
                        primitive.colors[element] = glm::vec4(color, 1.0f);
                    });
            } else if (accessor.type == fastgltf::AccessorType::Vec4) {
                copyAttribute(accessor, primitive.colors);
            }
        }
    }

    auto const vertexCount = primitive.positions.size();

    for (auto const& target : gltfPrimitive.targets) {
        for (auto const& attribute : target) {
            if (attribute.name != "POSITION" && attribute.name != "NORMAL"
                && attribute.name != "TANGENT") {
                throw std::runtime_error{"unsupported morph target attribute"};
            }
        }
    }

    auto const readDeltas =
        [&gltfAsset, &gltfPrimitive, vertexCount](
            std::string_view const name) -> std::vector<std::vector<glm::vec3>> {
        auto const readTargetDeltas =
            [&gltfAsset, &gltfPrimitive, vertexCount, name](
                std::size_t const targetIndex) -> std::vector<glm::vec3> {
            auto const attribute = gltfPrimitive.findTargetAttribute(targetIndex, name);

            if (attribute == gltfPrimitive.targets[targetIndex].end()) {
                return std::views::repeat(glm::vec3{0.0f}, vertexCount)
                     | std::ranges::to<std::vector>();
            }

            auto const& accessor = gltfAsset.accessors[attribute->accessorIndex];

            auto const fetchDelta =
                [&gltfAsset, &accessor](std::size_t const element) -> glm::vec3 {
                return fastgltf::getAccessorElement<glm::vec3>(
                    gltfAsset,
                    accessor,
                    element);
            };

            return std::views::iota(0uz, accessor.count)
                 | std::views::transform(fetchDelta) | std::ranges::to<std::vector>();
        };

        return std::views::iota(0uz, gltfPrimitive.targets.size())
             | std::views::transform(readTargetDeltas) | std::ranges::to<std::vector>();
    };

    primitive.positionDeltas = readDeltas("POSITION");
    primitive.normalDeltas   = readDeltas("NORMAL");
    primitive.tangentDeltas  = readDeltas("TANGENT");

    primitive = assembleMeshPrimitive(primitive);

    if (!hasNormals) {
        generateFlatNormals(primitive);
    }

    auto const& normalTexture = materials[primitive.materialIndex].core.normalTexture;
    auto const  texCoord      = normalTexture.texCoord;

    auto const shouldCalculateTangents =
        !(hasNormals && hasTangents) && normalTexture.textureIndex != kTexFlatNormals
        && texCoord < hasTexCoords.size() && hasTexCoords[texCoord];

    if (shouldCalculateTangents) {
        calculateTangents(primitive, texCoord == 0u ? primitive.uvs0 : primitive.uvs1);
    }

    return primitive;
}

auto loadMeshes(
    Asset&                            asset,
    fastgltf::Asset const&            gltfAsset,
    std::vector<std::uint32_t> const& matRemap) -> void
{
    auto const loadPrimitive =
        [&gltfAsset, &matRemap, &asset](
            fastgltf::Primitive const& gltfPrimitive) -> std::optional<Primitive> {
        return loadMeshPrimitive(gltfAsset, gltfPrimitive, matRemap, asset.materials);
    };

    auto const loadMesh = [&loadPrimitive](fastgltf::Mesh const& gltfMesh) -> Mesh {
        auto primitives = gltfMesh.primitives | std::views::transform(loadPrimitive)
                        | std::views::join | std::views::as_rvalue
                        | std::ranges::to<std::vector>();

        auto const weights = [&gltfMesh, &primitives]() -> std::vector<float> {
            if (!gltfMesh.weights.empty()) {
                return std::vector<float>(
                    gltfMesh.weights.begin(),
                    gltfMesh.weights.end());
            }

            auto const primitiveWithTargets = std::ranges::find_if(
                primitives,
                [](Primitive const& primitive) -> bool {
                    return !primitive.positionDeltas.empty();
                });

            if (primitiveWithTargets == primitives.end()) {
                return {};
            }

            return std::views::repeat(0.0f, primitiveWithTargets->positionDeltas.size())
                 | std::ranges::to<std::vector>();
        }();

        return {
            .primitives = std::move(primitives),
            .weights    = weights,
        };
    };

    asset.meshes.append_range(gltfAsset.meshes | std::views::transform(loadMesh));
}

auto loadCameras(
    Asset&                 asset,
    fastgltf::Asset const& gltfAsset) -> void
{
    auto const makeCamera = [](fastgltf::Camera const& gltfCamera) -> Camera {
        auto const cameraVisitor = overloads{
            [](fastgltf::Camera::Perspective const& p) -> Projection {
                return PerspectiveProjection{
                    .yfov        = p.yfov,
                    .aspectRatio = p.aspectRatio,
                    .znear       = p.znear,
                    .zfar        = p.zfar};
            },
            [](fastgltf::Camera::Orthographic const& o) -> Projection {
                return OrthographicProjection{
                    .xmag  = o.xmag,
                    .ymag  = o.ymag,
                    .znear = o.znear,
                    .zfar  = o.zfar};
            },
        };

        return {.projection = gltfCamera.camera.visit(cameraVisitor)};
    };

    asset.cameras = gltfAsset.cameras | std::views::transform(makeCamera)
                  | std::ranges::to<std::vector>();
}

auto loadLights(
    Asset&                 asset,
    fastgltf::Asset const& gltfAsset) -> void
{
    auto const makeLight = [](fastgltf::Light const& gltfLight) -> Light {
        auto const mapLightType = [](fastgltf::LightType const type) -> Light::Type {
            switch (type) {
            case fastgltf::LightType::Directional:
                return Light::Type::Directional;
            case fastgltf::LightType::Point:
                return Light::Type::Point;
            case fastgltf::LightType::Spot:
                return Light::Type::Spot;
            }

            throw std::runtime_error{"unknown light type"};
        };

        return {
            .type      = mapLightType(gltfLight.type),
            .color     = toGlm(gltfLight.color),
            .intensity = gltfLight.intensity,
            .range = gltfLight.range.value_or(std::numeric_limits<float>::infinity()),
            .innerConeAngle = gltfLight.innerConeAngle.value_or(0.0f),
            .outerConeAngle =
                gltfLight.outerConeAngle.value_or(std::numbers::pi_v<float> / 4.0f),
        };
    };

    asset.lights = gltfAsset.lights | std::views::transform(makeLight)
                 | std::ranges::to<std::vector>();
}

auto loadNodes(
    Asset&                 asset,
    fastgltf::Asset const& gltfAsset) -> void
{
    auto const makeNode = [](fastgltf::Node const& gltfNode) -> Node {
        auto const visitor = overloads{
            [](fastgltf::TRS const& trs)
                -> std::tuple<glm::vec3, glm::quat, glm::vec3> {
                return {toGlm(trs.translation), toGlm(trs.rotation), toGlm(trs.scale)};
            },
            [](fastgltf::math::fmat4x4 const&)
                -> std::tuple<glm::vec3, glm::quat, glm::vec3> {
                throw std::runtime_error{"node transform not TRS"};
            },
        };

        auto const toIndex = [](fastgltf::Optional<std::size_t> const index)
            -> std::optional<std::uint32_t> {
            if (!index) {
                return std::nullopt;
            }

            return static_cast<std::uint32_t>(*index);
        };

        if (!gltfNode.weights.empty()) {
            throw std::runtime_error{"node weights unsupported"};
        }

        auto const [translation, rotation, scale] = gltfNode.transform.visit(visitor);

        return {
            .translation = translation,
            .rotation    = rotation,
            .scale       = scale,
            .meshIndex   = toIndex(gltfNode.meshIndex),
            .cameraIndex = toIndex(gltfNode.cameraIndex),
            .lightIndex  = toIndex(gltfNode.lightIndex),
            .childNodeIndices =
                gltfNode.children | std::ranges::to<std::vector<std::uint32_t>>(),
        };
    };

    asset.nodes = gltfAsset.nodes | std::views::transform(makeNode)
                | std::ranges::to<std::vector>();
}

template <typename T>
auto readAccessor(
    fastgltf::Asset const&    gltfAsset,
    fastgltf::Accessor const& accessor) -> std::vector<T>
{
    auto const fetchElement = [&gltfAsset, &accessor](std::size_t const element) -> T {
        return fastgltf::getAccessorElement<T>(gltfAsset, accessor, element);
    };

    return std::views::iota(0uz, accessor.count) | std::views::transform(fetchElement)
         | std::ranges::to<std::vector>();
}

auto loadAnimations(
    Asset&                 asset,
    fastgltf::Asset const& gltfAsset) -> void
{
    auto const mapPath = [](fastgltf::AnimationPath const path) -> AnimationPath {
        switch (path) {
        case fastgltf::AnimationPath::Translation:
            return AnimationPath::Translation;
        case fastgltf::AnimationPath::Rotation:
            return AnimationPath::Rotation;
        case fastgltf::AnimationPath::Scale:
            return AnimationPath::Scale;
        case fastgltf::AnimationPath::Weights:
            return AnimationPath::Weights;
        }

        throw std::runtime_error{"unsupported animation path"};
    };

    auto const mapInterpolation =
        [](fastgltf::AnimationInterpolation const interpolation)
        -> AnimationInterpolation {
        switch (interpolation) {
        case fastgltf::AnimationInterpolation::Step:
            return AnimationInterpolation::Step;
        case fastgltf::AnimationInterpolation::Linear:
            return AnimationInterpolation::Linear;
        case fastgltf::AnimationInterpolation::CubicSpline:
            return AnimationInterpolation::CubicSpline;
        }

        throw std::runtime_error{"unknown animation interpolation"};
    };

    auto const makeSampler =
        [&gltfAsset, &mapInterpolation](
            fastgltf::AnimationSampler const& gltfSampler) -> AnimationSampler {
        auto const& inputAccessor  = gltfAsset.accessors[gltfSampler.inputAccessor];
        auto const& outputAccessor = gltfAsset.accessors[gltfSampler.outputAccessor];

        auto times = readAccessor<float>(gltfAsset, inputAccessor);

        auto values = std::variant<
            std::vector<glm::vec3>,
            std::vector<glm::quat>,
            std::vector<float>>{};

        if (outputAccessor.type == fastgltf::AccessorType::Vec4) {
            values = readAccessor<fastgltf::math::fquat>(gltfAsset, outputAccessor)
                   | std::views::transform(toGlm) | std::ranges::to<std::vector>();
        } else if (outputAccessor.type == fastgltf::AccessorType::Vec3) {
            values = readAccessor<glm::vec3>(gltfAsset, outputAccessor);
        } else {
            if (outputAccessor.componentType != fastgltf::ComponentType::Float) {
                throw std::runtime_error{"non-float weights output unsupported"};
            }

            values = readAccessor<float>(gltfAsset, outputAccessor);
        }

        return {
            .interpolation = mapInterpolation(gltfSampler.interpolation),
            .times         = std::move(times),
            .values        = std::move(values),
        };
    };

    auto const makeAnimation =
        [&mapPath,
         &makeSampler](fastgltf::Animation const& gltfAnimation) -> Animation {
        auto samplers = gltfAnimation.samplers | std::views::transform(makeSampler)
                      | std::ranges::to<std::vector>();

        auto const hasNode = [](fastgltf::AnimationChannel const& gltfChannel) -> bool {
            return static_cast<bool>(gltfChannel.nodeIndex);
        };

        auto const makeChannel =
            [&mapPath, &samplers](
                fastgltf::AnimationChannel const& gltfChannel) -> AnimationChannel {
            if (gltfChannel.path == fastgltf::AnimationPath::Weights
                && samplers[gltfChannel.samplerIndex].interpolation
                       != AnimationInterpolation::Linear) {
                throw std::runtime_error{"weights interpolation unsupported"};
            }

            return {
                .nodeIndex    = static_cast<std::uint32_t>(*gltfChannel.nodeIndex),
                .path         = mapPath(gltfChannel.path),
                .samplerIndex = static_cast<std::uint32_t>(gltfChannel.samplerIndex),
            };
        };

        auto channels = gltfAnimation.channels | std::views::filter(hasNode)
                      | std::views::transform(makeChannel)
                      | std::ranges::to<std::vector>();

        auto const getEndTime = [&samplers](AnimationChannel const& channel) -> float {
            return samplers[channel.samplerIndex].times.back();
        };
        auto const getLater = [](float const first, float const second) -> float {
            return std::max(first, second);
        };

        auto const duration = std::ranges::fold_left(
            channels | std::views::transform(getEndTime),
            0.0f,
            getLater);

        return {
            .samplers = std::move(samplers),
            .channels = std::move(channels),
            .duration = duration,
        };
    };

    asset.animations.append_range(
        gltfAsset.animations | std::views::transform(makeAnimation));
}

auto loadScenes(
    Asset&                 asset,
    fastgltf::Asset const& gltfAsset) -> void
{
    auto const makeSceneRoots = [](fastgltf::Scene const& gltfScene) -> SceneRoots {
        return {
            .rootNodeIndices =
                gltfScene.nodeIndices | std::ranges::to<std::vector<std::uint32_t>>()};
    };

    asset.scenes = gltfAsset.scenes | std::views::transform(makeSceneRoots)
                 | std::ranges::to<std::vector>();

    asset.defaultScene =
        static_cast<std::uint32_t>(gltfAsset.defaultScene.value_or(0u));
}

} // namespace

auto getAsset(std::filesystem::path const& gltfPath) -> Asset
{
    auto const gltfAsset = parseGltfAsset(gltfPath);

    auto asset = Asset{};

    makeDefaultTextures(asset);

    auto const texRemap = loadTextures(asset, gltfAsset, gltfPath.parent_path());
    auto const matRemap = loadMaterials(asset, gltfAsset, texRemap);

    loadMeshes(asset, gltfAsset, matRemap);
    loadCameras(asset, gltfAsset);
    loadLights(asset, gltfAsset);
    loadNodes(asset, gltfAsset);
    loadAnimations(asset, gltfAsset);
    loadScenes(asset, gltfAsset);

    return asset;
}
