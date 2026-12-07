#include "Renderer.hpp"
#include "DeviceAsset.hpp"
#include "Geometry.hpp"
#include "Scene.hpp"
#include "ShaderInterfaceTypes.hpp"
#include "Utility.hpp"
#include "View.hpp"
#include "ViewMode.hpp"

#include <tracy/Tracy.hpp>

#include <array>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <utility>

namespace
{

[[nodiscard]]
auto bufferAddress(
    Device const&            device,
    vma::raii::Buffer const& buffer) -> vk::DeviceAddress
{
    return device.handle.getBufferAddress(
        vk::BufferDeviceAddressInfo{.buffer = *buffer});
}

} // namespace

auto Renderer::initializePerFrameUniformBuffers(
    Allocator& allocator,
    uint32_t   meshInstancesCount) -> void
{
    frames.initializePerFrameUniformBuffers(allocator, meshInstancesCount);
}

Renderer::Renderer(
    RenderContext&        context_,
    RendererConfig const& config)
    : context{context_},
      heap{
          context.device,
          context.physicalDevice,
          context.allocator},
      shaders{createShaders(
          context.device.handle,
          config.shaderPath)},
      frames{
          context.device,
          config.maxFramesInFlight},
      viewMode{config.viewMode}
{
}

auto Renderer::beginFrame() -> bool
try {
    ZoneScoped;

    if (context.swapchain.needRecreate) {
        context.recreateRenderTargets();
    }

    auto const& timelineSemaphore = frames.timelineSemaphore();
    auto const& timelineValue     = frames.timelineValue();
    [[maybe_unused]]
    auto waitResult = context.device.handle.waitSemaphores(
        vk::SemaphoreWaitInfo{}
            .setSemaphores(timelineSemaphore)
            .setValues(timelineValue),
        std::numeric_limits<uint64_t>::max());

    frames.cmdPool().reset();
    frames.cmd().begin({});

    auto acquireResult =
        context.swapchain.acquireNextImage(frames.imageAvailableSemaphore());

    if (acquireResult == vk::Result::eSuboptimalKHR) {
        DEBUG_PRINTLN(
            "swapchain needs recreation (acquire: {})",
            vk::to_string(acquireResult));
        context.swapchain.needRecreate = true;
        return true;
    }

    if (acquireResult != vk::Result::eSuccess) {
        DEBUG_PRINTLN(
            "swapchain needs recreation (acquire failed: {})",
            vk::to_string(acquireResult));
        context.swapchain.needRecreate = true;
        return false;
    }

    return true;
} catch (vk::DeviceLostError const&) {
    context.device.printFaultReports();
    std::exit(EXIT_FAILURE);
}

