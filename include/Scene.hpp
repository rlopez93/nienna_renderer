#pragma once

#include "AABB.hpp"
#include "Camera.hpp"
#include "DrawItem.hpp"
#include "Light.hpp"

#include <glm/ext/matrix_float4x4.hpp>
#include <glm/ext/quaternion_float.hpp>
#include <glm/ext/vector_float4.hpp>

#include <cstdint>
#include <vector>

struct Asset;

// One camera node's camera this frame, placed in world space.
struct CameraInstance {
    Camera camera;

    glm::vec3 translation{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};

    std::uint32_t nodeIndex = 0u;
};

// One mesh node's placement this frame.
struct MeshInstance {
    glm::mat4 globalMatrix{1.0f};
};

// One light node's light this frame, placed in world space.
struct LightInstance {
    Light     light;
    glm::vec3 position{0.0f};
    glm::vec3 direction{0.0f, 0.0f, -1.0f};
};

// Draws for this frame, built from an Asset; holds no Asset.
struct Scene {
    std::vector<MeshInstance> meshInstances;
    std::vector<DrawItem>     opaqueDraws;
    std::vector<DrawItem>     transparentDraws;

    std::vector<CameraInstance> cameraInstances;

    std::vector<LightInstance> lights;

    AABB bounds;

    std::uint32_t activeCameraInstanceIndex = 0u;

    auto activeCameraInstance() -> CameraInstance&
    {
        return cameraInstances[activeCameraInstanceIndex];
    }
};

auto buildScene(
    Asset const&        asset,
    std::uint32_t const sceneIndex) -> Scene;

auto addDefaultCameraInstance(
    Scene& scene,
    float  viewportAspect) -> void;
