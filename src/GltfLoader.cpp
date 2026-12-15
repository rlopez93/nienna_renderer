#include "GltfLoader.hpp"

#include "Utility.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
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

    asset.textures.push_back(solid(255u, 255u, 255u));
    asset.textures.push_back(solid(255u, 255u, 255u));
    asset.textures.push_back(solid(128u, 128u, 255u));
}

auto loadTextures(
    Asset&                       asset,
    fastgltf::Asset const&       gltfAsset,
    std::filesystem::path const& directory) -> std::vector<std::uint32_t>
{
    auto texRemap = std::vector<std::uint32_t>{};
    texRemap.reserve(gltfAsset.textures.size());

    for (auto const& gltfTexture : gltfAsset.textures) {
        if (!gltfTexture.imageIndex) {
            throw std::runtime_error{"texture missing image"};
        }

        auto const& image = gltfAsset.images[*gltfTexture.imageIndex];

        auto texture        = decodeImage(gltfAsset, image, directory);
        texture.samplerInfo = makeSamplerInfo(gltfTexture.samplerIndex, gltfAsset);

        texRemap.push_back(static_cast<std::uint32_t>(asset.textures.size()));

        asset.textures.push_back(std::move(texture));
    }

    return texRemap;
}

auto loadMaterials(
    Asset&                            asset,
    fastgltf::Asset const&            gltfAsset,
    std::vector<std::uint32_t> const& texRemap) -> std::vector<std::uint32_t>
{
    asset.materials.emplace_back();

    auto matRemap = std::vector<std::uint32_t>{};
    matRemap.reserve(gltfAsset.materials.size());

    auto const makeTextureInfo =
        [&texRemap](fastgltf::TextureInfo const& gltfTextureInfo) -> TextureInfo {
        return TextureInfo{
            .textureIndex = texRemap[gltfTextureInfo.textureIndex],
            .texCoord     = static_cast<std::uint32_t>(gltfTextureInfo.texCoordIndex)};
    };

    for (auto const& gltfMaterial : gltfAsset.materials) {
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

        matRemap.push_back(static_cast<std::uint32_t>(asset.materials.size()));

        asset.materials.push_back(std::move(material));
    }

    return matRemap;
}

template <typename T>
auto deindex(
    std::vector<T> const&             values,
    std::vector<std::uint32_t> const& indices) -> std::vector<T>
{
    return indices | std::views::transform([&values](std::uint32_t const index) -> T {
               return values[index];
           })
         | std::ranges::to<std::vector>();
}

template <typename T>
auto deindex(
    std::vector<std::vector<T>> const& valuesPerTarget,
    std::vector<std::uint32_t> const&  indices) -> std::vector<std::vector<T>>
{
    return valuesPerTarget
         | std::views::transform(
               [&indices](std::vector<T> const& values) -> std::vector<T> {
                   return deindex(values, indices);
               })
         | std::ranges::to<std::vector>();
}

auto generateFlatNormals(Primitive& primitive) -> void
{
    auto const indices       = std::move(primitive.indices);
    primitive.vertices       = deindex(primitive.vertices, indices);
    primitive.morphPositions = deindex(primitive.morphPositions, indices);
    primitive.morphNormals   = deindex(primitive.morphNormals, indices);
    primitive.morphTangents  = deindex(primitive.morphTangents, indices);

    auto& vertices = primitive.vertices;

    auto const faceNormal =
        [](glm::vec3 const& a, glm::vec3 const& b, glm::vec3 const& c) -> glm::vec3 {
        return glm::normalize(glm::cross(b - a, c - a));
    };

    for (auto const triangle : std::views::iota(0uz, vertices.size() / 3u)) {
        auto const first  = 3u * triangle;
        auto const normal = faceNormal(
            vertices[first].position,
            vertices[first + 1u].position,
            vertices[first + 2u].position);

        vertices[first].normal      = normal;
        vertices[first + 1u].normal = normal;
        vertices[first + 2u].normal = normal;

        for (auto const [positions, normals] :
             std::views::zip(primitive.morphPositions, primitive.morphNormals)) {
            auto const delta =
                faceNormal(
                    vertices[first].position + positions[first],
                    vertices[first + 1u].position + positions[first + 1u],
                    vertices[first + 2u].position + positions[first + 2u])
                - normal;

            normals[first]      = delta;
            normals[first + 1u] = delta;
            normals[first + 2u] = delta;
        }
    }

    primitive.indices.resize(vertices.size());
    std::iota(primitive.indices.begin(), primitive.indices.end(), 0u);
}

