#pragma once

#include "AABB.hpp"
#include "Camera.hpp"
#include "Light.hpp"
#include "NodeAnimationState.hpp"
#include "SceneDraw.hpp"

#include <glm/ext/matrix_float4x4.hpp>
#include <glm/ext/quaternion_float.hpp>
#include <glm/ext/vector_float3.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

struct Asset;

struct CameraInstance {
    Camera    camera;
    glm::vec3 translation{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
};

struct MeshInstance {
    std::uint32_t meshIndex = 0u;

    glm::mat4 localToGlobalMatrix{1.0f};

    std::optional<std::uint32_t> skinIndex;

    std::vector<float> morphWeights;

    std::vector<glm::mat4> jointMatrices;
};

struct LightInstance {
    Light     light;
    glm::vec3 position{0.0f};
    glm::vec3 direction{0.0f, 0.0f, -1.0f};
};

// Draws for this frame, built from an Asset and a scene index; holds no Asset.
struct SceneInstance {
    std::vector<MeshInstance> meshInstances;
    std::vector<SceneDraw>    opaqueDraws;
    std::vector<SceneDraw>    transparentDraws;

    std::vector<CameraInstance> cameraInstances;

    std::vector<LightInstance> lightInstances;

    AABB bounds;
};

auto instantiateScene(
    Asset const&                        asset,
    std::uint32_t const                 sceneIndex,
    std::span<NodeAnimationState const> nodeAnimationStates) -> SceneInstance;

auto addDefaultCameraInstance(
    SceneInstance& sceneInstance,
    float          viewportAspect) -> void;
