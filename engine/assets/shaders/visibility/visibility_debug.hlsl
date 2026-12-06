#include "shader_configs/material_config.hlsli"
#include "cluster.hlsli"
#include "material.hlsli"
#include "utils.hlsli"

struct constant_data
{
    uint draw_infos;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);
ConstantBuffer<camera_data> camera : register(b0, space2);

#ifndef DEBUG_MODE
#define DEBUG_MODE 3
#endif

#define DEBUG_MODE_CLUSTER 1
#define DEBUG_MODE_CLUSTER_NODE 2
#define DEBUG_MODE_TRIANGLE 3

struct vs_output
{
    float4 position_cs : SV_POSITION;

#if DEBUG_MODE == DEBUG_MODE_CLUSTER
    uint cluster_id : CLUSTER_ID;
#elif DEBUG_MODE == DEBUG_MODE_CLUSTER_NODE
    uint cluster_node_id : CLUSTER_NODE_ID;
#elif DEBUG_MODE == DEBUG_MODE_TRIANGLE
    uint primitive_offset : PRIMITIVE_OFFSET;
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
#endif

    material_data material = load_material<material_data>(scene.material_buffer, mesh.get_material_address());

    material_context context;
    context.scene = scene;
    context.camera = camera;

    material::varying varying = material.data.evaluate_varying(context, mesh);

    output.position_cs = varying.position_cs;

#if DEBUG_MODE == DEBUG_MODE_CLUSTER
    output.cluster_id = draw_info.cluster_id;
#elif DEBUG_MODE == DEBUG_MODE_CLUSTER_NODE
    StructuredBuffer<cluster_data> clusters = ResourceDescriptorHeap[scene.cluster_buffer];
    cluster_data cluster = clusters[draw_info.cluster_id];
    output.cluster_node_id = cluster.cluster_node;
#elif DEBUG_MODE == DEBUG_MODE_TRIANGLE

#ifdef SHADER_VARIANT_CLUSTER
    output.primitive_offset = draw_info.cluster_id ^ 0x85ebca6b;
#else
    output.primitive_offset = 0;
#endif

#endif

#ifdef SHADER_VARIANT_OPACITY_CUTOFF
    output.uv = varying.uv;
    output.opacity_mask = material.common.get_opacity_mask();
    output.opacity_cutoff = material.common.get_opacity_cutoff();
#endif

    return output;
}

float4 fs_main(vs_output input, uint primitive_id : SV_PrimitiveID) : SV_Target0
{
#ifdef SHADER_VARIANT_OPACITY_CUTOFF
    Texture2D<float4> opacity_mask = ResourceDescriptorHeap[input.opacity_mask];
    SamplerState point_repeat_sampler = get_point_repeat_sampler();

    float mask = opacity_mask.Sample(point_repeat_sampler, input.uv).a;
    clip(mask * 255.0 - input.opacity_cutoff);
#endif

    float3 color;

#if DEBUG_MODE == DEBUG_MODE_CLUSTER
    color = to_color(input.cluster_id);
#elif DEBUG_MODE == DEBUG_MODE_CLUSTER_NODE
    color = to_color(input.cluster_node_id);
#elif DEBUG_MODE == DEBUG_MODE_TRIANGLE
    color = to_color(input.primitive_offset + primitive_id);
#endif

    return float4(color, 1.0);
}