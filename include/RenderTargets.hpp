#pragma once

#include <vulkan/vulkan_raii.hpp>

#include "vma.hpp"

struct Device;

struct ColorTarget {
    vk::Format          format = vk::Format::eUndefined;
    vma::raii::Image    image  = nullptr;
    vk::raii::ImageView view   = nullptr;

    auto recreate(
        Device&                     device,
        vma::raii::Allocator const& allocator,
        vk::Extent2D                extent,
        vk::Format                  swapchainFormat) -> void;

    [[nodiscard]]
    auto range() const -> vk::ImageSubresourceRange;
};

struct DepthTarget {
    vk::Format          format = vk::Format::eUndefined;
    vma::raii::Image    image  = nullptr;
    vk::raii::ImageView view   = nullptr;
    vk::ImageLayout     layout = vk::ImageLayout::eUndefined;

    auto recreate(
        Device&                     device,
        vma::raii::Allocator const& allocator,
        vk::Extent2D                extent,
        vk::Format                  depthFormat) -> void;

    [[nodiscard]]
    auto range() const -> vk::ImageSubresourceRange;
};

struct RenderTargets {
    ColorTarget sceneColorLdr{};
    DepthTarget mainDepth{};

    RenderTargets(
        Device&                     device,
        vma::raii::Allocator const& allocator,
        vk::Extent2D                extent,
        vk::Format                  swapchainFormat,
        vk::Format                  depthFormat);

    auto recreate(
        Device&                     device,
        vma::raii::Allocator const& allocator,
        vk::Extent2D                extent,
        vk::Format                  swapchainFormat,
        vk::Format                  depthFormat) -> void;
};
