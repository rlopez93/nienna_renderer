#include "View.hpp"

#include "Asset.hpp"
#include "Scene.hpp"

#include <glm/geometric.hpp>

#include <algorithm>
#include <numeric>

auto makeView(
    Camera const&         camera,
    RigidTransform const& transform,
    float                 aspect) -> View
{
    return View{
        .viewProjectionMatrix =
            camera.getProjectionMatrix(aspect)
            * camera.getViewMatrix(transform.translation, transform.rotation),
        .position = transform.translation,
        .forward  = transform.rotation * glm::vec3{0.0f, 0.0f, -1.0f},
    };
}

auto computeTransparentOrder(
    View const&  view,
    Scene const& scene,
    Asset const& asset) -> std::vector<std::uint32_t>
{
    auto depths = std::vector<float>{};
    depths.reserve(scene.transparentDraws.size());

    for (auto const& draw : scene.transparentDraws) {
        auto const& localBounds =
            asset.meshes[draw.meshIndex].primitives[draw.primitiveIndex].localBounds;
        auto const& globalMatrix =
            scene.meshInstances[draw.meshInstanceIndex].globalMatrix;

        auto const localCenter = (localBounds.min + localBounds.max) * 0.5f;
        auto const globalCenter =
            glm::vec3{globalMatrix * glm::vec4{localCenter, 1.0f}};

        depths.push_back(glm::dot(globalCenter - view.position, view.forward));
    }

    auto order = std::vector<std::uint32_t>(depths.size());
    std::ranges::iota(order, 0u);

    std::ranges::stable_sort(
        order,
        [&depths](std::uint32_t a, std::uint32_t b) -> bool {
            return depths[a] > depths[b];
        });

    return order;
}
