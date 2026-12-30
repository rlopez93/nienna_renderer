#include "Renderer.hpp"
#include "DeviceAsset.hpp"
#include "DeviceEnvironment.hpp"
#include "ImGuiLayer.hpp"
#include "Presentation.hpp"
#include "RenderCore.hpp"
#include "SceneInstance.hpp"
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
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <numeric>
#include <ranges>
#include <span>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

namespace
{

class DebugLabel
{
  public:
    DebugLabel(
        vk::raii::CommandBuffer& cmd_,
        char const*              name)
        : cmd{cmd_}
    {
        cmd.beginDebugUtilsLabelEXT(vk::DebugUtilsLabelEXT{.pLabelName = name});
    }

    DebugLabel(DebugLabel const&) = delete;

    ~DebugLabel()
    {
        cmd.endDebugUtilsLabelEXT();
    }

  private:
    vk::raii::CommandBuffer& cmd;
};

auto makeViewProjectionMatrix(
    View const& view,
    float       viewportAspect) -> glm::mat4
{
    auto const viewMatrix = glm::inverse(
        glm::translate(glm::mat4{1.0f}, view.translation)
        * glm::mat4_cast(view.rotation));

    // Fit the camera's frame inside the viewport; glTF advises against stretching it.
    auto projection = view.projection.visit(
        overloads{
            [viewportAspect](View::Perspective const& p) -> glm::mat4 {
                auto const cameraAspect = p.aspectRatio.value_or(viewportAspect);
                auto const widening     = std::max(1.0f, cameraAspect / viewportAspect);
                auto const yfov = 2.0f * std::atan(widening * std::tan(0.5f * p.yfov));

                return p.zfar
                         ? glm::perspectiveRH_ZO(yfov, viewportAspect, p.znear, *p.zfar)
                         : glm::infinitePerspectiveRH_ZO(yfov, viewportAspect, p.znear);
            },
            [viewportAspect](View::Orthographic const& o) -> glm::mat4 {
                auto const ymag = std::max(o.ymag, o.xmag / viewportAspect);
                auto const xmag = ymag * viewportAspect;

                return glm::orthoRH_ZO(-xmag, xmag, -ymag, ymag, o.znear, o.zfar);
            },
        });

    projection[1][1] *= -1.0f;

    return projection * viewMatrix;
}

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

Renderer::Renderer(
    RenderCore&           core_,
    Presentation&         presentation_,
    RendererConfig const& config)
    : core{core_},
      presentation{presentation_},
      tracyContext{TracyVkContextHostCalibrated(
          *core.physicalDevice.handle,
          *core.device.handle,
          core.device.handle.getDispatcher()->vkResetQueryPool,
          core.physicalDevice.handle.getDispatcher()
              ->vkGetPhysicalDeviceCalibrateableTimeDomainsKHR,
          core.device.handle.getDispatcher()->vkGetCalibratedTimestampsKHR)},
      ring{
          core.device,
          config.maxFramesInFlight},
      frames{
          [&device    = core_.device,
           &allocator = core_.allocator,
           &config] -> std::vector<FrameResources> {
              auto const makeFrameResources =
                  [&device, &allocator](std::uint32_t const) -> FrameResources {
                  return {device, allocator};
              };

              return std::views::iota(std::uint32_t{0}, config.maxFramesInFlight)
                   | std::views::transform(makeFrameResources)
                   | std::ranges::to<std::vector>();
          }()},
      viewMode{config.viewMode},
      backgroundBlur{config.backgroundBlur},
      frameGeometry{
          core_,
          config.shaderDirectory,
          config.maxFramesInFlight},
      brdfTable{
          core_,
          config.shaderDirectory},
      shaders{createShaders(
          core.device.handle,
          config.shaderDirectory / (config.shaderName + std::string(".spv")))},
      backgroundShaders{createShaders(
          core.device.handle,
          config.shaderDirectory / "background.slang.spv")},
      color{
          core.device,
          core.allocator,
          presentation.swapchain.extent(),
          presentation.swapchain.imageFormat,
          vk::ImageUsageFlagBits::eColorAttachment,
          getMaxUsableSampleCount(core.physicalDevice.handle)},
      depth{
          core.device,
          core.allocator,
          presentation.swapchain.extent(),
          findDepthFormat(core.physicalDevice.handle),
          vk::ImageUsageFlagBits::eDepthStencilAttachment,
          color.sampleCount()}
{
}

auto Renderer::beginFrame() -> bool
try {
    ZoneScoped;

    if (presentation.swapchain.needRecreate) {
        presentation.recreateSwapchain();

        color.recreate(presentation.swapchain.extent());
        depth.recreate(presentation.swapchain.extent());
    }

    ring.waitUntilFree(core.device);

    frame().begin();

    auto acquireResult = presentation.swapchain.acquireNextImage(
        presentation.imageAvailableSemaphore(ring.slot()));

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
    View const&              view,
    SceneInstance const&     sceneInstance,
    DeviceAsset const&       deviceAsset,
    DeviceEnvironment const& deviceEnvironment) -> void
{
    ZoneScoped;

    TracyVkCollect(tracyContext.get(), *frame().cmd());

    auto const label = DebugLabel{frame().cmd(), "Scene pass"};
    TracyVkZone(tracyContext.get(), *frame().cmd(), "Scene pass");

    constexpr auto kExposure = 1.0f;

    auto const viewportAspect =
        static_cast<float>(presentation.swapchain.extent().width)
        / static_cast<float>(presentation.swapchain.extent().height);

    auto const makeMeshInstanceData =
        [](MeshInstance const& meshInstance) -> MeshInstanceData {
        return {
            .localToGlobalMatrix = meshInstance.localToGlobalMatrix,
            .normalMatrix =
                glm::inverseTranspose(glm::mat3{meshInstance.localToGlobalMatrix}),
        };
    };

    auto const meshInstances = sceneInstance.meshInstances
                             | std::views::transform(makeMeshInstanceData)
                             | std::ranges::to<std::vector>();

    auto const makeLightInstanceData =
        [](LightInstance const& lightInstance) -> LightInstanceData {
        auto const mapLightType = [](Light::Type const type) -> LightType {
            switch (type) {
            case Light::Type::Directional:
                return LightType::Directional;
            case Light::Type::Point:
                return LightType::Point;
            case Light::Type::Spot:
                return LightType::Spot;
            }

            throw std::runtime_error{"unknown light type"};
        };

        auto const innerCos        = std::cos(lightInstance.light.innerConeAngle);
        auto const outerCos        = std::cos(lightInstance.light.outerConeAngle);
        auto const lightAngleScale = 1.0f / std::max(0.001f, innerCos - outerCos);

        return {
            .position         = lightInstance.position,
            .range            = lightInstance.light.range,
            .direction        = lightInstance.direction,
            .intensity        = lightInstance.light.intensity,
            .color            = lightInstance.light.color,
            .lightAngleScale  = lightAngleScale,
            .lightAngleOffset = -outerCos * lightAngleScale,
            .type             = mapLightType(lightInstance.light.type),
        };
    };

    auto const lightInstances = sceneInstance.lightInstances
                              | std::views::transform(makeLightInstanceData)
                              | std::ranges::to<std::vector>();

    auto const lightInstancesAddress = frame().lightInstances.write(lightInstances);

    auto const backgroundView =
        View{.projection = view.projection, .rotation = view.rotation};

    auto const frameUniforms = FrameUniforms{
        .lightInstances       = lightInstancesAddress,
        .viewProjectionMatrix = makeViewProjectionMatrix(view, viewportAspect),
        .backgroundViewProjectionMatrix =
            makeViewProjectionMatrix(backgroundView, viewportAspect),
        .viewPosition   = view.translation,
        .exposure       = kExposure,
        .backgroundBlur = backgroundBlur,
        .lightCount     = static_cast<std::uint32_t>(lightInstances.size()),
        .environmentSpecularImageSlot = deviceEnvironment.specular.imageSlot,
        .environmentDiffuseImageSlot  = deviceEnvironment.diffuse.imageSlot,
        .environmentSamplerSlot       = deviceEnvironment.specular.samplerSlot,
        .environmentMipCount          = deviceEnvironment.specular.mipCount,
        .brdfTableImageSlot           = brdfTable.imageSlot,
    };

    auto const frameUniformsAddress =
        frame().frameUniforms.write(std::span{&frameUniforms, 1uz});
    auto const meshInstancesAddress = frame().meshInstances.write(meshInstances);

    auto const materialsAddress = core.device.handle.getBufferAddress(
        vk::BufferDeviceAddressInfo{.buffer = *deviceAsset.materialsBuffer});

    auto const renderDrawLists =
        frameGeometry.prepare(frame().cmd(), ring.slot(), sceneInstance, deviceAsset);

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

    frame().cmd().pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(swapchainBarrier));

