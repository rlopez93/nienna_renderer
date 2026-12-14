#pragma once

#include <cstdint>

#include <vulkan/vulkan_raii.hpp>

#include "ViewMode.hpp"

// What the Renderer hands a path to record one frame; valid only during that call, owns
// nothing.
struct FrameRecording {
    vk::raii::CommandBuffer& cmd;
    vk::ImageView            target;
    vk::Extent2D             extent;

    // The ring has waited on this slot.
    std::uint32_t frameSlot;

    // This slot's buffers, already written for this frame.
    vk::DeviceAddress frameUniforms;
    vk::DeviceAddress meshInstances;

    ViewMode viewMode;
};
