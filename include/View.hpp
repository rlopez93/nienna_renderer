#pragma once

#include "Camera.hpp"
#include "RigidTransform.hpp"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

struct Asset;
struct Scene;

struct View {
    glm::mat4 viewProjectionMatrix{1.0f};
    glm::vec3 position{0.0f};
    glm::vec3 forward{0.0f, 0.0f, -1.0f};

    std::vector<std::uint32_t> transparentOrder;
};

auto makeView(
    Camera const&         camera,
    RigidTransform const& transform,
    float                 aspect) -> View;

auto computeTransparentOrder(
    View const&  view,
    Scene const& scene,
    Asset const& asset) -> std::vector<std::uint32_t>;
