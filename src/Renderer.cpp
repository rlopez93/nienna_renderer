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

        poolSizes.emplace_back(binding.type, binding.count * maxFramesInFlight);
    }

    return vk::raii::DescriptorPool{
        device.handle,
        vk::DescriptorPoolCreateInfo{}
            .setFlags(vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet)
            .setMaxSets(maxSets)
            .setPoolSizes(poolSizes)};
}

auto Renderer::allocateFrameDescriptorSets() -> void
{
    frames.descriptorSets.clear();
    frames.descriptorSets.reserve(frames.descriptorSets.capacity());

    auto layouts = std::vector<vk::DescriptorSetLayout>(
        frames.maxFrames(),
        *shaderInterface.handle);

    auto const allocInfo = vk::DescriptorSetAllocateInfo{}
                               .setDescriptorPool(*descriptorPool)
                               .setSetLayouts(layouts);
    auto       sets      = context.device.handle.allocateDescriptorSets(allocInfo);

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

    auto renderingColorAttachmentInfo =
        vk::RenderingAttachmentInfo{}
            .setImageView(context.swapchain.nextImageView())
            .setImageLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setLoadOp(vk::AttachmentLoadOp::eClear)
            .setStoreOp(vk::AttachmentStoreOp::eStore)
            .setClearValue(vk::ClearColorValue{std::array{0.2f, 0.5f, 1.0f, 1.0f}});

    auto& depth = context.renderTargets.mainDepth;

    auto renderingDepthAttachmentInfo =
        vk::RenderingAttachmentInfo{}
            .setImageView(depth.view)
            .setImageLayout(vk::ImageLayout::eDepthAttachmentOptimal)
            .setLoadOp(vk::AttachmentLoadOp::eClear)
            .setStoreOp(vk::AttachmentStoreOp::eDontCare)
            .setClearValue(vk::ClearDepthStencilValue{1.0f, 0});

    auto renderingInfo = vk::RenderingInfo{}
                             .setRenderArea(vk::Rect2D{{}, context.extent()})
                             .setLayerCount(1)
                             .setColorAttachments(renderingColorAttachmentInfo)
                             .setPDepthAttachment(&renderingDepthAttachmentInfo);

    auto& swapchainLayout = context.swapchain.nextImageLayout();

    auto const swapchainBarrier =
        vk::ImageMemoryBarrier2{}
            .setSrcStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput)
            .setSrcAccessMask(vk::AccessFlagBits2::eNone)
            .setDstStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput)
            .setDstAccessMask(
                vk::AccessFlagBits2::eColorAttachmentWrite
                | vk::AccessFlagBits2::eColorAttachmentRead)
            .setOldLayout(swapchainLayout)
            .setNewLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setSrcQueueFamilyIndex(vk::QueueFamilyIgnored)
            .setDstQueueFamilyIndex(vk::QueueFamilyIgnored)
            .setImage(context.swapchain.nextImage())
            .setSubresourceRange(
                vk::ImageSubresourceRange{vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1});

    frames.cmd().pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(swapchainBarrier));

    swapchainLayout = vk::ImageLayout::eColorAttachmentOptimal;

    auto const depthBarrier =
        vk::ImageMemoryBarrier2{}
            .setSrcStageMask(
                vk::PipelineStageFlagBits2::eEarlyFragmentTests
                | vk::PipelineStageFlagBits2::eLateFragmentTests)
            .setSrcAccessMask(vk::AccessFlagBits2::eDepthStencilAttachmentWrite)
            .setDstStageMask(
                vk::PipelineStageFlagBits2::eEarlyFragmentTests
                | vk::PipelineStageFlagBits2::eLateFragmentTests)
            .setDstAccessMask(
                vk::AccessFlagBits2::eDepthStencilAttachmentWrite
                | vk::AccessFlagBits2::eDepthStencilAttachmentRead)
            .setOldLayout(depth.layout)
            .setNewLayout(vk::ImageLayout::eDepthAttachmentOptimal)
            .setSrcQueueFamilyIndex(vk::QueueFamilyIgnored)
            .setDstQueueFamilyIndex(vk::QueueFamilyIgnored)
            .setImage(*depth.image)
            .setSubresourceRange(depth.range());

    frames.cmd().pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(depthBarrier));

    depth.layout = vk::ImageLayout::eDepthAttachmentOptimal;

    frames.cmd().beginRendering(renderingInfo);
    frames.cmd().setViewportWithCount(
        vk::Viewport(
            0.0f,
            0.0f,
            context.extent().width,
            context.extent().height,
            0.0f,
            1.0f));
    frames.cmd().setScissorWithCount(vk::Rect2D{vk::Offset2D(0, 0), context.extent()});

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

    for (auto const& draw : renderableResources.draws) {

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
            vk::PushConstantsInfo{}
                .setLayout(*pipelineLayout)
                .setStageFlags(
                    vk::ShaderStageFlagBits::eVertex
                    | vk::ShaderStageFlagBits::eFragment)
                .setOffset(0)
                .setSize(sizeof(PushConstants))
                .setPValues(&pushConstant));

        frames.cmd()
            .drawIndexed(draw.indexCount, 1, draw.firstIndex, draw.vertexOffset, 0);
    }

    frames.cmd().endRendering();
}

