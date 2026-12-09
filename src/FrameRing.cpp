#include "FrameRing.hpp"

#include <limits>
#include <ranges>
#include <stdexcept>

namespace
{

auto createTimelineSemaphore(
    Device&       device,
    std::uint32_t maxFramesInFlight) -> vk::raii::Semaphore
{
    if (maxFramesInFlight == 0u) {
        throw std::invalid_argument{"maxFramesInFlight must be >= 1"};
    }

    auto const timelineInfo = vk::SemaphoreTypeCreateInfo{
        .semaphoreType = vk::SemaphoreType::eTimeline,
        .initialValue  = maxFramesInFlight - 1u};

    return vk::raii::Semaphore{
        device.handle,
        vk::SemaphoreCreateInfo{.pNext = &timelineInfo}};
}

} // namespace

FrameRing::FrameRing(
    Device&       device,
    std::uint32_t maxFrames)
    : maxFramesInFlight{maxFrames},
      timelineSemaphore{createTimelineSemaphore(
          device,
          maxFrames)}
{
    timelineValues.reserve(maxFrames);
    for (auto const i : std::views::iota(0u, maxFrames)) {
        timelineValues.push_back(i);
    }
}

auto FrameRing::slot() const -> std::uint32_t
{
    return frameSlot;
}

auto FrameRing::waitUntilFree(Device const& device) const -> void
{
    [[maybe_unused]]
    auto const result = device.handle.waitSemaphores(
        vk::SemaphoreWaitInfo{}
            .setSemaphores(*timelineSemaphore)
            .setValues(timelineValues[frameSlot]),
        std::numeric_limits<std::uint64_t>::max());
}

auto FrameRing::signalInfo() const -> vk::SemaphoreSubmitInfo
{
    return vk::SemaphoreSubmitInfo{
        .semaphore = timelineSemaphore,
        .value     = timelineValues[frameSlot] + maxFramesInFlight,
        .stageMask = vk::PipelineStageFlagBits2::eAllCommands};
}

auto FrameRing::advance() -> void
{
    timelineValues[frameSlot] += maxFramesInFlight;
    frameSlot = (frameSlot + 1u) % maxFramesInFlight;
}
