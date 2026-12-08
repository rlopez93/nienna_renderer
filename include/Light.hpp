#pragma once

#include <glm/ext/vector_float3.hpp>

#include <limits>
#include <numbers>

struct Light {
    enum class Type { Directional, Point, Spot };

    Type      type = Type::Point;
    glm::vec3 color{1.0f};
    float     intensity = 1.0f;

    float range = std::numeric_limits<float>::infinity();

    float innerConeAngle = 0.0f;
    float outerConeAngle = std::numbers::pi_v<float> / 4.0f;
};
