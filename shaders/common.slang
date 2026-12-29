static const float kPi = 3.14159265358979323846;

static float heaviside(float x)
{
    return x > 0.0 ? 1.0 : 0.0;
}

static float visibilitySmithGgx(float alpha, float NdotL, float NdotV, float HdotL, float HdotV)
{
    float alpha2 = alpha * alpha;

    float denominator =
        2.0
        * (NdotV * sqrt(alpha2 + (1.0 - alpha2) * NdotL * NdotL)
           + NdotL * sqrt(alpha2 + (1.0 - alpha2) * NdotV * NdotV));

    return heaviside(HdotL) * heaviside(HdotV) / denominator;
}

static float fresnelSchlickWeight(float VdotH)
{
    return pow(1.0 - VdotH, 5.0);
}

static float3 toneMapPbrNeutral(float3 color)
{
    const float startCompression = 0.8 - 0.04;
    const float desaturation     = 0.15;

    float x      = min(color.r, min(color.g, color.b));
    float offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
    color -= offset;

    float peak = max(color.r, max(color.g, color.b));

    if (peak < startCompression)
    {
        return color;
    }

    const float d       = 1.0 - startCompression;
    float       newPeak = 1.0 - d * d / (peak + d - startCompression);
    color *= newPeak / peak;

    float g = 1.0 - 1.0 / (desaturation * (peak - newPeak) + 1.0);

    return lerp(color, float3(newPeak), g);
}
