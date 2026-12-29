#include "Device.hpp"

#include <vulkan/vulkan_to_string.hpp>

#include <algorithm>
#include <fmt/base.h>
#include <ranges>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace
{

auto findGraphicsQueueFamily(PhysicalDevice const& physicalDevice) -> std::uint32_t
{
    auto const queueFamilyProperties = physicalDevice.handle.getQueueFamilyProperties();

    auto const required = vk::QueueFlagBits::eGraphics | vk::QueueFlagBits::eCompute;

    for (auto const index : std::views::iota(0uz, queueFamilyProperties.size())) {
        if ((queueFamilyProperties[index].queueFlags & required) == required) {
            return static_cast<std::uint32_t>(index);
        }
    }

    throw std::runtime_error{"Device has no graphics and compute queue"};
}

} // namespace

Device::Device(
    PhysicalDevice const&           physicalDevice,
    std::vector<char const*> const& requiredExtensions)
    : graphicsQueueFamily{findGraphicsQueueFamily(physicalDevice)},
      handle{createDevice(
          physicalDevice,
          graphicsQueueFamily,
          requiredExtensions)},
      graphicsQueue(
          handle,
          graphicsQueueFamily,
          0)
{
}

auto Device::createDevice(
    PhysicalDevice const&           physicalDevice,
    std::uint32_t                   graphicsQueueFamily,
    std::vector<char const*> const& requiredExtensions) -> vk::raii::Device
{

    auto features = vk::StructureChain<
        vk::PhysicalDeviceFeatures2,
        vk::PhysicalDeviceVulkan11Features,
        vk::PhysicalDeviceVulkan12Features,
        vk::PhysicalDeviceVulkan13Features,
        vk::PhysicalDeviceVulkan14Features,
        vk::PhysicalDeviceExtendedDynamicState3FeaturesEXT,
        vk::PhysicalDeviceSwapchainMaintenance1FeaturesKHR,
        vk::PhysicalDeviceFaultFeaturesKHR,
        vk::PhysicalDeviceUnifiedImageLayoutsFeaturesKHR,
        vk::PhysicalDeviceShaderObjectFeaturesEXT,
        vk::PhysicalDeviceVertexInputDynamicStateFeaturesEXT,
        vk::PhysicalDeviceDescriptorHeapFeaturesEXT,
        vk::PhysicalDeviceShaderUntypedPointersFeaturesKHR>{
        vk::PhysicalDeviceFeatures2{
            .features =
                vk::PhysicalDeviceFeatures{
                    .fillModeNonSolid = vk::True,
                    .shaderInt64      = vk::True,
                    .shaderInt16      = vk::True}},
        vk::PhysicalDeviceVulkan11Features{
            .storageBuffer16BitAccess = vk::True,
            .shaderDrawParameters     = vk::True},
        vk::PhysicalDeviceVulkan12Features{
            .scalarBlockLayout   = vk::True,
            .timelineSemaphore   = vk::True,
            .bufferDeviceAddress = vk::True},
        vk::PhysicalDeviceVulkan13Features{
            .shaderDemoteToHelperInvocation = vk::True,
            .synchronization2               = vk::True,
            .dynamicRendering               = vk::True},
        vk::PhysicalDeviceVulkan14Features{.maintenance5 = vk::True},
        vk::PhysicalDeviceExtendedDynamicState3FeaturesEXT{
            .extendedDynamicState3PolygonMode      = vk::True,
            .extendedDynamicState3ColorBlendEnable = vk::True},
        vk::PhysicalDeviceSwapchainMaintenance1FeaturesKHR{
            .swapchainMaintenance1 = vk::True},
        vk::PhysicalDeviceFaultFeaturesKHR{.deviceFault = vk::True},
        vk::PhysicalDeviceUnifiedImageLayoutsFeaturesKHR{
            .unifiedImageLayouts = vk::True},
        vk::PhysicalDeviceShaderObjectFeaturesEXT{.shaderObject = vk::True},
        vk::PhysicalDeviceVertexInputDynamicStateFeaturesEXT{
            .vertexInputDynamicState = vk::True},
        vk::PhysicalDeviceDescriptorHeapFeaturesEXT{.descriptorHeap = vk::True},
        vk::PhysicalDeviceShaderUntypedPointersFeaturesKHR{
            .shaderUntypedPointers = vk::True}};

#ifdef TRACY_ENABLE
    features.get<vk::PhysicalDeviceVulkan12Features>().hostQueryReset = vk::True;
#endif

    if (!std::ranges::contains(
            requiredExtensions,
            std::string_view{VK_KHR_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME})) {
        features.unlink<vk::PhysicalDeviceSwapchainMaintenance1FeaturesKHR>();
    }

    auto const queuePriority = 1.0f;

    auto const queueCreateInfo = vk::DeviceQueueCreateInfo{
        .queueFamilyIndex = graphicsQueueFamily,
        .queueCount       = 1,
        .pQueuePriorities = &queuePriority};

    auto deviceCreateInfo =
        vk::DeviceCreateInfo{.pNext = &features.get<vk::PhysicalDeviceFeatures2>()}
            .setQueueCreateInfos(queueCreateInfo)
            .setPEnabledExtensionNames(requiredExtensions);

    return {physicalDevice.handle, deviceCreateInfo};
}

auto Device::printFaultReports() const -> void
{
    auto const [reportsResult, reports] = handle.getFaultReportsKHR(0);
    fmt::println(
        stderr,
        "device lost: {} fault report(s) ({})",
        reports.size(),
        vk::to_string(reportsResult));

    auto const printAddress = [](std::string_view                     label,
                                 vk::DeviceFaultAddressInfoKHR const& info) -> void {
        fmt::println(
            stderr,
            "    {}: {} 0x{:x} (precision 0x{:x})",
            label,
            vk::to_string(info.addressType),
            info.reportedAddress,
            info.addressPrecision);
    };

    for (auto const& report : reports) {
        fmt::println(
            stderr,
            "  {} (flags {}, group {})",
            std::string_view{report.description},
            vk::to_string(report.flags),
            report.groupId);
        printAddress("fault address", report.faultAddressInfo);
        printAddress("instruction address", report.instructionAddressInfo);
        fmt::println(
            stderr,
            "    vendor: {} (code 0x{:x}, data 0x{:x})",
            std::string_view{report.vendorInfo.description},
            report.vendorInfo.vendorFaultCode,
            report.vendorInfo.vendorFaultData);
    }

    auto       debugInfo   = vk::DeviceFaultDebugInfoKHR{};
    auto const debugResult = handle.getFaultDebugInfoKHR(&debugInfo);
    fmt::println(
        stderr,
        "  vendor binary size: {} ({})",
        debugInfo.vendorBinarySize,
        vk::to_string(debugResult));
}
