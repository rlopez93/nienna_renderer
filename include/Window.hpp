#pragma once

#include <vulkan/vulkan.hpp>

#include <SDL3/SDL_video.h>

#include <memory>
#include <vector>

struct WindowDeleter {
    void operator()(SDL_Window* window) const;
};

using Window = std::unique_ptr<SDL_Window, WindowDeleter>;

auto createWindow(
    std::array<
        int,
        2> extent) -> Window;

auto getFramebufferExtent(SDL_Window* window) -> vk::Extent2D;

auto getSurfaceInstanceExtensions() -> std::vector<char const*>;
