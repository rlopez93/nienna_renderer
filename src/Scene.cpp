#include "Scene.hpp"

#include <cstdint>
#include <numeric>
#include <ranges>
#include <stdexcept>

#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/matrix.hpp>

#include "Asset.hpp"

namespace
{

auto makeLocalTransform(SceneNode const& node) -> glm::mat4
{
    auto const t = glm::translate(glm::mat4{1.0f}, node.translation);
    auto const r = glm::mat4_cast(node.rotation);
    auto const s = glm::scale(glm::mat4{1.0f}, node.scale);

    return t * r * s;
}

struct CameraTR {
    glm::vec3 translation{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
};

auto extractCameraTranslationRotation(glm::mat4 const& worldTransform) -> CameraTR
{
    constexpr auto eps = 1e-8f;

    auto const column0 = glm::vec3{worldTransform[0]};
    auto const column1 = glm::vec3{worldTransform[1]};

    if (glm::length(column0) < eps) {
        throw std::runtime_error{"camera basis degenerate (x)"};
    }

    auto const x = glm::normalize(column0);

    auto const yOrthogonal = column1 - x * glm::dot(column1, x);

    if (glm::length(yOrthogonal) < eps) {
        throw std::runtime_error{"camera basis degenerate (y)"};
    }

    auto const y = glm::normalize(yOrthogonal);

    return CameraTR{
        .translation = glm::vec3{worldTransform[3]},
        .rotation = glm::normalize(glm::quat_cast(glm::mat3{x, y, glm::cross(x, y)})),
    };
}

auto visitNode(
    Scene&           scene,
    Asset const&     asset,
    std::uint32_t    nodeIndex,
    glm::mat4 const& parentWorldTransform) -> void
{
    auto const& node = asset.nodes[nodeIndex];

    auto const localTransform = makeLocalTransform(node);

    auto const worldTransform = parentWorldTransform * localTransform;

    if (node.cameraIndex.has_value()) {

        auto const cameraTR = extractCameraTranslationRotation(worldTransform);

        scene.cameraInstances.push_back(
            CameraInstance{
                .translation = cameraTR.translation,
                .rotation    = cameraTR.rotation,
                .nodeIndex   = nodeIndex,
                .cameraIndex = static_cast<std::uint32_t>(*node.cameraIndex),
            });
    }

    if (node.meshIndex.has_value()) {

        auto const meshIndex = node.meshIndex.value();

        auto const meshInstanceIndex =
            static_cast<std::uint32_t>(scene.meshInstances.size());

        scene.meshInstances.push_back(
            MeshInstance{
                .worldMatrix = worldTransform,
                .nodeIndex   = nodeIndex,
            });

        auto const frontFace = glm::determinant(worldTransform) < 0.0f
                                 ? vk::FrontFace::eClockwise
                                 : vk::FrontFace::eCounterClockwise;

        for (auto const& [primitiveIndex, primitive] :
             std::views::enumerate(asset.meshes[meshIndex].primitives)) {

            auto const& material = asset.materials[primitive.materialIndex];

            auto const draw = DrawItem{
                .indexCount     = static_cast<std::uint32_t>(primitive.indices.size()),
                .firstIndex     = 0u,
                .vertexOffset   = 0,
                .meshIndex      = meshIndex,
                .primitiveIndex = static_cast<std::uint32_t>(primitiveIndex),
                .geometryIndex  = 0u,
                .meshInstanceIndex = meshInstanceIndex,
                .materialIndex     = primitive.materialIndex,
                .cullMode          = material.core.cullMode,
                .frontFace         = frontFace,
            };

            if (material.core.alphaBlendEnable) {
                scene.transparentDraws.push_back(draw);
            } else {
                scene.opaqueDraws.push_back(draw);
            }
        }
    }

    for (auto const childIndex : node.childNodeIndices) {
        visitNode(scene, asset, childIndex, worldTransform);
    }
}
} // namespace

auto buildScene(Asset const& asset) -> Scene
{
    auto scene = Scene{
        .sceneIndex = asset.defaultScene,
    };

    if (asset.scenes.empty()) {
        return scene;
    }

    auto const& sceneRoots = asset.scenes[scene.sceneIndex];

    for (auto const rootIndex : sceneRoots.rootNodeIndices) {
        visitNode(scene, asset, rootIndex, glm::mat4{1.0f});
    }

    // meshOffsets[m]: index of mesh m's first primitive in DeviceAsset'
    // vertex/index buffers (same order as DeviceAsset::create())
    auto meshOffsets = std::vector<std::uint32_t>(asset.meshes.size() + 1, 0u);
    (void)std::transform_inclusive_scan(
        asset.meshes.begin(),
        asset.meshes.end(),
        meshOffsets.begin() + 1,
        std::plus<>{},
        [](Mesh const& mesh) -> std::uint32_t {
            return static_cast<std::uint32_t>(mesh.primitives.size());
        });

    for (auto& draw : std::views::concat(scene.opaqueDraws, scene.transparentDraws)) {
        draw.geometryIndex = meshOffsets[draw.meshIndex] + draw.primitiveIndex;
    }

    return scene;
}
