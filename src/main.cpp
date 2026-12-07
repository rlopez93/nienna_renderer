#include "Camera.hpp"
#include "DeviceAsset.hpp"
#include "FrameClock.hpp"
#include "GltfLoader.hpp"
#include "ImGuiLayer.hpp"
#include "InputAction.hpp"
#include "InputState.hpp"
#include "RenderContext.hpp"
#include "Renderer.hpp"
#include "Scene.hpp"
#include "ShaderInterfaceTypes.hpp"
#include "View.hpp"
#include "Window.hpp"

#include <CLI/CLI.hpp>
#include <SDL3/SDL_events.h>
#include <glm/gtc/matrix_inverse.hpp>
#include <imgui.h>
#include <tracy/Tracy.hpp>
#include <tracy/TracyVulkan.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fmt/format.h>
#include <limits>
#include <optional>
#include <string_view>

// TODO: add SDL event polling
void processEvents(bool& running)
{
}

auto chooseSurfaceFormat(std::vector<vk::SurfaceFormatKHR> const& availableFormats)
    -> vk::SurfaceFormatKHR
{
    constexpr auto preferredSurfaceFormats = std::array{
        vk::Format::eR8G8B8A8Srgb,
        vk::Format::eB8G8R8A8Unorm,
        vk::Format::eR8G8B8A8Snorm};

    constexpr auto preferredColorSpace = vk::ColorSpaceKHR::eSrgbNonlinear;

    for (auto preferredSurfaceFormat : preferredSurfaceFormats) {
        for (auto format : availableFormats) {
            if (format.format == preferredSurfaceFormat
                && format.colorSpace == preferredColorSpace) {
                return format;
            }
        }
    }

    return availableFormats.front();
}

auto updatePerFrameUniformBuffers(
    vma::raii::Buffer const&             frameUBO,
    vma::raii::Buffer const&             meshInstancesSSBO,
    FrameUniforms const&                 frame,
    std::vector<MeshInstanceData> const& meshInstances) -> void
{
    ZoneScoped;

    frameUBO.getAllocation().copyFromMemory(&frame, 0, sizeof(FrameUniforms));

    if (meshInstances.empty()) {
        return;
    }

    auto const bytes = static_cast<vk::DeviceSize>(sizeof(MeshInstanceData))
                     * static_cast<vk::DeviceSize>(meshInstances.size());

    meshInstancesSSBO.getAllocation().copyFromMemory(meshInstances.data(), 0, bytes);
}

