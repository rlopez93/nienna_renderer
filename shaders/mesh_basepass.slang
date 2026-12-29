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
ConstantBuffer<PushData> g_pc;

static const float kPi = 3.14159265358979323846;

static float2 selectUv(VSOutput v, TextureInfoData info)
{
    float2 uv = v.uvs[info.texCoord];
    float2 p  = info.transform.scale * uv;
    float  c  = cos(info.transform.rotation);
    float  s  = sin(info.transform.rotation);

    return float2(c * p.x + s * p.y, c * p.y - s * p.x) + info.transform.offset;
}

static float4 sampleSrgb(TextureInfoData info, VSOutput v)
{
    Texture2D<float4> image   = ResourceDescriptorHeap[info.srgbSlot];
    SamplerState      sampler = SamplerDescriptorHeap[info.samplerSlot];

    return image.Sample(sampler, selectUv(v, info));
}

static float4 sampleLinear(TextureInfoData info, VSOutput v)
{
    Texture2D<float4> image   = ResourceDescriptorHeap[info.linearSlot];
    SamplerState      sampler = SamplerDescriptorHeap[info.samplerSlot];

    return image.Sample(sampler, selectUv(v, info));
}

static float heaviside(float x)
{
    return x > 0.0 ? 1.0 : 0.0;
}

static float D(float alpha, float NdotH)
{
    float alpha2 = alpha * alpha;
    float f      = NdotH * NdotH * (alpha2 - 1.0) + 1.0;

    return alpha2 * heaviside(NdotH) / (kPi * f * f);
}

static float Vis(float alpha, float NdotL, float NdotV, float HdotL, float HdotV)
{
    float alpha2 = alpha * alpha;

    float denominator =
        2.0
        * (NdotV * sqrt(alpha2 + (1.0 - alpha2) * NdotL * NdotL)
           + NdotL * sqrt(alpha2 + (1.0 - alpha2) * NdotV * NdotV));

    return heaviside(HdotL) * heaviside(HdotV) / denominator;
}

[shader("vertex")]
VSOutput vertexMain(VSInput input)
{
    VSOutput output;

    FrameUniforms    frame        = *g_pc.frameUniforms;
    MeshInstanceData meshInstance =
        g_pc.meshInstances[g_pc.meshInstanceIndex];

    float4 globalPos =
        mul(meshInstance.localToGlobalMatrix, float4(input.position, 1.0));

    output.position =
        mul(frame.viewProjectionMatrix, globalPos);

    output.globalPosition = globalPos.xyz;

    float3 globalN =
        mul(meshInstance.normalMatrix, input.normal);

    output.normal = normalize(globalN);
    output.uvs    = input.uvs;
    output.color  = input.color;

    float3 globalT =
        mul((float3x3)meshInstance.localToGlobalMatrix, input.tangent.xyz);

    output.tangent = float4(
        dot(globalT, globalT) > 0.0 ? normalize(globalT) : globalT,
        input.tangent.w);

    return output;
}

