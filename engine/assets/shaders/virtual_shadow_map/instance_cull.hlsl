#include "common.hlsli"
#include "cluster.hlsli"
#include "material.hlsli"
#include "virtual_shadow_map/vsm_cull.hlsli"

struct constant_data
{
    uint vsm_info;
    uint visible_vsm_list;
    uint vsm_buffer;
    uint virtual_page_table;
    uint physical_page_table;
    uint vsm_bounds_buffer;
    uint hzb;
    uint hzb_sampler;
    uint draw_commands;
    uint draw_counts;
    uint draw_infos;
    uint batch_buffer;
    uint cluster_queue;
    uint cluster_queue_state;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);

groupshared uint gs_draw_count;
groupshared uint gs_draw_offset;

[shader("compute")]
[numthreads(64, 1, 1)]
void cs_main(uint3 dtid : SV_DispatchThreadID, uint group_index : SV_GroupIndex)
{
    bool visible = true;

    uint instance_id = dtid.x;
    if (instance_id >= scene.instance_count)
    {
        visible = false;
    }

    RWStructuredBuffer<vsm_info> vsm_info = ResourceDescriptorHeap[constant.vsm_info];
    uint vsm_count = vsm_info[0].visible_vsm_count;
    
    StructuredBuffer<uint> visible_vsm_list = ResourceDescriptorHeap[constant.visible_vsm_list];
    StructuredBuffer<vsm_data> vsms = ResourceDescriptorHeap[constant.vsm_buffer];
    StructuredBuffer<vsm_bounds> vsm_bounds = ResourceDescriptorHeap[constant.vsm_bounds_buffer];

    instance_data instance;
    geometry_data geometry;
    mesh_data mesh;

    if (visible)
    {
        StructuredBuffer<instance_data> instances = ResourceDescriptorHeap[scene.instance_buffer];
        instance = instances[instance_id];

        StructuredBuffer<geometry_data> geometries = ResourceDescriptorHeap[scene.geometry_buffer];
        geometry = geometries[instance.submesh_id];

        StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];
        mesh = meshes[instance.mesh_id];
    }

    bool static_mesh = (mesh.flags & MESH_STATIC) != 0;

    float sphere_vs_radius = geometry.bounding_sphere.w * mesh.scale.w;
    if (sphere_vs_radius <= 0.0)
    {
        visible = false;
    }

    uint draw_queue_rear = 0;
    uint draw_queue[32];

    if (visible)
    {
        for (uint i = 0; i < vsm_count && draw_queue_rear < 32; ++i)
        {
            uint vsm_id = visible_vsm_list[i];
            vsm_data vsm = vsms[vsm_id];

            uint4 page_bounds = static_mesh ? vsm_bounds[vsm_id].invalidated_bounds : vsm_bounds[vsm_id].required_bounds;
            if (page_bounds.x > page_bounds.z || page_bounds.y > page_bounds.w)
            {
                continue;
            }

            float4 sphere_vs = mul(vsm.matrix_v, mul(mesh.matrix_m, float4(geometry.bounding_sphere.xyz, 1.0)));
            sphere_vs.w = sphere_vs_radius;

            StructuredBuffer<uint> virtual_page_table = ResourceDescriptorHeap[constant.virtual_page_table];
    #ifdef USE_OCCLUSION
            StructuredBuffer<uint4> physical_page_table = ResourceDescriptorHeap[constant.physical_page_table];
            Texture2D<float> hzb = ResourceDescriptorHeap[constant.hzb];
            SamplerState hzb_sampler = ResourceDescriptorHeap[constant.hzb_sampler];
            if (vsm_cull(vsm_id, page_bounds, sphere_vs, static_mesh, vsm, virtual_page_table, physical_page_table, hzb, hzb_sampler))
    #else
            if (vsm_cull(vsm_id, page_bounds, sphere_vs, static_mesh, vsm, virtual_page_table))
    #endif
            {
                draw_queue[draw_queue_rear] = vsm_id;
                ++draw_queue_rear;
            }
        }

        visible = draw_queue_rear > 0;
    }

    if (group_index == 0)
    {
        gs_draw_count = 0;
    }
    GroupMemoryBarrierWithGroupSync();

    uint draw_offset;

    if (visible)
    {
        if (geometry.cluster_root != 0xFFFFFFFF)
        {
            RWStructuredBuffer<uint2> cluster_queue = ResourceDescriptorHeap[constant.cluster_queue];
            RWStructuredBuffer<cluster_queue_state_data> cluster_queue_state = ResourceDescriptorHeap[constant.cluster_queue_state];

            uint cluster_node_queue_rear = 0;
            InterlockedAdd(cluster_queue_state[0].cluster_node_queue_rear, draw_queue_rear, cluster_node_queue_rear);

            for (uint i = 0; i < draw_queue_rear; ++i)
            {
                uint2 cluster_queue_item;
                cluster_queue_item.x = draw_queue[i] << 24 | geometry.cluster_root;
                cluster_queue_item.y = instance_id;
                cluster_queue[cluster_node_queue_rear + i] = cluster_queue_item;
            }
        }
        else
        {
            InterlockedAdd(gs_draw_count, draw_queue_rear, draw_offset);
        }
    }

    GroupMemoryBarrierWithGroupSync();

    if (group_index == 0)
    {
        InterlockedAdd(vsm_info[0].draw_count, gs_draw_count, gs_draw_offset);
    }

    GroupMemoryBarrierWithGroupSync();

    if (visible && geometry.cluster_root == 0xFFFFFFFF)
    {
        draw_offset += gs_draw_offset;

        RWStructuredBuffer<uint2> draw_counts = ResourceDescriptorHeap[constant.draw_counts];
        RWStructuredBuffer<vsm_draw_info> draw_infos = ResourceDescriptorHeap[constant.draw_infos];

        uint remaining = draw_offset < MAX_SHADOW_DRAWS_PER_FRAME ? MAX_SHADOW_DRAWS_PER_FRAME - draw_offset : 0;
        uint draw_count = min(draw_queue_rear, remaining);

        if (draw_count > 0)
        {
            StructuredBuffer<uint> batch_buffer = ResourceDescriptorHeap[constant.batch_buffer];
            RWStructuredBuffer<draw_indexed_command> draw_commands = ResourceDescriptorHeap[constant.draw_commands];

            uint batch_id = instance.get_shadow_batch();

            uint command_index;
            InterlockedAdd(draw_counts[batch_id].x, 1, command_index);

            command_index += batch_buffer[batch_id];

            draw_indexed_command command;
            command.index_count = geometry.index_count;
            command.instance_count = draw_count;
            command.index_offset = geometry.index_offset;
            command.vertex_offset = 0;
            command.instance_offset = draw_offset;
            draw_commands[command_index] = command;
        }

        for (uint i = 0; i < draw_count; ++i)
        {
            vsm_draw_info draw_info;
            draw_info.vsm_id = draw_queue[i];
            draw_info.instance_id = instance_id;
            draw_info.cluster_id = 0xFFFFFFFF;
            draw_info.batch_index = 0;

            draw_infos[draw_offset + i] = draw_info;
        }
    }
}