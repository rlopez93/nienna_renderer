#pragma once

#include <vector>

#include <vulkan/vulkan_raii.hpp>

#include "DescriptorHeap.hpp"
#include "DrawItem.hpp"
#include "FrameContext.hpp"
#include "RenderContext.hpp"
#include "RendererConfig.hpp"
#include "Shader.hpp"
#include "ShaderInterfaceTypes.hpp"
#include "ViewMode.hpp"

struct DeviceAsset;
struct Scene;
struct View;

struct Renderer {
    Renderer(
        RenderContext&        context,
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

    auto descriptorHeap() -> DescriptorHeap&;
    auto currentFrameUBO() -> vma::raii::Buffer&;
    auto currentMeshInstancesSSBO() -> vma::raii::Buffer&;

    auto initializePerFrameUniformBuffers(
        Allocator& allocator,
        uint32_t   meshInstancesCount) -> void;

    void cycleViewMode();

  private:
    RenderContext& context;

    DescriptorHeap heap;
    Shaders        shaders;

    FrameContext frames;

    ViewMode viewMode = ViewMode::Shaded;

    auto setSceneState() -> void;

    auto recordDraw(
        DrawItem const&    draw,
        DeviceAsset const& deviceAsset,
        PushData           pushData) -> void;

    auto submit() -> void;
    auto present() -> void;
};
