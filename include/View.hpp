#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <optional>
#include <variant>

struct View {
    struct Perspective {
        float                yfov = 0.0f;
        std::optional<float> aspectRatio;
        float                znear = 0.0f;
        std::optional<float> zfar;
    };

    struct Orthographic {
        float xmag  = 0.0f;
        float ymag  = 0.0f;
        float znear = 0.0f;
        float zfar  = 0.0f;
    };

    using Projection = std::variant<Perspective, Orthographic>;

    Projection projection;
    glm::vec3  translation{0.0f};
    glm::quat  rotation{1.0f, 0.0f, 0.0f, 0.0f};
};
