#include "Presentation.hpp"

#include "RenderCore.hpp"
#include "Utility.hpp"

#include <tracy/Tracy.hpp>

#include <limits>
#include <ranges>

Presentation::Presentation(
    RenderCore&   core_,
    Window&       window_,
    std::uint32_t framesInFlight)
    : core{core_},
      window{window_},
      surface{
          core.instance,
          window},
      swapchain{
          core.device,
          core.physicalDevice,
          surface,
          getFramebufferExtent(window.get())}
{
    imageAvailableSemaphores.reserve(framesInFlight);
    presentFences.reserve(framesInFlight);

    for (auto const _ : std::views::iota(0u, framesInFlight)) {
        imageAvailableSemaphores.emplace_back(
            core.device.handle,
            vk::SemaphoreCreateInfo{});
        presentFences.emplace_back(
            core.device.handle,
            vk::FenceCreateInfo{.flags = vk::FenceCreateFlagBits::eSignaled});
    }
}

auto Presentation::imageAvailableSemaphore(std::uint32_t frameSlot) const
    -> vk::Semaphore
{
    return *imageAvailableSemaphores[frameSlot];
}

auto Presentation::present(std::uint32_t frameSlot) -> void
{
    ZoneScoped;

    auto const presentFence = *presentFences[frameSlot];

    [[maybe_unused]]
    auto const waitResult = core.device.handle.waitForFences(
        presentFence,
        vk::True,
        std::numeric_limits<uint64_t>::max());
    core.device.handle.resetFences(presentFence);

    auto const presentFenceInfo =
        vk::SwapchainPresentFenceInfoKHR{}.setFences(presentFence);

    auto renderFinishedSemaphore = swapchain.renderFinishedSemaphore();
    auto presentResult           = core.device.graphicsQueue.presentKHR(
        vk::PresentInfoKHR{.pNext = &presentFenceInfo}
            .setWaitSemaphores(renderFinishedSemaphore)
            .setSwapchains(*swapchain.handle)
            .setImageIndices(swapchain.nextImageIndex));

    swapchain.lastPresentFence = presentFence;

    if (presentResult == vk::Result::eErrorOutOfDateKHR
        || presentResult == vk::Result::eSuboptimalKHR) {
        DEBUG_PRINTLN(
            "swapchain needs recreation (present: {})",
            vk::to_string(presentResult));
        swapchain.needRecreate = true;
    }
}

auto Presentation::recreateSwapchain() -> void
{
    core.device.handle.waitIdle();

    swapchain.recreate(
        core.device,
        core.physicalDevice,
        surface,
        getFramebufferExtent(window.get()));
}
