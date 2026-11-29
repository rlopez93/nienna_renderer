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
        vk::PipelineShaderStageCreateInfo{
            .stage  = vk::ShaderStageFlagBits::eVertex,
            .module = shaderModule,
            .pName  = "vertexMain"},
        vk::PipelineShaderStageCreateInfo{
            .stage  = vk::ShaderStageFlagBits::eFragment,
            .module = shaderModule,
            .pName  = "fragmentMain"},
    };

    auto const vertexBindingDescriptions = std::array{vk::VertexInputBindingDescription{
        .binding   = 0u,
        .stride    = static_cast<std::uint32_t>(sizeof(MeshVertex)),
        .inputRate = vk::VertexInputRate::eVertex,
    }};

    auto const vertexAttributeDescriptions = std::array{
        vk::VertexInputAttributeDescription{
            .location = 0u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32B32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(MeshVertex, position)),
        },
        vk::VertexInputAttributeDescription{
            .location = 1u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32B32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(MeshVertex, normal)),
        },
        vk::VertexInputAttributeDescription{
            .location = 2u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32B32A32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(MeshVertex, tangent)),
        },
        vk::VertexInputAttributeDescription{
            .location = 3u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(MeshVertex, uv0)),
        },
        vk::VertexInputAttributeDescription{
            .location = 4u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(MeshVertex, uv1)),
        },
        vk::VertexInputAttributeDescription{
            .location = 5u,
            .binding  = 0u,
            .format   = vk::Format::eR32G32B32A32Sfloat,
            .offset   = static_cast<std::uint32_t>(offsetof(MeshVertex, color)),
        },
    };

    auto const vertexInputStateCreateInfo =
        vk::PipelineVertexInputStateCreateInfo{}
            .setVertexBindingDescriptions(vertexBindingDescriptions)
            .setVertexAttributeDescriptions(vertexAttributeDescriptions);

    auto const inputAssemblyCreateInfo = vk::PipelineInputAssemblyStateCreateInfo{
        .topology               = vk::PrimitiveTopology::eTriangleList,
        .primitiveRestartEnable = false};

    auto const pipelineViewportStateCreateInfo = vk::PipelineViewportStateCreateInfo{};

    auto const pipelineRasterizationStateCreateInfo =
        vk::PipelineRasterizationStateCreateInfo{
            .depthClampEnable        = false,
            .rasterizerDiscardEnable = false,
            .polygonMode             = vk::PolygonMode::eFill,
            .cullMode                = vk::CullModeFlagBits::eBack,
            .frontFace               = vk::FrontFace::eCounterClockwise,
            .depthBiasEnable         = false,
            .depthBiasConstantFactor = 0.0f,
            .depthBiasClamp          = 0.0f,
            .depthBiasSlopeFactor    = 0.0f,
            .lineWidth               = 1.0f};

    auto const pipelineMultisampleStateCreateInfo =
        vk::PipelineMultisampleStateCreateInfo{};

    auto const pipelineDepthStencilStateCreateInfo =
        vk::PipelineDepthStencilStateCreateInfo{
            .depthTestEnable  = true,
            .depthWriteEnable = true,
            .depthCompareOp   = vk::CompareOp::eLessOrEqual};

    auto const colorBlendAttachmentState = vk::PipelineColorBlendAttachmentState{
        .blendEnable         = false,
        .srcColorBlendFactor = vk::BlendFactor::eSrcAlpha,
        .dstColorBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
        .colorBlendOp        = vk::BlendOp::eAdd,
        .srcAlphaBlendFactor = vk::BlendFactor::eOne,
        .dstAlphaBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
        .alphaBlendOp        = vk::BlendOp::eAdd,
        .colorWriteMask =
            vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG
            | vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA,
    };

    auto const pipelineColorBlendStateCreateInfo =
        vk::PipelineColorBlendStateCreateInfo{
            .logicOpEnable = false,
            .logicOp       = vk::LogicOp::eCopy}
            .setAttachments(colorBlendAttachmentState);

    auto const dynamicStates = std::array{
        vk::DynamicState::eViewportWithCount,
        vk::DynamicState::eScissorWithCount,
        vk::DynamicState::ePolygonModeEXT,
        vk::DynamicState::eCullMode,
        vk::DynamicState::eFrontFace,
        vk::DynamicState::eDepthWriteEnable,
        vk::DynamicState::eColorBlendEnableEXT,
    };

    auto const pipelineDynamicStateCreateInfo =
        vk::PipelineDynamicStateCreateInfo{}.setDynamicStates(dynamicStates);

    auto pipelineRenderingCreateInfo =
        vk::PipelineRenderingCreateInfo{.depthAttachmentFormat = depthFormat}
            .setColorAttachmentFormats(imageFormat);

    auto graphicsPipelineCreateInfo =
        vk::GraphicsPipelineCreateInfo{
            .pNext               = &pipelineRenderingCreateInfo,
            .pVertexInputState   = &vertexInputStateCreateInfo,
            .pInputAssemblyState = &inputAssemblyCreateInfo,
            .pViewportState      = &pipelineViewportStateCreateInfo,
            .pRasterizationState = &pipelineRasterizationStateCreateInfo,
            .pMultisampleState   = &pipelineMultisampleStateCreateInfo,
            .pDepthStencilState  = &pipelineDepthStencilStateCreateInfo,
            .pColorBlendState    = &pipelineColorBlendStateCreateInfo,
            .pDynamicState       = &pipelineDynamicStateCreateInfo,
            .layout              = *pipelineLayout}
            .setStages(shaderStages);

    return vk::raii::Pipeline{
        device.handle,
        nullptr,
        graphicsPipelineCreateInfo,
    };
}
