#include "Renderer.hpp"
#include "DebugView.hpp"
#include "Pipeline.hpp"
#include "PipelineLayout.hpp"
#include "RenderableResources.hpp"
#include "ShaderInterfaceTypes.hpp"
#include "Utility.hpp"

#include <tracy/Tracy.hpp>

auto Renderer::createDescriptorPool(
    Device&                           device,
    ShaderInterfaceDescription const& shaderInterfaceDescription,
    uint32_t                          maxFramesInFlight) -> vk::raii::DescriptorPool
{
    std::vector<vk::DescriptorPoolSize> poolSizes;
    poolSizes.reserve(shaderInterfaceDescription.bindings.size());

    uint32_t maxSets = maxFramesInFlight;

    for (auto const& binding : shaderInterfaceDescription.bindings) {

        poolSizes.push_back({
            .type            = binding.type,
            .descriptorCount = binding.count * maxFramesInFlight,
        });
    }

    return vk::raii::DescriptorPool{
        device.handle,
        vk::DescriptorPoolCreateInfo{
            .flags   = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
            .maxSets = maxSets}
            .setPoolSizes(poolSizes)};
}

auto Renderer::allocateFrameDescriptorSets() -> void
{
    frames.descriptorSets.clear();
    frames.descriptorSets.reserve(frames.descriptorSets.capacity());

    auto layouts = std::vector<vk::DescriptorSetLayout>(
        frames.maxFrames(),
        *shaderInterface.handle);

    auto const allocInfo =
        vk::DescriptorSetAllocateInfo{.descriptorPool = *descriptorPool}.setSetLayouts(
            layouts);
    auto sets = context.device.handle.allocateDescriptorSets(allocInfo);

    for (auto& set : sets) {
        frames.descriptorSets.emplace_back(std::move(set));
    }
}

auto Renderer::initializePerFrameUniformBuffers(
    Allocator& allocator,
    uint32_t   nodeInstancesCount) -> void
{
    frames.initializePerFrameUniformBuffers(allocator, nodeInstancesCount);
}

Renderer::Renderer(
    RenderContext&        context_,
    RendererConfig const& config)
    : context{context_},
      shaderInterface{
          context.device,
          config.shaderInterfaceDescription},
      descriptorPool{createDescriptorPool(
          context.device,
          config.shaderInterfaceDescription,
          config.maxFramesInFlight)},
      pipelineLayout{createPipelineLayout(
          context.device.handle,
          {{*shaderInterface.handle}})},
      graphicsPipeline{createPipeline(
          context.device,
          config.shaderPath,
          config.colorFormat,
          config.depthFormat,
          pipelineLayout)},
      frames{
          context.device,
          config.maxFramesInFlight}
{
    allocateFrameDescriptorSets();
}

auto Renderer::beginFrame() -> bool
{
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

    if (acquireResult == vk::Result::eErrorOutOfDateKHR
        || acquireResult == vk::Result::eSuboptimalKHR) {
        DEBUG_PRINTLN(
            "swapchain needs recreation (acquire: {})",
            vk::to_string(acquireResult));
        context.swapchain.needRecreate = true;
        return false;
    }

    if (acquireResult != vk::Result::eSuccess) {
        DEBUG_PRINTLN(
            "swapchain needs recreation (acquire failed: {})",
            vk::to_string(acquireResult));
        context.swapchain.needRecreate = true;
        return false;
    }

    return true;
}

