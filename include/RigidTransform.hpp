#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

struct RigidTransform {
    glm::vec3 translation{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
};
