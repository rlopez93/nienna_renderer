#pragma once

#include "AABB.hpp"
#include "Camera.hpp"
#include "DrawItem.hpp"
#include "Light.hpp"
#include "NodeAnimationState.hpp"

#include <glm/ext/matrix_float4x4.hpp>
#include <glm/ext/quaternion_float.hpp>
#include <glm/ext/vector_float3.hpp>

#include <cstdint>
#include <span>
#include <vector>

struct Asset;

// One camera node's camera this frame, placed in world space.
struct CameraInstance {
    Camera    camera;
    glm::vec3 translation{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
};

// One mesh node's placement this frame.
struct MeshInstance {

    glm::mat4 localToGlobalMatrix{1.0f};
};

// One light node's light this frame, placed in world space.
struct LightInstance {
    Light     light;
    glm::vec3 position{0.0f};
    glm::vec3 direction{0.0f, 0.0f, -1.0f};
};

// Draws for this frame, built from an Asset and a scene index; holds no Asset.
struct SceneInstance {
    std::vector<MeshInstance> meshInstances;
    std::vector<DrawItem>     opaqueDraws;
    std::vector<DrawItem>     transparentDraws;

    std::vector<CameraInstance> cameraInstances;

    std::vector<LightInstance> lights;

    AABB bounds;
};

// nodeAnimationStates has one entry per node of asset, indexed like asset.nodes.
auto buildSceneInstance(
    Asset const&                        asset,
    std::uint32_t const                 sceneIndex,
    std::span<NodeAnimationState const> nodeAnimationStates) -> SceneInstance;

auto addDefaultCameraInstance(
    SceneInstance& sceneInstance,
    float          viewportAspect) -> void;