auto cornerTangents(
    std::vector<Vertex> const&        vertices,
    std::vector<std::uint32_t> const& indices,
    glm::vec2 Vertex::* const uvField) -> std::vector<glm::vec4>
{
    auto tangents = std::vector<glm::vec4>(indices.size());
    meshopt_generateTangents(
        glm::value_ptr(tangents.front()),
        indices.data(),
        indices.size(),
        glm::value_ptr(vertices.front().position),
        vertices.size(),
        sizeof(Vertex),
        glm::value_ptr(vertices.front().normal),
        sizeof(Vertex),
        glm::value_ptr(vertices.front().*uvField),
        sizeof(Vertex),
        meshopt_TangentCompatible);
    return tangents;
}

auto generateTangents(
    Primitive&          primitive,
    std::uint32_t const texCoord) -> void
{
    auto const uvField = texCoord == 0u ? &Vertex::uv0 : &Vertex::uv1;

    auto const tangents =
        cornerTangents(primitive.vertices, primitive.indices, uvField);

    auto const morphVertex = [](Vertex const&   vertex,
                                glm::vec3 const position,
                                glm::vec3 const normal) -> Vertex {
        return Vertex{
            .position = vertex.position + position,
            .normal   = glm::normalize(vertex.normal + normal),
            .tangent  = vertex.tangent,
            .uv0      = vertex.uv0,
            .uv1      = vertex.uv1,
            .color    = vertex.color,
        };
    };

    auto const makeMorphedVertices =
        [&primitive, &morphVertex](
            std::vector<glm::vec3> const& positions,
            std::vector<glm::vec3> const& normals) -> std::vector<Vertex> {
        return std::views::zip_transform(
                   morphVertex,
                   primitive.vertices,
                   positions,
                   normals)
             | std::ranges::to<std::vector>();
    };

    auto const makeMorphedTangents =
        [&primitive,
         uvField](std::vector<Vertex> const& vertices) -> std::vector<glm::vec4> {
        return cornerTangents(vertices, primitive.indices, uvField);
    };

    // Lazy: reads primitive when consumed, so consuming it after primitive.indices is
    // moved below is undefined behavior.
    auto const morphedVertices = std::views::zip_transform(
        makeMorphedVertices,
        primitive.morphPositions,
        primitive.morphNormals);

    auto const morphedTangents = morphedVertices
                               | std::views::transform(makeMorphedTangents)
                               | std::ranges::to<std::vector>();

    auto const indices       = std::move(primitive.indices);
    primitive.vertices       = deindex(primitive.vertices, indices);
    primitive.morphPositions = deindex(primitive.morphPositions, indices);
    primitive.morphNormals   = deindex(primitive.morphNormals, indices);
    primitive.morphTangents  = deindex(primitive.morphTangents, indices);

    for (auto const [vertex, tangent] : std::views::zip(primitive.vertices, tangents)) {
        vertex.tangent = glm::vec4{glm::vec3{tangent}, -tangent.w};
    }

    for (auto const [targetTangents, cornerMorphedTangents] :
         std::views::zip(primitive.morphTangents, morphedTangents)) {
        for (auto const [delta, morphedTangent, tangent] :
             std::views::zip(targetTangents, cornerMorphedTangents, tangents)) {
            delta = glm::vec3{morphedTangent} - glm::vec3{tangent};
        }
    }

    if (!primitive.morphPositions.empty()) {
        primitive.indices.resize(primitive.vertices.size());
        std::iota(primitive.indices.begin(), primitive.indices.end(), 0u);
        return;
    }

    auto const cornerCount = indices.size();
    auto       remap       = std::vector<std::uint32_t>(cornerCount);
    auto const vertexCount = meshopt_generateVertexRemap(
        remap.data(),
        nullptr,
        cornerCount,
        primitive.vertices.data(),
        cornerCount,
        sizeof(Vertex));

    auto remappedVertices = std::vector<Vertex>(vertexCount);
    meshopt_remapVertexBuffer(
        remappedVertices.data(),
        primitive.vertices.data(),
        primitive.vertices.size(),
        sizeof(Vertex),
        remap.data());
    primitive.vertices = std::move(remappedVertices);

    primitive.indices.resize(cornerCount);
    meshopt_remapIndexBuffer(
        primitive.indices.data(),
        nullptr,
        cornerCount,
        remap.data());
}

