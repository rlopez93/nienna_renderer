#include "ShaderInterfaceTypes.hpp"
#include "common.slang"

[[vk::push_constant]]
ConstantBuffer<BrdfTablePushData> g_pc;

static const uint kSampleCount = 512u;

static float radicalInverseVdC(uint bits)
{
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
    bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
    bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
    return float(bits) * 2.3283064365386963e-10; // / 0x100000000
}

static float2 hammersley(uint i, uint N)
{
    return float2(float(i) / float(N), radicalInverseVdC(i));
}

static float3 importanceSampleGgx(float2 xi, float alpha)
{
    float cosTheta = saturate(sqrt((1.0 - xi.y) / (1.0 + (alpha * alpha - 1.0) * xi.y)));
    float sinTheta = sqrt(1.0 - cosTheta * cosTheta);
    float phi      = 2.0 * kPi * xi.x;

    return float3(sinTheta * cos(phi), sinTheta * sin(phi), cosTheta);
}

static float2 integrateBrdf(float NdotV, float roughness)
{
    float  alpha = roughness * roughness;
    float3 V     = float3(sqrt(1.0 - NdotV * NdotV), 0.0, NdotV);
    float2 AB    = float2(0.0, 0.0);

    for (uint i = 0u; i < kSampleCount; ++i)
    {
        float3 H     = importanceSampleGgx(hammersley(i, kSampleCount), alpha);
        float3 L     = reflect(-V, H);
        float  NdotL = saturate(L.z);
        float  NdotH = saturate(H.z);
        float  VdotH = saturate(dot(V, H));

        if (NdotL > 0.0)
        {
            float weight =
                4.0 * visibilitySmithGgx(alpha, NdotL, NdotV, VdotH, VdotH) * VdotH * NdotL / NdotH;
            float fresnel_w = fresnelSchlickWeight(VdotH);

            AB += float2(1.0 - fresnel_w, fresnel_w) * weight;
        }
    }

    return AB / float(kSampleCount);
}

[shader("compute")]
[numthreads(16, 16, 1)]
void computeMain(uint3 threadId : SV_DispatchThreadID)
{
    RWTexture2D<float4> table = ResourceDescriptorHeap[g_pc.imageSlot];
    float2              uv    = (float2(threadId.xy) + 0.5) / float(kBrdfTableSize);

    table[threadId.xy] = float4(integrateBrdf(uv.x, uv.y), 0.0, 1.0);
}
