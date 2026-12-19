#include "ForwardRenderer.hpp"

#include "DeviceAsset.hpp"
#include "FrameRecording.hpp"
#include "RenderCore.hpp"
#include "SceneDraw.hpp"
#include "SceneInstance.hpp"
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
    std::vector<SceneDraw> const& sceneDraws,
    glm::vec3 const&              viewPosition,
    glm::vec3 const&              viewForward) -> std::vector<std::uint32_t>
{
    auto const getViewDepth = [&viewPosition,
                               &viewForward](SceneDraw const& sceneDraw) -> float {
        return glm::dot(
            sceneDraw.drawState.globalBoundsCenter - viewPosition,
            viewForward);
    };

    auto const depths = sceneDraws | std::views::transform(getViewDepth)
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

auto ForwardRenderer::record(
    FrameRecording const& frame,
    View const&           view,
    SceneInstance const&  sceneInstance,
    DeviceAsset const&    deviceAsset) -> void
{
    ZoneScoped;

    auto renderingColorAttachmentInfo = vk::RenderingAttachmentInfo{
        .imageView   = frame.target,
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
            .renderArea       = vk::Rect2D{.extent = frame.extent},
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

    frame.cmd.pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(depthBarrier));

    frame.cmd.beginRendering(renderingInfo);
    frame.cmd.setViewportWithCount(
        vk::Viewport{
            .x        = 0.0f,
            .y        = 0.0f,
            .width    = static_cast<float>(frame.extent.width),
            .height   = static_cast<float>(frame.extent.height),
            .minDepth = 0.0f,
            .maxDepth = 1.0f});
    frame.cmd.setScissorWithCount(
        vk::Rect2D{.offset = vk::Offset2D{.x = 0, .y = 0}, .extent = frame.extent});

    core.descriptorHeap.bind(frame.cmd);

    frame.cmd.bindShadersEXT(
        std::array{
            vk::ShaderStageFlagBits::eVertex,
            vk::ShaderStageFlagBits::eFragment},
        std::array{*shaders.vertex, *shaders.fragment});

    frame.cmd.setRasterizerDiscardEnable(vk::False);
    frame.cmd.setPolygonModeEXT(
        frame.viewMode == ViewMode::Wireframe ? vk::PolygonMode::eLine
                                              : vk::PolygonMode::eFill);
    frame.cmd.setLineWidth(1.0f);
    frame.cmd.setDepthBiasEnable(vk::False);
    frame.cmd.setRasterizationSamplesEXT(vk::SampleCountFlagBits::e1);
    frame.cmd.setSampleMaskEXT(
        vk::SampleCountFlagBits::e1,
        std::numeric_limits<vk::SampleMask>::max());
    frame.cmd.setAlphaToCoverageEnableEXT(vk::False);
    frame.cmd.setDepthTestEnable(vk::True);
    frame.cmd.setDepthCompareOp(vk::CompareOp::eLessOrEqual);
    frame.cmd.setStencilTestEnable(vk::False);
    frame.cmd.setPrimitiveTopology(vk::PrimitiveTopology::eTriangleList);
    frame.cmd.setPrimitiveRestartEnable(vk::False);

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
            .offset   = static_cast<std::uint32_t>(offsetof(VertexData, uv0))},
        vk::VertexInputAttributeDescription2EXT{
            .location = 4u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(VertexData, uv1))},
        vk::VertexInputAttributeDescription2EXT{
            .location = 5u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32B32A32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(VertexData, color))},
    };

    frame.cmd.setVertexInputEXT(vertexBinding, vertexAttributes);

    frame.cmd.setColorBlendEquationEXT(
        0,
        vk::ColorBlendEquationEXT{
            .srcColorBlendFactor = vk::BlendFactor::eSrcAlpha,
            .dstColorBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
            .colorBlendOp        = vk::BlendOp::eAdd,
            .srcAlphaBlendFactor = vk::BlendFactor::eOne,
            .dstAlphaBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
            .alphaBlendOp        = vk::BlendOp::eAdd});
    frame.cmd.setColorWriteMaskEXT(
        0,
        vk::ColorComponentFlags{
            vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG
            | vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA});

    auto const pushData = PushData{
        .frameUniforms = frame.frameUniforms,
        .meshInstances = frame.meshInstances,
        .materials     = core.device.handle.getBufferAddress(
            vk::BufferDeviceAddressInfo{.buffer = *deviceAsset.materialsSSBO}),
        .viewMode = frame.viewMode};

    frame.cmd.setColorBlendEnableEXT(0, vk::False);
    frame.cmd.setDepthWriteEnable(vk::True);

    for (auto const& sceneDraw : sceneInstance.opaqueDraws) {
        recordDraw(frame, sceneDraw, deviceAsset, pushData);
    }

    frame.cmd.setColorBlendEnableEXT(0, vk::True);
    frame.cmd.setDepthWriteEnable(vk::False);

    auto const viewForward = view.rotation * glm::vec3{0.0f, 0.0f, -1.0f};

    for (auto const drawIndex : transparentDrawOrder(
             sceneInstance.transparentDraws,
             view.translation,
             viewForward)) {
        recordDraw(
            frame,
            sceneInstance.transparentDraws[drawIndex],
            deviceAsset,
            pushData);
    }

    frame.cmd.endRendering();
}

auto ForwardRenderer::recordDraw(
    FrameRecording const& frame,
    SceneDraw const&      sceneDraw,
    DeviceAsset const&    deviceAsset,
    PushData              pushData) -> void
{
    frame.cmd.setCullMode(sceneDraw.drawState.cullMode);
    frame.cmd.setFrontFace(sceneDraw.drawState.frontFace);

    auto const& primitive = deviceAsset.meshes[sceneDraw.sceneGeometry.meshIndex]
                                .primitives[sceneDraw.sceneGeometry.primitiveIndex];

    frame.cmd.bindVertexBuffers(0, *primitive.vertexBuffer, {0});

    frame.cmd.bindIndexBuffer(*primitive.indexBuffer, 0, vk::IndexType::eUint32);

    pushData.meshInstanceIndex = sceneDraw.drawState.meshInstanceIndex;
    pushData.materialIndex     = sceneDraw.drawState.materialIndex;

    frame.cmd.pushDataEXT(
        vk::PushDataInfoEXT{
            .offset = 0u,
            .data   = vk::HostAddressRangeConstEXT{
                .address = &pushData,
                .size    = sizeof(PushData)}});

    frame.cmd.drawIndexed(primitive.indexCount, 1, 0, 0, 0);
}
