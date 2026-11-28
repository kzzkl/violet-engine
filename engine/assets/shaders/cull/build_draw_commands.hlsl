#include "common.hlsli"
#include "cull/cull_common.hlsli"
#include "cluster.hlsli"

struct constant_data
{
    uint mesh_draw_commands;
    uint mesh_draw_infos;
    uint mesh_batches;

    uint cluster_draw_commands;
    uint cluster_batches;

    uint visible_instances;
    uint instance_command_infos;

    uint cull_state;

    uint visible_cluster_indirect_args;

    uint max_draw_instances;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);

groupshared uint gs_mesh_draw_count;
groupshared uint gs_mesh_draw_offset;

groupshared uint gs_cluster_draw_count;
groupshared uint gs_cluster_draw_offset;

[shader("compute")]
[numthreads(64, 1, 1)]
void cs_main(uint3 dtid : SV_DispatchThreadID, uint group_index : SV_GroupIndex)
{
    RWStructuredBuffer<cull_state> cull_state = ResourceDescriptorHeap[constant.cull_state];

    if (group_index == 0)
    {
        gs_mesh_draw_count = 0;
        gs_cluster_draw_count = 0;
    }

    GroupMemoryBarrierWithGroupSync();
    
    RWStructuredBuffer<instance_command_info> command_infos = ResourceDescriptorHeap[constant.instance_command_infos];

    instance_data instance;
    geometry_data geometry;
    instance_command_info command_info;

    uint instance_id = 0xFFFFFFFF;

    if (dtid.x < cull_state[0].visible_instance_count)
    {
        StructuredBuffer<uint> visible_instances = ResourceDescriptorHeap[constant.visible_instances];
        instance_id = visible_instances[dtid.x];
        
        StructuredBuffer<instance_data> instances = ResourceDescriptorHeap[scene.instance_buffer];
        instance = instances[instance_id];

        StructuredBuffer<geometry_data> geometries = ResourceDescriptorHeap[scene.geometry_buffer];
        geometry = geometries[instance.submesh_id];

        command_info = command_infos[instance_id];

        if (geometry.is_clustered())
        {
            InterlockedAdd(gs_cluster_draw_count, command_info.draw_count, command_info.draw_offset);
        }
        else
        {
            InterlockedAdd(gs_mesh_draw_count, command_info.draw_count, command_info.draw_offset);
        }
    }

    GroupMemoryBarrierWithGroupSync();

    if (group_index == 0)
    {
        if (gs_mesh_draw_count != 0)
        {
            InterlockedAdd(cull_state[0].mesh_draw_count, gs_mesh_draw_count, gs_mesh_draw_offset);
        }

        if (gs_cluster_draw_count != 0)
        {
            InterlockedAdd(cull_state[0].cluster_draw_count, gs_cluster_draw_count, gs_cluster_draw_offset);
        }
    }

    GroupMemoryBarrierWithGroupSync();

    if (instance_id != 0xFFFFFFFF)
    {
        if (geometry.is_clustered())
        {
            StructuredBuffer<uint> cluster_batches = ResourceDescriptorHeap[constant.cluster_batches];
            RWStructuredBuffer<draw_command> cluster_draw_commands = ResourceDescriptorHeap[constant.cluster_draw_commands];

            command_info.draw_offset += gs_cluster_draw_offset;

            draw_command command;
            command.vertex_count = CLUSTER_VERTEX_COUNT;
            command.instance_count = command_info.draw_count;
            command.vertex_offset = 0;
            command.instance_offset = command_info.draw_offset;

            if (command.instance_offset < constant.max_draw_instances)
            {
                uint command_index = command_info.batch_offset + cluster_batches[instance.get_render_batch()];
                cluster_draw_commands[command_index] = command;
            }
        }
        else
        {
            StructuredBuffer<uint> mesh_batches = ResourceDescriptorHeap[constant.mesh_batches];
            RWStructuredBuffer<draw_indexed_command> mesh_draw_commands = ResourceDescriptorHeap[constant.mesh_draw_commands];
            RWStructuredBuffer<mesh_draw_info> mesh_draw_infos = ResourceDescriptorHeap[constant.mesh_draw_infos];

            command_info.draw_offset += gs_mesh_draw_offset;

            draw_indexed_command command;
            command.index_count = geometry.index_count;
            command.instance_count = 1;
            command.index_offset = geometry.index_offset;
            command.vertex_offset = 0;
            command.instance_offset = command_info.draw_offset;

            if (command.instance_offset < constant.max_draw_instances)
            {
                uint command_index = command_info.batch_offset + mesh_batches[instance.get_render_batch()];
                mesh_draw_commands[command_index] = command;

                mesh_draw_info draw_info;
                draw_info.instance_id = instance_id;
                draw_info.mesh_id = instance.mesh_id;
                draw_info.geometry_id = instance.submesh_id;
                draw_info.material_address = instance.material_address;
                mesh_draw_infos[command.instance_offset] = draw_info;
            }
        }

        command_infos[instance_id] = command_info;
    }

    uint visible_cluster_count = cull_state[0].visible_cluster_count;
    if (dtid.x == 0 && visible_cluster_count != 0)
    {
        RWStructuredBuffer<dispatch_command> visible_cluster_indirect_args = ResourceDescriptorHeap[constant.visible_cluster_indirect_args];
        visible_cluster_indirect_args[0].x = (visible_cluster_count + 63) / 64;
    }
}