    auto const colorBarrier = vk::ImageMemoryBarrier2{
        .srcStageMask        = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        .srcAccessMask       = vk::AccessFlagBits2::eColorAttachmentWrite,
        .dstStageMask        = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        .dstAccessMask       = vk::AccessFlagBits2::eColorAttachmentWrite
                             | vk::AccessFlagBits2::eColorAttachmentRead,
        .oldLayout           = vk::ImageLayout::eUndefined,
        .newLayout           = vk::ImageLayout::eGeneral,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image               = color.image(),
        .subresourceRange    = color.range()};

    frame().cmd().pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(colorBarrier));

    auto renderingColorAttachmentInfo = vk::RenderingAttachmentInfo{
        .imageView          = color.view(),
        .imageLayout        = vk::ImageLayout::eGeneral,
        .resolveMode        = vk::ResolveModeFlagBits::eAverage,
        .resolveImageView   = presentation.swapchain.nextImageView(),
        .resolveImageLayout = vk::ImageLayout::eGeneral,
        .loadOp             = vk::AttachmentLoadOp::eClear,
        .storeOp            = vk::AttachmentStoreOp::eDontCare,
        .clearValue = {.color = {.float32 = std::array{0.2f, 0.5f, 1.0f, 1.0f}}}};

    auto renderingDepthAttachmentInfo = vk::RenderingAttachmentInfo{
        .imageView   = depth.view(),
        .imageLayout = vk::ImageLayout::eGeneral,
        .loadOp      = vk::AttachmentLoadOp::eClear,
        .storeOp     = vk::AttachmentStoreOp::eDontCare,
        .clearValue  = {.depthStencil = {.depth = 1.0f, .stencil = 0}}};

    auto renderingInfo =
        vk::RenderingInfo{
            .renderArea       = vk::Rect2D{.extent = presentation.swapchain.extent()},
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
        .image               = depth.image(),
        .subresourceRange    = depth.range()};

    frame().cmd().pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(depthBarrier));

    frame().cmd().beginRendering(renderingInfo);
    frame().cmd().setViewportWithCount(
        vk::Viewport{
            .x        = 0.0f,
            .y        = 0.0f,
            .width    = static_cast<float>(presentation.swapchain.extent().width),
            .height   = static_cast<float>(presentation.swapchain.extent().height),
            .minDepth = 0.0f,
            .maxDepth = 1.0f});
    frame().cmd().setScissorWithCount(
        vk::Rect2D{
            .offset = vk::Offset2D{.x = 0, .y = 0},
            .extent = presentation.swapchain.extent()});

    core.descriptorHeap.bind(frame().cmd());

    frame().cmd().setRasterizerDiscardEnable(vk::False);
    frame().cmd().setLineWidth(1.0f);
    frame().cmd().setDepthBiasEnable(vk::False);

    auto const sampleMask = std::vector<vk::SampleMask>(
        (static_cast<std::uint32_t>(color.sampleCount()) + 31u) / 32u,
        std::numeric_limits<vk::SampleMask>::max());

    frame().cmd().setRasterizationSamplesEXT(color.sampleCount());
    frame().cmd().setSampleMaskEXT(color.sampleCount(), sampleMask);
    frame().cmd().setAlphaToCoverageEnableEXT(vk::False);
    frame().cmd().setDepthTestEnable(vk::True);
    frame().cmd().setDepthCompareOp(vk::CompareOp::eLessOrEqual);
    frame().cmd().setStencilTestEnable(vk::False);
    frame().cmd().setPrimitiveTopology(vk::PrimitiveTopology::eTriangleList);
    frame().cmd().setPrimitiveRestartEnable(vk::False);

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

    frame().cmd().setColorBlendEquationEXT(
        0,
        vk::ColorBlendEquationEXT{
            .srcColorBlendFactor = vk::BlendFactor::eSrcAlpha,
            .dstColorBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
            .colorBlendOp        = vk::BlendOp::eAdd,
            .srcAlphaBlendFactor = vk::BlendFactor::eOne,
            .dstAlphaBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
            .alphaBlendOp        = vk::BlendOp::eAdd});
    frame().cmd().setColorWriteMaskEXT(
        0,
        vk::ColorComponentFlags{
            vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG
            | vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA});

    auto const pushData = PushData{
        .frameUniforms = frameUniformsAddress,
        .meshInstances = meshInstancesAddress,
        .materials     = materialsAddress,
        .viewMode      = viewMode};

    frame().cmd().setColorBlendEnableEXT(0, vk::False);

    frame().cmd().bindShadersEXT(
        std::array{
            vk::ShaderStageFlagBits::eVertex,
            vk::ShaderStageFlagBits::eFragment},
        std::array{*backgroundShaders.vertex, *backgroundShaders.fragment});
    frame().cmd().setVertexInputEXT({}, {});
    frame().cmd().setPolygonModeEXT(vk::PolygonMode::eFill);
    frame().cmd().setCullMode(vk::CullModeFlagBits::eNone);
    frame().cmd().setFrontFace(vk::FrontFace::eCounterClockwise);
    frame().cmd().setDepthWriteEnable(vk::False);
    frame().cmd().pushDataEXT(
        vk::PushDataInfoEXT{
            .offset = 0u,
            .data   = vk::HostAddressRangeConstEXT{
                .address = &pushData,
                .size    = sizeof(PushData)}});
    frame().cmd().draw(kBackgroundVertexCount, 1u, 0u, 0u);

    frame().cmd().bindShadersEXT(
        std::array{
            vk::ShaderStageFlagBits::eVertex,
            vk::ShaderStageFlagBits::eFragment},
        std::array{*shaders.vertex, *shaders.fragment});
    frame().cmd().setVertexInputEXT(vertexBinding, vertexAttributes);
    frame().cmd().setPolygonModeEXT(
        viewMode == ViewMode::Wireframe ? vk::PolygonMode::eLine
                                        : vk::PolygonMode::eFill);
    frame().cmd().setDepthWriteEnable(vk::True);

    for (auto const& renderDraw : renderDrawLists.opaque) {
        recordDraw(renderDraw, pushData);
    }

    frame().cmd().setColorBlendEnableEXT(0, vk::True);
    frame().cmd().setDepthWriteEnable(vk::False);

    auto const viewForward = view.rotation * glm::vec3{0.0f, 0.0f, -1.0f};

    for (auto const drawIndex : transparentDrawOrder(
             renderDrawLists.transparent,
             view.translation,
             viewForward)) {
        recordDraw(renderDrawLists.transparent[drawIndex], pushData);
    }

    frame().cmd().endRendering();
}

