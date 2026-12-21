#pragma once

#include <memory>
#include <type_traits>
#include <variant>
#include <vector>

#include <vulkan/vulkan_raii.hpp>

#include <tracy/TracyVulkan.hpp>

#include "Command.hpp"
#include "ForwardRenderer.hpp"
#include "FrameGeometry.hpp"
#include "FrameRing.hpp"
#include "FrameSlotBuffer.hpp"
#include "NullRenderer.hpp"
#include "RendererConfig.hpp"
#include "ViewMode.hpp"

struct DeviceAsset;
struct ImGuiLayer;
struct Presentation;
struct RenderCore;
struct SceneInstance;
struct View;

// Owns the frame, its FrameGeometry and its scene renderer; never sees the Asset.
struct Renderer {
    Renderer(
        RenderCore&           core,
        Presentation&         presentation,
        RendererConfig const& config);

    // false: skip this frame (swapchain acquire failed, e.g. out of date)
    [[nodiscard]]
    auto beginFrame() -> bool;

    auto render(
        View const&          view,
        SceneInstance const& sceneInstance,
        DeviceAsset const&   deviceAsset) -> void;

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

    // Renderer's per-slot command buffer and per-frame buffers; a scene renderer's
    // per-slot data stays in that renderer.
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

    FrameGeometry frameGeometry;

    std::variant<ForwardRenderer, NullRenderer> sceneRenderer;

    auto frame() -> FrameResources&;
    auto submit() -> void;
};
