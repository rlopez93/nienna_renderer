#include "ForwardRenderer.hpp"

#include "FrameRecording.hpp"
#include "RenderCore.hpp"
#include "Utility.hpp"
#include "View.hpp"
#include "ViewMode.hpp"

#include <glm/geometric.hpp>
#include <tracy/Tracy.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <ranges>
#include <vector>

namespace
{

auto transparentDrawOrder(
    std::span<RenderDraw const> renderDraws,
    glm::vec3 const&            viewPosition,
    glm::vec3 const&            viewForward) -> std::vector<std::uint32_t>
{
    auto const getViewDepth = [&viewPosition,
                               &viewForward](RenderDraw const& renderDraw) -> float {
        return glm::dot(
            renderDraw.drawState.globalBoundsCenter - viewPosition,
            viewForward);
    };

    auto const depths = renderDraws | std::views::transform(getViewDepth)
                      | std::ranges::to<std::vector>();

    auto order = std::views::repeat(std::uint32_t{0}, depths.size())
               | std::ranges::to<std::vector>();
    std::ranges::iota(order, 0u);

    std::ranges::stable_sort(
        order,
        [&depths](std::uint32_t a, std::uint32_t b) -> bool {
            return depths[a] > depths[b];
        });

    return order;
}

} // namespace

ForwardRenderer::ForwardRenderer(
    RenderCore&                  core_,
    std::filesystem::path const& shaderPath,
    vk::Extent2D                 extent)
    : core{core_},
      shaders{createShaders(
          core.device.handle,
          shaderPath)}
{
    depth.recreate(
        core.device,
        core.allocator.vmaAllocator(),
        extent,
        findDepthFormat(core.physicalDevice.handle));
}

auto ForwardRenderer::resize(vk::Extent2D extent) -> void
{
    depth.recreate(core.device, core.allocator.vmaAllocator(), extent, depth.format);
}

