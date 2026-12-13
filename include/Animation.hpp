#pragma once

#include <cstdint>
#include <variant>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

enum class AnimationInterpolation { Step, Linear, CubicSpline };

enum class AnimationPath { Translation, Rotation, Scale };

struct AnimationChannel {
    std::uint32_t          nodeIndex     = 0u;
    AnimationPath          path          = AnimationPath::Translation;
    AnimationInterpolation interpolation = AnimationInterpolation::Linear;

    std::vector<float> times;

    // One value per time, or three (in-tangent, value, out-tangent) for CubicSpline.
    std::variant<std::vector<glm::vec3>, std::vector<glm::quat>> values;
};

struct Animation {
    std::vector<AnimationChannel> channels;
    float                         duration = 0.0f;
};
