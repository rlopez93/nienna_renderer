#pragma once

#include <vulkan/vulkan_raii.hpp>

#include "UniqueImage.hpp"
#include "vma.hpp"

struct Device;

struct ColorTarget {
    vk::Format          format = vk::Format::eUndefined;
    UniqueImage         image{};
    vk::raii::ImageView view = nullptr;

    auto recreate(
        Device&      device,
        VmaAllocator allocator,
        vk::Extent2D extent,
        vk::Format   swapchainFormat) -> void;

    [[nodiscard]]
    auto range() const -> vk::ImageSubresourceRange;
};

struct DepthTarget {
    vk::Format          format = vk::Format::eUndefined;
    UniqueImage         image{};
    vk::raii::ImageView view   = nullptr;
    vk::ImageLayout     layout = vk::ImageLayout::eUndefined;

    auto recreate(
        Device&      device,
        VmaAllocator allocator,
        vk::Extent2D extent,
        vk::Format   depthFormat) -> void;

    [[nodiscard]]
    auto range() const -> vk::ImageSubresourceRange;
};

struct RenderTargets {
    VmaAllocator allocator;
    ColorTarget  sceneColorLdr{};
    DepthTarget  mainDepth{};
    vk::Extent2D extent{};

    RenderTargets(
        Device&      device,
        VmaAllocator vma,
        vk::Extent2D extent_,
        vk::Format   swapchainFormat,
        vk::Format   depthFormat);

    auto recreate(
        Device&      device,
        vk::Extent2D extent_,
        vk::Format   swapchainFormat,
        vk::Format   depthFormat) -> void;
};
