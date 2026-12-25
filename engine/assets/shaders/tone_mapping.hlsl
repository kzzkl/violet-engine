#include "common.hlsli"

static const uint TONE_MAPPING_MODE_AGX = 0;
static const uint TONE_MAPPING_MODE_AGX_PUNCHY = 1;
static const uint TONE_MAPPING_MODE_ACES = 2;
static const uint TONE_MAPPING_MODE_KHRONOS_PBR_NEUTRAL = 3;

struct constant_data
{
    uint hdr;
    uint ldr;

    uint blue_noise;
    uint blue_noise_slice;
    float2 blue_noise_size_inv;
    uint mode;
};
PushConstant(constant_data, constant);

static const float NOISE_GRANULARITY = 0.5 / 255.0;

float3 linear_to_srgb(float3 color)
{
    float3 low = color * 12.92;
    float3 high = 1.055 * pow(color, 1.0 / 2.4) - 0.055;

    return lerp(high, low, color <= 0.0031308);
}

// AgX (Benjamin Wrensch / Troy Sobotka minimal implementation)
float3 agx_default_contrast_approx(float3 x)
{
    float3 x2 = x * x;
    float3 x4 = x2 * x2;

    return + 15.5     * x4 * x2
           - 40.14    * x4 * x
           + 31.96    * x4
           - 6.868    * x2 * x
           + 0.4298   * x2
           + 0.1191   * x
           - 0.00232;
}

float3 agx_look_punchy(float3 color)
{
    const float3 lw = float3(0.2126, 0.7152, 0.0722);
    const float3 power = float3(1.35, 1.35, 1.35);
    const float saturation = 1.4;

    color = pow(max(color, 0.0), power);
    float luma = dot(color, lw);
    return luma + saturation * (color - luma);
}

float3 tone_map_agx(float3 color, bool punchy)
{
    static const float3x3 agx_mat = float3x3(
        0.842479062253094,  0.0784335999999992, 0.0792237451477643,
        0.0423282422610123, 0.878468636469772,  0.0791661274605434,
        0.0423756549057051, 0.0784336,          0.879142973793104
    );

    static const float3x3 agx_mat_inv = float3x3(
        1.19687900512017,    -0.0980208811401368, -0.0990297440797205,
        -0.0528968517574562,  1.15190312990417,   -0.0989611768448433,
        -0.0529716355144438, -0.0980434501171241,  1.15107367264116
    );

    const float min_ev = -12.47393;
    const float max_ev = 4.026069;

    color = mul(agx_mat, color);
    color = clamp(log2(max(color, 1e-10)), min_ev, max_ev);
    color = (color - min_ev) / (max_ev - min_ev);
    color = agx_default_contrast_approx(color);

    if (punchy)
    {
        color = agx_look_punchy(color);
    }

    color = mul(agx_mat_inv, color);
    return pow(saturate(color), 2.2);
}

// ACES (Stephen Hill RRT + ODT fit)
float3 rrt_and_odt_fit(float3 v)
{
    float3 a = v * (v + 0.0245786) - 0.000090537;
    float3 b = v * (0.983729 * v + 0.4329510) + 0.238081;
    return a / b;
}

float3 tone_map_aces(float3 color)
{
    static const float3x3 aces_input_mat = float3x3(
        0.59719, 0.35458, 0.04823,
        0.07600, 0.90834, 0.01566,
        0.02840, 0.13383, 0.83777
    );

    static const float3x3 aces_output_mat = float3x3(
        1.60475, -0.53108, -0.07367,
        -0.10208, 1.10813, -0.00605,
        -0.00327, -0.07276, 1.07602
    );

    color = mul(aces_input_mat, color);
    color = rrt_and_odt_fit(color);
    color = mul(aces_output_mat, color);
    return saturate(color);
}

// Khronos PBR Neutral
float3 tone_map_khronos_pbr_neutral(float3 color)
{
    const float start_compression = 0.8 - 0.04;
    const float desaturation = 0.15;

    float x = min(color.r, min(color.g, color.b));
    float offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
    color -= offset;

    float peak = max(color.r, max(color.g, color.b));
    if (peak < start_compression)
    {
        return saturate(color);
    }

    const float d = 1.0 - start_compression;
    float new_peak = 1.0 - d * d / (peak + d - start_compression);
    color *= new_peak / peak;

    float g = 1.0 - 1.0 / (desaturation * (peak - new_peak) + 1.0);
    return saturate(lerp(color, new_peak.xxx, g));
}

[shader("compute")]
[numthreads(8, 8, 1)]
void cs_main(uint3 dtid : SV_DispatchThreadID)
{
    Texture2D<float4> hdr = ResourceDescriptorHeap[constant.hdr];

    uint width;
    uint height;
    hdr.GetDimensions(width, height);

    if (dtid.x >= width || dtid.y >= height)
    {
        return;
    }

    float3 color = max(hdr[dtid.xy].rgb, 0.0);

    switch (constant.mode)
    {
    case TONE_MAPPING_MODE_AGX:
        color = tone_map_agx(color, false);
        break;
    case TONE_MAPPING_MODE_AGX_PUNCHY:
        color = tone_map_agx(color, true);
        break;
    case TONE_MAPPING_MODE_ACES:
        color = tone_map_aces(color);
        break;
    case TONE_MAPPING_MODE_KHRONOS_PBR_NEUTRAL:
        color = tone_map_khronos_pbr_neutral(color);
        break;
    default:
        break;
    }

    color = linear_to_srgb(saturate(color));

    if (constant.blue_noise != 0)
    {
        SamplerState point_repeat_sampler = get_point_repeat_sampler();
        Texture2DArray<float> blue_noise = ResourceDescriptorHeap[constant.blue_noise];

        float noise = blue_noise.SampleLevel(point_repeat_sampler, float3(dtid.xy * constant.blue_noise_size_inv, constant.blue_noise_slice), 0);
        noise = lerp(-NOISE_GRANULARITY, NOISE_GRANULARITY, noise);

        color = saturate(color + noise);
    }

    RWTexture2D<float4> ldr = ResourceDescriptorHeap[constant.ldr];
    ldr[dtid.xy] = float4(color, 1.0);
}