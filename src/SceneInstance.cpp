#include "SceneInstance.hpp"

#include "AABB.hpp"
#include "Asset.hpp"

#include <glm/common.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/matrix.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <ranges>
#include <span>

#include <tracy/Tracy.hpp>

namespace
{

auto computeLocalAABB(std::span<glm::vec3 const> const positions) -> AABB
{
    auto localAABB = AABB{};

    for (auto const& position : positions) {
        localAABB.min = glm::min(localAABB.min, position);
        localAABB.max = glm::max(localAABB.max, position);
    }

    return localAABB;
}

auto makeLocalToParentMatrix(
    glm::vec3 const& translation,
    glm::quat const& rotation,
    glm::vec3 const& scale) -> glm::mat4
{
    auto const t = glm::translate(glm::mat4{1.0f}, translation);
    auto const r = glm::mat4_cast(rotation);
    auto const s = glm::scale(glm::mat4{1.0f}, scale);

    return t * r * s;
}

auto makeCameraInstance(
    Camera const&    camera,
    glm::mat4 const& localToGlobalMatrix) -> CameraInstance
{
    auto const x = glm::normalize(glm::vec3{localToGlobalMatrix[0]});
    auto const y = glm::normalize(glm::vec3{localToGlobalMatrix[1]});
    auto const z = glm::normalize(glm::vec3{localToGlobalMatrix[2]});

    return CameraInstance{
        .camera      = camera,
        .translation = glm::vec3{localToGlobalMatrix[3]},
        .rotation    = glm::quat_cast(glm::mat3{x, y, z}),
    };
}

auto updateLocalToGlobalMatrices(
    std::vector<glm::mat4>&             localToGlobalMatrices,
    Asset const&                        asset,
    std::span<NodeAnimationState const> nodeAnimationStates,
    std::uint32_t                       nodeIndex,
    glm::mat4 const&                    parentToGlobalMatrix) -> void
{
    auto const& nodeAnimationState = nodeAnimationStates[nodeIndex];

    auto const localToGlobalMatrix = parentToGlobalMatrix
                                   * makeLocalToParentMatrix(
                                         nodeAnimationState.translation,
                                         nodeAnimationState.rotation,
                                         nodeAnimationState.scale);

    localToGlobalMatrices[nodeIndex] = localToGlobalMatrix;

    for (auto const childIndex : asset.nodes[nodeIndex].children) {
        updateLocalToGlobalMatrices(
            localToGlobalMatrices,
            asset,
            nodeAnimationStates,
            childIndex,
            localToGlobalMatrix);
    }
}

auto instantiateNode(
    SceneInstance&                      sceneInstance,
    Asset const&                        asset,
    std::span<NodeAnimationState const> nodeAnimationStates,
    std::span<glm::mat4 const>          localToGlobalMatrices,
    std::uint32_t                       nodeIndex) -> void
{
    auto const& node               = asset.nodes[nodeIndex];
    auto const& nodeAnimationState = nodeAnimationStates[nodeIndex];

    auto const& localToGlobalMatrix = localToGlobalMatrices[nodeIndex];

    if (node.cameraIndex) {
        sceneInstance.cameraInstances.push_back(
            makeCameraInstance(asset.cameras[*node.cameraIndex], localToGlobalMatrix));
    }

    if (node.meshIndex) {
        auto const meshIndex = *node.meshIndex;

        auto const meshInstanceIndex =
            static_cast<std::uint32_t>(sceneInstance.meshInstances.size());

        auto jointMatrices =
            [&asset, &node, localToGlobalMatrices] -> std::vector<glm::mat4> {
            if (!node.skinIndex) {
                return {};
            }

            auto const& skin = asset.skins[*node.skinIndex];

            return std::views::zip_transform(
                       std::multiplies{},
                       skin.joints
                           | std::views::transform(
                               [localToGlobalMatrices](
                                   std::uint32_t const jointNodeIndex) -> glm::mat4 {
                                   return localToGlobalMatrices[jointNodeIndex];
                               }),
                       skin.inverseBindMatrices)
                 | std::ranges::to<std::vector>();
        }();

        sceneInstance.meshInstances.push_back(
            MeshInstance{
                .meshIndex = meshIndex,
                .localToGlobalMatrix =
                    node.skinIndex ? glm::mat4{1.0f} : localToGlobalMatrix,
                .skinIndex     = node.skinIndex,
                .morphWeights  = nodeAnimationState.weights,
                .jointMatrices = std::move(jointMatrices),
            });

        auto const frontFace = glm::determinant(localToGlobalMatrix) < 0.0f
                                 ? vk::FrontFace::eClockwise
                                 : vk::FrontFace::eCounterClockwise;

        for (auto const& [primitiveIndex, primitive] :
             std::views::enumerate(asset.meshes[meshIndex].primitives)) {

            auto const& material = asset.materials[primitive.materialIndex];

            auto const localBounds = computeLocalAABB(primitive.positions);

            sceneInstance.bounds.merge(
                computeGlobalAABBFromLocalAABB(localBounds, localToGlobalMatrix));

            auto const localBoundsCenter = (localBounds.min + localBounds.max) * 0.5f;

            auto const sceneDraw = SceneDraw{
                .sceneGeometry =
                    {.meshIndex      = meshIndex,
                     .primitiveIndex = static_cast<std::uint32_t>(primitiveIndex)},
                .drawState =
                    {.meshInstanceIndex = meshInstanceIndex,
                     .materialIndex     = primitive.materialIndex,
                     .cullMode          = material.core.cullMode,
                     .frontFace         = frontFace,
                     .globalBoundsCenter =
                         glm::vec3{
                             localToGlobalMatrix * glm::vec4{localBoundsCenter, 1.0f}}},
            };

            if (material.core.alphaBlendEnable) {
                sceneInstance.transparentDraws.push_back(sceneDraw);
            } else {
                sceneInstance.opaqueDraws.push_back(sceneDraw);
            }
        }
    }

    if (node.lightIndex) {
        sceneInstance.lightInstances.push_back(
            LightInstance{
                .light     = asset.lights[*node.lightIndex],
                .position  = glm::vec3{localToGlobalMatrix[3]},
                .direction = glm::normalize(
                    glm::mat3{localToGlobalMatrix} * glm::vec3{0.0f, 0.0f, -1.0f}),
            });
    }

    for (auto const childIndex : node.children) {
        instantiateNode(
            sceneInstance,
            asset,
            nodeAnimationStates,
            localToGlobalMatrices,
            childIndex);
    }
}

} // namespace

