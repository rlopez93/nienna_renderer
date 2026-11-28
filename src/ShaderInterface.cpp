#include "ShaderInterface.hpp"
#include <vector>

#include "ShaderInterface.hpp"

#include <vector>

ShaderInterface::ShaderInterface(
    Device&                           device,
    ShaderInterfaceDescription const& description)
    : handle{create(
          device,
          description)}
{
}

auto ShaderInterface::create(
    Device&                           device,
    ShaderInterfaceDescription const& description) -> vk::raii::DescriptorSetLayout
{
    std::vector<vk::DescriptorSetLayoutBinding> bindings;
    bindings.reserve(description.bindings.size());

    for (auto const& b : description.bindings) {
        bindings.push_back({
            .binding         = b.binding,
            .descriptorType  = b.type,
            .descriptorCount = b.count,
            .stageFlags      = b.stages,
        });
    }

    return {device.handle, vk::DescriptorSetLayoutCreateInfo{}.setBindings(bindings)};
}

// ShaderInterface::ShaderInterface(
//     vk::raii::Device &device,
//     uint32_t          meshCount,
//     uint32_t          textureCount)
//     : handle{create(
//           device,
//           meshCount,
//           textureCount)}
// {
// }
//
// auto ShaderInterface::create(
//     vk::raii::Device &device,
//     uint32_t          meshCount,
//     uint32_t          textureCount) -> vk::raii::DescriptorSetLayout
// {
//     auto bindings = std::vector<vk::DescriptorSetLayoutBinding>{};
//
//     if (meshCount > 0) {
//         bindings.emplace_back(
//             0,
//             vk::DescriptorType::eUniformBuffer,
//             meshCount,
//             vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment);
//     }
//
//     if (textureCount > 0) {
//         bindings.emplace_back(
//             1,
//             vk::DescriptorType::eCombinedImageSampler,
//             textureCount,
//             vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment);
//     }
//
//     bindings.emplace_back(
//         2,
//         vk::DescriptorType::eUniformBuffer,
//         1,
//         vk::ShaderStageFlagBits::eFragment);
//
//     return {device, vk::DescriptorSetLayoutCreateInfo{{}, bindings}};
// }
