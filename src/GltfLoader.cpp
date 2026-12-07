#include "GltfLoader.hpp"

#include "AABB.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string_view>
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

template <class... Ts> struct overloads : Ts... {
    using Ts::operator()...;
};

template <typename T>
concept HasBytes = requires(T const& source) {
    source.bytes.data();
    source.bytes.size();
};

auto toGlm(fastgltf::math::fvec3 const& vector) -> glm::vec3
{
    return {vector.x(), vector.y(), vector.z()};
}

auto toGlm(fastgltf::math::fvec4 const& vector) -> glm::vec4
{
    return {vector.x(), vector.y(), vector.z(), vector.w()};
}

auto toGlm(fastgltf::math::fquat const& quat) -> glm::quat
{
    return {quat.w(), quat.x(), quat.y(), quat.z()};
}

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

auto mapWrap(fastgltf::Wrap wrap) -> vk::SamplerAddressMode
{
    switch (wrap) {
    case fastgltf::Wrap::ClampToEdge:
        return vk::SamplerAddressMode::eClampToEdge;
    case fastgltf::Wrap::MirroredRepeat:
        return vk::SamplerAddressMode::eMirroredRepeat;
    case fastgltf::Wrap::Repeat:
        return vk::SamplerAddressMode::eRepeat;
    }

    // fastgltf casts the JSON number without validating it
    return vk::SamplerAddressMode::eRepeat;
}

auto mapMagFilter(fastgltf::Filter magFilter) -> vk::Filter
{
    return magFilter == fastgltf::Filter::Nearest ? vk::Filter::eNearest
                                                  : vk::Filter::eLinear;
}

struct MinFilter {
    vk::Filter            filter;
    vk::SamplerMipmapMode mipmapMode;
    float                 maxLod;
};

