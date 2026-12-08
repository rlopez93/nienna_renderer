#pragma once

#include "RigidTransform.hpp"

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

    Projection     projection;
    RigidTransform pose;
};
