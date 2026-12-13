#include "material.hlsli"
#include "virtual_shadow_map/vsm_common.hlsli"

struct constant_data
{
    uint draw_infos;
    uint vsm_bounds;
    float slope_depth_bias_scale;
    float max_slope_depth_bias;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);

StructuredBuffer<vsm_data> vsms : register(t0, space2);
StructuredBuffer<uint> virtual_page_table : register(t1, space2);
RWTexture2DArray<uint> physical_shadow_map : register(u2, space2);

struct vs_output
{
    float4 position_cs : SV_POSITION;
    float depth_bias : DEPTH_BIAS;
    uint vsm_id : VSM_ID;

#ifdef SHADER_VARIANT_OPACITY_CUTOFF
    float2 uv : TEXCOORD;
    uint opacity_mask : OPACITY_MASK;
    uint opacity_cutoff : OPACITY_CUTOFF;
#endif

    bool is_static : IS_STATIC;

    float4 clip_distance : SV_ClipDistance0;
};

vs_output vs_main(uint vertex_id : SV_VertexID, uint draw_id : SV_InstanceID)
{
    vs_output output;

#ifndef SHADER_VARIANT_CLUSTER
    StructuredBuffer<vsm_mesh_draw_info> mesh_draw_infos = ResourceDescriptorHeap[constant.draw_infos];
    vsm_mesh_draw_info draw_info = mesh_draw_infos[draw_id];

    mesh mesh = load_mesh(draw_info, vertex_id, scene.mesh_buffer, scene.section_buffer);
#else
    StructuredBuffer<vsm_cluster_draw_info> cluster_draw_infos = ResourceDescriptorHeap[constant.draw_infos];
    vsm_cluster_draw_info draw_info = cluster_draw_infos[draw_id];

    bool is_degenerate;
    mesh mesh = load_cluster(draw_info, vertex_id, scene.mesh_buffer, scene.cluster_stream, is_degenerate);

    if (is_degenerate)
    {
        output.position_cs = float4(0.0, 0.0, 0.0, 1.0);
        output.depth_bias = 0.0;
        output.clip_distance = 1.0;
        return output;
    }
#endif

    vsm_data vsm = vsms[draw_info.vsm_id];

    output.position_cs = mul(vsm.matrix_vp, mesh.get_position_ws());
    output.vsm_id = draw_info.vsm_id;

    float3x3 light_matrix = mul((float3x3)vsm.matrix_v, (float3x3)mesh.get_model_matrix());
    float n_dot_l = abs(normalize(mul(light_matrix, mesh.get_normal())).z);

    float slope = n_dot_l > 0.0 ? sqrt(saturate(1.0 - n_dot_l * n_dot_l)) / n_dot_l : constant.max_slope_depth_bias;
    slope = min(slope, constant.max_slope_depth_bias);

    float depth_per_texel = vsm.texel_size / (2.0 * vsm.view_z_radius);

    output.depth_bias = constant.slope_depth_bias_scale * slope * depth_per_texel;

    output.is_static = mesh.is_static();

    StructuredBuffer<vsm_bounds> vsm_bounds = ResourceDescriptorHeap[constant.vsm_bounds];

    uint4 page_bounds = output.is_static ? vsm_bounds[draw_info.vsm_id].invalidated_bounds : vsm_bounds[draw_info.vsm_id].required_bounds;

    const float page_to_ndc = 2.0 / float(VIRTUAL_PAGE_TABLE_SIZE);
    float2 ndc_min = float2(page_bounds.x, page_bounds.y) * page_to_ndc - 1.0;
    float2 ndc_max = float2(page_bounds.z + 1u, page_bounds.w + 1u) * page_to_ndc - 1.0;

    float w = output.position_cs.w;
    output.clip_distance.x = output.position_cs.x - ndc_min.x * w;
    output.clip_distance.y = ndc_max.x * w - output.position_cs.x;
    output.clip_distance.z = output.position_cs.y - ndc_min.y * w;
    output.clip_distance.w = ndc_max.y * w - output.position_cs.y;

#ifdef SHADER_VARIANT_OPACITY_CUTOFF
    output.uv = mesh.get_uv();

    material_common material = load_material<material_common>(scene.material_buffer, mesh.get_material_address());
    output.opacity_mask = material.get_opacity_mask();
    output.opacity_cutoff = material.get_opacity_cutoff();
#endif

    return output;
}

void fs_main(vs_output input)
{
#ifdef SHADER_VARIANT_OPACITY_CUTOFF
    Texture2D<float4> opacity_mask = ResourceDescriptorHeap[input.opacity_mask];
    SamplerState point_repeat_sampler = get_point_repeat_sampler();

    float mask = opacity_mask.Sample(point_repeat_sampler, input.uv).a;
    clip(mask * 255.0 - input.opacity_cutoff);
#endif

    uint2 virtual_texel = uint2(input.position_cs.x, float(VIRTUAL_RESOLUTION) - input.position_cs.y);
    uint2 virtual_page_coord = virtual_texel / PAGE_RESOLUTION;
    uint2 virtual_page_texel = virtual_texel % PAGE_RESOLUTION;

    uint virtual_page_index = get_virtual_page_index(input.vsm_id, virtual_page_coord);
    vsm_virtual_page virtual_page = vsm_virtual_page::unpack(virtual_page_table[virtual_page_index]);

    if ((input.is_static && (virtual_page.flags & VIRTUAL_PAGE_FLAG_RENDERING) == 0) ||
        (!input.is_static && !virtual_page.valid()))
    {
        return;
    }

    float depth = input.position_cs.z - input.depth_bias;

    uint2 physical_texel = virtual_page.get_physical_texel(virtual_page_texel);
    InterlockedMax(physical_shadow_map[uint3(physical_texel, input.is_static ? 1 : 0)], asuint(depth));
}