#pragma once

#include <cstdint>
#include <vector>

#include <vulkan/vulkan_raii.hpp>

#include "Allocator.hpp"
#include "Command.hpp"
#include "Device.hpp"

// Per-frame resources; a frame's set is reused only after the timeline shows it done.
class FrameContext
{
  public:
    FrameContext(
        Device&          device,
        Allocator const& allocator,
        uint32_t         maxFramesInFlight);

    [[nodiscard]]
    auto currentFrameSlot() const -> uint32_t;
    auto maxFrames() const -> uint32_t;

    auto advance() -> void;

    auto cmd() -> vk::raii::CommandBuffer&;
    auto cmdPool() -> vk::raii::CommandPool&;

    [[nodiscard]]
    auto timelineValue() const -> uint64_t const&;
    auto timelineValue() -> uint64_t&;

    [[nodiscard]]
    auto timelineSemaphore() const -> vk::Semaphore;

    // Indexed by frame slot; capacities count elements.
    std::vector<vma::raii::Buffer> frameUBO;
    std::vector<vma::raii::Buffer> meshInstancesSSBO;
    std::vector<uint32_t>          meshInstancesCapacity;

    auto reserveMeshInstances(uint32_t meshInstanceCount) -> void;

  private:
    static auto createTimelineSemaphore(
        Device&  device,
        uint32_t maxFramesInFlight) -> vk::raii::Semaphore;

    Allocator const& allocator;

    uint32_t frameSlot         = 0;
    uint32_t maxFramesInFlight = 0;

    vk::raii::Semaphore timelineSemaphoreHandle;

    std::vector<uint64_t> timelineValues;

    std::vector<Command> commands;
};
