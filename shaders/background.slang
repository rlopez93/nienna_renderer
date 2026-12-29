#include "ShaderInterfaceTypes.hpp"
#include "common.slang"

struct VSOutput
{
    float4 position : SV_Position;

    [[vk::location(0)]] float3 direction;
};

struct PSOutput
{
    float4 color : SV_TARGET;
};

[[vk::push_constant]]
ConstantBuffer<PushData> g_pc;

static const float3 kCubeCorners[8] = {
    float3(-1.0, -1.0,  1.0),
    float3( 1.0, -1.0,  1.0),
    float3( 1.0,  1.0,  1.0),
    float3(-1.0,  1.0,  1.0),

    float3(-1.0, -1.0, -1.0),
    float3( 1.0, -1.0, -1.0),
    float3( 1.0,  1.0, -1.0),
    float3(-1.0,  1.0, -1.0),
};

static const uint kCubeIndices[kBackgroundVertexCount] = {
    0, 1, 2, 2, 3, 0,
    1, 5, 6, 6, 2, 1,
    7, 6, 5, 5, 4, 7,
    4, 0, 3, 3, 7, 4,
    4, 5, 1, 1, 0, 4,
    3, 2, 6, 6, 7, 3,
};

[shader("vertex")]
VSOutput vertexMain(uint vertexIndex : SV_VertexID)
{
    VSOutput output;

    FrameUniforms frame  = *g_pc.frameUniforms;
    float3        corner = kCubeCorners[kCubeIndices[vertexIndex]];

    output.direction = corner;
    output.position  =
        mul(frame.backgroundViewProjectionMatrix, float4(corner, 1.0)).xyww;

    return output;
}

[shader("fragment")]
PSOutput fragmentMain(VSOutput input)
{
    PSOutput output;

    FrameUniforms frame = *g_pc.frameUniforms;

    TextureCube<float4> specularCube = ResourceDescriptorHeap[frame.environmentSpecularImageSlot];
    SamplerState        sampler      = SamplerDescriptorHeap[frame.environmentSamplerSlot];

    float  mip   = frame.backgroundBlur * float(frame.environmentMipCount - 1u);
    float3 color = specularCube.SampleLevel(sampler, input.direction, mip).rgb;

    output.color = float4(toneMapPbrNeutral(color * frame.exposure), 1.0);
    return output;
}
