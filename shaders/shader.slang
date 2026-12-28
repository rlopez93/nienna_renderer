#include "ShaderInterfaceTypes.hpp"

// Vertex input must match Renderer::render() attribute locations:
// 0: position (float3)
// 1: normal   (float3)
// 2: tangent  (float4)
// 3: uvs[0]   (float2)
// 4: uvs[1]   (float2)
// 5: color    (float4)

struct VSInput
{
    [[vk::location(0)]] float3 position;
    [[vk::location(1)]] float3 normal;
    [[vk::location(2)]] float4 tangent;
    [[vk::location(3)]] float2 uvs[2];
    [[vk::location(5)]] float4 color;
};

struct VSOutput
{
    float4 position : SV_Position;

    [[vk::location(0)]] float3 normal;
    [[vk::location(1)]] float2 uvs[2];
    [[vk::location(3)]] float4 color;
    [[vk::location(4)]] float4 tangent;
    [[vk::location(5)]] float3 globalPosition;
};

struct PSOutput
{
    float4 color : SV_TARGET;
};

[[vk::push_constant]]
ConstantBuffer<PushData> g_pd;

[shader("vertex")]
VSOutput vertexMain(VSInput input)
{
    VSOutput output;

    return output;
}

[shader("fragment")]
PSOutput fragmentMain(VSOutput input, bool isFrontFace : SV_IsFrontFace) : SV_TARGET
{
    PSOutput output;

    return output;
}

