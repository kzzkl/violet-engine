#ifndef VSM_CULL_HLSLI
#define VSM_CULL_HLSLI

#include "virtual_shadow_map/vsm_common.hlsli"
#include "utils.hlsli"

struct section_batch
{
    uint section_id;
    uint geometry_batch_id;
};

struct section_batch_range
{
    uint instance_count;
    uint instance_offset;
};

struct cluster_batch
{
    uint geometry_batch_id;
};

struct cluster_batch_range
{
    uint instance_count;
    uint instance_offset;
};

struct vsm_visible_mesh
{
    uint instance_id;
    uint instance_offset;
    uint vsm_id;
};

struct vsm_visible_cluster
{
    uint instance_id;
    uint cluster_id;
    uint instance_offset;
    uint vsm_id;
};

bool vsm_cull(
    uint vsm_id,
    uint4 page_bounds,
    float3 bounds_center_vs,
    float3 bounds_extent_vs,
    bool is_static,
    vsm_data vsm,
    StructuredBuffer<uint> virtual_page_table
#ifdef USE_OCCLUSION
    ,
    StructuredBuffer<uint4> physical_page_table,
    Texture2D<float> hzb,
    SamplerState hzb_sampler
#endif
    )
{
    float3 bounds_min_vs = bounds_center_vs - bounds_extent_vs;
    float3 bounds_max_vs = bounds_center_vs + bounds_extent_vs;

    float nearest_z = bounds_min_vs.z;

    float4 projected_aabb = project_aabb_orthographic(bounds_min_vs, bounds_max_vs, vsm.matrix_p[0][0], vsm.matrix_p[1][1]);
    projected_aabb = projected_aabb * 0.5 + 0.5;

    float4 projected_page_bounds = projected_aabb * VIRTUAL_PAGE_TABLE_SIZE;
    uint4 overlap_page_bounds;
    overlap_page_bounds.xy = max(0.0, floor(projected_page_bounds.xy));
    overlap_page_bounds.zw = max(0.0, floor(projected_page_bounds.zw));

    projected_aabb *= VIRTUAL_RESOLUTION;

    overlap_page_bounds.xy = max(overlap_page_bounds.xy, page_bounds.xy);
    overlap_page_bounds.zw = min(overlap_page_bounds.zw, page_bounds.zw);

    if (overlap_page_bounds.x > overlap_page_bounds.z || overlap_page_bounds.y > overlap_page_bounds.w)
    {
        return false;
    }

    float depth = nearest_z * vsm.matrix_p[2][2] + vsm.matrix_p[2][3];

    uint vsm_base = vsm_id * VIRTUAL_PAGE_TABLE_PAGE_COUNT;
    for (uint y = overlap_page_bounds.y; y <= overlap_page_bounds.w; ++y)
    {
        uint row_base = vsm_base + y * VIRTUAL_PAGE_TABLE_SIZE;
        for (uint x = overlap_page_bounds.x; x <= overlap_page_bounds.z; ++x)
        {
            vsm_virtual_page virtual_page = vsm_virtual_page::unpack(virtual_page_table[row_base + x]);

            if ((is_static && (virtual_page.flags & VIRTUAL_PAGE_FLAG_RENDERING) == 0) ||
                (!is_static && (virtual_page.flags & VIRTUAL_PAGE_FLAG_VISIBLE) == 0))
            {
                continue;
            }

            float2 virtual_texel_offset = float2(x, y) * PAGE_RESOLUTION;

            float4 page_aabb;
            page_aabb.xy = max(virtual_texel_offset, projected_aabb.xy);
            page_aabb.zw = min(virtual_texel_offset + PAGE_RESOLUTION, projected_aabb.zw);

            float width = page_aabb.z - page_aabb.x;
            float height = page_aabb.w - page_aabb.y;

            if (width < 1.0 || height < 1.0)
            {
                continue;
            }

#ifdef USE_OCCLUSION
            uint physical_page_index = get_physical_page_index(virtual_page.physical_page_coord);
            vsm_physical_page physical_page = vsm_physical_page::unpack(physical_page_table[physical_page_index]);

            if (physical_page.flags & PHYSICAL_PAGE_FLAG_HZB_DIRTY)
            {
                return true;
            }

            float2 physical_texel_offset = virtual_page.physical_page_coord * PAGE_RESOLUTION;

            page_aabb.xy = page_aabb.xy - virtual_texel_offset + physical_texel_offset;
            page_aabb.zw = page_aabb.zw - virtual_texel_offset + physical_texel_offset;

            float level = clamp(ceil(log2(max(width, height))), 0.0, 5.0);
            bool visible = hzb.SampleLevel(hzb_sampler, (page_aabb.xy + page_aabb.zw) * 0.5 / PHYSICAL_RESOLUTION, level) < depth;

            if (visible)
            {
                return true;
            }
#else
            return true;
#endif
        }
    }

    return false;
}
#endif