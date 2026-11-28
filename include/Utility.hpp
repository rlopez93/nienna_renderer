#pragma once

#include <vulkan/vulkan_raii.hpp>

#ifdef NDEBUG
#define VK_CHECK(vkFnc) vkFnc
#define DEBUG_PRINTLN(...) static_cast<void>(0)
#else
#define DEBUG_PRINTLN(...) fmt::println(stderr, __VA_ARGS__)
#include <cassert>
#include <fmt/base.h>
#include <vulkan/vk_enum_string_helper.h>
#define VK_CHECK(vkFnc)                                                                \
    {                                                                                  \
        if (const VkResult checkResult = (vkFnc); checkResult != VK_SUCCESS) {         \
            const char* errMsg = string_VkResult(checkResult);                         \
            fmt::print(stderr, "Vulkan error: {}", errMsg);                            \
            assert(checkResult == VK_SUCCESS);                                         \
        }                                                                              \
    }
#endif

auto findDepthFormat(vk::raii::PhysicalDevice& physicalDevice) -> vk::Format;
