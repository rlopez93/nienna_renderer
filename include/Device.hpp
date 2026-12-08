#pragma once

#include <cstdint>
#include <vector>

#include <vulkan/vulkan_raii.hpp>

#include "PhysicalDevice.hpp"

struct Device {
    Device(
        PhysicalDevice const&           physicalDevice,
        std::vector<char const*> const& requiredExtensions);

    static auto createDevice(
        PhysicalDevice const&           physicalDevice,
        std::uint32_t                   graphicsQueueFamily,
        std::vector<char const*> const& requiredExtensions) -> vk::raii::Device;

    auto printFaultReports() const -> void;

    std::uint32_t    graphicsQueueFamily;
    vk::raii::Device handle;
    vk::raii::Queue  graphicsQueue;
};
