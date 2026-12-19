#include "Shader.hpp"

#include <array>
#include <fstream>

auto readShaders(std::string const& filename) -> std::vector<char>
{
    std::ifstream file(filename, std::ios::ate | std::ios::binary);

    if (!file.is_open()) {
        throw std::runtime_error("failed to open file.");
    }

    auto fileSize = file.tellg();
    auto buffer   = std::vector<char>(static_cast<std::size_t>(fileSize));

    file.seekg(0);
    file.read(buffer.data(), fileSize);
    file.close();

    return buffer;
}

auto createShaders(
    vk::raii::Device const&      device,
    std::filesystem::path const& path) -> Shaders
{
    auto const code = readShaders(path.string());

    auto createInfos = std::array{
        vk::ShaderCreateInfoEXT{
            .flags     = vk::ShaderCreateFlagBitsEXT::eDescriptorHeap,
            .stage     = vk::ShaderStageFlagBits::eVertex,
            .nextStage = vk::ShaderStageFlagBits::eFragment,
            .codeType  = vk::ShaderCodeTypeEXT::eSpirv,
            .codeSize  = code.size(),
            .pCode     = code.data(),
            .pName     = "vertexMain"},
        vk::ShaderCreateInfoEXT{
            .flags    = vk::ShaderCreateFlagBitsEXT::eDescriptorHeap,
            .stage    = vk::ShaderStageFlagBits::eFragment,
            .codeType = vk::ShaderCodeTypeEXT::eSpirv,
            .codeSize = code.size(),
            .pCode    = code.data(),
            .pName    = "fragmentMain"},
    };

    auto shaders = device.createShadersEXT(createInfos);

    return Shaders{
        .vertex   = std::move(shaders[0]),
        .fragment = std::move(shaders[1]),
    };
}

auto createComputeShader(
    vk::raii::Device const&      device,
    std::filesystem::path const& path) -> vk::raii::ShaderEXT
{
    auto const code = readShaders(path.string());

    auto const createInfo = vk::ShaderCreateInfoEXT{
        .flags    = vk::ShaderCreateFlagBitsEXT::eDescriptorHeap,
        .stage    = vk::ShaderStageFlagBits::eCompute,
        .codeType = vk::ShaderCodeTypeEXT::eSpirv,
        .codeSize = code.size(),
        .pCode    = code.data(),
        .pName    = "computeMain"};

    auto shaders = device.createShadersEXT(createInfo);

    return std::move(shaders[0]);
}