[shader("fragment")]
PSOutput fragmentMain(VSOutput input, bool isFrontFace : SV_IsFrontFace) : SV_TARGET
{
    PSOutput output;

    FrameUniforms frame = *g_pc.frameUniforms;
    MaterialData  mat   = g_pc.materials[g_pc.materialIndex];

    float3 N = normalize(input.normal);

    if ((mat.flags & kMaterialFlagNormalTexture) != 0u)
    {
        float3 interpolatedN = input.normal;

        float3 T = input.tangent.xyz;
        float3 B = cross(interpolatedN, T) * input.tangent.w;

        float3 n =
            (sampleLinear(mat.normalTexture, input).rgb * 2.0 - 1.0)
            * float3(mat.normalScale, mat.normalScale, 1.0);
        n = normalize(n);

        N = normalize(T * n.x + B * n.y + interpolatedN * n.z);
    }

    if (!isFrontFace)
    {
        N = -N;
    }

    if (g_pc.viewMode == ViewMode::Normals)
    {
        output.color = float4(N * 0.5 + 0.5, 1.0);
        return output;
    }

    if (g_pc.viewMode == ViewMode::Tangents)
    {
        float3 T = input.tangent.xyz;

        output.color = dot(T, T) < 1e-8
            ? float4(1.0, 0.0, 1.0, 1.0)
            : float4(normalize(T) * 0.5 + 0.5, 1.0);
        return output;
    }

    if (g_pc.viewMode == ViewMode::Bitangents)
    {
        float3 B = cross(normalize(input.normal), input.tangent.xyz) * input.tangent.w;

        output.color = dot(B, B) < 1e-8
            ? float4(1.0, 0.0, 1.0, 1.0)
            : float4(normalize(B) * 0.5 + 0.5, 1.0);
        return output;
    }

    float4 baseColor =
        input.color
        * sampleSrgb(mat.baseColorTexture, input)
        * mat.baseColorFactor;

    if ((mat.flags & kMaterialFlagAlphaMask) != 0u && baseColor.a < mat.alphaCutoff)
    {
        discard;
    }

    float alpha =
        ((mat.flags & kMaterialFlagAlphaBlend) != 0u) ? baseColor.a : 1.0;

    float4 metallicRoughness =
        sampleLinear(mat.metallicRoughnessTexture, input);

    float metallic  = mat.metallicFactor * metallicRoughness.b;
    float roughness = mat.roughnessFactor * metallicRoughness.g;

    float3 emissive =
        mat.emissiveFactor * sampleSrgb(mat.emissiveTexture, input).rgb;

    float occlusion =
        1.0 + mat.occlusionStrength * (sampleLinear(mat.occlusionTexture, input).r - 1.0);

    if (g_pc.viewMode == ViewMode::Metallic)
    {
        output.color = float4(metallic, metallic, metallic, alpha);
        return output;
    }

    if (g_pc.viewMode == ViewMode::Roughness)
    {
        output.color = float4(roughness, roughness, roughness, alpha);
        return output;
    }

    if (g_pc.viewMode == ViewMode::Emissive)
    {
        output.color = float4(emissive, alpha);
        return output;
    }

    if (g_pc.viewMode == ViewMode::Occlusion)
    {
        output.color = float4(occlusion, occlusion, occlusion, alpha);
        return output;
    }

    if ((mat.flags & kMaterialFlagUnlit) != 0u)
    {
        output.color = float4(baseColor.rgb, alpha);
        return output;
    }

    float3 V = normalize(frame.viewPosition - input.globalPosition);

    float alphaRoughness = roughness * roughness;

    float specular = mat.specularFactor * sampleLinear(mat.specularTexture, input).a;

    float3 specularColor =
        mat.specularColorFactor * sampleSrgb(mat.specularColorTexture, input).rgb;

    float iorRatio = (mat.ior - 1.0) / (mat.ior + 1.0);

    float3 dielectric_f0 =
        min(iorRatio * iorRatio * specularColor, float3(1.0)) * specular;

    float3 color = float3(0.0, 0.0, 0.0);

    for (uint lightIndex = 0u; lightIndex < frame.lightCount; ++lightIndex)
    {
        LightInstanceData lightInstanceData = frame.lightInstances[lightIndex];

        float3 L             = float3(0.0, 0.0, 0.0);
        float3 lightRadiance = float3(0.0, 0.0, 0.0);

        if (lightInstanceData.type == LightType::Directional)
        {
            L             = normalize(-lightInstanceData.direction);
            lightRadiance = lightInstanceData.color * lightInstanceData.intensity;
        }
        else
        {
            float3 toLight         = lightInstanceData.position - input.globalPosition;
            float  distanceToLight = length(toLight);

            L = toLight / distanceToLight;

            float rangeAttenuation = 1.0 / (distanceToLight * distanceToLight);

            if (!isinf(lightInstanceData.range))
            {
                rangeAttenuation *=
                    max(min(1.0 - pow(distanceToLight / lightInstanceData.range, 4.0), 1.0), 0.0);
            }

            lightRadiance =
                lightInstanceData.color * lightInstanceData.intensity * rangeAttenuation;

            if (lightInstanceData.type == LightType::Spot)
            {
                float cosAngleToSpotAxis = dot(lightInstanceData.direction, -L);
                float angularAttenuation = saturate(
                    cosAngleToSpotAxis * lightInstanceData.lightAngleScale
                    + lightInstanceData.lightAngleOffset);

                lightRadiance *= angularAttenuation * angularAttenuation;
            }
        }

        float3 H = normalize(L + V);

        float NdotL = dot(N, L);

        if (NdotL > 0.0)
        {
            float NdotV = abs(dot(N, V));
            float NdotH = dot(N, H);
            float VdotH = abs(dot(V, H));
            float HdotL = dot(H, L);
            float HdotV = dot(H, V);

            float specular_brdf = 0.0;

            if (alphaRoughness > 0.0)
            {
                specular_brdf =
                    Vis(alphaRoughness, NdotL, NdotV, HdotL, HdotV) * D(alphaRoughness, NdotH);
            }

            float fresnel_w = pow(1.0 - VdotH, 5.0);

            float3 diffuse_brdf = (1.0 / kPi) * baseColor.rgb;

            float3 dielectric_fresnel = lerp(dielectric_f0, float3(specular), fresnel_w);

            float max_fresnel =
                max(dielectric_fresnel.r, max(dielectric_fresnel.g, dielectric_fresnel.b));

            float3 dielectric_brdf =
                dielectric_fresnel * specular_brdf + (1.0 - max_fresnel) * diffuse_brdf;

            float3 metal_fresnel = baseColor.rgb + (1.0 - baseColor.rgb) * fresnel_w;
            float3 metal_brdf    = metal_fresnel * specular_brdf;

            float3 material = lerp(dielectric_brdf, metal_brdf, metallic);

            color += material * lightRadiance * NdotL;
        }
    }

    float3 ambient =
        frame.ambientColor
        * frame.ambientIntensity
        * baseColor.rgb
        * (1.0 - metallic)
        * occlusion;

    output.color = float4((color + ambient + emissive) * frame.exposure, alpha);
    return output;
}