auto loadMeshes(
    Asset&                            asset,
    fastgltf::Asset const&            gltfAsset,
    std::vector<std::uint32_t> const& matRemap) -> void
{
    asset.meshes.reserve(gltfAsset.meshes.size());

    for (auto const& gltfMesh : gltfAsset.meshes) {
        auto primitives = std::vector<Primitive>{};
        primitives.reserve(gltfMesh.primitives.size());

        for (auto const& gltfPrimitive : gltfMesh.primitives) {
            if (gltfPrimitive.type != fastgltf::PrimitiveType::Triangles) {
                throw std::runtime_error{"primitive type not TRIANGLES"};
            }

            auto const positionAttribute = gltfPrimitive.findAttribute("POSITION");

            if (positionAttribute == gltfPrimitive.attributes.end()) {
                continue;
            }

            auto primitive = Primitive{};

            if (gltfPrimitive.materialIndex) {
                primitive.materialIndex = matRemap[*gltfPrimitive.materialIndex];
            }

            auto const copyAttribute = [&gltfAsset, &primitive]<typename T>(
                                           fastgltf::Accessor const& accessor,
                                           T Vertex::* const field) -> void {
                fastgltf::iterateAccessorWithIndex<T>(
                    gltfAsset,
                    accessor,
                    [&primitive, field](T const value, std::size_t const element)
                        -> void { primitive.vertices[element].*field = value; });
            };

            auto const& positionAccessor =
                gltfAsset.accessors[positionAttribute->accessorIndex];
            primitive.vertices.resize(positionAccessor.count);

            copyAttribute(positionAccessor, &Vertex::position);

            // indices assumed present (GenerateMeshIndices)
            auto const& indexAccessor =
                gltfAsset.accessors[*gltfPrimitive.indicesAccessor];
            primitive.indices.resize(indexAccessor.count);

            fastgltf::iterateAccessorWithIndex<std::uint32_t>(
                gltfAsset,
                indexAccessor,
                [&primitive](std::uint32_t const index, std::size_t const element)
                    -> void { primitive.indices[element] = index; });

            auto hasNormals   = false;
            auto hasTangents  = false;
            auto hasTexCoords = std::array{false, false};
            for (auto const& attribute : gltfPrimitive.attributes) {
                auto const& accessor = gltfAsset.accessors[attribute.accessorIndex];

                if (attribute.name == "NORMAL") {
                    hasNormals = true;
                    copyAttribute(accessor, &Vertex::normal);
                } else if (attribute.name == "TANGENT") {
                    hasTangents = true;
                    copyAttribute(accessor, &Vertex::tangent);
                } else if (attribute.name == "TEXCOORD_0") {
                    hasTexCoords[0] = true;
                    copyAttribute(accessor, &Vertex::uv0);
                } else if (attribute.name == "TEXCOORD_1") {
                    hasTexCoords[1] = true;
                    copyAttribute(accessor, &Vertex::uv1);
                } else if (attribute.name == "COLOR_0") {
                    if (accessor.type == fastgltf::AccessorType::Vec3) {
                        fastgltf::iterateAccessorWithIndex<glm::vec3>(
                            gltfAsset,
                            accessor,
                            [&primitive](
                                glm::vec3 const   color,
                                std::size_t const element) -> void {
                                primitive.vertices[element].color =
                                    glm::vec4(color, 1.0f);
                            });
                    } else if (accessor.type == fastgltf::AccessorType::Vec4) {
                        copyAttribute(accessor, &Vertex::color);
                    }
                }
            }

            auto const vertexCount = primitive.vertices.size();

            auto const readDeltas =
                [&gltfAsset, &gltfPrimitive, vertexCount](
                    std::size_t const      targetIndex,
                    std::string_view const name) -> std::vector<glm::vec3> {
                auto const attribute =
                    gltfPrimitive.findTargetAttribute(targetIndex, name);

                if (attribute == gltfPrimitive.targets[targetIndex].end()) {
                    return std::vector<glm::vec3>(vertexCount, glm::vec3{0.0f});
                }

                auto deltas = std::vector<glm::vec3>{};
                deltas.reserve(vertexCount);

                fastgltf::iterateAccessor<glm::vec3>(
                    gltfAsset,
                    gltfAsset.accessors[attribute->accessorIndex],
                    [&deltas](glm::vec3 const delta) -> void {
                        deltas.push_back(delta);
                    });

                return deltas;
            };

            primitive.morphPositions.reserve(gltfPrimitive.targets.size());
            primitive.morphNormals.reserve(gltfPrimitive.targets.size());
            primitive.morphTangents.reserve(gltfPrimitive.targets.size());

            for (auto const targetIndex :
                 std::views::iota(0uz, gltfPrimitive.targets.size())) {
                for (auto const& attribute : gltfPrimitive.targets[targetIndex]) {
                    if (attribute.name != "POSITION" && attribute.name != "NORMAL"
                        && attribute.name != "TANGENT") {
                        throw std::runtime_error{"unsupported morph target attribute"};
                    }
                }

                primitive.morphPositions.push_back(readDeltas(targetIndex, "POSITION"));
                primitive.morphNormals.push_back(readDeltas(targetIndex, "NORMAL"));
                primitive.morphTangents.push_back(readDeltas(targetIndex, "TANGENT"));
            }

            if (!hasNormals) {
                generateFlatNormals(primitive);
            }

            auto const& normalTexture =
                asset.materials[primitive.materialIndex].core.normalTexture;
            auto const texCoord = normalTexture.texCoord;

            if (!(hasNormals && hasTangents)
                && normalTexture.textureIndex != kTexFlatNormals
                && texCoord < hasTexCoords.size() && hasTexCoords[texCoord]) {
                generateTangents(primitive, texCoord);
            }

            primitives.push_back(std::move(primitive));
        }

        auto const weights = [&gltfMesh, &primitives]() -> std::vector<float> {
            if (!gltfMesh.weights.empty()) {
                return std::vector<float>(
                    gltfMesh.weights.begin(),
                    gltfMesh.weights.end());
            }

            auto const primitiveWithTargets = std::ranges::find_if(
                primitives,
                [](Primitive const& primitive) -> bool {
                    return !primitive.morphPositions.empty();
                });

            if (primitiveWithTargets == primitives.end()) {
                return {};
            }

            return std::vector<float>(
                primitiveWithTargets->morphPositions.size(),
                0.0f);
        }();

        asset.meshes.push_back(
            Mesh{
                .primitives = std::move(primitives),
                .weights    = weights,
            });
    }
}

