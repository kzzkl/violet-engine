#include "common.hlsli"

struct constant_data
{
    uint hdr;
    uint ldr;

    uint blue_noise;
    uint blue_noise_slice;
    float2 blue_noise_size_inv;
};
PushConstant(constant_data, constant);

static const float NOISE_GRANULARITY = 0.5 / 255.0;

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

    float3 color = hdr[dtid.xy].rgb;

    if (constant.blue_noise != 0)
    {
        SamplerState point_repeat_sampler = get_point_repeat_sampler();
        Texture2DArray<float> blue_noise = ResourceDescriptorHeap[constant.blue_noise];

        float noise = blue_noise.SampleLevel(point_repeat_sampler, float3(dtid.xy * constant.blue_noise_size_inv, constant.blue_noise_slice), 0);
        noise = lerp(-NOISE_GRANULARITY, NOISE_GRANULARITY, noise);

        color += noise;
    }

    float a = 2.51;
    float b = 0.03;
    float c = 2.43;
    float d = 0.59;
    float e = 0.14;

    color = saturate((color * (a * color + b)) / (color * (c * color + d) + e));

    RWTexture2D<float4> ldr = ResourceDescriptorHeap[constant.ldr];
    ldr[dtid.xy] = float4(color, 1.0);
}