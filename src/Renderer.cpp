#include "Renderer.hpp"
#include "DeviceAsset.hpp"
#include "Geometry.hpp"
#include "Presentation.hpp"
#include "RenderCore.hpp"
#include "Scene.hpp"
#include "ShaderInterfaceTypes.hpp"
#include "Utility.hpp"
#include "VertexPacking.hpp"
#include "View.hpp"
#include "ViewMode.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/quaternion.hpp>
#include <tracy/Tracy.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <numeric>
#include <utility>
#include <variant>
#include <vector>

namespace
{

template <class... Ts> struct overloads : Ts... {
    using Ts::operator()...;
};

auto makeViewProjectionMatrix(
    View const& view,
    float       viewportAspect) -> glm::mat4
{
    auto const viewMatrix = glm::inverse(
        glm::translate(glm::mat4{1.0f}, view.pose.translation)
        * glm::mat4_cast(view.pose.rotation));

    auto projection = view.projection.visit(
        overloads{
            [viewportAspect](View::Perspective const& p) -> glm::mat4 {
                auto const aspect = p.aspectRatio ? *p.aspectRatio : viewportAspect;

                return p.zfar ? glm::perspectiveRH_ZO(p.yfov, aspect, p.znear, *p.zfar)
                              : glm::infinitePerspectiveRH_ZO(p.yfov, aspect, p.znear);
            },
            [](View::Orthographic const& o) -> glm::mat4 {
                return glm::orthoRH_ZO(
                    -o.xmag,
                    o.xmag,
                    -o.ymag,
                    o.ymag,
                    o.znear,
                    o.zfar);
            },
        });

    projection[1][1] *= -1.0f;

    return projection * viewMatrix;
}

auto transparentDrawOrder(
    std::vector<DrawItem> const& draws,
    glm::vec3 const&             viewPosition,
    glm::vec3 const&             viewForward) -> std::vector<std::uint32_t>
{
    auto depths = std::vector<float>{};
    depths.reserve(draws.size());

    for (auto const& draw : draws) {
        depths.push_back(glm::dot(draw.globalBoundsCenter - viewPosition, viewForward));
    }

    auto order = std::vector<std::uint32_t>(depths.size());
    std::ranges::iota(order, 0u);

    std::ranges::stable_sort(
        order,
        [&depths](std::uint32_t a, std::uint32_t b) -> bool {
            return depths[a] > depths[b];
        });

    return order;
}

} // namespace

Renderer::Renderer(
    RenderCore&           core_,
    Presentation&         presentation_,
    RendererConfig const& config)
    : core{core_},
      presentation{presentation_},
      shaders{createShaders(
          core.device.handle,
          config.shaderPath)},
      frames{
          core.device,
          core.allocator,
          config.maxFramesInFlight},
      viewMode{config.viewMode}
{
    depth.recreate(
        core.device,
        core.allocator.vmaAllocator(),
        presentation.swapchain.extent(),
        findDepthFormat(core.physicalDevice.handle));
}

auto Renderer::beginFrame() -> bool
try {
    ZoneScoped;

    if (presentation.swapchain.needRecreate) {
        presentation.recreateSwapchain();

        depth.recreate(
            core.device,
            core.allocator.vmaAllocator(),
            presentation.swapchain.extent(),
            depth.format);
    }

    auto const& timelineSemaphore = frames.timelineSemaphore();
    auto const& timelineValue     = frames.timelineValue();
    [[maybe_unused]]
    auto waitResult = core.device.handle.waitSemaphores(
        vk::SemaphoreWaitInfo{}
            .setSemaphores(timelineSemaphore)
            .setValues(timelineValue),
        std::numeric_limits<uint64_t>::max());

    frames.cmdPool().reset();
    frames.cmd().begin({});

    auto acquireResult = presentation.swapchain.acquireNextImage(
        presentation.imageAvailableSemaphore(frames.currentFrameSlot()));

    if (acquireResult == vk::Result::eSuboptimalKHR) {
        DEBUG_PRINTLN(
            "swapchain needs recreation (acquire: {})",
            vk::to_string(acquireResult));
        presentation.swapchain.needRecreate = true;
        return true;
    }

    if (acquireResult != vk::Result::eSuccess) {
        DEBUG_PRINTLN(
            "swapchain needs recreation (acquire failed: {})",
            vk::to_string(acquireResult));
        presentation.swapchain.needRecreate = true;
        return false;
    }

    return true;
} catch (vk::DeviceLostError const&) {
    core.device.printFaultReports();
    std::exit(EXIT_FAILURE);
}

