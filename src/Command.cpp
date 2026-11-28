#include "Command.hpp"
Command::Command(
    Device&                    device,
    vk::CommandPoolCreateFlags poolFlags)
    : pool{
          device.handle,
          vk::CommandPoolCreateInfo{}
              .setFlags(poolFlags | vk::CommandPoolCreateFlagBits::eResetCommandBuffer)
              .setQueueFamilyIndex(device.queueFamilyIndices.graphicsIndex)},
      buffer{std::move(
          vk::raii::CommandBuffers{
              device.handle,
              vk::CommandBufferAllocateInfo{}
                  .setCommandPool(pool)
                  .setLevel(vk::CommandBufferLevel::ePrimary)
                  .setCommandBufferCount(1)}
              .front())}
{
}
auto Command::beginSingleTime() -> void
{
    buffer.begin(
        vk::CommandBufferBeginInfo{}.setFlags(
            vk::CommandBufferUsageFlagBits::eOneTimeSubmit));
}
auto Command::endSingleTime(Device& device) -> void
{
    buffer.end();

    auto fenceCreateInfo = vk::FenceCreateInfo{};
    auto fence           = vk::raii::Fence{device.handle, fenceCreateInfo};
    auto commandBufferSubmitInfo =
        vk::CommandBufferSubmitInfo{}.setCommandBuffer(buffer);

    device.graphicsQueue.submit2(
        vk::SubmitInfo2{}.setCommandBufferInfos(commandBufferSubmitInfo),
        fence);
    auto result =
        device.handle.waitForFences(*fence, true, std::numeric_limits<uint64_t>::max());

    assert(result == vk::Result::eSuccess);
}
