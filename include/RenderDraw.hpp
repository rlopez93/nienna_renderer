#pragma once

#include <cstdint>

#include <vulkan/vulkan.hpp>

#include "SceneDraw.hpp"

// Non-owning handles to the vertices and indices of one primitive to draw this frame.
struct RenderGeometry {
    vk::Buffer     vertexBuffer;
    vk::DeviceSize vertexOffset = 0u;

    vk::Buffer    indexBuffer;
    std::uint32_t indexCount = 0u;
};

struct RenderDraw {
    RenderGeometry renderGeometry;
    DrawState      drawState;
};
