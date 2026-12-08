#pragma once

#include <cstdint>
#include <vector>

#include <vulkan/vulkan_raii.hpp>

#include "Surface.hpp"
#include "Swapchain.hpp"
#include "Window.hpp"

struct RenderCore;

// Gets frames onto the window; the only part of the renderer that knows one exists.
struct Presentation {
    Presentation(
        RenderCore&   core,
        Window&       window,
        std::uint32_t framesInFlight);

    [[nodiscard]]
    auto imageAvailableSemaphore(std::uint32_t frameSlot) const -> vk::Semaphore;

    auto present(std::uint32_t frameSlot) -> void;

    auto recreateSwapchain() -> void;

    RenderCore& core;
    Window&     window;
    Surface     surface;
    Swapchain   swapchain;

    std::vector<vk::raii::Semaphore> imageAvailableSemaphores;
    std::vector<vk::raii::Fence>     presentFences;
};
