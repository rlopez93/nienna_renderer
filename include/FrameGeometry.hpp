#pragma once

#include <cstdint>
#include <vector>

#include <vulkan/vulkan_raii.hpp>

#include "RenderDraw.hpp"

struct DeviceAsset;
struct SceneInstance;

struct RenderDrawLists {
    std::vector<RenderDraw> opaque;
    std::vector<RenderDraw> transparent;
};

class FrameGeometry
{
  public:
    [[nodiscard]]
    auto prepare(
        vk::raii::CommandBuffer&,
        std::uint32_t,
        SceneInstance const& sceneInstance,
        DeviceAsset const&   deviceAsset) -> RenderDrawLists;
};
