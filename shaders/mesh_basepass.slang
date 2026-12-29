#include "ShaderInterfaceTypes.hpp"
#include "common.slang"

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

static float2 transformUv(TextureTransformData transform, float2 uv)
{
    float2 p = transform.scale * uv;
    float  c = cos(transform.rotation);
    float  s = sin(transform.rotation);

    return float2(c * p.x + s * p.y, c * p.y - s * p.x) + transform.offset;
}

static float4 sampleTexture(TextureInfoData info, float2 uvs[2])
{
    Texture2D<float4> image   = ResourceDescriptorHeap[info.imageSlot];
    SamplerState      sampler = SamplerDescriptorHeap[info.samplerSlot];

    return image.Sample(sampler, transformUv(info.transform, uvs[info.texCoord]));
}

static float distributionGgx(float alpha, float NdotH)
{
    float alpha2 = alpha * alpha;
    float f      = NdotH * NdotH * (alpha2 - 1.0) + 1.0;

    return alpha2 * heaviside(NdotH) / (kPi * f * f);
}

static float3 splitSum(float3 f0, float3 f90, float2 AB)
{
    return f0 * AB.x + f90 * AB.y;
}

static float3 mapNormalMikkTSpace(VSOutput v, MaterialData mat)
{
    float3 N = v.normal;
    float3 T = v.tangent.xyz;
    float3 B = cross(N, T) * v.tangent.w;

    float3 n =
        (sampleTexture(mat.normalTexture, v.uvs).rgb * 2.0 - 1.0)
        * float3(mat.normalScale, mat.normalScale, 1.0);
    n = normalize(n);

    return normalize(T * n.x + B * n.y + N * n.z);
}

static float rangeAttenuation(float distance, float range)
{
    float attenuation = 1.0 / (distance * distance);

    if (!isinf(range))
    {
        attenuation *= max(min(1.0 - pow(distance / range, 4.0), 1.0), 0.0);
    }

    return attenuation;
}

static float spotAttenuation(LightInstanceData light, float3 L)
{
    float cosAngleToSpotAxis = dot(light.direction, -L);
    float angularAttenuation =
        saturate(cosAngleToSpotAxis * light.lightAngleScale + light.lightAngleOffset);

    return angularAttenuation * angularAttenuation;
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
        N = mapNormalMikkTSpace(input, mat);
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
        * sampleTexture(mat.baseColorTexture, input.uvs)
        * mat.baseColorFactor;

    if ((mat.flags & kMaterialFlagAlphaMask) != 0u && baseColor.a < mat.alphaCutoff)
    {
        discard;
    }

    float alpha =
        ((mat.flags & kMaterialFlagAlphaBlend) != 0u) ? baseColor.a : 1.0;

    float4 metallicRoughness =
        sampleTexture(mat.metallicRoughnessTexture, input.uvs);

    float metallic  = mat.metallicFactor * metallicRoughness.b;
    float roughness = mat.roughnessFactor * metallicRoughness.g;

    float3 emissive =
        mat.emissiveFactor * sampleTexture(mat.emissiveTexture, input.uvs).rgb;

    float occlusion =
        1.0
        + mat.occlusionStrength * (sampleTexture(mat.occlusionTexture, input.uvs).r - 1.0);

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

    float specular =
        mat.specularFactor * sampleTexture(mat.specularTexture, input.uvs).a;

    float3 specularColor =
        mat.specularColorFactor * sampleTexture(mat.specularColorTexture, input.uvs).rgb;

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

            lightRadiance =
                lightInstanceData.color
                * lightInstanceData.intensity
                * rangeAttenuation(distanceToLight, lightInstanceData.range);

            if (lightInstanceData.type == LightType::Spot)
            {
                lightRadiance *= spotAttenuation(lightInstanceData, L);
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
                    visibilitySmithGgx(alphaRoughness, NdotL, NdotV, HdotL, HdotV)
                    * distributionGgx(alphaRoughness, NdotH);
            }

            float fresnel_w = fresnelSchlickWeight(VdotH);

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

    TextureCube<float4> diffuseCube  = ResourceDescriptorHeap[frame.environmentDiffuseImageSlot];
    TextureCube<float4> specularCube = ResourceDescriptorHeap[frame.environmentSpecularImageSlot];
    Texture2D<float4>   brdfTable    = ResourceDescriptorHeap[frame.brdfTableImageSlot];
    SamplerState        sampler      = SamplerDescriptorHeap[frame.environmentSamplerSlot];

    float  NdotV = saturate(dot(N, V));
    float3 R     = reflect(-V, N);
    float  mip   = roughness * float(frame.environmentMipCount - 1u);

    float3 diffuseLight  = diffuseCube.SampleLevel(sampler, N, 0.0).rgb;
    float3 specularLight = specularCube.SampleLevel(sampler, R, mip).rgb;
    float2 AB            = brdfTable.SampleLevel(sampler, float2(NdotV, roughness), 0.0).rg;

    float3 metal             = specularLight * splitSum(baseColor.rgb, float3(1.0), AB);
    float3 dielectricFresnel = splitSum(dielectric_f0, float3(specular), AB);
    float3 dielectric        = lerp(diffuseLight * baseColor.rgb, specularLight, dielectricFresnel);

    float3 environment = lerp(dielectric, metal, metallic) * occlusion;

    output.color =
        float4(toneMapPbrNeutral((color + environment + emissive) * frame.exposure), alpha);
    return output;
}

