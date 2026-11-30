#include "ImGuiLayer.hpp"

#include "RenderContext.hpp"

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>
#include <tracy/Tracy.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <cstdlib>
#include <stdexcept>

namespace
{

auto checkVkResult(VkResult result) -> void
{
    if (result == VK_SUCCESS) {
        return;
    }

    fmt::println(
        stderr,
        "[imgui vulkan] {}",
        vk::to_string(static_cast<vk::Result>(result)));

    if (result < 0) {
        std::abort();
    }
}

} // namespace

ImGuiLayer::ImGuiLayer(
    SDL_Window*    window,
    RenderContext& context,
    std::uint32_t  framesInFlight)
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    auto& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    ImGui::StyleColorsDark();

    if (!ImGui_ImplSDL3_InitForVulkan(window)) {
        ImGui::DestroyContext();
        throw std::runtime_error{"ImGui_ImplSDL3_InitForVulkan failed"};
    }

    auto const colorFormat = context.colorFormat();

    auto initInfo = ImGui_ImplVulkan_InitInfo{
        .ApiVersion         = vk::ApiVersion14,
        .Instance           = *context.instance.handle,
        .PhysicalDevice     = *context.physicalDevice.handle,
        .Device             = *context.device.handle,
        .QueueFamily        = context.device.queueFamilyIndices.graphicsIndex,
        .Queue              = *context.device.graphicsQueue,
        .DescriptorPoolSize = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE,
        .MinImageCount      = 2u,
        .ImageCount         = std::max(framesInFlight, 2u),
        .PipelineInfoMain =
            {
                .MSAASamples =
                    static_cast<VkSampleCountFlagBits>(vk::SampleCountFlagBits::e1),
                .PipelineRenderingCreateInfo =
                    vk::PipelineRenderingCreateInfo{}.setColorAttachmentFormats(
                        colorFormat),
            },
        .UseDynamicRendering = true,
        .CheckVkResultFn     = checkVkResult,
        .MinAllocationSize   = 1024u * 1024u,
    };

    if (!ImGui_ImplVulkan_Init(&initInfo)) {
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        throw std::runtime_error{"ImGui_ImplVulkan_Init failed"};
    }
}

auto ImGuiLayer::processEvent(SDL_Event const& event) -> void
{
    ImGui_ImplSDL3_ProcessEvent(&event);
}

auto ImGuiLayer::capturesEvent(SDL_Event const& event) const -> bool
{
    auto const& io = ImGui::GetIO();

    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_TEXT_EDITING:
        return io.WantCaptureKeyboard;

    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL:
        return io.WantCaptureMouse;

    default:
        return false;
    }
}

auto ImGuiLayer::beginFrame() -> void
{
    ZoneScopedN("ImGuiLayer::beginFrame");

    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
}

auto ImGuiLayer::record(vk::raii::CommandBuffer& cmd) -> void
{
    ZoneScopedN("ImGuiLayer::record");

    ImGui::Render();
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), *cmd);
}

ImGuiLayer::~ImGuiLayer()
{
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
}
