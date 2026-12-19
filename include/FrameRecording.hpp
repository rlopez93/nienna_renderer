#pragma once

#include <cstdint>
#include <span>

#include <vulkan/vulkan_raii.hpp>

#include "RenderDraw.hpp"
#include "View.hpp"
#include "ViewMode.hpp"

// What the Renderer hands a scene renderer to record one frame: simple values and
// non-owning handles, valid only during that call.
struct FrameRecording {
    vk::raii::CommandBuffer& cmd;
    vk::ImageView            target;
    vk::Extent2D             extent;

    // The ring has waited on this slot.
    std::uint32_t frameSlot;

    // This slot's buffers, already written for this frame.
    vk::DeviceAddress frameUniforms;
    vk::DeviceAddress meshInstances;

    // The asset's materials, written once.
    vk::DeviceAddress materials;

    ViewMode viewMode;
    View     view;

    // Point into the Renderer's RenderDrawLists for this frame.
    std::span<RenderDraw const> opaqueDraws;
    std::span<RenderDraw const> transparentDraws;
};