auto Renderer::render(
    View const&        view,
    Scene const&       scene,
    DeviceAsset const& deviceAsset) -> void
{
    ZoneScoped;

    auto renderingColorAttachmentInfo = vk::RenderingAttachmentInfo{
        .imageView   = context.swapchain.nextImageView(),
        .imageLayout = vk::ImageLayout::eGeneral,
        .loadOp      = vk::AttachmentLoadOp::eClear,
        .storeOp     = vk::AttachmentStoreOp::eStore,
        .clearValue  = vk::ClearColorValue{std::array{0.2f, 0.5f, 1.0f, 1.0f}}};

    auto& depth = context.renderTargets.mainDepth;

    auto renderingDepthAttachmentInfo = vk::RenderingAttachmentInfo{
        .imageView   = depth.view,
        .imageLayout = vk::ImageLayout::eGeneral,
        .loadOp      = vk::AttachmentLoadOp::eClear,
        .storeOp     = vk::AttachmentStoreOp::eDontCare,
        .clearValue  = vk::ClearDepthStencilValue{.depth = 1.0f, .stencil = 0}};

    auto renderingInfo =
        vk::RenderingInfo{
            .renderArea       = vk::Rect2D{.extent = context.extent()},
            .layerCount       = 1,
            .pDepthAttachment = &renderingDepthAttachmentInfo}
            .setColorAttachments(renderingColorAttachmentInfo);

    auto const swapchainBarrier = vk::ImageMemoryBarrier2{
        .srcStageMask        = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        .srcAccessMask       = vk::AccessFlagBits2::eNone,
        .dstStageMask        = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        .dstAccessMask       = vk::AccessFlagBits2::eColorAttachmentWrite
                             | vk::AccessFlagBits2::eColorAttachmentRead,
        .oldLayout           = vk::ImageLayout::eUndefined,
        .newLayout           = vk::ImageLayout::eGeneral,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image               = context.swapchain.nextImage(),
        .subresourceRange    = vk::ImageSubresourceRange{
            .aspectMask     = vk::ImageAspectFlagBits::eColor,
            .baseMipLevel   = 0,
            .levelCount     = 1,
            .baseArrayLayer = 0,
            .layerCount     = 1}};

    frames.cmd().pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(swapchainBarrier));

    auto const depthBarrier = vk::ImageMemoryBarrier2{
        .srcStageMask        = vk::PipelineStageFlagBits2::eEarlyFragmentTests
                             | vk::PipelineStageFlagBits2::eLateFragmentTests,
        .srcAccessMask       = vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
        .dstStageMask        = vk::PipelineStageFlagBits2::eEarlyFragmentTests
                             | vk::PipelineStageFlagBits2::eLateFragmentTests,
        .dstAccessMask       = vk::AccessFlagBits2::eDepthStencilAttachmentWrite
                             | vk::AccessFlagBits2::eDepthStencilAttachmentRead,
        .oldLayout           = vk::ImageLayout::eUndefined,
        .newLayout           = vk::ImageLayout::eGeneral,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image               = *depth.image,
        .subresourceRange    = depth.range()};

    frames.cmd().pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(depthBarrier));

    frames.cmd().beginRendering(renderingInfo);
    frames.cmd().setViewportWithCount(
        vk::Viewport{
            .x        = 0.0f,
            .y        = 0.0f,
            .width    = static_cast<float>(context.extent().width),
            .height   = static_cast<float>(context.extent().height),
            .minDepth = 0.0f,
            .maxDepth = 1.0f});
    frames.cmd().setScissorWithCount(
        vk::Rect2D{.offset = vk::Offset2D{.x = 0, .y = 0}, .extent = context.extent()});

    heap.bind(frames.cmd());

    frames.cmd().bindShadersEXT(
        std::array{
            vk::ShaderStageFlagBits::eVertex,
            vk::ShaderStageFlagBits::eFragment},
        std::array{*shaders.vertex, *shaders.fragment});

    setSceneState();

    auto const pushData = PushData{
        .frameUniforms =
            bufferAddress(context.device, frames.frameUBO[frames.current()]),
        .meshInstances =
            bufferAddress(context.device, frames.meshInstancesSSBO[frames.current()]),
        .materials = bufferAddress(context.device, deviceAsset.materialsSSBO),
        .viewMode  = viewMode};

    frames.cmd().setColorBlendEnableEXT(0, vk::False);
    frames.cmd().setDepthWriteEnable(vk::True);

    for (auto const& draw : scene.opaqueDraws) {
        recordDraw(draw, deviceAsset, pushData);
    }

    frames.cmd().setColorBlendEnableEXT(0, vk::True);
    frames.cmd().setDepthWriteEnable(vk::False);

    for (auto const drawIndex : view.transparentOrder) {
        recordDraw(scene.transparentDraws[drawIndex], deviceAsset, pushData);
    }

    frames.cmd().endRendering();
}