auto Renderer::beginUiPass() -> void
{
    ZoneScoped;

    // No implicit ordering between render passes (spec: note under vkCmdEndRendering)
    auto const uiPassBarrier =
        vk::ImageMemoryBarrier2{}
            .setSrcStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput)
            .setSrcAccessMask(vk::AccessFlagBits2::eColorAttachmentWrite)
            .setDstStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput)
            .setDstAccessMask(
                vk::AccessFlagBits2::eColorAttachmentRead
                | vk::AccessFlagBits2::eColorAttachmentWrite)
            .setOldLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setNewLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setSrcQueueFamilyIndex(vk::QueueFamilyIgnored)
            .setDstQueueFamilyIndex(vk::QueueFamilyIgnored)
            .setImage(context.swapchain.nextImage())
            .setSubresourceRange(
                vk::ImageSubresourceRange{vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1});

    frames.cmd().pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(uiPassBarrier));

    auto const colorAttachmentInfo =
        vk::RenderingAttachmentInfo{}
            .setImageView(context.swapchain.nextImageView())
            .setImageLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setLoadOp(vk::AttachmentLoadOp::eLoad)
            .setStoreOp(vk::AttachmentStoreOp::eStore);

    auto const renderingInfo = vk::RenderingInfo{}
                                   .setRenderArea(vk::Rect2D{{}, context.extent()})
                                   .setLayerCount(1)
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

    auto const presentBarrier =
        vk::ImageMemoryBarrier2{}
            .setSrcStageMask(vk::PipelineStageFlagBits2::eColorAttachmentOutput)
            .setSrcAccessMask(
                vk::AccessFlagBits2::eColorAttachmentWrite
                | vk::AccessFlagBits2::eColorAttachmentRead)
            .setDstStageMask(vk::PipelineStageFlagBits2::eNone)
            .setDstAccessMask(vk::AccessFlagBits2::eNone)
            .setOldLayout(vk::ImageLayout::eColorAttachmentOptimal)
            .setNewLayout(vk::ImageLayout::ePresentSrcKHR)
            .setSrcQueueFamilyIndex(vk::QueueFamilyIgnored)
            .setDstQueueFamilyIndex(vk::QueueFamilyIgnored)
            .setImage(context.swapchain.nextImage())
            .setSubresourceRange(
                vk::ImageSubresourceRange{vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1});

    frames.cmd().pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(presentBarrier));

    context.swapchain.nextImageLayout() = vk::ImageLayout::ePresentSrcKHR;

    frames.cmd().end();

    uint64_t signalFrameValue = frames.timelineValue() + frames.maxFrames();
    frames.timelineValue()    = signalFrameValue;

    auto waitSemaphoreSubmitInfo =
        vk::SemaphoreSubmitInfo{}
            .setSemaphore(frames.imageAvailableSemaphore())
            .setStageMask(vk::PipelineStageFlagBits2::eAllCommands);

    auto signalSemaphoreSubmitInfos = std::array{
        vk::SemaphoreSubmitInfo{}
            .setSemaphore(context.swapchain.renderFinishedSemaphore())
            .setStageMask(vk::PipelineStageFlagBits2::eAllCommands),
        vk::SemaphoreSubmitInfo{}
            .setSemaphore(frames.timelineSemaphore())
            .setValue(signalFrameValue)
            .setStageMask(vk::PipelineStageFlagBits2::eAllCommands)};

    auto commandBufferSubmitInfo =
        vk::CommandBufferSubmitInfo{}.setCommandBuffer(frames.cmd());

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
