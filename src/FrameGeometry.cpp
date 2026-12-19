#include "FrameGeometry.hpp"

#include "DeviceAsset.hpp"
#include "SceneInstance.hpp"

#include <ranges>
#include <vector>

auto FrameGeometry::prepare(
    vk::raii::CommandBuffer&,
    std::uint32_t,
    SceneInstance const& sceneInstance,
    DeviceAsset const&   deviceAsset) -> RenderDrawLists
{
    auto const makeRenderDraw =
        [&deviceAsset](SceneDraw const& sceneDraw) -> RenderDraw {
        auto const& primitive = deviceAsset.meshes[sceneDraw.sceneGeometry.meshIndex]
                                    .primitives[sceneDraw.sceneGeometry.primitiveIndex];

        return {
            .renderGeometry =
                {.vertexBuffer = *primitive.vertexBuffer,
                 .vertexOffset = 0u,
                 .indexBuffer  = *primitive.indexBuffer,
                 .indexCount   = primitive.indexCount},
            .drawState = sceneDraw.drawState,
        };
    };

    return {
        .opaque      = sceneInstance.opaqueDraws | std::views::transform(makeRenderDraw)
                     | std::ranges::to<std::vector>(),
        .transparent = sceneInstance.transparentDraws
                     | std::views::transform(makeRenderDraw)
                     | std::ranges::to<std::vector>(),
    };
}
