#include "Utility.hpp"

#include <array>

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

auto getMaxUsableSampleCount(vk::raii::PhysicalDevice const& physicalDevice)
    -> vk::SampleCountFlagBits
{
    auto const limits = physicalDevice.getProperties().limits;

    auto const supportedCounts =
        limits.framebufferColorSampleCounts & limits.framebufferDepthSampleCounts;

    constexpr auto candidates = std::array{
        vk::SampleCountFlagBits::e64,
        vk::SampleCountFlagBits::e32,
        vk::SampleCountFlagBits::e16,
        vk::SampleCountFlagBits::e8};

    for (auto const candidate : candidates) {
        if (supportedCounts & candidate) {
            return candidate;
        }
    }

    // The spec guarantees 4x for both color and depth.
    return vk::SampleCountFlagBits::e4;
}
