#pragma once

#include <glm/ext/matrix_float4x4.hpp>
#include <glm/ext/vector_float3.hpp>

#include <limits>

struct Primitive;
struct Asset;
struct Scene;

struct AABB {
    glm::vec3 min{std::numeric_limits<float>::infinity()};
    glm::vec3 max{-std::numeric_limits<float>::infinity()};

    auto isValid() const -> bool;

    auto merge(AABB const& other) -> void;
};

auto computeGlobalAABBFromLocalAABB(
    AABB const&      localAABB,
    glm::mat4 const& globalFromLocalTransform) -> AABB;

auto computeLocalAABB(Primitive const& primitive) -> AABB;

auto computeSceneAABB(
    Asset const& asset,
    Scene const& scene) -> AABB;
