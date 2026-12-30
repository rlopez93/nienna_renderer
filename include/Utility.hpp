#pragma once

#include <vulkan/vulkan_raii.hpp>

#ifdef NDEBUG
#define DEBUG_PRINTLN(...) static_cast<void>(0)
#else
#include <fmt/base.h>
#define DEBUG_PRINTLN(...) fmt::println(stderr, __VA_ARGS__)
#endif

template <class... Ts> struct overloads : Ts... {
    using Ts::operator()...;
};

auto findDepthFormat(vk::raii::PhysicalDevice& physicalDevice) -> vk::Format;

[[nodiscard]]
auto getMaxUsableSampleCount(vk::raii::PhysicalDevice const& physicalDevice)
    -> vk::SampleCountFlagBits;
