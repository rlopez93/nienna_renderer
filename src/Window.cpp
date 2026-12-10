#include "Window.hpp"

#include <SDL3/SDL_init.h>
#include <SDL3/SDL_vulkan.h>
#include <fmt/base.h>
#include <fmt/format.h>

#include <stdexcept>

void WindowDeleter::operator()(SDL_Window* window) const
{
    SDL_DestroyWindow(window);
}

auto createWindow(
    std::array<
        int,
        2> extent) -> Window
{

#define SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS 1

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        throw std::runtime_error{fmt::format("SDL_Init Error: {}\n", SDL_GetError())};
    }

    if (!SDL_Vulkan_LoadLibrary(nullptr)) {
        throw std::runtime_error{
            fmt::format("SDL_Vulkan_LoadLibrary Error: {}\n", SDL_GetError())};
    }

    auto window = SDL_CreateWindow(
        "Vulkan + SDL3",
        extent[0],
        extent[1],
        SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
    if (!window) {
        throw std::runtime_error{
            fmt::format("SDL_CreateWindow Error: {}\n", SDL_GetError())};
    }

    return Window{window};
}

auto getFramebufferExtent(SDL_Window* window) -> vk::Extent2D
{
    int width  = 0;
    int height = 0;
    SDL_GetWindowSizeInPixels(window, &width, &height);

    if (width <= 0 || height <= 0) {
        return {.width = 0u, .height = 0u};
    }

    return {
        .width  = static_cast<uint32_t>(width),
        .height = static_cast<uint32_t>(height)};
}

auto getSurfaceInstanceExtensions() -> std::vector<char const*>
{
    auto       count      = Uint32{0};
    auto const extensions = SDL_Vulkan_GetInstanceExtensions(&count);

    if (!extensions) {
        throw std::runtime_error{
            fmt::format("SDL_Vulkan_GetInstanceExtensions failed: {}", SDL_GetError())};
    }

    return std::vector<char const*>(extensions, extensions + count);
}