auto ForwardRenderer::record(FrameRecording const& frameRecording) -> void
{
    ZoneScoped;

    auto renderingColorAttachmentInfo = vk::RenderingAttachmentInfo{
        .imageView   = frameRecording.target,
        .imageLayout = vk::ImageLayout::eGeneral,
        .loadOp      = vk::AttachmentLoadOp::eClear,
        .storeOp     = vk::AttachmentStoreOp::eStore,
        .clearValue  = {.color = {.float32 = std::array{0.2f, 0.5f, 1.0f, 1.0f}}}};

    auto renderingDepthAttachmentInfo = vk::RenderingAttachmentInfo{
        .imageView   = depth.view,
        .imageLayout = vk::ImageLayout::eGeneral,
        .loadOp      = vk::AttachmentLoadOp::eClear,
        .storeOp     = vk::AttachmentStoreOp::eDontCare,
        .clearValue  = {.depthStencil = {.depth = 1.0f, .stencil = 0}}};

    auto renderingInfo =
        vk::RenderingInfo{
            .renderArea       = vk::Rect2D{.extent = frameRecording.extent},
            .layerCount       = 1,
            .pDepthAttachment = &renderingDepthAttachmentInfo}
            .setColorAttachments(renderingColorAttachmentInfo);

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

    frameRecording.cmd.pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(depthBarrier));

    frameRecording.cmd.beginRendering(renderingInfo);
    frameRecording.cmd.setViewportWithCount(
        vk::Viewport{
            .x        = 0.0f,
            .y        = 0.0f,
            .width    = static_cast<float>(frameRecording.extent.width),
            .height   = static_cast<float>(frameRecording.extent.height),
            .minDepth = 0.0f,
            .maxDepth = 1.0f});
    frameRecording.cmd.setScissorWithCount(
        vk::Rect2D{
            .offset = vk::Offset2D{.x = 0, .y = 0},
            .extent = frameRecording.extent});

    core.descriptorHeap.bind(frameRecording.cmd);

    frameRecording.cmd.bindShadersEXT(
        std::array{
            vk::ShaderStageFlagBits::eVertex,
            vk::ShaderStageFlagBits::eFragment},
        std::array{*shaders.vertex, *shaders.fragment});

    frameRecording.cmd.setRasterizerDiscardEnable(vk::False);
    frameRecording.cmd.setPolygonModeEXT(
        frameRecording.viewMode == ViewMode::Wireframe ? vk::PolygonMode::eLine
                                                       : vk::PolygonMode::eFill);
    frameRecording.cmd.setLineWidth(1.0f);
    frameRecording.cmd.setDepthBiasEnable(vk::False);
    frameRecording.cmd.setRasterizationSamplesEXT(vk::SampleCountFlagBits::e1);
    frameRecording.cmd.setSampleMaskEXT(
        vk::SampleCountFlagBits::e1,
        std::numeric_limits<vk::SampleMask>::max());
    frameRecording.cmd.setAlphaToCoverageEnableEXT(vk::False);
    frameRecording.cmd.setDepthTestEnable(vk::True);
    frameRecording.cmd.setDepthCompareOp(vk::CompareOp::eLessOrEqual);
    frameRecording.cmd.setStencilTestEnable(vk::False);
    frameRecording.cmd.setPrimitiveTopology(vk::PrimitiveTopology::eTriangleList);
    frameRecording.cmd.setPrimitiveRestartEnable(vk::False);

    auto const vertexBinding = vk::VertexInputBindingDescription2EXT{
        .binding   = 0u,
        .stride    = static_cast<std::uint32_t>(sizeof(VertexData)),
        .inputRate = vk::VertexInputRate::eVertex,
        .divisor   = 1u};

    auto const vertexAttributes = std::array{
        vk::VertexInputAttributeDescription2EXT{
            .location = 0u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32B32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(VertexData, position))},
        vk::VertexInputAttributeDescription2EXT{
            .location = 1u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32B32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(VertexData, normal))},
        vk::VertexInputAttributeDescription2EXT{
            .location = 2u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32B32A32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(VertexData, tangent))},
        vk::VertexInputAttributeDescription2EXT{
            .location = 3u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(VertexData, uvs))},
        vk::VertexInputAttributeDescription2EXT{
            .location = 4u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32Sfloat,
            .offset   = static_cast<std::uint32_t>(
                offsetof(VertexData, uvs) + sizeof(glm::vec2))},
        vk::VertexInputAttributeDescription2EXT{
            .location = 5u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32B32A32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(VertexData, color))},
    };

    frameRecording.cmd.setVertexInputEXT(vertexBinding, vertexAttributes);

    frameRecording.cmd.setColorBlendEquationEXT(
        0,
        vk::ColorBlendEquationEXT{
            .srcColorBlendFactor = vk::BlendFactor::eSrcAlpha,
            .dstColorBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
            .colorBlendOp        = vk::BlendOp::eAdd,
            .srcAlphaBlendFactor = vk::BlendFactor::eOne,
            .dstAlphaBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
            .alphaBlendOp        = vk::BlendOp::eAdd});
    frameRecording.cmd.setColorWriteMaskEXT(
        0,
        vk::ColorComponentFlags{
            vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG
            | vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA});

    auto const pushData = PushData{
        .frameUniforms = frameRecording.frameUniforms,
        .meshInstances = frameRecording.meshInstances,
        .materials     = frameRecording.materials,
        .viewMode      = frameRecording.viewMode};

    frameRecording.cmd.setColorBlendEnableEXT(0, vk::False);
    frameRecording.cmd.setDepthWriteEnable(vk::True);

    for (auto const& renderDraw : frameRecording.opaqueDraws) {
        recordDraw(frameRecording.cmd, renderDraw, pushData);
    }

    frameRecording.cmd.setColorBlendEnableEXT(0, vk::True);
    frameRecording.cmd.setDepthWriteEnable(vk::False);

    auto const viewForward =
        frameRecording.view.rotation * glm::vec3{0.0f, 0.0f, -1.0f};

    for (auto const drawIndex : transparentDrawOrder(
             frameRecording.transparentDraws,
             frameRecording.view.translation,
             viewForward)) {
        recordDraw(
            frameRecording.cmd,
            frameRecording.transparentDraws[drawIndex],
            pushData);
    }

    frameRecording.cmd.endRendering();
}

auto ForwardRenderer::recordDraw(
    vk::raii::CommandBuffer& cmd,
    RenderDraw const&        renderDraw,
    PushData                 pushData) -> void
{
    cmd.setCullMode(renderDraw.drawState.cullMode);
    cmd.setFrontFace(renderDraw.drawState.frontFace);

    cmd.bindVertexBuffers(
        0,
        renderDraw.renderGeometry.vertexBuffer,
        {renderDraw.renderGeometry.vertexOffset});

    cmd.bindIndexBuffer(
        renderDraw.renderGeometry.indexBuffer,
        0,
        vk::IndexType::eUint32);

    pushData.meshInstanceIndex = renderDraw.drawState.meshInstanceIndex;
    pushData.materialIndex     = renderDraw.drawState.materialIndex;

    cmd.pushDataEXT(
        vk::PushDataInfoEXT{
            .offset = 0u,
            .data   = vk::HostAddressRangeConstEXT{
                .address = &pushData,
                .size    = sizeof(PushData)}});

    cmd.drawIndexed(renderDraw.renderGeometry.indexCount, 1, 0, 0, 0);
}