auto Renderer::setSceneState() -> void
{
    auto const& cmd = frames.cmd();

    cmd.setRasterizerDiscardEnable(vk::False);
    cmd.setPolygonModeEXT(
        viewMode == ViewMode::Wireframe ? vk::PolygonMode::eLine
                                        : vk::PolygonMode::eFill);
    cmd.setLineWidth(1.0f);
    cmd.setDepthBiasEnable(vk::False);
    cmd.setRasterizationSamplesEXT(vk::SampleCountFlagBits::e1);
    cmd.setSampleMaskEXT(
        vk::SampleCountFlagBits::e1,
        std::numeric_limits<vk::SampleMask>::max());
    cmd.setAlphaToCoverageEnableEXT(vk::False);
    cmd.setDepthTestEnable(vk::True);
    cmd.setDepthCompareOp(vk::CompareOp::eLessOrEqual);
    cmd.setStencilTestEnable(vk::False);
    cmd.setPrimitiveTopology(vk::PrimitiveTopology::eTriangleList);
    cmd.setPrimitiveRestartEnable(vk::False);

    auto const vertexBinding = vk::VertexInputBindingDescription2EXT{
        .binding   = 0u,
        .stride    = static_cast<std::uint32_t>(sizeof(Vertex)),
        .inputRate = vk::VertexInputRate::eVertex,
        .divisor   = 1u};

    auto const vertexAttributes = std::array{
        vk::VertexInputAttributeDescription2EXT{
            .location = 0u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32B32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(Vertex, position))},
        vk::VertexInputAttributeDescription2EXT{
            .location = 1u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32B32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(Vertex, normal))},
        vk::VertexInputAttributeDescription2EXT{
            .location = 2u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32B32A32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(Vertex, tangent))},
        vk::VertexInputAttributeDescription2EXT{
            .location = 3u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(Vertex, uv0))},
        vk::VertexInputAttributeDescription2EXT{
            .location = 4u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(Vertex, uv1))},
        vk::VertexInputAttributeDescription2EXT{
            .location = 5u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32B32A32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(Vertex, color))},
    };

    cmd.setVertexInputEXT(vertexBinding, vertexAttributes);

    cmd.setColorBlendEquationEXT(
        0,
        vk::ColorBlendEquationEXT{
            .srcColorBlendFactor = vk::BlendFactor::eSrcAlpha,
            .dstColorBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
            .colorBlendOp        = vk::BlendOp::eAdd,
            .srcAlphaBlendFactor = vk::BlendFactor::eOne,
            .dstAlphaBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
            .alphaBlendOp        = vk::BlendOp::eAdd});
    cmd.setColorWriteMaskEXT(
        0,
        vk::ColorComponentFlags{
            vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG
            | vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA});
}

auto Renderer::recordDraw(
    DrawItem const&    draw,
    DeviceAsset const& deviceAsset,
    PushData           pushData) -> void
{
    frames.cmd().setCullMode(draw.cullMode);
    frames.cmd().setFrontFace(draw.frontFace);

    auto const& primitive =
        deviceAsset.meshes[draw.meshIndex].primitives[draw.primitiveIndex];

    frames.cmd().bindVertexBuffers(0, *primitive.vertexBuffer, {0});

    frames.cmd().bindIndexBuffer(*primitive.indexBuffer, 0, vk::IndexType::eUint32);

    pushData.meshInstanceIndex = draw.meshInstanceIndex;
    pushData.materialIndex     = draw.materialIndex;

    frames.cmd().pushDataEXT(
        vk::PushDataInfoEXT{
            .offset = 0u,
            .data   = vk::HostAddressRangeConstEXT{
                .address = &pushData,
                .size    = sizeof(PushData)}});

    frames.cmd().drawIndexed(primitive.indexCount, 1, 0, 0, 0);
}

auto Renderer::beginUiPass() -> void
{
    ZoneScoped;

    // No implicit ordering between render passes (spec: note under vkCmdEndRendering)
    auto const uiPassBarrier = vk::ImageMemoryBarrier2{
        .srcStageMask        = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        .srcAccessMask       = vk::AccessFlagBits2::eColorAttachmentWrite,
        .dstStageMask        = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        .dstAccessMask       = vk::AccessFlagBits2::eColorAttachmentRead
                             | vk::AccessFlagBits2::eColorAttachmentWrite,
        .oldLayout           = vk::ImageLayout::eGeneral,
        .newLayout           = vk::ImageLayout::eGeneral,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image               = context.swapchain.nextImage(),
        .subresourceRange    = vk::ImageSubresourceRange{
            .aspectMask     = vk::ImageAspectFlagBits::eColor,
            .baseMipLevel   = 0,
            .levelCount     = 1,
            .baseArrayLayer = 0,
            .layerCount     = 1}};

    frames.cmd().pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(uiPassBarrier));

    auto const colorAttachmentInfo = vk::RenderingAttachmentInfo{
        .imageView   = context.swapchain.nextImageView(),
        .imageLayout = vk::ImageLayout::eGeneral,
        .loadOp      = vk::AttachmentLoadOp::eLoad,
        .storeOp     = vk::AttachmentStoreOp::eStore};

    auto const renderingInfo =
        vk::RenderingInfo{
            .renderArea = vk::Rect2D{.extent = context.extent()},
            .layerCount = 1}
            .setColorAttachments(colorAttachmentInfo);

    frames.cmd().beginRendering(renderingInfo);
}

auto Renderer::endUiPass() -> void
{
    ZoneScoped;

    frames.cmd().endRendering();
}

