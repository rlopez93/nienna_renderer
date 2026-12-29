#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

#include <vulkan/vulkan.hpp>

struct CubeMap {
    vk::Format    format = vk::Format::eUndefined;
    std::uint32_t size   = 0u;

    // Byte offset of each mip level in data, where its six faces are contiguous.
    std::vector<vk::DeviceSize> mipOffsets;
    std::vector<std::byte>      data;
};

struct Environment {
    CubeMap specular;
    CubeMap diffuse;
};

auto loadEnvironment(std::filesystem::path const& directory) -> Environment;
