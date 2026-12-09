#pragma once

#include <cstddef>
#include <span>

#include <vulkan/vulkan_raii.hpp>

#include "vma.hpp"

struct Allocator;
struct Device;

struct UploadRange {
    vk::DeviceAddress address = 0u;
    vk::DeviceSize    offset  = 0u;
};

// Host-written bytes the GPU reads this frame; one per frame slot.
class UploadBuffer
{
  public:
    static constexpr auto kAlignment = vk::DeviceSize{16u};

    // Rewinds to 0; may replace the buffer, so call before the frame's first upload.
    auto reserve(
        Device const&    device,
        Allocator const& allocator,
        vk::DeviceSize   bytes) -> void;

    auto upload(std::span<std::byte const> bytes) -> UploadRange;

    [[nodiscard]]
    auto buffer() const -> vk::Buffer;

  private:
    vma::raii::Buffer handle   = nullptr;
    vk::DeviceSize    capacity = 0u;
    vk::DeviceSize    offset   = 0u;
    vk::DeviceAddress address  = 0u;
};
