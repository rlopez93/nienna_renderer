#pragma once

#include <numbers>
#include <optional>
#include <variant>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

struct PerspectiveProjection {
    float yfov = std::numbers::pi_v<float> / 3.0f;

    std::optional<float> aspectRatio;

    float                znear = 0.1f;
    std::optional<float> zfar;
};

struct OrthographicProjection {
    float xmag = 0.0f;
    float ymag = 0.0f;

    float znear = 0.0f;
    float zfar  = 0.0f;
};

using Projection = std::variant<PerspectiveProjection, OrthographicProjection>;

struct Camera {
    Projection projection;

    [[nodiscard]]
    auto getViewMatrix(
        glm::vec3 const& translation,
        glm::quat const& rotation) const -> glm::mat4;

    [[nodiscard]]
    auto getProjectionMatrix(float viewportAspect) const -> glm::mat4;
};