auto loadCameras(
    Asset&                 asset,
    fastgltf::Asset const& gltfAsset) -> void
{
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

    asset.cameras =
        gltfAsset.cameras
        | std::views::transform(
            [&cameraVisitor](fastgltf::Camera const& gltfCamera) -> Camera {
                return Camera{.projection = gltfCamera.camera.visit(cameraVisitor)};
            })
        | std::ranges::to<std::vector>();
}

auto loadLights(
    Asset&                 asset,
    fastgltf::Asset const& gltfAsset) -> void
{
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

    asset.lights =
        gltfAsset.lights
        | std::views::transform(
            [&mapLightType](fastgltf::Light const& gltfLight) -> Light {
                return Light{
                    .type      = mapLightType(gltfLight.type),
                    .color     = toGlm(gltfLight.color),
                    .intensity = gltfLight.intensity,
                    .range     = gltfLight.range.value_or(
                        std::numeric_limits<float>::infinity()),
                    .innerConeAngle = gltfLight.innerConeAngle.value_or(0.0f),
                    .outerConeAngle = gltfLight.outerConeAngle.value_or(
                        std::numbers::pi_v<float> / 4.0f),
                };
            })
        | std::ranges::to<std::vector>();
}

auto loadNodes(
    Asset&                 asset,
    fastgltf::Asset const& gltfAsset) -> void
{
    asset.nodes.reserve(gltfAsset.nodes.size());

    auto const visitor = overloads{
        [](fastgltf::TRS const& trs) -> std::tuple<glm::vec3, glm::quat, glm::vec3> {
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

    for (auto const& gltfNode : gltfAsset.nodes) {
        if (!gltfNode.weights.empty()) {
            throw std::runtime_error{"node weights unsupported"};
        }

        auto const [translation, rotation, scale] = gltfNode.transform.visit(visitor);

        asset.nodes.push_back(
            Node{
                .translation = translation,
                .rotation    = rotation,
                .scale       = scale,
                .meshIndex   = toIndex(gltfNode.meshIndex),
                .cameraIndex = toIndex(gltfNode.cameraIndex),
                .lightIndex  = toIndex(gltfNode.lightIndex),
                .childNodeIndices =
                    gltfNode.children | std::ranges::to<std::vector<std::uint32_t>>(),
            });
    }
}

auto loadAnimations(
    Asset&                 asset,
    fastgltf::Asset const& gltfAsset) -> void
{
    asset.animations.reserve(gltfAsset.animations.size());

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

    for (auto const& gltfAnimation : gltfAsset.animations) {
        auto samplers = std::vector<AnimationSampler>{};
        samplers.reserve(gltfAnimation.samplers.size());

        for (auto const& gltfSampler : gltfAnimation.samplers) {
            auto const& inputAccessor = gltfAsset.accessors[gltfSampler.inputAccessor];
            auto const& outputAccessor =
                gltfAsset.accessors[gltfSampler.outputAccessor];

            auto times = std::vector<float>{};
            times.reserve(inputAccessor.count);

            fastgltf::iterateAccessor<float>(
                gltfAsset,
                inputAccessor,
                [&times](float const time) -> void { times.push_back(time); });

            auto values = std::variant<
                std::vector<glm::vec3>,
                std::vector<glm::quat>,
                std::vector<float>>{};

            if (outputAccessor.type == fastgltf::AccessorType::Vec4) {
                auto rotations = std::vector<glm::quat>{};
                rotations.reserve(outputAccessor.count);

                fastgltf::iterateAccessor<fastgltf::math::fquat>(
                    gltfAsset,
                    outputAccessor,
                    [&rotations](fastgltf::math::fquat const rotation) -> void {
                        rotations.push_back(toGlm(rotation));
                    });

                values = std::move(rotations);
            } else if (outputAccessor.type == fastgltf::AccessorType::Vec3) {
                auto vectors = std::vector<glm::vec3>{};
                vectors.reserve(outputAccessor.count);

                fastgltf::iterateAccessor<glm::vec3>(
                    gltfAsset,
                    outputAccessor,
                    [&vectors](glm::vec3 const vector) -> void {
                        vectors.push_back(vector);
                    });

                values = std::move(vectors);
            } else {
                if (outputAccessor.componentType != fastgltf::ComponentType::Float) {
                    throw std::runtime_error{"non-float weights output unsupported"};
                }

                auto weights = std::vector<float>{};
                weights.reserve(outputAccessor.count);

                fastgltf::iterateAccessor<float>(
                    gltfAsset,
                    outputAccessor,
                    [&weights](float const weight) -> void {
                        weights.push_back(weight);
                    });

                values = std::move(weights);
            }

            samplers.push_back(
                AnimationSampler{
                    .interpolation = mapInterpolation(gltfSampler.interpolation),
                    .times         = std::move(times),
                    .values        = std::move(values),
                });
        }

        auto channels = std::vector<AnimationChannel>{};
        channels.reserve(gltfAnimation.channels.size());

        auto duration = 0.0f;

        for (auto const& gltfChannel : gltfAnimation.channels) {
            if (!gltfChannel.nodeIndex) {
                continue;
            }

            if (gltfChannel.path == fastgltf::AnimationPath::Weights
                && samplers[gltfChannel.samplerIndex].interpolation
                       != AnimationInterpolation::Linear) {
                throw std::runtime_error{"weights interpolation unsupported"};
            }

            duration =
                std::max(duration, samplers[gltfChannel.samplerIndex].times.back());

            channels.push_back(
                AnimationChannel{
                    .nodeIndex = static_cast<std::uint32_t>(*gltfChannel.nodeIndex),
                    .path      = mapPath(gltfChannel.path),
                    .samplerIndex =
                        static_cast<std::uint32_t>(gltfChannel.samplerIndex),
                });
        }

        asset.animations.push_back(
            Animation{
                .samplers = std::move(samplers),
                .channels = std::move(channels),
                .duration = duration,
            });
    }
}

auto loadScenes(
    Asset&                 asset,
    fastgltf::Asset const& gltfAsset) -> void
{
    asset.scenes.reserve(gltfAsset.scenes.size());

    for (auto const& gltfScene : gltfAsset.scenes) {
        auto rootNodeIndices = std::vector<std::uint32_t>{};
        rootNodeIndices.reserve(gltfScene.nodeIndices.size());

        for (auto const nodeIndex : gltfScene.nodeIndices) {
            rootNodeIndices.push_back(static_cast<std::uint32_t>(nodeIndex));
        }

        asset.scenes.push_back(
            SceneRoots{.rootNodeIndices = std::move(rootNodeIndices)});
    }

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
