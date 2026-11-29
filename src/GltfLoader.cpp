#include "GltfLoader.hpp"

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

auto mapMagFilter(fastgltf::Optional<fastgltf::Filter> const& magFilter) -> vk::Filter
{
    return magFilter.has_value() && *magFilter == fastgltf::Filter::Nearest
             ? vk::Filter::eNearest
             : vk::Filter::eLinear;
}

struct MinFilter {
    vk::Filter            filter;
    vk::SamplerMipmapMode mipmapMode;
};

auto mapMinFilter(fastgltf::Optional<fastgltf::Filter> const& minFilter) -> MinFilter
{
    if (!minFilter.has_value()) {
        return {
            .filter     = vk::Filter::eLinear,
            .mipmapMode = vk::SamplerMipmapMode::eLinear};
    }

    switch (*minFilter) {
    case fastgltf::Filter::Nearest:
    case fastgltf::Filter::NearestMipMapNearest:
        return {
            .filter     = vk::Filter::eNearest,
            .mipmapMode = vk::SamplerMipmapMode::eNearest};
    case fastgltf::Filter::Linear:
    case fastgltf::Filter::LinearMipMapNearest:
        return {
            .filter     = vk::Filter::eLinear,
            .mipmapMode = vk::SamplerMipmapMode::eNearest};
    case fastgltf::Filter::NearestMipMapLinear:
        return {
            .filter     = vk::Filter::eNearest,
            .mipmapMode = vk::SamplerMipmapMode::eLinear};
    case fastgltf::Filter::LinearMipMapLinear:
        return {
            .filter     = vk::Filter::eLinear,
            .mipmapMode = vk::SamplerMipmapMode::eLinear};
    }

    // fastgltf casts the JSON number without validating it
    return {
        .filter     = vk::Filter::eLinear,
        .mipmapMode = vk::SamplerMipmapMode::eLinear};
}

auto makeSamplerInfo(
    fastgltf::Optional<std::size_t> const& samplerIndex,
    fastgltf::Asset const&                 gltfAsset) -> vk::SamplerCreateInfo
{
    auto samplerInfo = makeDefaultSamplerInfo();

    if (!samplerIndex.has_value()) {
        return samplerInfo;
    }

    auto const& sampler = gltfAsset.samplers[*samplerIndex];

    samplerInfo.addressModeU = mapWrap(sampler.wrapS);
    samplerInfo.addressModeV = mapWrap(sampler.wrapT);
    samplerInfo.addressModeW = samplerInfo.addressModeU;

    samplerInfo.magFilter = mapMagFilter(sampler.magFilter);

    auto const minFilter   = mapMinFilter(sampler.minFilter);
    samplerInfo.minFilter  = minFilter.filter;
    samplerInfo.mipmapMode = minFilter.mipmapMode;

    return samplerInfo;
}

auto textureFromStbi(
    stbi_uc*         pixels,
    int              width,
    int              height,
    std::string_view source) -> Texture
{
    if (pixels == nullptr) {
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
            throw std::runtime_error("buffer bytes unsupported");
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
                throw std::runtime_error("image URI unsupported");
            }

            if (uri.fileByteOffset != 0u) {
                throw std::runtime_error("image URI offset");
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
            throw std::runtime_error("image source unsupported");
        },
    };

    return image.data.visit(visitor);
}

auto makeDefaultTextures(RenderAsset& asset) -> void
{
    auto const samplerInfo = makeDefaultSamplerInfo();

    asset.textures.push_back(
        Texture{
            .rgba8 =
                {std::byte{255u}, std::byte{255u}, std::byte{255u}, std::byte{255u}},
            .extent      = {.width = 1u, .height = 1u},
            .samplerInfo = samplerInfo,
        });

    asset.textures.push_back(
        Texture{
            .rgba8 =
                {std::byte{255u}, std::byte{255u}, std::byte{255u}, std::byte{255u}},
            .extent      = {.width = 1u, .height = 1u},
            .samplerInfo = samplerInfo,
        });

    asset.textures.push_back(
        Texture{
            .rgba8 =
                {std::byte{128u}, std::byte{128u}, std::byte{255u}, std::byte{255u}},
            .extent      = {.width = 1u, .height = 1u},
            .samplerInfo = samplerInfo,
        });
}

auto makeTextureRef(
    fastgltf::TextureInfo const&      textureInfo,
    std::vector<std::uint32_t> const& texRemap) -> TextureRef
{
    auto textureRef         = TextureRef{};
    textureRef.textureIndex = texRemap[textureInfo.textureIndex];
    textureRef.texCoord     = static_cast<std::uint32_t>(textureInfo.texCoordIndex);

    return textureRef;
}

