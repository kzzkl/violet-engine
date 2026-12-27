#include "common.hlsli"

struct constant_data
{
    float2 scale_offset;
    uint render_target;
    uint histogram;
    float center_weight;
};
PushConstant(constant_data, constant);

static const uint HISTOGRAM_BIN_COUNT = 64;

groupshared uint gs_histogram[HISTOGRAM_BIN_COUNT];

float get_histogram_bin_from_luminance(float luminance, float2 scale_offset)
{
    return saturate(log2(max(luminance, 1e-6)) * scale_offset.x + scale_offset.y);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void cs_main(uint3 dtid : SV_DispatchThreadID, uint3 gtid : SV_GroupThreadID)
{
    Texture2D<float3> render_target = ResourceDescriptorHeap[constant.render_target];

    uint group_thread_index = gtid.y * 8 + gtid.x;
    if (group_thread_index < HISTOGRAM_BIN_COUNT)
    {
        gs_histogram[group_thread_index] = 0;
    }
    GroupMemoryBarrierWithGroupSync();

    uint height;
    uint width;
    render_target.GetDimensions(width, height);

    if (dtid.x < width && dtid.y < height)
    {
        float3 color = render_target[dtid.xy];
        float luminance = get_luminance(color);
        uint bin = (uint)(get_histogram_bin_from_luminance(luminance, constant.scale_offset) * (HISTOGRAM_BIN_COUNT - 1));

        float2 uv = get_compute_uv(dtid.xy, width, height);
        float2 offset = (uv - 0.5) * 2.0;

        const float sigma = 0.6;
        float gaussian = exp(-dot(offset, offset) / (2.0 * sigma * sigma));
        float w = lerp(1.0, gaussian, saturate(constant.center_weight));

        uint weight = max(1u, (uint)round(w * 256.0));
        InterlockedAdd(gs_histogram[bin], weight);
    }

    GroupMemoryBarrierWithGroupSync();

    if (group_thread_index < HISTOGRAM_BIN_COUNT)
    {
        RWStructuredBuffer<uint> histogram = ResourceDescriptorHeap[constant.histogram];
        InterlockedAdd(histogram[group_thread_index], gs_histogram[group_thread_index]);
    }
}