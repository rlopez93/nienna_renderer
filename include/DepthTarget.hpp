#pragma once

#include <vulkan/vulkan_raii.hpp>

#include "vma.hpp"

struct Device;

struct DepthTarget {
    vk::Format          format = vk::Format::eUndefined;
    vma::raii::Image    image  = nullptr;
    vk::raii::ImageView view   = nullptr;

    auto recreate(
        Device&                     device,
        vma::raii::Allocator const& allocator,
        vk::Extent2D                extent,
        vk::Format                  depthFormat) -> void;

    [[nodiscard]]
    auto range() const -> vk::ImageSubresourceRange;
};
