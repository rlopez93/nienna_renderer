#pragma once

#include <vector>

#include <vulkan/vulkan_raii.hpp>

#include "DrawItem.hpp"
#include "FrameContext.hpp"
#include "RenderContext.hpp"
#include "RendererConfig.hpp"
#include "ShaderInterface.hpp"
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

    auto currentDescriptorSet() const -> vk::DescriptorSet;
    auto currentFrameUBO() -> vma::raii::Buffer&;
    auto currentMeshInstancesSSBO() -> vma::raii::Buffer&;

    auto initializePerFrameUniformBuffers(
        Allocator& allocator,
        uint32_t   meshInstancesCount) -> void;

    void cycleViewMode();

  private:
    RenderContext& context;

    ShaderInterface          shaderInterface;
    vk::raii::DescriptorPool descriptorPool;
    vk::raii::PipelineLayout pipelineLayout;
    vk::raii::Pipeline       graphicsPipeline;

    FrameContext frames;

    ViewMode viewMode = ViewMode::Shaded;

    auto recordDraw(
        DrawItem const&    draw,
        DeviceAsset const& deviceAsset) -> void;

    auto        submit() -> void;
    auto        present() -> void;
    auto        allocateFrameDescriptorSets() -> void;
    static auto createDescriptorPool(
        Device&                           device,
        ShaderInterfaceDescription const& interfaceDesc,
        uint32_t maxFramesInFlight) -> vk::raii::DescriptorPool;
};