auto Renderer::render(RenderableResources const& renderableResources) -> void
{
    ZoneScoped;

    auto renderingColorAttachmentInfo = vk::RenderingAttachmentInfo{
        .imageView   = context.swapchain.nextImageView(),
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .loadOp      = vk::AttachmentLoadOp::eClear,
        .storeOp     = vk::AttachmentStoreOp::eStore,
        .clearValue  = vk::ClearColorValue{std::array{0.2f, 0.5f, 1.0f, 1.0f}}};

    auto& depth = context.renderTargets.mainDepth;

    auto renderingDepthAttachmentInfo = vk::RenderingAttachmentInfo{
        .imageView   = depth.view,
        .imageLayout = vk::ImageLayout::eDepthAttachmentOptimal,
        .loadOp      = vk::AttachmentLoadOp::eClear,
        .storeOp     = vk::AttachmentStoreOp::eDontCare,
        .clearValue  = vk::ClearDepthStencilValue{.depth = 1.0f, .stencil = 0}};

    auto renderingInfo =
        vk::RenderingInfo{
            .renderArea       = vk::Rect2D{.extent = context.extent()},
            .layerCount       = 1,
            .pDepthAttachment = &renderingDepthAttachmentInfo}
            .setColorAttachments(renderingColorAttachmentInfo);

    auto& swapchainLayout = context.swapchain.nextImageLayout();

    auto const swapchainBarrier = vk::ImageMemoryBarrier2{
        .srcStageMask        = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        .srcAccessMask       = vk::AccessFlagBits2::eNone,
        .dstStageMask        = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        .dstAccessMask       = vk::AccessFlagBits2::eColorAttachmentWrite
                             | vk::AccessFlagBits2::eColorAttachmentRead,
        .oldLayout           = swapchainLayout,
        .newLayout           = vk::ImageLayout::eColorAttachmentOptimal,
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

    swapchainLayout = vk::ImageLayout::eColorAttachmentOptimal;

    auto const depthBarrier = vk::ImageMemoryBarrier2{
        .srcStageMask        = vk::PipelineStageFlagBits2::eEarlyFragmentTests
                             | vk::PipelineStageFlagBits2::eLateFragmentTests,
        .srcAccessMask       = vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
        .dstStageMask        = vk::PipelineStageFlagBits2::eEarlyFragmentTests
                             | vk::PipelineStageFlagBits2::eLateFragmentTests,
        .dstAccessMask       = vk::AccessFlagBits2::eDepthStencilAttachmentWrite
                             | vk::AccessFlagBits2::eDepthStencilAttachmentRead,
        .oldLayout           = depth.layout,
        .newLayout           = vk::ImageLayout::eDepthAttachmentOptimal,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image               = *depth.image,
        .subresourceRange    = depth.range()};

    frames.cmd().pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(depthBarrier));

    depth.layout = vk::ImageLayout::eDepthAttachmentOptimal;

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

    if (debugView == DebugView::Wireframe) {
        frames.cmd().setPolygonModeEXT(vk::PolygonMode::eLine);
    }

    else {
        frames.cmd().setPolygonModeEXT(vk::PolygonMode::eFill);
    }

    frames.cmd().bindPipeline(vk::PipelineBindPoint::eGraphics, *graphicsPipeline);

    frames.cmd().bindDescriptorSets(
        vk::PipelineBindPoint::eGraphics,
        *pipelineLayout,
        0,
        frames.currentDescriptorSet(),
        {});

    frames.cmd().setColorBlendEnableEXT(0, vk::False);
    frames.cmd().setDepthWriteEnable(vk::True);

    recordDraws(renderableResources.opaqueDraws, renderableResources);

    frames.cmd().setColorBlendEnableEXT(0, vk::True);
    frames.cmd().setDepthWriteEnable(vk::False);

    recordDraws(renderableResources.transparentDraws, renderableResources);

    frames.cmd().endRendering();
}

auto Renderer::recordDraws(
    std::vector<DrawItem> const& draws,
    RenderableResources const&   renderableResources) -> void
{
    for (auto const& draw : draws) {

        frames.cmd().setCullMode(draw.cullMode);
        frames.cmd().setFrontFace(draw.frontFace);

        frames.cmd().bindVertexBuffers(
            0,
            *renderableResources.vertexBuffers[draw.geometryIndex],
            {0});

        frames.cmd().bindIndexBuffer(
            *renderableResources.indexBuffers[draw.geometryIndex],
            0,
            vk::IndexType::eUint32);

        auto pushConstant = PushConstants{
            .nodeInstanceIndex = draw.nodeInstanceIndex,
            .materialIndex     = draw.materialIndex,
            .debugView         = static_cast<uint32_t>(debugView)};

        frames.cmd().pushConstants2(
            vk::PushConstantsInfo{
                .layout     = *pipelineLayout,
                .stageFlags = vk::ShaderStageFlagBits::eVertex
                            | vk::ShaderStageFlagBits::eFragment,
                .offset     = 0,
                .size       = sizeof(PushConstants),
                .pValues    = &pushConstant});

        frames.cmd()
            .drawIndexed(draw.indexCount, 1, draw.firstIndex, draw.vertexOffset, 0);
    }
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
        .oldLayout           = vk::ImageLayout::eColorAttachmentOptimal,
        .newLayout           = vk::ImageLayout::eColorAttachmentOptimal,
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
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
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
        .oldLayout           = vk::ImageLayout::eColorAttachmentOptimal,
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

    context.swapchain.nextImageLayout() = vk::ImageLayout::ePresentSrcKHR;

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

    auto renderFinishedSemaphore = context.swapchain.renderFinishedSemaphore();
    auto presentResult           = context.device.presentQueue.presentKHR(
        vk::PresentInfoKHR{}
            .setWaitSemaphores(renderFinishedSemaphore)
            .setSwapchains(*context.swapchain.handle)
            .setImageIndices(context.swapchain.nextImageIndex));

    if (presentResult == vk::Result::eErrorOutOfDateKHR
        || presentResult == vk::Result::eSuboptimalKHR) {
        DEBUG_PRINTLN(
            "swapchain needs recreation (present: {})",
            vk::to_string(presentResult));
        context.swapchain.needRecreate = true;
    }
}

auto Renderer::endFrame() -> void
{
    submit();
    present();
    frames.advance();
}

auto Renderer::currentDescriptorSet() const -> vk::DescriptorSet
{
    return frames.currentDescriptorSet();
}

auto Renderer::currentFrameUBO() -> vma::raii::Buffer&
{
    return frames.frameUBO[frames.current()];
}

auto Renderer::currentNodeInstancesSSBO() -> vma::raii::Buffer&
{
    return frames.nodeInstancesSSBO[frames.current()];
}

void Renderer::cycleDebugView()
{
    switch (debugView) {
    case DebugView::Shaded:
        debugView = DebugView::Normals;
        break;
    case DebugView::Normals:
        debugView = DebugView::Wireframe;
        break;
    case DebugView::Wireframe:
        debugView = DebugView::Shaded;
        break;
    }
}
