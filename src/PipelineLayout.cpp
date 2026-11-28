#include "PipelineLayout.hpp"
#include "ShaderInterfaceTypes.hpp"

vk::raii::PipelineLayout createPipelineLayout(
    vk::raii::Device&                        device,
    std::span<vk::DescriptorSetLayout const> setLayouts)
{
    auto pushConstants = std::array{vk::PushConstantRange{
        .stageFlags =
            vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment,
        .offset = 0,
        .size   = sizeof(PushConstants)}};

    return {
        device,
        vk::PipelineLayoutCreateInfo{}
            .setSetLayouts(setLayouts)
            .setPushConstantRanges(pushConstants)};
}