auto instantiateScene(
    Asset const&                        asset,
    std::uint32_t const                 sceneIndex,
    std::span<NodeAnimationState const> nodeAnimationStates) -> SceneInstance
{
    ZoneScoped;

    auto sceneInstance = SceneInstance{};

    if (asset.scenes.empty()) {
        return sceneInstance;
    }

    auto localToGlobalMatrices = std::views::repeat(glm::mat4{1.0f}, asset.nodes.size())
                               | std::ranges::to<std::vector>();

    auto const& nodeIndices = asset.scenes[sceneIndex].nodeIndices;

    for (auto const nodeIndex : nodeIndices) {
        updateLocalToGlobalMatrices(
            localToGlobalMatrices,
            asset,
            nodeAnimationStates,
            nodeIndex,
            glm::mat4{1.0f});
    }

    for (auto const nodeIndex : nodeIndices) {
        instantiateNode(
            sceneInstance,
            asset,
            nodeAnimationStates,
            localToGlobalMatrices,
            nodeIndex);
    }

    return sceneInstance;
}

// Distance fit from nvpro_core2 CameraManipulator::fit (Apache-2.0):
// https://github.com/nvpro-samples/nvpro_core2/blob/main/nvutils/camera_manipulator.cpp
auto addDefaultCameraInstance(
    SceneInstance& sceneInstance,
    float          viewportAspect) -> void
{
    auto const projection = PerspectiveProjection{};

    auto const boxHalfSize =
        0.5f * (sceneInstance.bounds.max - sceneInstance.bounds.min);
    auto const boxCenter = 0.5f * (sceneInstance.bounds.min + sceneInstance.bounds.max);

    auto const tanHalfFovY = std::tan(0.5f * projection.yfov);
    auto const tanHalfFovX = tanHalfFovY * viewportAspect;

    auto const radius        = glm::length(boxHalfSize);
    auto const idealDistance = std::max(radius / tanHalfFovX, radius / tanHalfFovY);

    auto const rotation =
        glm::angleAxis(glm::radians(-30.0f), glm::vec3{1.0f, 0.0f, 0.0f});

    sceneInstance.cameraInstances.push_back(
        CameraInstance{
            .camera      = Camera{.projection = projection},
            .translation = boxCenter + rotation * glm::vec3{0.0f, 0.0f, idealDistance},
            .rotation    = rotation,
        });
}
