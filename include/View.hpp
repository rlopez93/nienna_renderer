#pragma once

#include "Camera.hpp"
#include "RigidTransform.hpp"

#include <glm/glm.hpp>

struct View {
    glm::mat4 viewProjectionMatrix{1.0f};
};

auto makeView(
    Camera const&         camera,
    RigidTransform const& transform,
    float                 aspect) -> View;
