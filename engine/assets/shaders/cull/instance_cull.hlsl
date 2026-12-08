#include "cull/cull.hlsli"
#include "cull/cull_common.hlsli"
#include "cluster.hlsli"

struct constant_data
{
    uint hzb;
    uint hzb_sampler;

    uint cluster_queue;
    uint cluster_queue_state;

    uint cull_state;

    uint section_batch_ranges;

    uint mesh_prev_matrices;

    uint visible_meshes;
    uint visible_mesh_indirect_args;

    uint recheck_instances;
    uint recheck_instance_indirect_args;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);
ConstantBuffer<camera_data> camera : register(b0, space2);

groupshared uint gs_recheck_offset;
groupshared uint gs_recheck_count;

groupshared uint gs_visible_mesh_offset;
groupshared uint gs_visible_mesh_count;

groupshared uint gs_visible_cluster_offset;
groupshared uint gs_visible_cluster_count;

#ifndef CULL_MAIN_PASS
#define CULL_MAIN_PASS 0
#endif

[shader("compute")]
[numthreads(64, 1, 1)]
void cs_main(uint3 dtid : SV_DispatchThreadID, uint group_index : SV_GroupIndex)
{
    RWStructuredBuffer<cull_state> cull_state = ResourceDescriptorHeap[constant.cull_state];

    Texture2D<float> hzb = ResourceDescriptorHeap[constant.hzb];
    SamplerState hzb_sampler = SamplerDescriptorHeap[constant.hzb_sampler];

    uint instance_id = 0xFFFFFFFF;

#if CULL_MAIN_PASS
    if (dtid.x < scene.instance_count)
    {
        instance_id = dtid.x;
    }
#else
    StructuredBuffer<uint> recheck_instances = ResourceDescriptorHeap[constant.recheck_instances];

    if (dtid.x < cull_state[0].recheck_count)
    {
        instance_id = recheck_instances[dtid.x];
    }
#endif

    instance_data instance;
    section_data section;
    mesh_data mesh;

    if (instance_id != 0xFFFFFFFF)
    {
        StructuredBuffer<instance_data> instances = ResourceDescriptorHeap[scene.instance_buffer];
        instance = instances[instance_id];

        StructuredBuffer<section_data> sections = ResourceDescriptorHeap[scene.section_buffer];
        section = sections[instance.section_id];

        StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];
        mesh = meshes[instance.mesh_id];
    }

    bool visible = instance_id != 0xFFFFFFFF;

    if (group_index == 0)
    {
        gs_recheck_count = 0;
        gs_visible_mesh_count = 0;
        gs_visible_cluster_count = 0;
    }

    GroupMemoryBarrierWithGroupSync();

#if CULL_MAIN_PASS
    if (visible && (mesh.flags & MESH_SKIP_FRUSTUM_CULL) == 0)
    {
        float4x4 matrix_mv = mul(camera.matrix_v, mesh.get_matrix_m());

        float3 bounds_center;
        float3 bounds_extent;
        transform_aabb(matrix_mv, section.bounds_center, section.bounds_extent, bounds_center, bounds_extent);

        visible = visible && frustum_cull(bounds_center, bounds_extent, camera);
    }

    uint recheck_offset = 0xFFFFFFFF;
    if (visible && (mesh.flags & MESH_SKIP_OCCLUSION_CULL) == 0)
    {
        float4x4 prev_matrix_mv;
        if (mesh.prev_matrix_m != 0xFFFFFFFF)
        {
            StructuredBuffer<float4x4> mesh_prev_matrices = ResourceDescriptorHeap[constant.mesh_prev_matrices];
            prev_matrix_mv = mul(camera.prev_matrix_v, mesh_prev_matrices[mesh.prev_matrix_m]);
        }
        else
        {
            prev_matrix_mv = mul(camera.prev_matrix_v, mesh.get_matrix_m());
        }

        float3 bounds_center;
        float3 bounds_extent;
        transform_aabb(prev_matrix_mv, section.bounds_center, section.bounds_extent, bounds_center, bounds_extent);

        if (!occlusion_cull(
                bounds_center,
                bounds_extent,
                hzb,
                hzb_sampler,
                camera.prev_matrix_p,
                camera.near,
                camera.type))
        {
            visible = false;
            InterlockedAdd(gs_recheck_count, 1, recheck_offset);
        }
    }

    GroupMemoryBarrierWithGroupSync();

    if (group_index == 0)
    {
        InterlockedAdd(cull_state[0].recheck_count, gs_recheck_count, gs_recheck_offset);

        uint dispatch_group_count = get_dispatch_group_count(gs_recheck_offset, gs_recheck_count, 64);
        if (dispatch_group_count > 0)
        {
            RWStructuredBuffer<dispatch_command> recheck_instance_indirect_args = ResourceDescriptorHeap[constant.recheck_instance_indirect_args];
            InterlockedAdd(recheck_instance_indirect_args[0].x, dispatch_group_count);
        }
    }

    GroupMemoryBarrierWithGroupSync();

    if (recheck_offset != 0xFFFFFFFF)
    {
        RWStructuredBuffer<uint> recheck_instances = ResourceDescriptorHeap[constant.recheck_instances];
        recheck_instances[gs_recheck_offset + recheck_offset] = instance_id;
    }
#else
    if (visible)
    {
        float4x4 matrix_mv = mul(camera.matrix_v, mesh.get_matrix_m());

        float3 bounds_center;
        float3 bounds_extent;
        transform_aabb(matrix_mv, section.bounds_center, section.bounds_extent, bounds_center, bounds_extent);

        visible = occlusion_cull(
            bounds_center,
            bounds_extent,
            hzb,
            hzb_sampler,
            camera.matrix_p,
            camera.near,
            camera.type);
    }
#endif

    uint visible_offset = 0xFFFFFFFF;

    if (visible)
    {
        if (section.is_clustered())
        {
            InterlockedAdd(gs_visible_cluster_count, 1, visible_offset);
        }
        else
        {
            InterlockedAdd(gs_visible_mesh_count, 1, visible_offset);
        }
    }

    GroupMemoryBarrierWithGroupSync();

    if (group_index == 0)
    {
        if (gs_visible_mesh_count != 0)
        {
            InterlockedAdd(cull_state[0].visible_mesh_count, gs_visible_mesh_count, gs_visible_mesh_offset);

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
            RWStructuredBuffer<uint2> cluster_queue = ResourceDescriptorHeap[constant.cluster_queue];
#if CULL_MAIN_PASS
            cluster_queue[gs_visible_cluster_offset + visible_offset] = uint2(section.cluster_root, instance_id);
#else
            cluster_queue[gs_visible_cluster_offset + visible_offset] = uint2((0xFFu << 24) | section.cluster_root, instance_id);
#endif
        }
        else
        {
            visible_mesh visible;
            visible.instance_id = instance_id;

            RWStructuredBuffer<section_batch_range> section_batch_ranges = ResourceDescriptorHeap[constant.section_batch_ranges];
            InterlockedAdd(section_batch_ranges[instance.render_batch_id].instance_count, 1, visible.instance_offset);

            RWStructuredBuffer<visible_mesh> visible_meshes = ResourceDescriptorHeap[constant.visible_meshes];
            visible_meshes[gs_visible_mesh_offset + visible_offset] = visible;
        }
    }
}