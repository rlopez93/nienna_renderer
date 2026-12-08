#include "Scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <ranges>
#include <span>
#include <stdexcept>

#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/matrix.hpp>
#include <glm/trigonometric.hpp>

#include "AABB.hpp"
#include "Asset.hpp"

namespace
{

auto computeLocalAABB(std::span<Vertex const> const vertices) -> AABB
{
    auto localAABB = AABB{};

    for (auto const& vertex : vertices) {
        localAABB.min = glm::min(localAABB.min, vertex.position);
        localAABB.max = glm::max(localAABB.max, vertex.position);
    }

    return localAABB;
}

auto makeLocalTransform(Node const& node) -> glm::mat4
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

auto extractCameraTranslationRotation(glm::mat4 const& globalTransform) -> CameraTR
{
    constexpr auto eps = 1e-8f;

    auto const column0 = glm::vec3{globalTransform[0]};
    auto const column1 = glm::vec3{globalTransform[1]};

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
        .translation = glm::vec3{globalTransform[3]},
        .rotation = glm::normalize(glm::quat_cast(glm::mat3{x, y, glm::cross(x, y)})),
    };
}

auto visitNode(
    Scene&           scene,
    Asset const&     asset,
    std::uint32_t    nodeIndex,
    glm::mat4 const& parentGlobalTransform) -> void
{
    auto const& node = asset.nodes[nodeIndex];

    auto const localTransform = makeLocalTransform(node);

    auto const globalTransform = parentGlobalTransform * localTransform;

    if (node.cameraIndex.has_value()) {

        auto const cameraTR = extractCameraTranslationRotation(globalTransform);

        scene.cameraInstances.push_back(
            CameraInstance{
                .camera      = asset.cameras[*node.cameraIndex],
                .translation = cameraTR.translation,
                .rotation    = cameraTR.rotation,
                .nodeIndex   = nodeIndex,
            });
    }

    if (node.meshIndex.has_value()) {

        auto const meshIndex = node.meshIndex.value();

        auto const meshInstanceIndex =
            static_cast<std::uint32_t>(scene.meshInstances.size());

        scene.meshInstances.push_back(MeshInstance{.globalMatrix = globalTransform});

        auto const frontFace = glm::determinant(globalTransform) < 0.0f
                                 ? vk::FrontFace::eClockwise
                                 : vk::FrontFace::eCounterClockwise;

        for (auto const& [primitiveIndex, primitive] :
             std::views::enumerate(asset.meshes[meshIndex].primitives)) {

            auto const& material = asset.materials[primitive.materialIndex];

            auto const localBounds = computeLocalAABB(primitive.vertices);

            scene.bounds.merge(
                computeGlobalAABBFromLocalAABB(localBounds, globalTransform));

            auto const localBoundsCenter = (localBounds.min + localBounds.max) * 0.5f;

            auto const draw = DrawItem{
                .meshIndex         = meshIndex,
                .primitiveIndex    = static_cast<std::uint32_t>(primitiveIndex),
                .meshInstanceIndex = meshInstanceIndex,
                .materialIndex     = primitive.materialIndex,
                .cullMode          = material.core.cullMode,
                .frontFace         = frontFace,
                .globalBoundsCenter =
                    glm::vec3{globalTransform * glm::vec4{localBoundsCenter, 1.0f}},
            };

            if (material.core.alphaBlendEnable) {
                scene.transparentDraws.push_back(draw);
            } else {
                scene.opaqueDraws.push_back(draw);
            }
        }
    }

    if (node.lightIndex) {
        scene.lights.push_back(
            LightInstance{
                .light     = asset.lights[*node.lightIndex],
                .position  = glm::vec3{globalTransform[3]},
                .direction = glm::normalize(
                    glm::mat3{globalTransform} * glm::vec3{0.0f, 0.0f, -1.0f}),
            });
    }

    for (auto const childIndex : node.childNodeIndices) {
        visitNode(scene, asset, childIndex, globalTransform);
    }
}
} // namespace

auto buildScene(
    Asset const&        asset,
    std::uint32_t const sceneIndex) -> Scene
{
    auto scene = Scene{};

    if (asset.scenes.empty()) {
        return scene;
    }

    auto const& sceneRoots = asset.scenes[sceneIndex];

    for (auto const rootIndex : sceneRoots.rootNodeIndices) {
        visitNode(scene, asset, rootIndex, glm::mat4{1.0f});
    }

    return scene;
}

// Distance fit from nvpro_core2 CameraManipulator::fit (Apache-2.0):
// https://github.com/nvpro-samples/nvpro_core2/blob/main/nvutils/camera_manipulator.cpp
auto addDefaultCameraInstance(
    Scene& scene,
    float  viewportAspect) -> void
{
    auto const projection = PerspectiveProjection{};

    auto const boxHalfSize = 0.5f * (scene.bounds.max - scene.bounds.min);
    auto const boxCenter   = 0.5f * (scene.bounds.min + scene.bounds.max);

    auto const tanHalfFovY = std::tan(0.5f * projection.yfov);
    auto const tanHalfFovX = tanHalfFovY * viewportAspect;

    auto const radius        = glm::length(boxHalfSize);
    auto const idealDistance = std::max(radius / tanHalfFovX, radius / tanHalfFovY);

    auto const rotation =
        glm::angleAxis(glm::radians(-30.0f), glm::vec3{1.0f, 0.0f, 0.0f});
    auto const translation =
        boxCenter + rotation * glm::vec3{0.0f, 0.0f, idealDistance};

    scene.cameraInstances.push_back(
        CameraInstance{
            .camera      = Camera{.projection = projection},
            .translation = translation,
            .rotation    = rotation,
            .nodeIndex   = std::numeric_limits<std::uint32_t>::max(),
        });
}
