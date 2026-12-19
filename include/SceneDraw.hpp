#pragma once

#include <cstdint>
#include <glm/vec3.hpp>
#include <vulkan/vulkan.hpp>

struct SceneGeometry {
    uint32_t meshIndex      = 0u;
    uint32_t primitiveIndex = 0u;
};

struct DrawState {

    uint32_t meshInstanceIndex = 0u;
    uint32_t materialIndex     = 0u;

    vk::CullModeFlags cullMode = vk::CullModeFlagBits::eBack;

    vk::FrontFace frontFace = vk::FrontFace::eCounterClockwise;

    glm::vec3 globalBoundsCenter{0.0f};
};

// One primitive of one MeshInstance to draw this frame; indices and state only.
struct SceneDraw {
    SceneGeometry sceneGeometry;
    DrawState     drawState;
};
