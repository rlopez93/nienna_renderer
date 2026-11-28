#include "Pipeline.hpp"
#include "Geometry.hpp"
#include "Shader.hpp"

auto createPipeline(
    Device&                      device,
    std::filesystem::path const& shaderPath,
    vk::Format                   imageFormat,
    vk::Format                   depthFormat,
    vk::raii::PipelineLayout&    pipelineLayout) -> vk::raii::Pipeline
{
    auto shaderModule = createShaderModule(device.handle, shaderPath);

    auto const shaderStages = std::array{
        vk::PipelineShaderStageCreateInfo{}
            .setStage(vk::ShaderStageFlagBits::eVertex)
            .setModule(shaderModule)
            .setPName("vertexMain"),
        vk::PipelineShaderStageCreateInfo{}
            .setStage(vk::ShaderStageFlagBits::eFragment)
            .setModule(shaderModule)
            .setPName("fragmentMain"),
    };

    auto const vertexBindingDescriptions = std::array{vk::VertexInputBindingDescription{
        0u,
        static_cast<std::uint32_t>(sizeof(MeshVertex)),
        vk::VertexInputRate::eVertex,
    }};

    auto const vertexAttributeDescriptions = std::array{
        vk::VertexInputAttributeDescription{
            0u,
            0u,
            vk::Format::eR32G32B32Sfloat,
            static_cast<std::uint32_t>(offsetof(MeshVertex, position)),
        },
        vk::VertexInputAttributeDescription{
            1u,
            0u,
            vk::Format::eR32G32B32Sfloat,
            static_cast<std::uint32_t>(offsetof(MeshVertex, normal)),
        },
        vk::VertexInputAttributeDescription{
            2u,
            0u,
            vk::Format::eR32G32B32A32Sfloat,
            static_cast<std::uint32_t>(offsetof(MeshVertex, tangent)),
        },
        vk::VertexInputAttributeDescription{
            3u,
            0u,
            vk::Format::eR32G32Sfloat,
            static_cast<std::uint32_t>(offsetof(MeshVertex, uv0)),
        },
        vk::VertexInputAttributeDescription{
            4u,
            0u,
            vk::Format::eR32G32Sfloat,
            static_cast<std::uint32_t>(offsetof(MeshVertex, uv1)),
        },
        vk::VertexInputAttributeDescription{
            5u,
            0u,
            vk::Format::eR32G32B32A32Sfloat,
            static_cast<std::uint32_t>(offsetof(MeshVertex, color)),
        },
    };

    auto const vertexInputStateCreateInfo =
        vk::PipelineVertexInputStateCreateInfo{}
            .setVertexBindingDescriptions(vertexBindingDescriptions)
            .setVertexAttributeDescriptions(vertexAttributeDescriptions);

    auto const inputAssemblyCreateInfo =
        vk::PipelineInputAssemblyStateCreateInfo{}
            .setTopology(vk::PrimitiveTopology::eTriangleList)
            .setPrimitiveRestartEnable(false);

    auto const pipelineViewportStateCreateInfo = vk::PipelineViewportStateCreateInfo{};

    auto const pipelineRasterizationStateCreateInfo =
        vk::PipelineRasterizationStateCreateInfo{}
            .setDepthClampEnable(false)
            .setRasterizerDiscardEnable(false)
            .setPolygonMode(vk::PolygonMode::eFill)
            .setCullMode(vk::CullModeFlagBits::eBack)
            .setFrontFace(vk::FrontFace::eCounterClockwise)
            .setDepthBiasEnable(false)
            .setDepthBiasConstantFactor(0.0f)
            .setDepthBiasClamp(0.0f)
            .setDepthBiasSlopeFactor(0.0f)
            .setLineWidth(1.0f);

    auto const pipelineMultisampleStateCreateInfo =
        vk::PipelineMultisampleStateCreateInfo{};

    auto const pipelineDepthStencilStateCreateInfo =
        vk::PipelineDepthStencilStateCreateInfo{}
            .setDepthTestEnable(true)
            .setDepthWriteEnable(true)
            .setDepthCompareOp(vk::CompareOp::eLessOrEqual);

    auto const colorBlendAttachmentState = vk::PipelineColorBlendAttachmentState{
        false,
        {},
        {},
        {},
        {},
        {},
        {},
        vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG
            | vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA,
    };

    auto const pipelineColorBlendStateCreateInfo =
        vk::PipelineColorBlendStateCreateInfo{}
            .setLogicOpEnable(false)
            .setLogicOp(vk::LogicOp::eCopy)
            .setAttachments(colorBlendAttachmentState);

    auto const dynamicStates = std::array{
        vk::DynamicState::eViewportWithCount,
        vk::DynamicState::eScissorWithCount,
        vk::DynamicState::ePolygonModeEXT,
    };

    auto const pipelineDynamicStateCreateInfo =
        vk::PipelineDynamicStateCreateInfo{}.setDynamicStates(dynamicStates);

    auto pipelineRenderingCreateInfo = vk::PipelineRenderingCreateInfo{}
                                           .setColorAttachmentFormats(imageFormat)
                                           .setDepthAttachmentFormat(depthFormat);

    auto graphicsPipelineCreateInfo =
        vk::GraphicsPipelineCreateInfo{}
            .setPNext(&pipelineRenderingCreateInfo)
            .setStages(shaderStages)
            .setPVertexInputState(&vertexInputStateCreateInfo)
            .setPInputAssemblyState(&inputAssemblyCreateInfo)
            .setPViewportState(&pipelineViewportStateCreateInfo)
            .setPRasterizationState(&pipelineRasterizationStateCreateInfo)
            .setPMultisampleState(&pipelineMultisampleStateCreateInfo)
            .setPDepthStencilState(&pipelineDepthStencilStateCreateInfo)
            .setPColorBlendState(&pipelineColorBlendStateCreateInfo)
            .setPDynamicState(&pipelineDynamicStateCreateInfo)
            .setLayout(*pipelineLayout);

    return vk::raii::Pipeline{
        device.handle,
        nullptr,
        graphicsPipelineCreateInfo,
    };
}
