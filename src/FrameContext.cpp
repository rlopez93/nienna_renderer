#include "FrameContext.hpp"
#include "ShaderInterfaceTypes.hpp"

#include <numeric>

auto FrameContext::createTimelineSemaphore(
    Device&  device,
    uint32_t maxFramesInFlight) -> vk::raii::Semaphore
{
    auto const timelineInfo = vk::SemaphoreTypeCreateInfo{
        .semaphoreType = vk::SemaphoreType::eTimeline,
        .initialValue  = maxFramesInFlight - 1};

    return vk::raii::Semaphore{
        device.handle,
        vk::SemaphoreCreateInfo{.pNext = &timelineInfo}};
}

FrameContext::FrameContext(
    Device&  device,
    uint32_t maxFrames)
    : frameIndex(0),
      maxFramesInFlight(maxFrames),
      timelineSemaphoreHandle{createTimelineSemaphore(
          device,
          maxFrames)}
{
    if (maxFrames == 0) {
        throw std::invalid_argument("maxFramesInFlight must be >= 1");
    }

    commands.reserve(maxFramesInFlight);
    imageAvailableSemaphores.reserve(maxFramesInFlight);
    presentFences.reserve(maxFramesInFlight);
    for (uint32_t i = 0; i < maxFramesInFlight; ++i) {
        commands.emplace_back(
            device,
            vk::CommandPoolCreateFlagBits::eResetCommandBuffer); // TODO : Why?
        // Binary semaphores per frame
        imageAvailableSemaphores.emplace_back(device.handle, vk::SemaphoreCreateInfo{});
        presentFences.emplace_back(
            device.handle,
            vk::FenceCreateInfo{.flags = vk::FenceCreateFlagBits::eSignaled});
    }

    timelineValues.resize(maxFramesInFlight);
    std::iota(timelineValues.begin(), timelineValues.end(), 0u);
}

auto FrameContext::current() const -> uint32_t
{
    return frameIndex;
}

auto FrameContext::maxFrames() const -> uint32_t
{
    return maxFramesInFlight;
}
auto FrameContext::advance() -> void
{
    frameIndex = (frameIndex + 1) % maxFramesInFlight;
}

auto FrameContext::cmd() -> vk::raii::CommandBuffer&
{
    return commands[frameIndex].buffer;
}

auto FrameContext::cmdPool() -> vk::raii::CommandPool&
{
    return commands[frameIndex].pool;
}

auto FrameContext::timelineValue() const -> uint64_t const&
{
    return timelineValues[frameIndex];
}

auto FrameContext::timelineValue() -> uint64_t&
{
    return timelineValues[frameIndex];
}

auto FrameContext::timelineSemaphore() const -> vk::Semaphore
{
    return *timelineSemaphoreHandle;
}

auto FrameContext::imageAvailableSemaphore() const -> vk::Semaphore
{
    return *imageAvailableSemaphores[frameIndex];
}

auto FrameContext::presentFence() const -> vk::Fence
{
    return *presentFences[frameIndex];
}

auto FrameContext::initializePerFrameUniformBuffers(
    Allocator& allocator,
    uint32_t   meshInstanceCount) -> void
{
    frameUBO.clear();
    meshInstancesSSBO.clear();

    frameUBO.reserve(maxFramesInFlight);
    meshInstancesSSBO.reserve(maxFramesInFlight);

    auto const elemCount         = (meshInstanceCount == 0u) ? 1u : meshInstanceCount;
    auto const frameBytes        = static_cast<vk::DeviceSize>(sizeof(FrameUniforms));
    auto const meshInstanceBytes = static_cast<vk::DeviceSize>(sizeof(MeshInstanceData))
                                 * static_cast<vk::DeviceSize>(elemCount);

    for (uint32_t i = 0u; i < maxFramesInFlight; ++i) {
        frameUBO.emplace_back(allocator.createBuffer(
            frameBytes,
            vk::BufferUsageFlagBits2::eTransferDst,
            vma::MemoryUsage::eAuto,
            vma::AllocationCreateFlagBits::eHostAccessSequentialWrite
                | vma::AllocationCreateFlagBits::eMapped));

        meshInstancesSSBO.emplace_back(allocator.createBuffer(
            meshInstanceBytes,
            vk::BufferUsageFlagBits2::eTransferDst,
            vma::MemoryUsage::eAuto,
            vma::AllocationCreateFlagBits::eHostAccessSequentialWrite
                | vma::AllocationCreateFlagBits::eMapped));
    }
}
