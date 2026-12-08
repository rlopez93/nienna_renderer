#include "AABB.hpp"

#include <initializer_list>

#include <glm/common.hpp>
#include <glm/ext/vector_float4.hpp>

auto AABB::isValid() const -> bool
{
    return min.x <= max.x && min.y <= max.y && min.z <= max.z;
}

auto AABB::merge(AABB const& other) -> void
{
    min = glm::min(min, other.min);
    max = glm::max(max, other.max);
}

auto computeGlobalAABBFromLocalAABB(
    AABB const&      localAABB,
    glm::mat4 const& globalFromLocalTransform) -> AABB
{
    if (!localAABB.isValid()) {
        return AABB{};
    }

    auto globalAABB = AABB{};

    for (auto const x : {localAABB.min.x, localAABB.max.x}) {
        for (auto const y : {localAABB.min.y, localAABB.max.y}) {
            for (auto const z : {localAABB.min.z, localAABB.max.z}) {
                auto const globalCorner =
                    glm::vec3{globalFromLocalTransform * glm::vec4{x, y, z, 1.0f}};

                globalAABB.min = glm::min(globalAABB.min, globalCorner);
                globalAABB.max = glm::max(globalAABB.max, globalCorner);
            }
        }
    }

    return globalAABB;
}
