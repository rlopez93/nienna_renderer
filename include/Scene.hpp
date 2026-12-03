#pragma once

#include "Camera.hpp"
#include "DrawItem.hpp"

#include <glm/ext/matrix_float4x4.hpp>
#include <glm/ext/quaternion_float.hpp>
#include <glm/ext/vector_float4.hpp>

#include <cstdint>
#include <vector>

struct Asset;

struct MeshInstance {
    glm::mat4 globalMatrix{1.0f};

    std::uint32_t nodeIndex = 0u;
};

struct CameraInstance {
    Camera camera;

    glm::vec3 translation{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};

    std::uint32_t nodeIndex = 0u;
};

struct Scene {
    std::uint32_t             sceneIndex = 0u;
    std::vector<MeshInstance> meshInstances;
    std::vector<DrawItem>     opaqueDraws;
    std::vector<DrawItem>     transparentDraws;

    std::vector<CameraInstance> cameraInstances;

    std::uint32_t activeCameraInstanceIndex = 0u;

    auto activeCameraInstance() -> CameraInstance&
    {
        return cameraInstances[activeCameraInstanceIndex];
    }
};

auto buildScene(Asset const& asset) -> Scene;

auto addDefaultCameraInstance(
    Asset const& asset,
    Scene&       scene,
    float        viewportAspect) -> void;