auto Renderer::recordDraw(
    RenderDraw const& renderDraw,
    PushData          pushData) -> void
{
    frame().cmd().setCullMode(renderDraw.drawState.cullMode);
    frame().cmd().setFrontFace(renderDraw.drawState.frontFace);

    frame().cmd().bindVertexBuffers(
        0,
        renderDraw.renderGeometry.vertexBuffer,
        {renderDraw.renderGeometry.vertexOffset});

    frame().cmd().bindIndexBuffer(
        renderDraw.renderGeometry.indexBuffer,
        0,
        vk::IndexType::eUint32);

    pushData.meshInstanceIndex = renderDraw.drawState.meshInstanceIndex;
    pushData.materialIndex     = renderDraw.drawState.materialIndex;

    frame().cmd().pushDataEXT(
        vk::PushDataInfoEXT{
            .offset = 0u,
            .data   = vk::HostAddressRangeConstEXT{
                .address = &pushData,
                .size    = sizeof(PushData)}});

    frame().cmd().drawIndexed(renderDraw.renderGeometry.indexCount, 1, 0, 0, 0);
}

auto Renderer::recordUi(ImGuiLayer& ui) -> void
{
    ZoneScoped;

    auto const label = DebugLabel{frame().cmd(), "UI pass"};
    TracyVkZone(tracyContext.get(), *frame().cmd(), "UI pass");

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

    frame().cmd().pipelineBarrier2(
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

    frame().cmd().beginRendering(renderingInfo);
    ui.record(frame().cmd());
    frame().cmd().endRendering();
}

auto Renderer::frame() -> FrameResources&
{
    return frames[ring.slot()];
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

    frame().cmd().pipelineBarrier2(
        vk::DependencyInfo{}.setImageMemoryBarriers(presentBarrier));

    frame().end();

    auto waitSemaphoreSubmitInfo = vk::SemaphoreSubmitInfo{
        .semaphore = presentation.imageAvailableSemaphore(ring.slot()),
        .stageMask = vk::PipelineStageFlagBits2::eAllCommands};

    auto signalSemaphoreSubmitInfos = std::array{
        vk::SemaphoreSubmitInfo{
            .semaphore = presentation.swapchain.renderFinishedSemaphore(),
            .stageMask = vk::PipelineStageFlagBits2::eAllCommands},
        ring.signalInfo()};

    auto commandBufferSubmitInfo =
        vk::CommandBufferSubmitInfo{.commandBuffer = frame().cmd()};

    core.device.graphicsQueue.submit2(
        vk::SubmitInfo2{}
            .setWaitSemaphoreInfos(waitSemaphoreSubmitInfo)
            .setCommandBufferInfos(commandBufferSubmitInfo)
            .setSignalSemaphoreInfos(signalSemaphoreSubmitInfos));
}

auto Renderer::endFrame() -> void
try {
    submit();
    presentation.present(ring.slot());
    ring.advance();
} catch (vk::DeviceLostError const&) {
    core.device.printFaultReports();
    std::exit(EXIT_FAILURE);
}

void Renderer::cycleViewMode()
{
    auto const next = (std::to_underlying(viewMode) + 1u) % kViewModeNames.size();
    viewMode        = static_cast<ViewMode>(next);
}