auto Renderer::cmd() -> vk::raii::CommandBuffer&
{
    return frames.cmd();
}

auto Renderer::submit() -> void
{
    ZoneScoped;

    auto const presentBarrier = vk::ImageMemoryBarrier2{
        .srcStageMask        = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        .srcAccessMask       = vk::AccessFlagBits2::eColorAttachmentWrite
                             | vk::AccessFlagBits2::eColorAttachmentRead,
        .dstStageMask        = vk::PipelineStageFlagBits2::eNone,
        .dstAccessMask       = vk::AccessFlagBits2::eNone,
        .oldLayout           = vk::ImageLayout::eGeneral,
        .newLayout           = vk::ImageLayout::ePresentSrcKHR,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image               = context.swapchain.nextImage(),
        .subresourceRange    = vk::ImageSubresourceRange{
            .aspectMask     = vk::ImageAspectFlagBits::eColor,
            .baseMipLevel   = 0,
            .levelCount     = 1,
            .baseArrayLayer = 0,
            .layerCount     = 1}};

    frames.cmd().pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(presentBarrier));

    frames.cmd().end();

    uint64_t signalFrameValue = frames.timelineValue() + frames.maxFrames();
    frames.timelineValue()    = signalFrameValue;

    auto waitSemaphoreSubmitInfo = vk::SemaphoreSubmitInfo{
        .semaphore = frames.imageAvailableSemaphore(),
        .stageMask = vk::PipelineStageFlagBits2::eAllCommands};

    auto signalSemaphoreSubmitInfos = std::array{
        vk::SemaphoreSubmitInfo{
            .semaphore = context.swapchain.renderFinishedSemaphore(),
            .stageMask = vk::PipelineStageFlagBits2::eAllCommands},
        vk::SemaphoreSubmitInfo{
            .semaphore = frames.timelineSemaphore(),
            .value     = signalFrameValue,
            .stageMask = vk::PipelineStageFlagBits2::eAllCommands}};

    auto commandBufferSubmitInfo =
        vk::CommandBufferSubmitInfo{.commandBuffer = frames.cmd()};

    context.device.graphicsQueue.submit2(
        vk::SubmitInfo2{}
            .setWaitSemaphoreInfos(waitSemaphoreSubmitInfo)
            .setCommandBufferInfos(commandBufferSubmitInfo)
            .setSignalSemaphoreInfos(signalSemaphoreSubmitInfos));
}

auto Renderer::present() -> void
{
    ZoneScoped;

    auto const presentFence = frames.presentFence();

    [[maybe_unused]]
    auto const waitResult = context.device.handle.waitForFences(
        presentFence,
        vk::True,
        std::numeric_limits<uint64_t>::max());
    context.device.handle.resetFences(presentFence);

    auto const presentFenceInfo =
        vk::SwapchainPresentFenceInfoKHR{}.setFences(presentFence);

    auto renderFinishedSemaphore = context.swapchain.renderFinishedSemaphore();
    auto presentResult           = context.device.presentQueue.presentKHR(
        vk::PresentInfoKHR{.pNext = &presentFenceInfo}
            .setWaitSemaphores(renderFinishedSemaphore)
            .setSwapchains(*context.swapchain.handle)
            .setImageIndices(context.swapchain.nextImageIndex));

    context.swapchain.lastPresentFence = presentFence;

    if (presentResult == vk::Result::eErrorOutOfDateKHR
        || presentResult == vk::Result::eSuboptimalKHR) {
        DEBUG_PRINTLN(
            "swapchain needs recreation (present: {})",
            vk::to_string(presentResult));
        context.swapchain.needRecreate = true;
    }
}

auto Renderer::endFrame() -> void
try {
    submit();
    present();
    frames.advance();
} catch (vk::DeviceLostError const&) {
    context.device.printFaultReports();
    std::exit(EXIT_FAILURE);
}

auto Renderer::descriptorHeap() -> DescriptorHeap&
{
    return heap;
}

auto Renderer::currentFrameUBO() -> vma::raii::Buffer&
{
    return frames.frameUBO[frames.current()];
}

auto Renderer::currentMeshInstancesSSBO() -> vma::raii::Buffer&
{
    return frames.meshInstancesSSBO[frames.current()];
}

void Renderer::cycleViewMode()
{
    auto const next = (std::to_underlying(viewMode) + 1u) % kViewModeNames.size();
    viewMode        = static_cast<ViewMode>(next);
}
