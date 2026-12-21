#include "Renderer.hpp"
#include "DeviceAsset.hpp"
#include "FrameRecording.hpp"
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
      frameGeometry{
          core_,
          config.shaderDirectory,
          config.maxFramesInFlight},
      sceneRenderer{
          [&core_,
           &presentation_,
           &config]
          -> std::variant<
              ForwardRenderer,
              NullRenderer> {
              if (config.nullRenderer) {
                  return NullRenderer{};
              }
              return ForwardRenderer{
                  core_,
                  config.shaderDirectory / "mesh_basepass.slang.spv",
                  presentation_.swapchain.extent()};
          }()}
{
}

auto Renderer::beginFrame() -> bool
try {
    ZoneScoped;

    if (presentation.swapchain.needRecreate) {
        presentation.recreateSwapchain();

        sceneRenderer.visit(
            [extent = presentation.swapchain.extent()](auto& path) -> void {
                path.resize(extent);
            });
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
    View const&          view,
    SceneInstance const& sceneInstance,
    DeviceAsset const&   deviceAsset) -> void
{
    ZoneScoped;

    TracyVkCollect(tracyContext.get(), *frame().cmd());

    auto const label = DebugLabel{frame().cmd(), "Scene pass"};
    TracyVkZone(tracyContext.get(), *frame().cmd(), "Scene pass");

    constexpr auto kAmbientColor     = glm::vec3{1.0f, 1.0f, 1.0f};
    constexpr auto kAmbientIntensity = 0.2f;
    constexpr auto kExposure         = 1.0f;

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

    auto const frameUniforms = FrameUniforms{
        .lightInstances       = lightInstancesAddress,
        .viewProjectionMatrix = makeViewProjectionMatrix(view, viewportAspect),
        .viewPosition         = view.translation,
        .ambientColor         = kAmbientColor,
        .ambientIntensity     = kAmbientIntensity,
        .exposure             = kExposure,
        .lightCount           = static_cast<std::uint32_t>(lightInstances.size()),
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

    auto const frameRecording = FrameRecording{
        .cmd              = frame().cmd(),
        .target           = *presentation.swapchain.nextImageView(),
        .extent           = presentation.swapchain.extent(),
        .frameSlot        = ring.slot(),
        .frameUniforms    = frameUniformsAddress,
        .meshInstances    = meshInstancesAddress,
        .materials        = materialsAddress,
        .viewMode         = viewMode,
        .view             = view,
        .opaqueDraws      = renderDrawLists.opaque,
        .transparentDraws = renderDrawLists.transparent,
    };

    sceneRenderer.visit(
        [&frameRecording](auto& path) -> void { path.record(frameRecording); });
}

auto Renderer::recordUi(ImGuiLayer& ui) -> void
{
    ZoneScoped;

    auto const label = DebugLabel{frame().cmd(), "UI pass"};
    TracyVkZone(tracyContext.get(), *frame().cmd(), "UI pass");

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
