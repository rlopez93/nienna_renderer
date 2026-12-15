#pragma once

#include <cstdint>
#include <span>
#include <variant>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "NodeAnimationState.hpp"

enum class AnimationInterpolation { Step, Linear, CubicSpline };

enum class AnimationPath { Translation, Rotation, Scale };

struct AnimationSampler {
    AnimationInterpolation interpolation = AnimationInterpolation::Linear;

    std::vector<float> times;

    // One value per time, or three (in-tangent, value, out-tangent) for CubicSpline.
    std::variant<std::vector<glm::vec3>, std::vector<glm::quat>> values;
};

struct AnimationChannel {
    std::uint32_t nodeIndex    = 0u;
    AnimationPath path         = AnimationPath::Translation;
    std::uint32_t samplerIndex = 0u;
};

struct Animation {
    std::vector<AnimationSampler> samplers;
    std::vector<AnimationChannel> channels;
    float                         duration = 0.0f;

    auto sample(
        float const                         time,
        std::span<NodeAnimationState> const nodeAnimationStates) const -> void;
};
