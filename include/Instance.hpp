#pragma once

#include <vulkan/vulkan_raii.hpp>

#include <vector>

struct Instance {

    static constexpr auto kValidationLayerName = "VK_LAYER_KHRONOS_validation";

    Instance(
        std::vector<char const*> const& requiredExtensions,
        bool                            enableValidationLayer);

    // Precondition of Instance(true); without it, vkCreateInstance fails with
    // VK_ERROR_LAYER_NOT_PRESENT.
    static auto isValidationLayerAvailable() -> bool;

    static auto createInstance(
        vk::raii::Context const&        context,
        std::vector<char const*> const& requiredExtensions,
        bool                            enableValidationLayer) -> vk::raii::Instance;
    static auto createDebugUtilsMessenger(vk::raii::Instance const& instance)
        -> vk::raii::DebugUtilsMessengerEXT;

    vk::raii::Context                context;
    vk::raii::Instance               handle;
    vk::raii::DebugUtilsMessengerEXT debugUtils;
};
