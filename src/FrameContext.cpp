#include "FrameContext.hpp"
#include "ShaderInterfaceTypes.hpp"

#include <bit>
#include <numeric>
#include <ranges>

namespace
{

auto createMeshInstancesSSBO(
    Allocator const& allocator,
    uint32_t         capacity) -> vma::raii::Buffer
{
    return allocator.createBuffer(
        static_cast<vk::DeviceSize>(sizeof(MeshInstanceData))
            * static_cast<vk::DeviceSize>(capacity),
        vk::BufferUsageFlagBits2::eTransferDst,
        vma::MemoryUsage::eAuto,
        vma::AllocationCreateFlagBits::eHostAccessSequentialWrite
            | vma::AllocationCreateFlagBits::eMapped);
}

} // namespace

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
    Device&          device,
    Allocator const& allocator_,
    uint32_t         maxFrames)
    : allocator{allocator_},
      frameIndex(0),
      maxFramesInFlight(maxFrames),
      timelineSemaphoreHandle{createTimelineSemaphore(
          device,
          maxFrames)}
{
    if (maxFrames == 0) {
        throw std::invalid_argument("maxFramesInFlight must be >= 1");
    }

    commands.reserve(maxFramesInFlight);
    frameUBO.reserve(maxFramesInFlight);
    meshInstancesSSBO.reserve(maxFramesInFlight);
    for (auto const _ : std::views::iota(0u, maxFramesInFlight)) {
        commands.emplace_back(
            device,
            vk::CommandPoolCreateFlagBits::eResetCommandBuffer); // TODO : Why?
        frameUBO.emplace_back(allocator.createBuffer(
            sizeof(FrameUniforms),
            vk::BufferUsageFlagBits2::eTransferDst,
            vma::MemoryUsage::eAuto,
            vma::AllocationCreateFlagBits::eHostAccessSequentialWrite
                | vma::AllocationCreateFlagBits::eMapped));
        meshInstancesSSBO.push_back(createMeshInstancesSSBO(allocator, 1u));
    }

    meshInstancesCapacity.assign(maxFramesInFlight, 1u);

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

auto FrameContext::reserveMeshInstances(uint32_t meshInstanceCount) -> void
{
    if (meshInstanceCount <= meshInstancesCapacity[frameIndex]) {
        return;
    }

    auto const capacity = std::bit_ceil(meshInstanceCount);

    meshInstancesSSBO[frameIndex]     = createMeshInstancesSSBO(allocator, capacity);
    meshInstancesCapacity[frameIndex] = capacity;
}
