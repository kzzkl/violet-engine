#include "common.hlsli"
#include "cluster.hlsli"
#include "material.hlsli"
#include "virtual_shadow_map/vsm_cull.hlsli"

struct constant_data
{
    uint vsm_info;
    uint vsm_buffer;
    uint vsm_bounds_buffer;

    uint virtual_page_table;
    uint physical_page_table;

    uint visible_vsm_list;

    uint hzb;
    uint hzb_sampler;

    uint section_batch_ranges;

    uint visible_meshes;
    uint visible_mesh_indirect_args;

    uint cluster_queue;
    uint cluster_queue_state;

    uint visible_mesh_capacity;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);

groupshared uint gs_visible_mesh_offset;
groupshared uint gs_visible_mesh_count;

groupshared uint gs_visible_cluster_offset;
groupshared uint gs_visible_cluster_count;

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
    section_data section;
    mesh_data mesh;

    if (visible)
    {
        StructuredBuffer<instance_data> instances = ResourceDescriptorHeap[scene.instance_buffer];
        instance = instances[instance_id];

        StructuredBuffer<section_data> sections = ResourceDescriptorHeap[scene.section_buffer];
        section = sections[instance.section_id];

        StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];
        mesh = meshes[instance.mesh_id];
    }

    bool static_mesh = (mesh.flags & MESH_STATIC) != 0;

    uint draw_count = 0;
    uint draw_queue[MAX_DRAW_PER_INSTANCE];

    if (visible)
    {
        for (uint i = 0; i < vsm_count && draw_count < MAX_DRAW_PER_INSTANCE; ++i)
        {
            uint vsm_id = visible_vsm_list[i];
            vsm_data vsm = vsms[vsm_id];

            uint4 page_bounds = static_mesh ? vsm_bounds[vsm_id].invalidated_bounds : vsm_bounds[vsm_id].required_bounds;
            if (page_bounds.x > page_bounds.z || page_bounds.y > page_bounds.w)
            {
                continue;
            }

            float4x4 matrix_mv = mul(vsm.matrix_v, mesh.get_matrix_m());

            float3 bounds_center;
            float3 bounds_extent;
            transform_aabb(matrix_mv, section.bounds_center, section.bounds_extent, bounds_center, bounds_extent);

            StructuredBuffer<uint> virtual_page_table = ResourceDescriptorHeap[constant.virtual_page_table];
    #ifdef USE_OCCLUSION
            StructuredBuffer<uint4> physical_page_table = ResourceDescriptorHeap[constant.physical_page_table];
            Texture2D<float> hzb = ResourceDescriptorHeap[constant.hzb];
            SamplerState hzb_sampler = ResourceDescriptorHeap[constant.hzb_sampler];
            if (vsm_cull(vsm_id, page_bounds, bounds_center, bounds_extent, static_mesh, vsm.matrix_p, virtual_page_table, physical_page_table, hzb, hzb_sampler))
    #else
            if (vsm_cull(vsm_id, page_bounds, bounds_center, bounds_extent, static_mesh, vsm.matrix_p, virtual_page_table))
    #endif
            {
                draw_queue[draw_count] = vsm_id;
                ++draw_count;
            }
        }

        visible = draw_count > 0;
    }

    if (group_index == 0)
    {
        gs_visible_mesh_count = 0;
        gs_visible_cluster_count = 0;
    }

    GroupMemoryBarrierWithGroupSync();

    uint visible_offset = 0xFFFFFFFF;

    if (visible)
    {
        if (section.is_clustered())
        {
            InterlockedAdd(gs_visible_cluster_count, draw_count, visible_offset);
        }
        else
        {
            InterlockedAdd(gs_visible_mesh_count, draw_count, visible_offset);
        }
    }

    GroupMemoryBarrierWithGroupSync();

    if (group_index == 0)
    {
        if (gs_visible_mesh_count != 0)
        {
            InterlockedAdd(vsm_info[0].visible_mesh_count, gs_visible_mesh_count, gs_visible_mesh_offset);

            uint dispatch_group_count = get_dispatch_group_count(gs_visible_mesh_offset, gs_visible_mesh_count, 64);
            if (dispatch_group_count > 0)
            {
                RWStructuredBuffer<dispatch_command> visible_mesh_indirect_args = ResourceDescriptorHeap[constant.visible_mesh_indirect_args];
                InterlockedAdd(visible_mesh_indirect_args[0].x, dispatch_group_count);
            }
        }

        if (gs_visible_cluster_count != 0)
        {
            RWStructuredBuffer<cluster_queue_state_data> cluster_queue_state = ResourceDescriptorHeap[constant.cluster_queue_state];
            InterlockedAdd(cluster_queue_state[0].cluster_node_queue_rear, gs_visible_cluster_count, gs_visible_cluster_offset);
        }
    }

    GroupMemoryBarrierWithGroupSync();

    if (visible)
    {
        if (section.is_clustered())
        {
            visible_offset += gs_visible_cluster_offset;

            RWStructuredBuffer<uint2> cluster_queue = ResourceDescriptorHeap[constant.cluster_queue];

            for (uint i = 0; i < draw_count; ++i)
            {
                uint2 cluster_queue_item;
                cluster_queue_item.x = draw_queue[i] << 24 | section.cluster_root;
                cluster_queue_item.y = instance_id;
                cluster_queue[visible_offset + i] = cluster_queue_item;
            }
        }
        else
        {
            visible_offset += gs_visible_mesh_offset;

            vsm_visible_mesh visible;
            visible.instance_id = instance_id;

            RWStructuredBuffer<section_batch_range> section_batch_ranges = ResourceDescriptorHeap[constant.section_batch_ranges];

            uint instance_offset;
            InterlockedAdd(section_batch_ranges[instance.shadow_batch_id].instance_count, draw_count, instance_offset);

            RWStructuredBuffer<vsm_visible_mesh> visible_meshes = ResourceDescriptorHeap[constant.visible_meshes];

            for (uint i = 0; i < draw_count; ++i)
            {
                if (visible_offset + i < constant.visible_mesh_capacity)
                {
                    visible.instance_offset = instance_offset + i;
                    visible.vsm_id = draw_queue[i];
                    visible_meshes[visible_offset + i] = visible;
                }
            }
        }
    }
}