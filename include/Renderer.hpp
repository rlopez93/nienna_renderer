#pragma once

#include <vector>

#include <vulkan/vulkan_raii.hpp>

#include "DebugView.hpp"
#include "DrawItem.hpp"
#include "FrameContext.hpp"
#include "RenderContext.hpp"
#include "RendererConfig.hpp"
#include "ShaderInterface.hpp"

struct RenderableResources;

struct Renderer {
    Renderer(
        RenderContext&        context,
        RendererConfig const& config);

    // false: skip this frame (swapchain acquire failed, e.g. out of date)
    [[nodiscard]]
    auto beginFrame() -> bool;

    auto render(RenderableResources const& renderableResources) -> void;

    auto beginUiPass() -> void;
    auto endUiPass() -> void;

    auto cmd() -> vk::raii::CommandBuffer&;

    auto endFrame() -> void;

    auto currentDescriptorSet() const -> vk::DescriptorSet;
    auto currentFrameUBO() -> vma::raii::Buffer&;
    auto currentNodeInstancesSSBO() -> vma::raii::Buffer&;

    auto initializePerFrameUniformBuffers(
        Allocator& allocator,
        uint32_t   nodeInstancesCount) -> void;

    void cycleDebugView();

  private:
    RenderContext& context;

    ShaderInterface          shaderInterface;
    vk::raii::DescriptorPool descriptorPool;
    vk::raii::PipelineLayout pipelineLayout;
    vk::raii::Pipeline       graphicsPipeline;

    FrameContext frames;

    DebugView debugView = DebugView::Shaded;

    auto recordDraws(
        std::vector<DrawItem> const& draws,
        RenderableResources const&   renderableResources) -> void;

    auto        submit() -> void;
    auto        present() -> void;
    auto        allocateFrameDescriptorSets() -> void;
    static auto createDescriptorPool(
        Device&                           device,
        ShaderInterfaceDescription const& interfaceDesc,
        uint32_t maxFramesInFlight) -> vk::raii::DescriptorPool;
};
