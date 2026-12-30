#pragma once

#include <vulkan/vulkan_raii.hpp>

#include "vma.hpp"

struct Allocator;
struct Device;

class RenderTarget
{
  public:
    RenderTarget(
        Device const&           device,
        Allocator const&        allocator,
        vk::Extent2D            extent,
        vk::Format              format,
        vk::ImageUsageFlags     usage,
        vk::SampleCountFlagBits sampleCount);

    // Discards the contents; call only when the GPU is done with the image.
    auto recreate(vk::Extent2D extent) -> void;

    [[nodiscard]]
    auto image() const -> vk::Image;

    [[nodiscard]]
    auto view() const -> vk::ImageView;

    [[nodiscard]]
    auto range() const -> vk::ImageSubresourceRange;

    [[nodiscard]]
    auto sampleCount() const -> vk::SampleCountFlagBits;

  private:
    Device const&    device;
    Allocator const& allocator;

    vk::Format                format;
    vk::ImageUsageFlags       usage;
    vk::SampleCountFlagBits   samples;
    vk::ImageSubresourceRange subresourceRange;

    vma::raii::Image    handle    = nullptr;
    vk::raii::ImageView imageView = nullptr;
};
