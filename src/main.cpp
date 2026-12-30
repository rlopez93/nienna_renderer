#include "AABB.hpp"
#include "DeviceAsset.hpp"
#include "DeviceEnvironment.hpp"
#include "Environment.hpp"
#include "FrameClock.hpp"
#include "GltfLoader.hpp"
#include "ImGuiLayer.hpp"
#include "InputAction.hpp"
#include "InputState.hpp"
#include "Presentation.hpp"
#include "RenderCore.hpp"
#include "Renderer.hpp"
#include "SceneInstance.hpp"
#include "Utility.hpp"
#include "View.hpp"
#include "Window.hpp"
#include "vulkan/vulkan.hpp"

#include <CLI/CLI.hpp>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_mouse.h>
#include <imgui.h>
#include <tracy/Tracy.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fmt/format.h>
#include <limits>
#include <numbers>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace
{

enum class CameraType : std::uint32_t { Scene, Fly };

constexpr auto kCameraTypeNames = std::array{
    std::pair{std::string_view{"scene"}, CameraType::Scene},
    std::pair{std::string_view{"fly"}, CameraType::Fly},
};

auto cycleCameraType(CameraType& type) -> void
{
    auto const next = (std::to_underlying(type) + 1u) % kCameraTypeNames.size();
    type            = static_cast<CameraType>(next);
}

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
        .translation = instance.translation,
        .rotation    = instance.rotation,
    };
}

auto makeFlyCameraInstances(
    AABB const& bounds,
    float       viewportAspect) -> std::vector<CameraInstance>
{
    auto const projection = PerspectiveProjection{};

    auto const boxHalfSize = 0.5f * (bounds.max - bounds.min);
    auto const boxCenter   = 0.5f * (bounds.min + bounds.max);

    auto const tanHalfFovY = std::tan(0.5f * projection.yfov);
    auto const tanHalfFovX = tanHalfFovY * viewportAspect;

    auto const radius        = glm::length(boxHalfSize);
    auto const idealDistance = std::max(radius / tanHalfFovX, radius / tanHalfFovY);

    auto const yawPitchDegrees = std::array{
        std::pair{0.0f, 0.0f},
        std::pair{270.0f, 0.0f},
        std::pair{90.0f, 0.0f},
        std::pair{0.0f, -90.0f},
        std::pair{0.0f, 90.0f},
        std::pair{180.0f, 0.0f},
    };

    return yawPitchDegrees
         | std::views::transform(
               [projection, boxCenter, idealDistance](
                   std::pair<float, float> const& angles) -> CameraInstance {
                   auto const [yaw, pitch] = angles;

                   auto const yawTurn =
                       glm::angleAxis(glm::radians(yaw), glm::vec3{0.0f, 1.0f, 0.0f});
                   auto const pitchTurn =
                       glm::angleAxis(glm::radians(pitch), glm::vec3{1.0f, 0.0f, 0.0f});
                   auto const rotation = yawTurn * pitchTurn;

                   return {
                       .camera = {.projection = projection},
                       .translation =
                           boxCenter + rotation * glm::vec3{0.0f, 0.0f, idealDistance},
                       .rotation = rotation,
                   };
               })
         | std::ranges::to<std::vector>();
}

// `move` is {right, up, forward} in camera axes, except `up`, which is world up.
// `look` is yaw about world +Y and pitch about the camera's X, in radians; pitch stays
// within ±90°.
auto moveFlyCamera(
    glm::vec3 const& translation,
    glm::quat const& rotation,
    glm::vec3        move,
    glm::vec2        look)
    -> std::tuple<
        glm::vec3,
        glm::quat>
{
    auto const forward = rotation * glm::vec3{0.0f, 0.0f, -1.0f};
    auto const pitch   = std::asin(std::clamp(forward.y, -1.0f, 1.0f));
    auto const limit   = std::numbers::pi_v<float> / 2.0f;

    auto const pitchStep = std::clamp(look.y, -limit - pitch, limit - pitch);
    auto const yawTurn   = glm::angleAxis(look.x, glm::vec3{0.0f, 1.0f, 0.0f});
    auto const pitchTurn = glm::angleAxis(pitchStep, glm::vec3{1.0f, 0.0f, 0.0f});

    // Yaw in the world frame and pitch in the camera's own, so the horizon stays level.
    return {
        translation + rotation * glm::vec3{move.x, 0.0f, -move.z}
            + glm::vec3{0.0f, move.y, 0.0f},
        glm::normalize(yawTurn * rotation * pitchTurn),
    };
}

} // namespace

