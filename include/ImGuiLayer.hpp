#pragma once

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_video.h>
#include <vulkan/vulkan_raii.hpp>

#include <cstdint>

struct RenderCore;

struct ImGuiLayer {
    ImGuiLayer(
        SDL_Window*   window,
        RenderCore&   core,
        vk::Format    colorFormat,
        std::uint32_t framesInFlight);
    ~ImGuiLayer();

    [[nodiscard]]
    auto processEvent(SDL_Event const& event) -> bool;

    auto beginFrame() -> void;

    auto record(vk::raii::CommandBuffer& cmd) -> void;
};