auto loadTextures(
    RenderAsset&                 asset,
    fastgltf::Asset const&       gltfAsset,
    std::filesystem::path const& directory) -> std::vector<std::uint32_t>
{
    auto texRemap = std::vector<std::uint32_t>(gltfAsset.textures.size());

    for (std::size_t textureIndex = 0u; textureIndex < gltfAsset.textures.size();
         ++textureIndex) {

        auto const& gltfTexture = gltfAsset.textures[textureIndex];

        if (!gltfTexture.imageIndex.has_value()) {
            throw std::runtime_error("texture missing image");
        }

        auto const& image = gltfAsset.images[*gltfTexture.imageIndex];

        auto texture        = decodeImage(gltfAsset, image, directory);
        texture.samplerInfo = makeSamplerInfo(gltfTexture.samplerIndex, gltfAsset);

        texRemap[textureIndex] = static_cast<std::uint32_t>(asset.textures.size());

        asset.textures.push_back(std::move(texture));
    }

    return texRemap;
}

auto loadMaterials(
    RenderAsset&                      asset,
    fastgltf::Asset const&            gltfAsset,
    std::vector<std::uint32_t> const& texRemap) -> std::vector<std::uint32_t>
{
    asset.materials.emplace_back(); // default material

    auto matRemap = std::vector<std::uint32_t>(gltfAsset.materials.size());

    for (std::size_t materialIndex = 0u; materialIndex < gltfAsset.materials.size();
         ++materialIndex) {

        auto const& gltfMaterial = gltfAsset.materials[materialIndex];

        auto material                 = Material{};
        material.core.baseColorFactor = toGlm(gltfMaterial.pbrData.baseColorFactor);
        material.core.metallicFactor  = gltfMaterial.pbrData.metallicFactor;
        material.core.roughnessFactor = gltfMaterial.pbrData.roughnessFactor;

        if (gltfMaterial.pbrData.baseColorTexture.has_value()) {
            material.core.baseColorTexture =
                makeTextureRef(*gltfMaterial.pbrData.baseColorTexture, texRemap);
        }

        if (gltfMaterial.pbrData.metallicRoughnessTexture.has_value()) {
            material.core.metallicRoughnessTexture = makeTextureRef(
                *gltfMaterial.pbrData.metallicRoughnessTexture,
                texRemap);
        }

        if (gltfMaterial.normalTexture.has_value()) {
            auto const& info            = *gltfMaterial.normalTexture;
            material.core.normalTexture = makeTextureRef(info, texRemap);
            material.core.normalScale   = info.scale;
        }

        if (gltfMaterial.occlusionTexture.has_value()) {
            auto const& info                = *gltfMaterial.occlusionTexture;
            material.core.occlusionTexture  = makeTextureRef(info, texRemap);
            material.core.occlusionStrength = info.strength;
        }
        if (gltfMaterial.emissiveTexture.has_value()) {
            material.core.emissiveTexture =
                makeTextureRef(*gltfMaterial.emissiveTexture, texRemap);
        }

        material.core.emissiveFactor = toGlm(gltfMaterial.emissiveFactor);
        switch (gltfMaterial.alphaMode) {
        case fastgltf::AlphaMode::Opaque:
            break;
        case fastgltf::AlphaMode::Mask:
            material.core.alphaMaskEnable  = vk::True;
            material.core.alphaBlendEnable = vk::False;
            material.core.alphaCutoff      = gltfMaterial.alphaCutoff;
            break;
        case fastgltf::AlphaMode::Blend:
            material.core.alphaMaskEnable  = vk::False;
            material.core.alphaBlendEnable = vk::True;
            break;
        }

        material.core.doubleSided = gltfMaterial.doubleSided ? vk::True : vk::False;

        material.core.cullMode = gltfMaterial.doubleSided ? vk::CullModeFlagBits::eNone
                                                          : vk::CullModeFlagBits::eBack;

        material.unlit.enabled = gltfMaterial.unlit ? vk::True : vk::False;

        matRemap[materialIndex] = static_cast<std::uint32_t>(asset.materials.size());

        asset.materials.push_back(std::move(material));
    }

    return matRemap;
}

