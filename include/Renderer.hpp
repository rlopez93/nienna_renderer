#pragma once

#include <vector>

#include <vulkan/vulkan_raii.hpp>

#include "DepthTarget.hpp"
#include "DrawItem.hpp"
#include "FrameContext.hpp"
#include "RendererConfig.hpp"
#include "Shader.hpp"
#include "ShaderInterfaceTypes.hpp"
#include "ViewMode.hpp"

struct DeviceAsset;
struct Presentation;
struct RenderCore;
struct Scene;
struct View;

// Draws a View of a Scene into the output image; never sees the Asset.
struct Renderer {
    Renderer(
        RenderCore&           core,
        Presentation&         presentation,
        RendererConfig const& config);

    // false: skip this frame (swapchain acquire failed, e.g. out of date)
    [[nodiscard]]
    auto beginFrame() -> bool;

    auto render(
        View const&        view,
        Scene const&       scene,
        DeviceAsset const& deviceAsset) -> void;

    auto beginUiPass() -> void;
    auto endUiPass() -> void;

    auto cmd() -> vk::raii::CommandBuffer&;

    auto endFrame() -> void;

    void cycleViewMode();

  private:
    RenderCore&   core;
    Presentation& presentation;

    Shaders     shaders;
    DepthTarget depth;

    FrameContext frames;

    ViewMode viewMode = ViewMode::Shaded;

    auto recordDraw(
        DrawItem const&    draw,
        DeviceAsset const& deviceAsset,
        PushData           pushData) -> void;

    auto submit() -> void;
};
