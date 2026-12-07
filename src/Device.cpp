#include "Device.hpp"

#include <vulkan/vulkan_to_string.hpp>

#include <fmt/base.h>
#include <set>
#include <string_view>
#include <vector>

Device::Device(
    PhysicalDevice const&           physicalDevice,
    Window const&                   window,
    Surface const&                  surface,
    std::vector<char const*> const& requiredExtensions)
    : window{window},
      queueFamilyIndices{findQueueFamilies(
          physicalDevice,
          surface)},
      handle{createDevice(
          physicalDevice,
          queueFamilyIndices,
          requiredExtensions)},
      graphicsQueue(
          handle,
          queueFamilyIndices.graphicsIndex,
          0),
      presentQueue(
          handle,
          queueFamilyIndices.presentIndex,
          0)
{
}

auto Device::createDevice(
    PhysicalDevice const&           physicalDevice,
    QueueFamilyIndices const&       queueFamilyIndices,
    std::vector<char const*> const& requiredExtensions) -> vk::raii::Device
{

    auto features = vk::StructureChain<
        vk::PhysicalDeviceFeatures2,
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
                    .shaderInt64      = vk::True}},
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

    auto const queuePriority = 1.0f;

    std::vector<vk::DeviceQueueCreateInfo> queueCreateInfos;
    std::set<uint32_t>                     uniqueQueueFamilies = {
        queueFamilyIndices.graphicsIndex,
        queueFamilyIndices.presentIndex};

    for (uint32_t familyIndex : uniqueQueueFamilies) {
        queueCreateInfos.push_back(
            vk::DeviceQueueCreateInfo{
                .queueFamilyIndex = familyIndex,
                .queueCount       = 1,
                .pQueuePriorities = &queuePriority});
    }

    auto deviceCreateInfo =
        vk::DeviceCreateInfo{.pNext = &features.get<vk::PhysicalDeviceFeatures2>()}
            .setQueueCreateInfos(queueCreateInfos)
            .setPEnabledExtensionNames(requiredExtensions);

    return {physicalDevice.handle, deviceCreateInfo};
}

auto Device::findQueueFamilies(
    PhysicalDevice const& physicalDevice,
    Surface const&        surface) -> QueueFamilyIndices
{
    auto queueFamilyIndices = QueueFamilyIndices{};

    auto const queueFamilyProperties = physicalDevice.handle.getQueueFamilyProperties();

    for (uint32_t index = 0; index < queueFamilyProperties.size(); ++index) {
        auto const& properties = queueFamilyProperties[index];

        if ((properties.queueFlags & vk::QueueFlagBits::eGraphics)
            && queueFamilyIndices.graphicsIndex
                   == std::numeric_limits<uint32_t>::max()) {
            queueFamilyIndices.graphicsIndex = index;
        }

        if (physicalDevice.handle.getSurfaceSupportKHR(index, *surface.handle)
            && queueFamilyIndices.presentIndex
                   == std::numeric_limits<uint32_t>::max()) {
            queueFamilyIndices.presentIndex = index;
        }

        if (queueFamilyIndices.graphicsIndex != std::numeric_limits<uint32_t>::max()
            && queueFamilyIndices.presentIndex
                   != std::numeric_limits<uint32_t>::max()) {
            break;
        }
    }

    if (queueFamilyIndices.graphicsIndex == std::numeric_limits<uint32_t>::max()
        && queueFamilyIndices.presentIndex == std::numeric_limits<uint32_t>::max()) {
        throw std::runtime_error(
            "Device does not have necessary graphics queue and present queue.");
    }

    else if (queueFamilyIndices.graphicsIndex != queueFamilyIndices.presentIndex) {
        throw std::runtime_error(
            "Device does not have unified graphics + present queue. Support for "
            "separate queues not implemented yet.");
    }

    return queueFamilyIndices;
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
