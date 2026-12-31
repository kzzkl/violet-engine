
#include "shader_configs/material_config.hlsli"
#include "cluster.hlsli"
#include "visibility/visibility_utils.hlsli"

struct constant_data
{
    uint draw_infos;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);
ConstantBuffer<camera_data> camera : register(b0, space2);

struct vs_output
{
    float4 position_cs : SV_POSITION;
    uint instance_id : INSTANCE_ID;

#ifdef SHADER_VARIANT_CLUSTER
    uint cluster_id : CLUSTER_ID;
#endif

#ifdef SHADER_VARIANT_OPACITY_CUTOFF
    float2 uv : TEXCOORD;
    uint opacity_mask : OPACITY_MASK;
    uint opacity_cutoff : OPACITY_CUTOFF;
#endif
};

vs_output vs_main(uint vertex_id : SV_VertexID, uint draw_id : SV_InstanceID)
{
    vs_output output;

#ifndef SHADER_VARIANT_CLUSTER
    StructuredBuffer<mesh_draw_info> mesh_draw_infos = ResourceDescriptorHeap[constant.draw_infos];
    mesh_draw_info draw_info = mesh_draw_infos[draw_id];

    mesh mesh = load_mesh(draw_info, vertex_id, scene.mesh_buffer, scene.section_buffer);
#else
    StructuredBuffer<cluster_draw_info> cluster_draw_infos = ResourceDescriptorHeap[constant.draw_infos];
    cluster_draw_info draw_info = cluster_draw_infos[draw_id];

    bool is_degenerate;
    mesh mesh = load_cluster(draw_info, vertex_id, scene.mesh_buffer, scene.cluster_stream, is_degenerate);

    if (is_degenerate)
    {
        output.position_cs = float4(0.0, 0.0, 0.0, 1.0);
        return output;
    }

    output.cluster_id = draw_info.cluster_id;
#endif

    material_data material = load_material<material_data>(scene.material_buffer, mesh.get_material_address());

    material_context context;
    context.scene = scene;
    context.camera = camera;

    material::varying varying = material.data.evaluate_varying(context, mesh);

    output.position_cs = varying.position_cs;
    output.instance_id = draw_info.instance_id;

#ifdef SHADER_VARIANT_OPACITY_CUTOFF
    output.uv = varying.uv;
    output.opacity_mask = material.common.get_opacity_mask();
    output.opacity_cutoff = material.common.get_opacity_cutoff();
#endif

    return output;
}

uint2 fs_main(vs_output input, uint primitive_id : SV_PrimitiveID) : SV_Target0
{
#ifdef SHADER_VARIANT_OPACITY_CUTOFF
    Texture2D<float4> opacity_mask = ResourceDescriptorHeap[input.opacity_mask];
    SamplerState linear_repeat_sampler = get_linear_repeat_sampler();

    float mask = opacity_mask.Sample(linear_repeat_sampler, input.uv).a;
    clip(mask * 255.0 - input.opacity_cutoff);
#endif

#ifdef SHADER_VARIANT_CLUSTER
    return pack_visibility(input.instance_id, (input.cluster_id << 8) | primitive_id);
#else
    return pack_visibility(input.instance_id, primitive_id);
#endif
}