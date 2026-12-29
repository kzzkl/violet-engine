#include "shader_configs/material_config.hlsli"
#include "gbuffer.hlsli"

struct constant_data
{
    uint draw_infos;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);
ConstantBuffer<camera_data> camera : register(b0, space2);

struct vs_output
{
    material::varying varying;

    uint material_address : MATERIAL_ADDRESS;
    uint shading_model : SHADING_MODEL;

#ifdef SHADER_VARIANT_OPACITY_CUTOFF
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
        output.varying.position_cs = float4(0.0, 0.0, 0.0, 1.0);
        return output;
    }
#endif

    output.material_address = mesh.get_material_address();

    material_data material = load_material<material_data>(scene.material_buffer, output.material_address);
    output.shading_model = material.common.get_shading_model();

#ifdef SHADER_VARIANT_OPACITY_CUTOFF
    output.opacity_mask = material.common.get_opacity_mask();
    output.opacity_cutoff = material.common.get_opacity_cutoff();
#endif

    material_context context;
    context.scene = scene;
    context.camera = camera;
    output.varying = material.data.evaluate_varying(context, mesh);

    return output;
}

struct fs_output
{
    float4 albedo : SV_TARGET0;
    float2 material : SV_TARGET1;
    uint normal : SV_TARGET2;
    float3 emissive : SV_TARGET3;
};

fs_output fs_main(vs_output input, bool is_front_face : SV_IsFrontFace)
{
#ifdef SHADER_VARIANT_OPACITY_CUTOFF
    Texture2D<float4> opacity_mask = ResourceDescriptorHeap[input.opacity_mask];
    SamplerState point_repeat_sampler = get_point_repeat_sampler();

    float mask = opacity_mask.Sample(point_repeat_sampler, input.varying.uv).a;
    clip(mask * 255.0 - input.opacity_cutoff);
#endif

    material_context context;
    context.scene = scene;
    context.camera = camera;

    material material_data = load_material_data<material>(scene.material_buffer, input.material_address);

    surface surface = material_data.evaluate_surface(context, input.varying);

    if (!is_front_face)
    {
        surface.normal_ws = -surface.normal_ws;
    }

    gbuffer gbuffer;
    gbuffer.albedo = surface.albedo;
    gbuffer.roughness = surface.roughness;
    gbuffer.metallic = surface.metallic;
    gbuffer.emissive = surface.emissive;
    gbuffer.normal = surface.normal_ws;
    gbuffer.shading_model = input.shading_model;

    fs_output output;
    gbuffer.pack(output.albedo, output.material, output.normal, output.emissive);

    return output;
}