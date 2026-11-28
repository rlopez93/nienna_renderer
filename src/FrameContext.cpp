#include "FrameContext.hpp"
#include "ShaderInterfaceTypes.hpp"

#include <numeric>

auto FrameContext::createTimelineSemaphore(
    Device&  device,
    uint32_t maxFramesInFlight) -> vk::raii::Semaphore
{
    auto const timelineInfo = vk::SemaphoreTypeCreateInfo{}
                                  .setSemaphoreType(vk::SemaphoreType::eTimeline)
                                  .setInitialValue(maxFramesInFlight - 1);

    return vk::raii::Semaphore{
        device.handle,
        vk::SemaphoreCreateInfo{}.setPNext(&timelineInfo)};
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
    for (uint32_t i = 0; i < maxFramesInFlight; ++i) {
        commands.emplace_back(
            device,
            vk::CommandPoolCreateFlagBits::eResetCommandBuffer); // TODO : Why?
        // Binary semaphores per frame
        imageAvailableSemaphores.emplace_back(device.handle, vk::SemaphoreCreateInfo{});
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

auto FrameContext::currentDescriptorSet() const -> vk::DescriptorSet
{
    return *descriptorSets[frameIndex];
}

auto FrameContext::initializePerFrameUniformBuffers(
    Allocator& allocator,
    uint32_t   nodeInstanceCount) -> void
{
    frameUBO.clear();
    nodeInstancesSSBO.clear();

    frameUBO.reserve(maxFramesInFlight);
    nodeInstancesSSBO.reserve(maxFramesInFlight);

    auto const elemCount         = (nodeInstanceCount == 0u) ? 1u : nodeInstanceCount;
    auto const frameBytes        = static_cast<vk::DeviceSize>(sizeof(FrameUniforms));
    auto const nodeInstanceBytes = static_cast<vk::DeviceSize>(sizeof(NodeInstanceData))
                                 * static_cast<vk::DeviceSize>(elemCount);

    for (uint32_t i = 0u; i < maxFramesInFlight; ++i) {
        frameUBO.emplace_back(allocator.createBuffer(
            frameBytes,
            vk::BufferUsageFlagBits2::eUniformBuffer
                | vk::BufferUsageFlagBits2::eTransferDst,
            vma::MemoryUsage::eAuto,
            vma::AllocationCreateFlagBits::eHostAccessSequentialWrite
                | vma::AllocationCreateFlagBits::eMapped));

        nodeInstancesSSBO.emplace_back(allocator.createBuffer(
            nodeInstanceBytes,
            vk::BufferUsageFlagBits2::eStorageBuffer
                | vk::BufferUsageFlagBits2::eTransferDst,
            vma::MemoryUsage::eAuto,
            vma::AllocationCreateFlagBits::eHostAccessSequentialWrite
                | vma::AllocationCreateFlagBits::eMapped));
    }
}
