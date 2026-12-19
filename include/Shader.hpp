#pragma once

#include <vulkan/vulkan_raii.hpp>

#include <filesystem>
#include <string>
#include <vector>

struct Shaders {
    vk::raii::ShaderEXT vertex   = nullptr;
    vk::raii::ShaderEXT fragment = nullptr;
};

auto readShaders(std::string const& filename) -> std::vector<char>;
auto createShaders(
    vk::raii::Device const&      device,
    std::filesystem::path const& path) -> Shaders;
auto createComputeShader(
    vk::raii::Device const&      device,
    std::filesystem::path const& path) -> vk::raii::ShaderEXT;