auto generateFlatNormals(Submesh& submesh) -> void
{
    auto vertices = std::vector<MeshVertex>{};
    vertices.reserve(submesh.indices.size());

    for (auto const index : submesh.indices) {
        vertices.push_back(submesh.vertices[index]);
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

    submesh.vertices = std::move(vertices);
    submesh.indices.resize(submesh.vertices.size());
    std::iota(submesh.indices.begin(), submesh.indices.end(), 0u);
}

auto loadMeshes(
    RenderAsset&                      asset,
    fastgltf::Asset const&            gltfAsset,
    std::vector<std::uint32_t> const& matRemap) -> void
{
    asset.meshes.resize(gltfAsset.meshes.size());

    for (std::size_t meshIndex = 0u; meshIndex < gltfAsset.meshes.size(); ++meshIndex) {
        auto const& gltfMesh = gltfAsset.meshes[meshIndex];
        auto&       mesh     = asset.meshes[meshIndex];

        mesh.submeshes.reserve(gltfMesh.primitives.size());

        for (fastgltf::Primitive const& gltfPrimitive : gltfMesh.primitives) {
            if (gltfPrimitive.type != fastgltf::PrimitiveType::Triangles) {
                throw std::runtime_error("primitive type not TRIANGLES");
            }

            auto const positionAttribute = gltfPrimitive.findAttribute("POSITION");

            if (positionAttribute == gltfPrimitive.attributes.end()) {
                continue;
            }

            auto submesh = Submesh{};

            if (gltfPrimitive.materialIndex.has_value()) {
                submesh.materialIndex = matRemap[*gltfPrimitive.materialIndex];
            }

            auto const& positionAccessor =
                gltfAsset.accessors[positionAttribute->accessorIndex];
            submesh.vertices.resize(positionAccessor.count);

            fastgltf::iterateAccessorWithIndex<glm::vec3>(
                gltfAsset,
                positionAccessor,
                [&](glm::vec3 const position, std::size_t idx) -> void {
                    submesh.vertices[idx].position = position;
                });

            // indices assumed present (GenerateMeshIndices)
            auto const& indexAccessor =
                gltfAsset.accessors[gltfPrimitive.indicesAccessor.value()];
            submesh.indices.resize(indexAccessor.count);

            fastgltf::iterateAccessorWithIndex<std::uint32_t>(
                gltfAsset,
                indexAccessor,
                [&](std::uint32_t index, std::size_t idx) -> void {
                    submesh.indices[idx] = index;
                });

            auto hasNormals  = false;
            auto hasTangents = false;
            for (auto& attribute : gltfPrimitive.attributes) {
                auto& accessor = gltfAsset.accessors[attribute.accessorIndex];

                if (attribute.name == "NORMAL") {
                    hasNormals = true;
                    fastgltf::iterateAccessorWithIndex<glm::vec3>(
                        gltfAsset,
                        accessor,
                        [&](glm::vec3 normal, std::size_t idx) -> void {
                            submesh.vertices[idx].normal = normal;
                        });
                }

                else if (attribute.name == "TANGENT") {
                    hasTangents = true;
                    fastgltf::iterateAccessorWithIndex<glm::vec4>(
                        gltfAsset,
                        accessor,
                        [&](glm::vec4 tangent, std::size_t idx) -> void {
                            submesh.vertices[idx].tangent = tangent;
                        });
                }

                else if (attribute.name == "TEXCOORD_0") {
                    fastgltf::iterateAccessorWithIndex<glm::vec2>(
                        gltfAsset,
                        accessor,
                        [&](glm::vec2 uv, std::size_t idx) -> void {
                            submesh.vertices[idx].uv0 = uv;
                        });
                }

                else if (attribute.name == "TEXCOORD_1") {
                    fastgltf::iterateAccessorWithIndex<glm::vec2>(
                        gltfAsset,
                        accessor,
                        [&](glm::vec2 uv, std::size_t idx) -> void {
                            submesh.vertices[idx].uv1 = uv;
                        });
                }

                else if (attribute.name == "COLOR_0") {
                    if (accessor.type == fastgltf::AccessorType::Vec3) {
                        fastgltf::iterateAccessorWithIndex<glm::vec3>(
                            gltfAsset,
                            accessor,
                            [&](glm::vec3 color, std::size_t idx) -> void {
                                submesh.vertices[idx].color = glm::vec4(color, 1.0f);
                            });
                    } else if (accessor.type == fastgltf::AccessorType::Vec4) {
                        fastgltf::iterateAccessorWithIndex<glm::vec4>(
                            gltfAsset,
                            accessor,
                            [&](glm::vec4 color, std::size_t idx) -> void {
                                submesh.vertices[idx].color = color;
                            });
                    }
                }
            }

            if (!hasNormals) {
                generateFlatNormals(submesh);
            }

            submesh.tangentsValid = hasNormals && hasTangents;
            mesh.submeshes.push_back(std::move(submesh));
        }
    }
}

auto loadCameras(
    RenderAsset&           asset,
    fastgltf::Asset const& gltfAsset) -> void
{
    asset.cameras.resize(gltfAsset.cameras.size());

    auto const cameraVisitor = overloads{
        [&](fastgltf::Camera::Perspective const& p) -> CameraModel {
            PerspectiveCamera perspectiveCamera{};
            perspectiveCamera.yfov        = p.yfov;
            perspectiveCamera.aspectRatio = p.aspectRatio;
            perspectiveCamera.znear       = p.znear;
            perspectiveCamera.zfar        = p.zfar;

            return perspectiveCamera;
        },
        [&](fastgltf::Camera::Orthographic const& o) -> CameraModel {
            OrthographicCamera orthographicCamera{};
            orthographicCamera.xmag  = o.xmag;
            orthographicCamera.ymag  = o.ymag;
            orthographicCamera.znear = o.znear;
            orthographicCamera.zfar  = o.zfar;
            return orthographicCamera;
        },
    };

    for (std::size_t cameraIndex = 0u; cameraIndex < gltfAsset.cameras.size();
         ++cameraIndex) {

        auto const& gltfCamera = gltfAsset.cameras[cameraIndex];

        asset.cameras[cameraIndex] =
            Camera{.model = gltfCamera.camera.visit(cameraVisitor)};
    }

    // final default camera
    asset.cameras.push_back(Camera{.model = PerspectiveCamera{}});
}

auto loadNodes(
    RenderAsset&           asset,
    fastgltf::Asset const& gltfAsset) -> void
{
    asset.nodes.resize(gltfAsset.nodes.size());

    for (std::size_t nodeIndex = 0u; nodeIndex < gltfAsset.nodes.size(); ++nodeIndex) {

        auto const& gltfNode = gltfAsset.nodes[nodeIndex];

        auto node = SceneNode{};

        node.childNodeIndices.reserve(gltfNode.children.size());

        for (std::size_t const childIndex : gltfNode.children) {
            node.childNodeIndices.push_back(static_cast<std::uint32_t>(childIndex));
        }

        auto const visitor = overloads{
            [&](fastgltf::TRS const& trs) -> void {
                node.translation = toGlm(trs.translation);
                node.rotation    = toGlm(trs.rotation);
                node.scale       = toGlm(trs.scale);
            },
            [&](fastgltf::math::fmat4x4 const&) -> void {
                throw std::runtime_error("node transform not TRS");
            },
        };

        gltfNode.transform.visit(visitor);

        if (gltfNode.meshIndex.has_value()) {
            node.meshIndex = static_cast<std::uint32_t>(*gltfNode.meshIndex);
        }

        if (gltfNode.cameraIndex.has_value()) {
            node.cameraIndex = static_cast<std::uint32_t>(*gltfNode.cameraIndex);
        }

        asset.nodes[nodeIndex] = std::move(node);
    }
}

auto loadScenes(
    RenderAsset&           asset,
    fastgltf::Asset const& gltfAsset) -> void
{
    asset.scenes.resize(gltfAsset.scenes.size());

    for (std::size_t sceneIndex = 0u; sceneIndex < gltfAsset.scenes.size();
         ++sceneIndex) {

        auto const& gltfScene = gltfAsset.scenes[sceneIndex];

        auto sceneRoots = SceneRoots{};
        sceneRoots.rootNodeIndices.reserve(gltfScene.nodeIndices.size());

        for (std::size_t const nodeIndex : gltfScene.nodeIndices) {
            sceneRoots.rootNodeIndices.push_back(static_cast<std::uint32_t>(nodeIndex));
        }

        asset.scenes[sceneIndex] = std::move(sceneRoots);
    }

    asset.activeScene = static_cast<std::uint32_t>(gltfAsset.defaultScene.value_or(0u));
}

auto extractAsset(
    fastgltf::Asset const&       gltfAsset,
    std::filesystem::path const& directory) -> RenderAsset
{
    auto asset = RenderAsset{};

    makeDefaultTextures(asset);

    auto const texRemap = loadTextures(asset, gltfAsset, directory);
    auto const matRemap = loadMaterials(asset, gltfAsset, texRemap);

    loadMeshes(asset, gltfAsset, matRemap);
    loadCameras(asset, gltfAsset);
    loadNodes(asset, gltfAsset);
    loadScenes(asset, gltfAsset);

    return asset;
}

auto postProcessAsset(RenderAsset&) -> void
{
    // TODO:
    // - Generate tangents (MikkTSpace) when needed.
}

} // namespace

auto getAsset(std::filesystem::path const& gltfPath) -> RenderAsset
{
    auto const gltfAsset = parseGltfAsset(gltfPath);

    auto asset = extractAsset(gltfAsset, gltfPath.parent_path());

    postProcessAsset(asset);

    return asset;
}
