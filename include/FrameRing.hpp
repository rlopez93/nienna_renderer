#pragma once

#include <cstdint>
#include <vector>

#include <vulkan/vulkan_raii.hpp>

#include "Device.hpp"

// Frames-in-flight pacing: which slot this frame uses and when the GPU has released it;
// holds no per-slot resources.
class FrameRing
{
  public:
    FrameRing(
        Device&       device,
        std::uint32_t maxFramesInFlight);

    [[nodiscard]]
    auto slot() const -> std::uint32_t;

    // Blocks until the last frame that used this slot has finished on the GPU.
    auto waitUntilFree(Device const& device) const -> void;

    [[nodiscard]]
    auto signalInfo() const -> vk::SemaphoreSubmitInfo;

    auto advance() -> void;

  private:
    std::uint32_t frameSlot         = 0u;
    std::uint32_t maxFramesInFlight = 0u;

    vk::raii::Semaphore timelineSemaphore;

    std::vector<std::uint64_t> timelineValues;
};
