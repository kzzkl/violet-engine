#include "common.hlsli"

struct constant_data
{
    float2 depth_to_view;
    float radius;
    float falloff;
    uint depth_buffer;
    uint dst_mip0;
    uint dst_mip1;
    uint dst_mip2;
    uint dst_mip3;
    uint dst_mip4;
    uint perspective;
};
PushConstant(constant_data, constant);

groupshared float gs_depth[8][8];

float get_view_space_depth(float depth)
{
    if (depth == 0.0)
    {
        return 32768.0;
    }

    float z;

    if (constant.perspective)
    {
        z = constant.depth_to_view.x / (constant.depth_to_view.y - depth);
    }
    else
    {
        z = constant.depth_to_view.x * depth + constant.depth_to_view.y;
    }

    return clamp(z, 0.0, 32768.0);
}

float reduce_depth(float depth0, float depth1, float depth2, float depth3)
{
    float max_depth = max(max(depth0, depth1), max(depth2, depth3));

    const float depth_range_scale_factor = 0.75;
    float radius = depth_range_scale_factor * constant.radius;
    float falloff_range = (constant.falloff + 0.01) * radius;
    float falloff_from  = radius * (1.0 - constant.falloff);

    float falloff_mul = -1.0 / falloff_range;
    float falloff_add = falloff_from / falloff_range + 1.0;

    float weight0 = saturate((max_depth - depth0) * falloff_mul + falloff_add);
    float weight1 = saturate((max_depth - depth1) * falloff_mul + falloff_add);
    float weight2 = saturate((max_depth - depth2) * falloff_mul + falloff_add);
    float weight3 = saturate((max_depth - depth3) * falloff_mul + falloff_add);

    float weight_sum = weight0 + weight1 + weight2 + weight3;
    return (weight0 * depth0 + weight1 * depth1 + weight2 * depth2 + weight3 * depth3) / weight_sum;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void cs_main(
    uint3 dtid : SV_DispatchThreadID,
    uint3 gid : SV_GroupID,
    uint3 gtid : SV_GroupThreadID)
{
    Texture2D<float> depth_buffer = ResourceDescriptorHeap[constant.depth_buffer];

    uint width;
    uint height;
    depth_buffer.GetDimensions(width, height);

    SamplerState point_clamp_sampler = get_point_clamp_sampler();

    float4 depths = depth_buffer.GatherRed(point_clamp_sampler, (dtid.xy * 2 + 1.0) / float2(width, height));
    float depth0 = get_view_space_depth(depths.w);
    float depth1 = get_view_space_depth(depths.z);
    float depth2 = get_view_space_depth(depths.x);
    float depth3 = get_view_space_depth(depths.y);

    // Mip 0
    {
        RWTexture2D<float> dst_mip0 = ResourceDescriptorHeap[constant.dst_mip0];
        uint2 base_coord = dtid.xy * 2;

        dst_mip0[base_coord + uint2(0, 0)] = depth0;
        dst_mip0[base_coord + uint2(1, 0)] = depth1;
        dst_mip0[base_coord + uint2(0, 1)] = depth2;
        dst_mip0[base_coord + uint2(1, 1)] = depth3;
    }

    // Mip 1
    if (constant.dst_mip1 != 0)
    {
        float depth = reduce_depth(depth0, depth1, depth2, depth3);

        RWTexture2D<float> dst_mip1 = ResourceDescriptorHeap[constant.dst_mip1];
        dst_mip1[dtid.xy] = depth;
        gs_depth[gtid.x][gtid.y] = depth;
    }

    GroupMemoryBarrierWithGroupSync();

    // Mip 2
    if (constant.dst_mip2 != 0 && all((gtid.xy % 2) == 0))
    {
        float depth = reduce_depth(
            gs_depth[gtid.x + 0][gtid.y + 0],
            gs_depth[gtid.x + 1][gtid.y + 0],
            gs_depth[gtid.x + 0][gtid.y + 1],
            gs_depth[gtid.x + 1][gtid.y + 1]);

        RWTexture2D<float> dst_mip2 = ResourceDescriptorHeap[constant.dst_mip2];
        dst_mip2[dtid.xy / 2] = depth;
        gs_depth[gtid.x][gtid.y] = depth;
    }

    GroupMemoryBarrierWithGroupSync();

    // Mip 3
    if (constant.dst_mip3 != 0 && all((gtid.xy % 4) == 0))
    {
        float depth = reduce_depth(
            gs_depth[gtid.x + 0][gtid.y + 0],
            gs_depth[gtid.x + 2][gtid.y + 0],
            gs_depth[gtid.x + 0][gtid.y + 2],
            gs_depth[gtid.x + 2][gtid.y + 2]);
        
        RWTexture2D<float> dst_mip3 = ResourceDescriptorHeap[constant.dst_mip3];
        dst_mip3[dtid.xy / 4] = depth;
        gs_depth[gtid.x][gtid.y] = depth;
    }

    GroupMemoryBarrierWithGroupSync();

    // Mip 4
    if (constant.dst_mip4 != 0 && all((gtid.xy % 8) == 0))
    {
        float depth = reduce_depth(
            gs_depth[gtid.x + 0][gtid.y + 0],
            gs_depth[gtid.x + 4][gtid.y + 0],
            gs_depth[gtid.x + 0][gtid.y + 4],
            gs_depth[gtid.x + 4][gtid.y + 4]);

        RWTexture2D<float> dst_mip4 = ResourceDescriptorHeap[constant.dst_mip4];
        dst_mip4[dtid.xy / 8] = depth;
        gs_depth[gtid.x][gtid.y] = depth; 
    }
}