auto mapMinFilter(fastgltf::Filter minFilter) -> MinFilter
{
    switch (minFilter) {
    case fastgltf::Filter::Nearest:
        return {
            .filter     = vk::Filter::eNearest,
            .mipmapMode = vk::SamplerMipmapMode::eNearest,
            .maxLod     = 0.25f};
    case fastgltf::Filter::NearestMipMapNearest:
        return {
            .filter     = vk::Filter::eNearest,
            .mipmapMode = vk::SamplerMipmapMode::eNearest,
            .maxLod     = VK_LOD_CLAMP_NONE};
    case fastgltf::Filter::Linear:
        return {
            .filter     = vk::Filter::eLinear,
            .mipmapMode = vk::SamplerMipmapMode::eNearest,
            .maxLod     = 0.25f};
    case fastgltf::Filter::LinearMipMapNearest:
        return {
            .filter     = vk::Filter::eLinear,
            .mipmapMode = vk::SamplerMipmapMode::eNearest,
            .maxLod     = VK_LOD_CLAMP_NONE};
    case fastgltf::Filter::NearestMipMapLinear:
        return {
            .filter     = vk::Filter::eNearest,
            .mipmapMode = vk::SamplerMipmapMode::eLinear,
            .maxLod     = VK_LOD_CLAMP_NONE};
    case fastgltf::Filter::LinearMipMapLinear:
        return {
            .filter     = vk::Filter::eLinear,
            .mipmapMode = vk::SamplerMipmapMode::eLinear,
            .maxLod     = VK_LOD_CLAMP_NONE};
    }

    // fastgltf casts the JSON number without validating it
    return {
        .filter     = vk::Filter::eLinear,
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

    samplerInfo.addressModeU = mapWrap(sampler.wrapS);
    samplerInfo.addressModeV = mapWrap(sampler.wrapT);

    if (sampler.magFilter) {
        samplerInfo.magFilter = mapMagFilter(*sampler.magFilter);
    }

    if (sampler.minFilter) {
        auto const minFilter   = mapMinFilter(*sampler.minFilter);
        samplerInfo.minFilter  = minFilter.filter;
        samplerInfo.mipmapMode = minFilter.mipmapMode;
        samplerInfo.maxLod     = minFilter.maxLod;
    }

    return samplerInfo;
}

auto textureFromStbi(
    stbi_uc*         pixels,
    int              width,
    int              height,
    std::string_view source) -> Texture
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

auto decodeImageFromFile(std::filesystem::path const& path) -> Texture
{
    auto width    = 0;
    auto height   = 0;
    auto channels = 0;

    auto* pixels = stbi_load(path.string().c_str(), &width, &height, &channels, 4);

    return textureFromStbi(pixels, width, height, path.string());
}

auto decodeImageFromMemory(std::span<std::byte const> bytes) -> Texture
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

auto getBufferBytes(
    fastgltf::Asset const& gltfAsset,
    std::size_t            bufferIndex) -> std::span<std::byte const>
{
    auto const visitor = overloads{
        [](HasBytes auto const& source) -> std::span<std::byte const> {
            return {source.bytes.data(), source.bytes.size()};
        },
        [](auto const&) -> std::span<std::byte const> {
            throw std::runtime_error{"buffer bytes unsupported"};
        },
    };

    return gltfAsset.buffers[bufferIndex].data.visit(visitor);
}

auto decodeImage(
    fastgltf::Asset const&       gltfAsset,
    fastgltf::Image const&       image,
    std::filesystem::path const& directory) -> Texture
{
    auto const visitor = overloads{
        [&](fastgltf::sources::URI const& uri) -> Texture {
            if (!uri.uri.isLocalPath()) {
                throw std::runtime_error{"image URI unsupported"};
            }

            if (uri.fileByteOffset != 0u) {
                throw std::runtime_error{"image URI offset"};
            }

            return decodeImageFromFile(directory / uri.uri.fspath());
        },
        [](HasBytes auto const& source) -> Texture {
            return decodeImageFromMemory({source.bytes.data(), source.bytes.size()});
        },
        [&](fastgltf::sources::BufferView const& view) -> Texture {
            auto const& bufferView  = gltfAsset.bufferViews[view.bufferViewIndex];
            auto const  bufferBytes = getBufferBytes(gltfAsset, bufferView.bufferIndex);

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
    auto const solid = [](std::uint8_t r, std::uint8_t g, std::uint8_t b) -> Texture {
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

auto makeTextureInfo(
    fastgltf::TextureInfo const&      gltfTextureInfo,
    std::vector<std::uint32_t> const& texRemap) -> TextureInfo
{
    return TextureInfo{
        .textureIndex = texRemap[gltfTextureInfo.textureIndex],
        .texCoord     = static_cast<std::uint32_t>(gltfTextureInfo.texCoordIndex)};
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

    for (auto const& gltfMaterial : gltfAsset.materials) {
        auto material                 = Material{};
        material.core.baseColorFactor = toGlm(gltfMaterial.pbrData.baseColorFactor);
        material.core.metallicFactor  = gltfMaterial.pbrData.metallicFactor;
        material.core.roughnessFactor = gltfMaterial.pbrData.roughnessFactor;

        if (gltfMaterial.pbrData.baseColorTexture) {
            material.core.baseColorTexture =
                makeTextureInfo(*gltfMaterial.pbrData.baseColorTexture, texRemap);
        }

        if (gltfMaterial.pbrData.metallicRoughnessTexture) {
            material.core.metallicRoughnessTexture = makeTextureInfo(
                *gltfMaterial.pbrData.metallicRoughnessTexture,
                texRemap);
        }

        if (gltfMaterial.normalTexture) {
            auto const& info            = *gltfMaterial.normalTexture;
            material.core.normalTexture = makeTextureInfo(info, texRemap);
            material.core.normalScale   = info.scale;
        }

        if (gltfMaterial.occlusionTexture) {
            auto const& info                = *gltfMaterial.occlusionTexture;
            material.core.occlusionTexture  = makeTextureInfo(info, texRemap);
            material.core.occlusionStrength = info.strength;
        }

        if (gltfMaterial.emissiveTexture) {
            material.core.emissiveTexture =
                makeTextureInfo(*gltfMaterial.emissiveTexture, texRemap);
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

auto generateFlatNormals(Primitive& primitive) -> void
{
    auto vertices = std::vector<Vertex>{};
    vertices.reserve(primitive.indices.size());

    for (auto const index : primitive.indices) {
        vertices.push_back(primitive.vertices[index]);
    }

    for (auto const triangle : std::views::iota(0uz, vertices.size() / 3u)) {
        auto const  first  = 3u * triangle;
        auto const& p0     = vertices[first].position;
        auto const& p1     = vertices[first + 1u].position;
        auto const& p2     = vertices[first + 2u].position;
        auto const  normal = glm::normalize(glm::cross(p1 - p0, p2 - p0));

        vertices[first].normal      = normal;
        vertices[first + 1u].normal = normal;
        vertices[first + 2u].normal = normal;
    }

    primitive.vertices = std::move(vertices);
    primitive.indices.resize(primitive.vertices.size());
    std::iota(primitive.indices.begin(), primitive.indices.end(), 0u);
}

auto generateTangents(
    Primitive&    primitive,
    std::uint32_t texCoord) -> void
{
    auto const& vertices = primitive.vertices;
    auto const  uvField  = texCoord == 0u ? &Vertex::uv0 : &Vertex::uv1;

    auto tangents = std::vector<glm::vec4>(primitive.indices.size());
    meshopt_generateTangents(
        glm::value_ptr(tangents.front()),
        primitive.indices.data(),
        primitive.indices.size(),
        glm::value_ptr(vertices.front().position),
        vertices.size(),
        sizeof(Vertex),
        glm::value_ptr(vertices.front().normal),
        sizeof(Vertex),
        glm::value_ptr(vertices.front().*uvField),
        sizeof(Vertex),
        meshopt_TangentCompatible);

    auto corners = std::vector<Vertex>{};
    corners.reserve(primitive.indices.size());

    for (auto const [index, tangent] : std::views::zip(primitive.indices, tangents)) {
        auto corner    = vertices[index];
        corner.tangent = glm::vec4{glm::vec3{tangent}, -tangent.w};
        corners.push_back(corner);
    }

    auto       remap       = std::vector<std::uint32_t>(corners.size());
    auto const vertexCount = meshopt_generateVertexRemap(
        remap.data(),
        nullptr,
        corners.size(),
        corners.data(),
        corners.size(),
        sizeof(Vertex));

    primitive.vertices.resize(vertexCount);
    meshopt_remapVertexBuffer(
        primitive.vertices.data(),
        corners.data(),
        corners.size(),
        sizeof(Vertex),
        remap.data());
    meshopt_remapIndexBuffer(
        primitive.indices.data(),
        nullptr,
        corners.size(),
        remap.data());
}

auto loadMeshes(
    Asset&                            asset,
    fastgltf::Asset const&            gltfAsset,
    std::vector<std::uint32_t> const& matRemap) -> void
{
    asset.meshes.reserve(gltfAsset.meshes.size());

    for (auto const& gltfMesh : gltfAsset.meshes) {
        auto mesh = Mesh{};
        mesh.primitives.reserve(gltfMesh.primitives.size());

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

            auto const copyAttribute = [&]<typename T>(
                                           fastgltf::Accessor const& accessor,
                                           T Vertex::* field) -> void {
                fastgltf::iterateAccessorWithIndex<T>(
                    gltfAsset,
                    accessor,
                    [&](T const value, std::size_t element) -> void {
                        primitive.vertices[element].*field = value;
                    });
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
                [&](std::uint32_t const index, std::size_t element) -> void {
                    primitive.indices[element] = index;
                });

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
                            [&](glm::vec3 const color, std::size_t element) -> void {
                                primitive.vertices[element].color =
                                    glm::vec4(color, 1.0f);
                            });
                    } else if (accessor.type == fastgltf::AccessorType::Vec4) {
                        copyAttribute(accessor, &Vertex::color);
                    }
                }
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

            primitive.localBounds = computeLocalAABB(primitive);

            mesh.primitives.push_back(std::move(primitive));
        }

        asset.meshes.push_back(std::move(mesh));
    }
}

auto loadCameras(
    Asset&                 asset,
    fastgltf::Asset const& gltfAsset) -> void
{
    asset.cameras.reserve(gltfAsset.cameras.size());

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

    for (auto const& gltfCamera : gltfAsset.cameras) {
        asset.cameras.push_back(
            Camera{.projection = gltfCamera.camera.visit(cameraVisitor)});
    }
}

auto loadNodes(
    Asset&                 asset,
    fastgltf::Asset const& gltfAsset) -> void
{
    asset.nodes.reserve(gltfAsset.nodes.size());

    for (auto const& gltfNode : gltfAsset.nodes) {
        auto node = Node{};

        node.childNodeIndices.reserve(gltfNode.children.size());

        for (auto const childIndex : gltfNode.children) {
            node.childNodeIndices.push_back(static_cast<std::uint32_t>(childIndex));
        }

        auto const visitor = overloads{
            [&](fastgltf::TRS const& trs) -> void {
                node.translation = toGlm(trs.translation);
                node.rotation    = toGlm(trs.rotation);
                node.scale       = toGlm(trs.scale);
            },
            [&](fastgltf::math::fmat4x4 const&) -> void {
                throw std::runtime_error{"node transform not TRS"};
            },
        };

        gltfNode.transform.visit(visitor);

        if (gltfNode.meshIndex) {
            node.meshIndex = static_cast<std::uint32_t>(*gltfNode.meshIndex);
        }

        if (gltfNode.cameraIndex) {
            node.cameraIndex = static_cast<std::uint32_t>(*gltfNode.cameraIndex);
        }

        asset.nodes.push_back(std::move(node));
    }
}

auto loadScenes(
    Asset&                 asset,
    fastgltf::Asset const& gltfAsset) -> void
{
    asset.scenes.reserve(gltfAsset.scenes.size());

    for (auto const& gltfScene : gltfAsset.scenes) {
        auto sceneRoots = SceneRoots{};
        sceneRoots.rootNodeIndices.reserve(gltfScene.nodeIndices.size());

        for (auto const nodeIndex : gltfScene.nodeIndices) {
            sceneRoots.rootNodeIndices.push_back(static_cast<std::uint32_t>(nodeIndex));
        }

        asset.scenes.push_back(std::move(sceneRoots));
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
    loadNodes(asset, gltfAsset);
    loadScenes(asset, gltfAsset);

    return asset;
}
