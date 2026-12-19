#pragma once

#include <vulkan/vulkan_raii.hpp>

struct FrameRecording;

// A scene renderer that records nothing, so a frame holds only the Renderer's own work.
struct NullRenderer {
    auto resize(vk::Extent2D) -> void
    {
    }

    auto record(FrameRecording const&) -> void
    {
    }
};
