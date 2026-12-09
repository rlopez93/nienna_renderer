#include "Utility.hpp"

auto alignUp(
    vk::DeviceSize value,
    vk::DeviceSize alignment) -> vk::DeviceSize
{
    return (value + alignment - 1u) / alignment * alignment;
}

auto findDepthFormat(vk::raii::PhysicalDevice& physicalDevice) -> vk::Format
{
    auto candidateFormats =
        std::array{vk::Format::eD32Sfloat, vk::Format::eX8D24UnormPack32};

    for (auto format : candidateFormats) {
        auto properties = physicalDevice.getFormatProperties(format);

        if ((properties.optimalTilingFeatures
             & vk::FormatFeatureFlagBits::eDepthStencilAttachment)
            == vk::FormatFeatureFlagBits::eDepthStencilAttachment) {
            return format;
        }
    }

    assert(false);

    return vk::Format::eUndefined;
}