auto main(
    int   argc,
    char* argv[]) -> int
{
    auto app = CLI::App{"Nienna"};

    auto gltfPath = std::filesystem::path{
        "third_party/glTF-Sample-Assets/Models/Duck/glTF/Duck.gltf"};

    app.add_option("model", gltfPath, "glTF file to load")
        ->check(CLI::ExistingFile)
        ->capture_default_str();

    auto environmentName = std::string{"neutral"};

    app.add_option(
           "--environment",
           environmentName,
           "Environment to light the scene with")
        ->check(CLI::IsMember({"neutral", "field", "doge2"}))
        ->capture_default_str();

    auto backgroundBlur = 0.6f;

    app.add_option(
           "--background-blur",
           backgroundBlur,
           "Blur of the environment behind the scene, from 0 (sharp) to 1")
        ->check(CLI::Range(0.0f, 1.0f))
        ->capture_default_str();

#ifdef NDEBUG
    auto enableValidationLayer = false;
#else
    auto enableValidationLayer = true;
#endif

    auto shaderName = std::string{"mesh_basepass.slang"};

    app.add_option("--shader", shaderName, "supply non-default shader")
        ->capture_default_str();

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

    auto initialCameraType = CameraType::Fly;

    app.add_option(
           "--camera-type",
           initialCameraType,
           "Type of the initial camera (V cycles at runtime)")
        ->transform(CLI::CheckedTransformer(kCameraTypeNames))
        ->capture_default_str();

    auto initialCameraIndex = std::uint32_t{0};

    app.add_option(
           "--camera-index",
           initialCameraIndex,
           "Index of the initial camera (C cycles at runtime)")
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

    auto window = createWindow(windowSize);

    auto core = [enableValidationLayer] -> RenderCore {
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

        auto instanceExtensions = getSurfaceInstanceExtensions();
        instanceExtensions.append_range(
            std::array{
                VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME,
                VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME});

        return {instanceExtensions, deviceExtensions, enableValidationLayer};
    }();

    auto const rendererConfig =
        [&shaderName, viewMode, backgroundBlur] -> RendererConfig {
        // The shaders compiled with this binary's preset, relative to the repo root.
        auto const shaderDirectory = std::filesystem::path{
#if defined(TRACY_ENABLE)
            "build/profile/_autogen"
#elif defined(NDEBUG)
            "build/release/_autogen"
#else
            "build/debug/_autogen"
#endif
        };

        return {
            .shaderDirectory   = shaderDirectory,
            .shaderName        = shaderName,
            .maxFramesInFlight = 2,
            .viewMode          = viewMode,
            .backgroundBlur    = backgroundBlur,
        };
    }();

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

    auto renderer = Renderer{core, presentation, rendererConfig};

    auto ui = ImGuiLayer{
        window.get(),
        core,
        presentation.swapchain.imageFormat,
        rendererConfig.maxFramesInFlight};

    auto const asset = getAsset(gltfPath);

    auto sceneIndex     = asset.defaultScene;
    auto cameraType     = initialCameraType;
    auto cameraIndex    = initialCameraIndex;
    auto cameraInstance = CameraInstance{};
    auto cameraChanged  = true;

    auto deviceAsset = [&asset, &core] -> DeviceAsset {
        auto uploadCmd =
            Command{core.device, vk::CommandPoolCreateFlagBits::eTransient};
        return {asset, core.device, uploadCmd, core.allocator, core.descriptorHeap};
    }();

    auto const deviceEnvironment = [&environmentName, &core] -> DeviceEnvironment {
        auto const environmentDirectory =
            std::filesystem::path{"environments"} / environmentName;

        auto uploadCmd =
            Command{core.device, vk::CommandPoolCreateFlagBits::eTransient};
        return {
            loadEnvironment(environmentDirectory),
            core.device,
            uploadCmd,
            core.allocator,
            core.descriptorHeap};
    }();

    auto const mappings = std::vector<KeyMapping>{
        {.key    = {.kind = InputKey::Kind::Keyboard, .code = SDLK_RIGHTBRACKET},
         .action = "cycle_view_mode"},
        {.key    = {.kind = InputKey::Kind::Keyboard, .code = SDLK_F5},
         .action = "restart_scene"},
        {.key    = {.kind = InputKey::Kind::Keyboard, .code = SDLK_F6},
         .action = "cycle_scene"},
        {.key    = {.kind = InputKey::Kind::Keyboard, .code = SDLK_C},
         .action = "cycle_camera"},
        {.key    = {.kind = InputKey::Kind::Keyboard, .code = SDLK_V},
         .action = "cycle_camera_type"},
        {.key    = {.kind = InputKey::Kind::MouseButton, .code = SDL_BUTTON_LEFT},
         .action = "capture_mouse"},
        {.key    = {.kind = InputKey::Kind::Keyboard, .code = SDLK_ESCAPE},
         .action = "release_mouse"},
        {.key    = {.kind = InputKey::Kind::Keyboard, .code = SDLK_W},
         .action = "move_forward"},
        {.key    = {.kind = InputKey::Kind::Keyboard, .code = SDLK_S},
         .action = "move_forward",
         .scale  = -1.0f},
        {.key    = {.kind = InputKey::Kind::Keyboard, .code = SDLK_D},
         .action = "move_right"},
        {.key    = {.kind = InputKey::Kind::Keyboard, .code = SDLK_A},
         .action = "move_right",
         .scale  = -1.0f},
        {.key    = {.kind = InputKey::Kind::Keyboard, .code = SDLK_E},
         .action = "move_up"},
        {.key    = {.kind = InputKey::Kind::Keyboard, .code = SDLK_Q},
         .action = "move_up",
         .scale  = -1.0f},
    };

    auto input   = InputState{};
    auto actions = ActionState{};

    auto       running         = true;
    auto       totalFrameCount = std::uint64_t{0};
    auto const startTime       = std::chrono::steady_clock::now();
    auto       frameClock      = FrameClock{};
    auto       accFrameTime    = 0.0f;
    auto       animationTime   = 0.0f;
    auto       accFrameCount   = std::uint64_t{0};
    auto       fps             = std::optional<double>{};

    while (running) {
        if (exitAfterFrames && totalFrameCount == *exitAfterFrames) {
            break;
        }

        auto const dt = frameClock.stepSeconds();
        accFrameTime += dt;
        animationTime += dt;

        {
            ZoneScopedN("events");

            input.beginFrame();

            auto e = SDL_Event{};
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

        if (actions.started("capture_mouse")) {
            SDL_SetWindowRelativeMouseMode(window.get(), true);
        }

        if (actions.started("release_mouse")) {
            SDL_SetWindowRelativeMouseMode(window.get(), false);
        }

        if (actions.started("cycle_view_mode")) {
            renderer.cycleViewMode();
        }

        {
            auto const sceneCycled =
                asset.scenes.size() > 1 && actions.started("cycle_scene");

            auto const sceneRestarted = actions.started("restart_scene");

            if (sceneCycled || sceneRestarted) {
                cameraType    = initialCameraType;
                cameraIndex   = initialCameraIndex;
                cameraChanged = true;
                animationTime = 0.0f;
            }

            if (sceneCycled) {
                sceneIndex =
                    (sceneIndex + 1) % static_cast<std::uint32_t>(asset.scenes.size());
            }
        }

        auto const sceneInstance =
            [&asset, animationTime, sceneIndex] -> SceneInstance {
            ZoneScopedN("update");

            auto nodeAnimationStates =
                asset.nodes
                | std::views::transform([](Node const& node) -> NodeAnimationState {
                      return {
                          .translation = node.translation,
                          .rotation    = node.rotation,
                          .scale       = node.scale,
                          .weights     = node.weights,
                      };
                  })
                | std::ranges::to<std::vector>();

            for (auto const& animation : asset.animations) {
                auto const looped = animation.duration > 0.0f
                                      ? std::fmod(animationTime, animation.duration)
                                      : 0.0f;

                animation.sample(looped, nodeAnimationStates);
            }

            return instantiateScene(asset, sceneIndex, nodeAnimationStates);
        }();

        {
            auto const extent = presentation.swapchain.extent();
            auto const aspect =
                static_cast<float>(extent.width) / static_cast<float>(extent.height);

            auto const flyCameraInstances =
                makeFlyCameraInstances(sceneInstance.bounds, aspect);

            auto const getCameraInstances =
                [&sceneInstance, &flyCameraInstances](
                    CameraType const type) -> std::vector<CameraInstance> const& {
                switch (type) {
                case CameraType::Scene:
                    return sceneInstance.cameraInstances;
                case CameraType::Fly:
                    return flyCameraInstances;
                }

                throw std::runtime_error{"unknown camera type"};
            };

            if (actions.started("cycle_camera_type")) {
                for ([[maybe_unused]]
                     auto const& name : kCameraTypeNames) {
                    cycleCameraType(cameraType);

                    if (!getCameraInstances(cameraType).empty()) {
                        break;
                    }
                }

                cameraIndex   = 0;
                cameraChanged = true;
            }

            auto const& cameraInstances = getCameraInstances(cameraType);

            if (cameraIndex >= cameraInstances.size()) {
                throw std::runtime_error{fmt::format(
                    "camera index {} does not exist: the scene has {} cameras of this "
                    "type",
                    cameraIndex,
                    cameraInstances.size())};
            }

            if (actions.started("cycle_camera")) {
                cameraIndex   = (cameraIndex + 1)
                              % static_cast<std::uint32_t>(cameraInstances.size());
                cameraChanged = true;
            }

            if (cameraChanged || cameraType == CameraType::Scene) {
                cameraInstance = cameraInstances[cameraIndex];
                cameraChanged  = false;
            }
        }

        switch (cameraType) {
        case CameraType::Scene:
            break;
        case CameraType::Fly: {
            // One scene diagonal per second, so models of any size take the same time
            // to cross.
            auto const speed =
                glm::length(sceneInstance.bounds.max - sceneInstance.bounds.min) * dt;
            auto const move =
                glm::vec3{
                    actions.axis("move_right"),
                    actions.axis("move_up"),
                    actions.axis("move_forward")}
                * speed;

            auto const lookSensitivity = glm::radians(0.2f);
            auto const look            = SDL_GetWindowRelativeMouseMode(window.get())
                                           ? -input.mouse.delta * lookSensitivity
                                           : glm::vec2{0.0f};

            std::tie(cameraInstance.translation, cameraInstance.rotation) =
                moveFlyCamera(
                    cameraInstance.translation,
                    cameraInstance.rotation,
                    move,
                    look);
            break;
        }
        }

        if (!renderer.beginFrame()) {
            continue;
        }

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

        renderer.render(
            makeView(cameraInstance),
            sceneInstance,
            deviceAsset,
            deviceEnvironment);

        if (showUi) {
            renderer.recordUi(ui);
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
}