auto Renderer::render(
    View const&        view,
    Scene const&       scene,
    DeviceAsset const& deviceAsset) -> void
{
    ZoneScoped;

    constexpr auto kAmbientColor     = glm::vec3{1.0f, 1.0f, 1.0f};
    constexpr auto kAmbientIntensity = 0.2f;
    constexpr auto kExposure         = 1.0f;

    auto const viewportAspect =
        static_cast<float>(presentation.swapchain.extent().width)
        / static_cast<float>(presentation.swapchain.extent().height);

    auto const frameUniforms = FrameUniforms{
        .viewProjectionMatrix = makeViewProjectionMatrix(view, viewportAspect),
        .viewPosition         = view.pose.translation,
        .directionalLight = DirectionalLight{.intensity = std::numbers::pi_v<float>},
        .pointLight       = PointLight{},
        .ambientColor     = kAmbientColor,
        .ambientIntensity = kAmbientIntensity,
        .exposure         = kExposure,
    };

    frames.frameUBO[frames.currentFrameSlot()].getAllocation().copyFromMemory(
        &frameUniforms,
        0,
        sizeof(FrameUniforms));

    auto meshInstances = std::vector<MeshInstanceData>{};
    meshInstances.reserve(scene.meshInstances.size());
    for (auto const& meshInstance : scene.meshInstances) {
        meshInstances.push_back(
            MeshInstanceData{
                .globalMatrix = meshInstance.globalMatrix,
                .normalMatrix =
                    glm::inverseTranspose(glm::mat3{meshInstance.globalMatrix}),
            });
    }

    frames.reserveMeshInstances(static_cast<uint32_t>(meshInstances.size()));

    if (!meshInstances.empty()) {
        frames.meshInstancesSSBO[frames.currentFrameSlot()]
            .getAllocation()
            .copyFromMemory(
                meshInstances.data(),
                0,
                sizeof(MeshInstanceData) * meshInstances.size());
    }

    auto renderingColorAttachmentInfo = vk::RenderingAttachmentInfo{
        .imageView   = presentation.swapchain.nextImageView(),
        .imageLayout = vk::ImageLayout::eGeneral,
        .loadOp      = vk::AttachmentLoadOp::eClear,
        .storeOp     = vk::AttachmentStoreOp::eStore,
        .clearValue  = vk::ClearColorValue{std::array{0.2f, 0.5f, 1.0f, 1.0f}}};

    auto renderingDepthAttachmentInfo = vk::RenderingAttachmentInfo{
        .imageView   = depth.view,
        .imageLayout = vk::ImageLayout::eGeneral,
        .loadOp      = vk::AttachmentLoadOp::eClear,
        .storeOp     = vk::AttachmentStoreOp::eDontCare,
        .clearValue  = vk::ClearDepthStencilValue{.depth = 1.0f, .stencil = 0}};

    auto renderingInfo =
        vk::RenderingInfo{
            .renderArea       = vk::Rect2D{.extent = presentation.swapchain.extent()},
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
        .image               = presentation.swapchain.nextImage(),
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
            .width    = static_cast<float>(presentation.swapchain.extent().width),
            .height   = static_cast<float>(presentation.swapchain.extent().height),
            .minDepth = 0.0f,
            .maxDepth = 1.0f});
    frames.cmd().setScissorWithCount(
        vk::Rect2D{
            .offset = vk::Offset2D{.x = 0, .y = 0},
            .extent = presentation.swapchain.extent()});

    core.descriptorHeap.bind(frames.cmd());

    frames.cmd().bindShadersEXT(
        std::array{
            vk::ShaderStageFlagBits::eVertex,
            vk::ShaderStageFlagBits::eFragment},
        std::array{*shaders.vertex, *shaders.fragment});

    frames.cmd().setRasterizerDiscardEnable(vk::False);
    frames.cmd().setPolygonModeEXT(
        viewMode == ViewMode::Wireframe ? vk::PolygonMode::eLine
                                        : vk::PolygonMode::eFill);
    frames.cmd().setLineWidth(1.0f);
    frames.cmd().setDepthBiasEnable(vk::False);
    frames.cmd().setRasterizationSamplesEXT(vk::SampleCountFlagBits::e1);
    frames.cmd().setSampleMaskEXT(
        vk::SampleCountFlagBits::e1,
        std::numeric_limits<vk::SampleMask>::max());
    frames.cmd().setAlphaToCoverageEnableEXT(vk::False);
    frames.cmd().setDepthTestEnable(vk::True);
    frames.cmd().setDepthCompareOp(vk::CompareOp::eLessOrEqual);
    frames.cmd().setStencilTestEnable(vk::False);
    frames.cmd().setPrimitiveTopology(vk::PrimitiveTopology::eTriangleList);
    frames.cmd().setPrimitiveRestartEnable(vk::False);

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

    frames.cmd().setVertexInputEXT(vertexBinding, vertexAttributes);

    frames.cmd().setColorBlendEquationEXT(
        0,
        vk::ColorBlendEquationEXT{
            .srcColorBlendFactor = vk::BlendFactor::eSrcAlpha,
            .dstColorBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
            .colorBlendOp        = vk::BlendOp::eAdd,
            .srcAlphaBlendFactor = vk::BlendFactor::eOne,
            .dstAlphaBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
            .alphaBlendOp        = vk::BlendOp::eAdd});
    frames.cmd().setColorWriteMaskEXT(
        0,
        vk::ColorComponentFlags{
            vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG
            | vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA});

    auto const pushData = PushData{
        .frameUniforms = core.device.handle.getBufferAddress(
            vk::BufferDeviceAddressInfo{
                .buffer = *frames.frameUBO[frames.currentFrameSlot()]}),
        .meshInstances = core.device.handle.getBufferAddress(
            vk::BufferDeviceAddressInfo{
                .buffer = *frames.meshInstancesSSBO[frames.currentFrameSlot()]}),
        .materials = core.device.handle.getBufferAddress(
            vk::BufferDeviceAddressInfo{.buffer = *deviceAsset.materialsSSBO}),
        .viewMode = viewMode};

    frames.cmd().setColorBlendEnableEXT(0, vk::False);
    frames.cmd().setDepthWriteEnable(vk::True);

    for (auto const& draw : scene.opaqueDraws) {
        recordDraw(draw, deviceAsset, pushData);
    }

    frames.cmd().setColorBlendEnableEXT(0, vk::True);
    frames.cmd().setDepthWriteEnable(vk::False);

    auto const viewForward = view.pose.rotation * glm::vec3{0.0f, 0.0f, -1.0f};

    for (auto const drawIndex : transparentDrawOrder(
             scene.transparentDraws,
             view.pose.translation,
             viewForward)) {
        recordDraw(scene.transparentDraws[drawIndex], deviceAsset, pushData);
    }

    frames.cmd().endRendering();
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
        .image               = presentation.swapchain.nextImage(),
        .subresourceRange    = vk::ImageSubresourceRange{
            .aspectMask     = vk::ImageAspectFlagBits::eColor,
            .baseMipLevel   = 0,
            .levelCount     = 1,
            .baseArrayLayer = 0,
            .layerCount     = 1}};

    frames.cmd().pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(uiPassBarrier));

    auto const colorAttachmentInfo = vk::RenderingAttachmentInfo{
        .imageView   = presentation.swapchain.nextImageView(),
        .imageLayout = vk::ImageLayout::eGeneral,
        .loadOp      = vk::AttachmentLoadOp::eLoad,
        .storeOp     = vk::AttachmentStoreOp::eStore};

    auto const renderingInfo =
        vk::RenderingInfo{
            .renderArea = vk::Rect2D{.extent = presentation.swapchain.extent()},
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
        .image               = presentation.swapchain.nextImage(),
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
        .semaphore = presentation.imageAvailableSemaphore(frames.currentFrameSlot()),
        .stageMask = vk::PipelineStageFlagBits2::eAllCommands};

    auto signalSemaphoreSubmitInfos = std::array{
        vk::SemaphoreSubmitInfo{
            .semaphore = presentation.swapchain.renderFinishedSemaphore(),
            .stageMask = vk::PipelineStageFlagBits2::eAllCommands},
        vk::SemaphoreSubmitInfo{
            .semaphore = frames.timelineSemaphore(),
            .value     = signalFrameValue,
            .stageMask = vk::PipelineStageFlagBits2::eAllCommands}};

    auto commandBufferSubmitInfo =
        vk::CommandBufferSubmitInfo{.commandBuffer = frames.cmd()};

    core.device.graphicsQueue.submit2(
        vk::SubmitInfo2{}
            .setWaitSemaphoreInfos(waitSemaphoreSubmitInfo)
            .setCommandBufferInfos(commandBufferSubmitInfo)
            .setSignalSemaphoreInfos(signalSemaphoreSubmitInfos));
}

auto Renderer::endFrame() -> void
try {
    submit();
    presentation.present(frames.currentFrameSlot());
    frames.advance();
} catch (vk::DeviceLostError const&) {
    core.device.printFaultReports();
    std::exit(EXIT_FAILURE);
}

void Renderer::cycleViewMode()
{
    auto const next = (std::to_underlying(viewMode) + 1u) % kViewModeNames.size();
    viewMode        = static_cast<ViewMode>(next);
}
