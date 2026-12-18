#pragma once

#include <vulkan/vulkan_raii.hpp>

struct DeviceAsset;
struct FrameRecording;
struct SceneInstance;
struct View;

// A scene renderer that records nothing, so a frame holds only the Renderer's own work.
struct NullRenderer {
    auto resize(vk::Extent2D) -> void
    {
    }

    auto record(
        FrameRecording const&,
        View const&,
        SceneInstance const&,
        DeviceAsset const&) -> void
    {
    }
};
