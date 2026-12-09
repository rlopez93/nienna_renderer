#include "Command.hpp"
Command::Command(
    Device&                    device,
    vk::CommandPoolCreateFlags poolFlags)
    : pool{
          device.handle,
          vk::CommandPoolCreateInfo{
              .flags = poolFlags | vk::CommandPoolCreateFlagBits::eResetCommandBuffer,
              .queueFamilyIndex = device.graphicsQueueFamily}},
      buffer{std::move(
          vk::raii::CommandBuffers{
              device.handle,
              vk::CommandBufferAllocateInfo{
                  .commandPool        = pool,
                  .level              = vk::CommandBufferLevel::ePrimary,
                  .commandBufferCount = 1}}
              .front())}
{
}
auto Command::begin() -> void
{
    pool.reset();
    buffer.begin({});
}
auto Command::end() -> void
{
    buffer.end();
}
auto Command::beginSingleTime() -> void
{
    buffer.begin(
        vk::CommandBufferBeginInfo{
            .flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
}
auto Command::endSingleTime(Device& device) -> void
{
    buffer.end();

    auto fenceCreateInfo         = vk::FenceCreateInfo{};
    auto fence                   = vk::raii::Fence{device.handle, fenceCreateInfo};
    auto commandBufferSubmitInfo = vk::CommandBufferSubmitInfo{.commandBuffer = buffer};

    device.graphicsQueue.submit2(
        vk::SubmitInfo2{}.setCommandBufferInfos(commandBufferSubmitInfo),
        fence);
    [[maybe_unused]]
    auto const result =
        device.handle.waitForFences(*fence, true, std::numeric_limits<uint64_t>::max());

    assert(result == vk::Result::eSuccess);
}
