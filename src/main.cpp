#include "Camera.hpp"
#include "DeviceAsset.hpp"
#include "FrameClock.hpp"
#include "GltfLoader.hpp"
#include "ImGuiLayer.hpp"
#include "InputAction.hpp"
#include "InputState.hpp"
#include "Presentation.hpp"
#include "RenderCore.hpp"
#include "Renderer.hpp"
#include "Scene.hpp"
#include "View.hpp"
#include "Window.hpp"

#include <CLI/CLI.hpp>
#include <SDL3/SDL_events.h>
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

namespace
{

template <class... Ts> struct overloads : Ts... {
    using Ts::operator()...;
};

auto makeView(CameraInstance const& instance) -> View
{
    return View{
        .projection = instance.camera.projection.visit(
            overloads{
                [](PerspectiveProjection const& p) -> View::Projection {
                    return View::Perspective{
                        .yfov        = p.yfov,
                        .aspectRatio = p.aspectRatio,
                        .znear       = p.znear,
                        .zfar        = p.zfar,
                    };
                },
                [](OrthographicProjection const& o) -> View::Projection {
                    return View::Orthographic{
                        .xmag  = o.xmag,
                        .ymag  = o.ymag,
                        .znear = o.znear,
                        .zfar  = o.zfar,
                    };
                },
            }),
        .pose =
            RigidTransform{
                .translation = instance.translation,
                .rotation    = instance.rotation,
            },
    };
}

} // namespace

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

    auto window           = createWindow(windowSize[0], windowSize[1]);
    auto deviceExtensions = std::vector{
        VK_KHR_SWAPCHAIN_EXTENSION_NAME,
        VK_KHR_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME,
        VK_KHR_DEVICE_FAULT_EXTENSION_NAME,
        VK_KHR_UNIFIED_IMAGE_LAYOUTS_EXTENSION_NAME,
        VK_EXT_EXTENDED_DYNAMIC_STATE_3_EXTENSION_NAME,
        VK_EXT_SHADER_OBJECT_EXTENSION_NAME,
        VK_EXT_VERTEX_INPUT_DYNAMIC_STATE_EXTENSION_NAME,
        VK_EXT_DESCRIPTOR_HEAP_EXTENSION_NAME,
        VK_KHR_SHADER_UNTYPED_POINTERS_EXTENSION_NAME};

#ifdef TRACY_ENABLE
    deviceExtensions.push_back(VK_KHR_CALIBRATED_TIMESTAMPS_EXTENSION_NAME);
#endif

    auto rendererConfig = RendererConfig{
        .shaderPath        = shaderPath,
        .maxFramesInFlight = 2,
        .viewMode          = viewMode,
    };

    auto instanceExtensions = getSurfaceInstanceExtensions();
    instanceExtensions.append_range(
        std::array{
            VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME,
            VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME});

    auto core = RenderCore{instanceExtensions, deviceExtensions, enableValidationLayer};
    auto presentation = Presentation{core, window, rendererConfig.maxFramesInFlight};

#ifdef TRACY_ENABLE
    // Tracy's own check for this is an assert, compiled out in the profile preset.
    if (!std::ranges::contains(
            core.physicalDevice.handle.getCalibrateableTimeDomainsKHR(),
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
        *core.physicalDevice.handle,
        *core.device.handle,
        core.device.handle.getDispatcher()->vkResetQueryPool,
        core.physicalDevice.handle.getDispatcher()
            ->vkGetPhysicalDeviceCalibrateableTimeDomainsKHR,
        core.device.handle.getDispatcher()->vkGetCalibratedTimestampsKHR);

    auto uploadCmd = Command{core.device, vk::CommandPoolCreateFlagBits::eTransient};

    auto const asset = getAsset(gltfPath);

    auto sceneIndex = asset.defaultScene;
    auto scene      = buildScene(asset, sceneIndex);

    auto renderer = Renderer{core, presentation, rendererConfig};

    auto ui = ImGuiLayer{
        window.get(),
        core,
        presentation.swapchain.imageFormat,
        rendererConfig.maxFramesInFlight};

    auto const initialExtent         = presentation.swapchain.extent();
    auto const initialViewportAspect = static_cast<float>(initialExtent.width)
                                     / static_cast<float>(initialExtent.height);

    addDefaultCameraInstance(scene, initialViewportAspect);

    auto deviceAsset = DeviceAsset{};
    deviceAsset
        .create(asset, core.device, uploadCmd, core.allocator, core.descriptorHeap);

    auto const mappings = std::vector<KeyMapping>{
        {.key    = {.kind = InputKey::Kind::Keyboard, .code = SDLK_ESCAPE},
         .action = "quit"},
        {.key    = {.kind = InputKey::Kind::Keyboard, .code = SDLK_RIGHTBRACKET},
         .action = "cycle_view_mode"},
        {.key    = {.kind = InputKey::Kind::Keyboard, .code = SDLK_F6},
         .action = "cycle_scene"},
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
                    presentation.swapchain.needRecreate = true;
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

        if (started("cycle_scene") && !asset.scenes.empty()) {
            sceneIndex =
                (sceneIndex + 1) % static_cast<std::uint32_t>(asset.scenes.size());
            scene = buildScene(asset, sceneIndex);

            auto const extent = presentation.swapchain.extent();
            addDefaultCameraInstance(
                scene,
                static_cast<float>(extent.width) / static_cast<float>(extent.height));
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

        auto const view = makeView(scene.activeCameraInstance());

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

    core.device.graphicsQueue.waitIdle();
    presentation.swapchain.waitForLastPresent(core.device);
    TracyVkDestroy(tracyContext);
}
