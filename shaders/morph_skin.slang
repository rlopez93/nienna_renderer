#include "ShaderInterfaceTypes.hpp"

[[vk::push_constant]]
ConstantBuffer<MorphSkinPushData> g_pc;

[shader("compute")]
[numthreads(64, 1, 1)]
void computeMain(uint3 threadId : SV_DispatchThreadID)
{
    uint vertexIndex = threadId.x;

    if (vertexIndex >= g_pc.vertexCount)
    {
        return;
    }

    VertexData vertex = g_pc.originalVertices[vertexIndex];

    for (uint targetIndex = 0u; targetIndex < g_pc.targetCount; ++targetIndex)
    {
        float weight     = g_pc.morphWeights[targetIndex];
        uint  deltaIndex = targetIndex * g_pc.vertexCount + vertexIndex;

        vertex.position    += weight * g_pc.positionDeltas[deltaIndex];
        vertex.normal      += weight * g_pc.normalDeltas[deltaIndex];
        vertex.tangent.xyz += weight * g_pc.tangentDeltas[deltaIndex];
    }

    if (g_pc.jointCount > 0u)
    {
        float4x4 skinMatrix = float4x4(0.0);

        for (uint i = 0u; i < 4u; ++i)
        {
            skinMatrix += vertex.weights0[i] * g_pc.jointMatrices[vertex.joints0[i]];
            skinMatrix += vertex.weights1[i] * g_pc.jointMatrices[vertex.joints1[i]];
        }

        vertex.position    = mul(skinMatrix, float4(vertex.position, 1.0)).xyz;
        vertex.normal      = mul((float3x3)skinMatrix, vertex.normal);
        vertex.tangent.xyz = mul((float3x3)skinMatrix, vertex.tangent.xyz);
    }

    g_pc.morphSkinVertices[vertexIndex] = vertex;
}
