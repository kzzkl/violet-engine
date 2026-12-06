#include "material.hlsli"
#include "virtual_shadow_map/vsm_common.hlsli"

struct constant_data
{
    uint vsm_buffer;
    uint virtual_page_table;
    uint physical_shadow_map;
    uint draw_infos;
    float slope_scale_depth_bias;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);

struct vs_output
{
    float4 position_cs : SV_POSITION;
    float3 position_ndc : POSITION_NDC;
    uint vsm_id : VSM_ID;

    float2 uv : TEXCOORD;

#ifdef SHADER_VARIANT_OPACITY_CUTOFF
    uint opacity_mask : OPACITY_MASK;
    uint opacity_cutoff : OPACITY_CUTOFF;
#endif

    bool is_static : IS_STATIC;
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
        return output;
    }
#endif

    StructuredBuffer<vsm_data> vsms = ResourceDescriptorHeap[constant.vsm_buffer];
    vsm_data vsm = vsms[draw_info.vsm_id];

    float4 position_cs = mul(vsm.matrix_vp, mul(mesh.get_model_matrix(), float4(mesh.get_position(), 1.0)));

    output.position_cs = position_cs;
    output.position_ndc = position_cs.xyz / position_cs.w;
    output.vsm_id = draw_info.vsm_id;

    output.uv = mesh.get_uv();
    output.is_static = mesh.is_static();

#ifdef SHADER_VARIANT_OPACITY_CUTOFF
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

    float3 position_ndc = input.position_ndc;

    float2 vsm_uv = position_ndc.xy * 0.5 + 0.5;

    float2 virtual_page_coord_f = vsm_uv * VIRTUAL_PAGE_TABLE_SIZE;
    uint2 virtual_page_coord = floor(virtual_page_coord_f);
    float2 virtual_page_local_uv = frac(virtual_page_coord_f);

    StructuredBuffer<uint> virtual_page_table = ResourceDescriptorHeap[constant.virtual_page_table];
    uint virtual_page_index = get_virtual_page_index(input.vsm_id, virtual_page_coord);
    vsm_virtual_page virtual_page = vsm_virtual_page::unpack(virtual_page_table[virtual_page_index]);

    float slope_scale_depth_bias = max(abs(ddx(position_ndc.z)), abs(ddy(position_ndc.z))) * constant.slope_scale_depth_bias;
    position_ndc.z -= slope_scale_depth_bias;

    if ((input.is_static && (virtual_page.flags & VIRTUAL_PAGE_FLAG_RENDERING) == 0) ||
        (!input.is_static && !virtual_page.valid()))
    {
        return;
    }

    uint2 physical_texel = virtual_page.get_physical_texel(virtual_page_local_uv);
    RWTexture2DArray<uint> physical_shadow_map = ResourceDescriptorHeap[constant.physical_shadow_map];
    InterlockedMax(physical_shadow_map[uint3(physical_texel, input.is_static ? 1 : 0)], asuint(position_ndc.z));
}