auto main(
    int   argc,
    char* argv[]) -> int
{
    auto app = CLI::App{"Vulkan 1.4 glTF viewer"};

    auto gltfPath = std::filesystem::path{
        "third_party/glTF-Sample-Assets/Models/Duck/glTF/Duck.gltf"};
    auto shaderPath =
        std::filesystem::path{"build/debug/_autogen/mesh_basepass.slang.spv"};

    app.add_option("model", gltfPath, "glTF file to load")
        ->check(CLI::ExistingFile)
        ->capture_default_str();
    app.add_option("shader", shaderPath, "SPIR-V shader")
        ->check(CLI::ExistingFile)
        ->capture_default_str();

#ifdef NDEBUG
    auto enableValidationLayer = false;
#else
    auto enableValidationLayer = true;
#endif

    app.add_flag(
        "--validation,!--no-validation",
        enableValidationLayer,
        "Request VK_LAYER_KHRONOS_validation (default: on in debug builds)");

    auto exitAfterFrames = std::optional<std::uint64_t>{};

    app.add_option(
        "--exit-after-frames",
        exitAfterFrames,
        "Exit after rendering this many frames");

    auto windowSize = std::array{800, 600};

    app.add_option("--size", windowSize, "Window size in pixels, WIDTHxHEIGHT")
        ->delimiter('x')
        ->check(CLI::PositiveNumber)
        ->capture_default_str();

    auto viewMode = ViewMode::Shaded;

    app.add_option("--view-mode", viewMode, "Initial view mode (] cycles at runtime)")
        ->transform(CLI::CheckedTransformer(kViewModeNames))
        ->capture_default_str();

    auto showUi = true;

    app.add_flag("!--no-ui", showUi, "Don't build or draw the UI");

    CLI11_PARSE(app, argc, argv);

    if (enableValidationLayer && !Instance::isValidationLayerAvailable()) {
        fmt::println(
            stderr,
            "error: validation layer {} is not available; run with --no-validation "
            "to continue without it",
            Instance::kValidationLayerName);
        return EXIT_FAILURE;
    }

    auto gltfDirectory = gltfPath.parent_path();

    auto window             = createWindow(windowSize[0], windowSize[1]);
    auto requiredExtensions = std::vector{
        VK_KHR_SWAPCHAIN_EXTENSION_NAME,
        VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME,
        // VK_EXT_DESCRIPTOR_BUFFER_EXTENSION_NAME,
        VK_EXT_EXTENDED_DYNAMIC_STATE_EXTENSION_NAME,
        VK_EXT_EXTENDED_DYNAMIC_STATE_2_EXTENSION_NAME,
        VK_EXT_EXTENDED_DYNAMIC_STATE_3_EXTENSION_NAME,
        VK_EXT_IMAGE_ROBUSTNESS_EXTENSION_NAME,
        VK_EXT_ROBUSTNESS_2_EXTENSION_NAME,
        VK_EXT_PIPELINE_ROBUSTNESS_EXTENSION_NAME,
        VK_KHR_PIPELINE_EXECUTABLE_PROPERTIES_EXTENSION_NAME,
        VK_EXT_HOST_IMAGE_COPY_EXTENSION_NAME,
        VK_EXT_MEMORY_BUDGET_EXTENSION_NAME,
        VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME};

#ifdef TRACY_ENABLE
    requiredExtensions.push_back(VK_KHR_CALIBRATED_TIMESTAMPS_EXTENSION_NAME);
#endif

    auto context = RenderContext{window, requiredExtensions, enableValidationLayer};

#ifdef TRACY_ENABLE
    // Tracy's own check for this is an assert, compiled out in the profile preset.
    if (!std::ranges::contains(
            context.physicalDevice.handle.getCalibrateableTimeDomainsKHR(),
            vk::TimeDomainKHR::eClockMonotonicRaw)) {
        fmt::println(
            stderr,
            "error: Tracy GPU zones need the CLOCK_MONOTONIC_RAW calibrateable time "
            "domain, which this device does not support");
        return EXIT_FAILURE;
    }
#endif

    [[maybe_unused]]
    auto tracyContext = TracyVkContextHostCalibrated(
        *context.physicalDevice.handle,
        *context.device.handle,
        context.device.handle.getDispatcher()->vkResetQueryPool,
        context.physicalDevice.handle.getDispatcher()
            ->vkGetPhysicalDeviceCalibrateableTimeDomainsKHR,
        context.device.handle.getDispatcher()->vkGetCalibratedTimestampsKHR);

    auto const colorFormat = context.colorFormat();
    auto const depthFormat = context.depthFormat();

    auto uploadCmd = Command{context.device, vk::CommandPoolCreateFlagBits::eTransient};

    auto const asset = getAsset(gltfPath);
    auto       scene = buildScene(asset);

    auto textureCount = static_cast<uint32_t>(asset.textures.size());

    auto rendererConfig = RendererConfig{
        .shaderInterfaceDescription =
            ShaderInterfaceDescription{
                .bindings =
                    {
                        {.binding = kBindingFrameUniforms,
                         .type    = vk::DescriptorType::eUniformBuffer,
                         .count   = 1,
                         .stages  = vk::ShaderStageFlagBits::eVertex
                                  | vk::ShaderStageFlagBits::eFragment},

                        {.binding = kBindingMeshInstanceData,
                         .type    = vk::DescriptorType::eStorageBuffer,
                         .count   = 1,
                         .stages  = vk::ShaderStageFlagBits::eVertex},

                        {.binding = kBindingMaterialData,
                         .type    = vk::DescriptorType::eStorageBuffer,
                         .count   = 1,
                         .stages  = vk::ShaderStageFlagBits::eFragment},

                        {.binding = kBindingImagesSrgb,
                         .type    = vk::DescriptorType::eSampledImage,
                         .count   = textureCount,
                         .stages  = vk::ShaderStageFlagBits::eFragment},

                        {.binding = kBindingImagesLinear,
                         .type    = vk::DescriptorType::eSampledImage,
                         .count   = textureCount,
                         .stages  = vk::ShaderStageFlagBits::eFragment},

                        {.binding = kBindingSamplers,
                         .type    = vk::DescriptorType::eSampler,
                         .count   = textureCount,
                         .stages  = vk::ShaderStageFlagBits::eFragment},
                    }},
        .shaderPath        = shaderPath,
        .colorFormat       = colorFormat,
        .depthFormat       = depthFormat,
        .maxFramesInFlight = 2,
        .viewMode          = viewMode,
    };
    auto renderer = Renderer{context, rendererConfig};

    auto ui = ImGuiLayer{window.get(), context, rendererConfig.maxFramesInFlight};

    auto const initialExtent         = context.extent();
    auto const initialViewportAspect = static_cast<float>(initialExtent.width)
                                     / static_cast<float>(initialExtent.height);

    addDefaultCameraInstance(asset, scene, initialViewportAspect);

    auto viewTransform = RigidTransform{
        .translation = scene.activeCameraInstance().translation,
        .rotation    = scene.activeCameraInstance().rotation,
    };

    auto deviceAsset = DeviceAsset{};
    deviceAsset.create(asset, context.device, uploadCmd, context.allocator);

    auto meshInstancesData = std::vector<MeshInstanceData>{};
    meshInstancesData.reserve(scene.meshInstances.size());

    for (auto const& meshInstance : scene.meshInstances) {
        meshInstancesData.push_back(
            MeshInstanceData{
                .globalMatrix = meshInstance.globalMatrix,
                .normalMatrix =
                    glm::inverseTranspose(glm::mat3{meshInstance.globalMatrix}),
            });
    }

    auto const meshInstanceCount = static_cast<uint32_t>(meshInstancesData.size());
    renderer.initializePerFrameUniformBuffers(context.allocator, meshInstanceCount);

    auto const mappings = std::vector<KeyMapping>{
        {.key    = {.kind = InputKey::Kind::Keyboard, .code = SDLK_ESCAPE},
         .action = "quit"},
        {.key    = {.kind = InputKey::Kind::Keyboard, .code = SDLK_RIGHTBRACKET},
         .action = "cycle_view_mode"},
    };

    auto input   = InputState{};
    auto actions = ActionState{};

    auto       running         = true;
    auto       totalFrameCount = std::uint64_t{0};
    auto const startTime       = std::chrono::steady_clock::now();
    auto       frameClock      = FrameClock{};
    auto       accFrameTime    = 0.0f;
    auto       accFrameCount   = std::uint64_t{0};
    auto       fps             = std::optional<double>{};

    SDL_Event e;
    while (running) {
        if (exitAfterFrames && totalFrameCount == *exitAfterFrames) {
            break;
        }

        accFrameTime += frameClock.tick();

        {
            ZoneScopedN("events");

            input.beginFrame();

            while (SDL_PollEvent(&e)) {
                auto const capturedByUi = ui.processEvent(e);

                if (e.type == SDL_EVENT_QUIT) {
                    running = false;
                }

                if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED && e.window.data1 > 0
                    && e.window.data2 > 0) {
                    context.swapchain.needRecreate = true;
                }

                if (!capturedByUi) {
                    input.processEvent(e);
                }
            }
        }

        actions.update(input, mappings);

        auto const started = [&actions](std::string_view action) -> bool {
            auto const* value = actions.find(action);
            return value && value->started;
        };

        if (started("quit")) {
            running = false;
        }

        if (started("cycle_view_mode")) {
            renderer.cycleViewMode();
        }

        if (!renderer.beginFrame()) {
            continue;
        }

        TracyVkCollect(tracyContext, *renderer.cmd());

        if (showUi) {
            ui.beginFrame();
        }

        ++accFrameCount;

        if (accFrameTime > 0.5f) {
            fps =
                static_cast<double>(accFrameCount) / static_cast<double>(accFrameTime);
            fmt::println(stderr, "{:6.0f} FPS ({:4.2f} ms)", *fps, 1000.0 / *fps);

            accFrameTime  = 0.0f;
            accFrameCount = 0;
        }

        if (showUi) {
            ImGui::Begin("Stats", nullptr, ImGuiWindowFlags_NoNavInputs);
            if (fps) {
                ImGui::Text("%6.0f FPS (%4.2f ms)", *fps, 1000.0 / *fps);
            } else {
                ImGui::TextUnformatted("-- FPS");
            }
            ImGui::End();
        }

        auto const extent = context.extent();
        auto const viewportAspect =
            static_cast<float>(extent.width) / static_cast<float>(extent.height);

        auto view = makeView(
            scene.activeCameraInstance().camera,
            viewTransform,
            viewportAspect);
        view.transparentOrder = computeTransparentOrder(view, scene, asset);

        constexpr auto kAmbientColor     = glm::vec3{1.0f, 1.0f, 1.0f};
        constexpr auto kAmbientIntensity = 1.0f;
        constexpr auto kExposure         = 1.0f;

        auto frameUniforms = FrameUniforms{
            .viewProjectionMatrix = view.viewProjectionMatrix,
            .viewPosition         = viewTransform.translation,
            .directionalLight     = DirectionalLight{},
            .pointLight           = PointLight{},
            .ambientColor         = kAmbientColor,
            .ambientIntensity     = kAmbientIntensity,
            .exposure             = kExposure,
        };

        updatePerFrameUniformBuffers(
            renderer.currentFrameUBO(),
            renderer.currentMeshInstancesSSBO(),
            frameUniforms,
            meshInstancesData);

        deviceAsset.updateDescriptorSet(
            context.device,
            renderer.currentDescriptorSet(),
            renderer.currentFrameUBO(),
            renderer.currentMeshInstancesSSBO());

        {
            renderer.cmd().beginDebugUtilsLabelEXT(
                vk::DebugUtilsLabelEXT{.pLabelName = "Scene pass"});
            TracyVkZone(tracyContext, *renderer.cmd(), "Scene pass");
            renderer.render(view, scene, deviceAsset);
            renderer.cmd().endDebugUtilsLabelEXT();
        }

        {
            renderer.cmd().beginDebugUtilsLabelEXT(
                vk::DebugUtilsLabelEXT{.pLabelName = "UI pass"});
            TracyVkZone(tracyContext, *renderer.cmd(), "UI pass");
            renderer.beginUiPass();
            if (showUi) {
                ui.record(renderer.cmd());
            }
            renderer.endUiPass();
            renderer.cmd().endDebugUtilsLabelEXT();
        }

        renderer.endFrame();
        FrameMark;
        ++totalFrameCount;
    }

    if (totalFrameCount > 0) {
        auto const totalTime =
            std::chrono::duration<double>{std::chrono::steady_clock::now() - startTime};
        auto const averageFps =
            static_cast<double>(totalFrameCount) / totalTime.count();
        fmt::println(
            stderr,
            "average: {:6.0f} FPS ({:4.2f} ms) over {} frames",
            averageFps,
            1000.0 / averageFps,
            totalFrameCount);
    }

    context.device.graphicsQueue.waitIdle();
    TracyVkDestroy(tracyContext);
}
