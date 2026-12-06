#include "common.hlsli"
#include "virtual_shadow_map/vsm_common.hlsli"
#include "virtual_shadow_map/vsm_cull.hlsli"
#include "cluster.hlsli"

struct constant_data
{
    uint vsm_info;

    uint batches;
    uint batch_ranges;
    uint batch_count;

    uint geometry_batch_offsets;

    uint draw_commands;
    uint draw_counts;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);

groupshared uint gs_draw_count;
groupshared uint gs_draw_offset;

#ifdef BUILD_CLUSTER_DRAW_COMMANDS
using batch = cluster_batch;
using batch_range = cluster_batch_range;
#else
using batch = section_batch;
using batch_range = section_batch_range;
#endif

[shader("compute")]
[numthreads(64, 1, 1)]
void cs_main(uint3 dtid : SV_DispatchThreadID, uint group_index : SV_GroupIndex)
{
    if (group_index == 0)
    {
        gs_draw_count = 0;
    }

    GroupMemoryBarrierWithGroupSync();

    StructuredBuffer<batch> batches = ResourceDescriptorHeap[constant.batches];
    RWStructuredBuffer<batch_range> batch_ranges = ResourceDescriptorHeap[constant.batch_ranges];

    batch batch;
    batch_range batch_range;

    RWStructuredBuffer<vsm_info> vsm_info = ResourceDescriptorHeap[constant.vsm_info];
    RWStructuredBuffer<uint> draw_counts = ResourceDescriptorHeap[constant.draw_counts];

    uint draw_command_index = 0xFFFFFFFF;
    uint draw_offset = 0xFFFFFFFF;

    if (dtid.x < constant.batch_count)
    {
        batch = batches[dtid.x];
        batch_range = batch_ranges[dtid.x];

        if (batch_range.instance_count != 0)
        {
            InterlockedAdd(draw_counts[batch.geometry_batch_id], 1, draw_command_index);
            InterlockedAdd(gs_draw_count, batch_range.instance_count, draw_offset);
        }
    }

    GroupMemoryBarrierWithGroupSync();

    if (group_index == 0)
    {
        if (gs_draw_count != 0)
        {
#ifdef BUILD_CLUSTER_DRAW_COMMANDS
            InterlockedAdd(vsm_info[0].cluster_draw_count, gs_draw_count, gs_draw_offset);
#else
            InterlockedAdd(vsm_info[0].mesh_draw_count, gs_draw_count, gs_draw_offset);
#endif
        }
    }

    GroupMemoryBarrierWithGroupSync();

    if (draw_offset != 0xFFFFFFFF)
    {
        StructuredBuffer<uint> geometry_batch_offsets = ResourceDescriptorHeap[constant.geometry_batch_offsets];
        draw_command_index += geometry_batch_offsets[batch.geometry_batch_id];

#ifdef BUILD_CLUSTER_DRAW_COMMANDS
        draw_command command;
        command.vertex_count = CLUSTER_VERTEX_COUNT;
        command.instance_count = batch_range.instance_count;
        command.vertex_offset = 0;
        command.instance_offset = draw_offset + gs_draw_offset;

        RWStructuredBuffer<draw_command> draw_commands = ResourceDescriptorHeap[constant.draw_commands];
        draw_commands[draw_command_index] = command;
#else
        StructuredBuffer<section_data> sections = ResourceDescriptorHeap[scene.section_buffer];
        section_data section = sections[batch.section_id];

        draw_indexed_command command;
        command.index_count = section.index_count;
        command.instance_count = batch_range.instance_count;
        command.index_offset = section.index_offset;
        command.vertex_offset = 0;
        command.instance_offset = draw_offset + gs_draw_offset;

        RWStructuredBuffer<draw_indexed_command> draw_commands = ResourceDescriptorHeap[constant.draw_commands];
        draw_commands[draw_command_index] = command;
#endif

        batch_ranges[dtid.x].instance_offset = command.instance_offset;
    }
}