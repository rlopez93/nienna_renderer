#pragma once

#include <memory>
#include <type_traits>
#include <vector>

#include <vulkan/vulkan_raii.hpp>

#include <tracy/TracyVulkan.hpp>

#include "BrdfTable.hpp"
#include "Command.hpp"
#include "FrameGeometry.hpp"
#include "FrameRing.hpp"
#include "FrameSlotBuffer.hpp"
#include "RenderDraw.hpp"
#include "RenderTarget.hpp"
#include "RendererConfig.hpp"
#include "Shader.hpp"
#include "ShaderInterfaceTypes.hpp"
#include "ViewMode.hpp"

struct DeviceAsset;
struct DeviceEnvironment;
struct ImGuiLayer;
struct Presentation;
struct RenderCore;
struct SceneInstance;
struct View;

// Owns the frame and draws a View of a SceneInstance into the swapchain image; never
// sees the Asset.
struct Renderer {
    Renderer(
        RenderCore&           core,
        Presentation&         presentation,
        RendererConfig const& config);

    // false: skip this frame (swapchain acquire failed, e.g. out of date)
    [[nodiscard]]
    auto beginFrame() -> bool;

    auto render(
        View const&              view,
        SceneInstance const&     sceneInstance,
        DeviceAsset const&       deviceAsset,
        DeviceEnvironment const& deviceEnvironment) -> void;

    auto recordUi(ImGuiLayer& ui) -> void;

    auto endFrame() -> void;

    void cycleViewMode();

  private:
    RenderCore&   core;
    Presentation& presentation;

    struct TracyContextDeleter {
        auto operator()([[maybe_unused]] TracyVkCtx context) const -> void
        {
            TracyVkDestroy(context);
        }
    };

    std::unique_ptr<std::remove_pointer_t<TracyVkCtx>, TracyContextDeleter>
        tracyContext;

    struct FrameResources {
        FrameResources(
            Device&    device,
            Allocator& allocator)
            : command{
                  device,
                  vk::CommandPoolCreateFlags{}},
              frameUniforms{
                  device,
                  allocator},
              meshInstances{
                  device,
                  allocator},
              lightInstances{
                  device,
                  allocator}
        {
        }

        Command                            command;
        FrameSlotBuffer<FrameUniforms>     frameUniforms;
        FrameSlotBuffer<MeshInstanceData>  meshInstances;
        FrameSlotBuffer<LightInstanceData> lightInstances;

        auto cmd() -> vk::raii::CommandBuffer&
        {
            return command.buffer;
        }

        auto begin() -> void
        {
            command.begin();
        }

        auto end() -> void
        {
            command.end();
        }
    };

    FrameRing ring;

    // Indexed by frame slot; reused only after beginFrame waits on the ring.
    std::vector<FrameResources> frames;

    ViewMode viewMode = ViewMode::Shaded;

    float backgroundBlur = 0.0f;

    FrameGeometry frameGeometry;

    BrdfTable brdfTable;

    Shaders      shaders;
    Shaders      backgroundShaders;
    RenderTarget color;
    RenderTarget depth;

    auto frame() -> FrameResources&;

    auto recordDraw(
        RenderDraw const& renderDraw,
        PushData          pushData) -> void;

    auto submit() -> void;
};
