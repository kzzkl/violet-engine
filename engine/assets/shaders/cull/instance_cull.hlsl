#include "cull/cull.hlsli"
#include "cull/cull_common.hlsli"
#include "cluster.hlsli"

struct constant_data
{
    uint hzb;
    uint hzb_sampler;

    uint mesh_draw_counts;
    uint cluster_draw_counts;

    uint cluster_queue;
    uint cluster_queue_state;

    uint cull_state;
    uint instance_command_infos;

    uint visible_instances;
    uint visible_instance_indirect_args;

    uint recheck_instances;
    uint recheck_instance_indirect_args;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);
ConstantBuffer<camera_data> camera : register(b0, space2);

groupshared uint gs_recheck_offset;
groupshared uint gs_recheck_count;

groupshared uint gs_visible_instance_offset;
groupshared uint gs_visible_instance_count;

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

    StructuredBuffer<instance_data> instances = ResourceDescriptorHeap[scene.instance_buffer];
    instance_data instance;

    StructuredBuffer<geometry_data> geometries = ResourceDescriptorHeap[scene.geometry_buffer];
    geometry_data geometry;

    StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];
    mesh_data mesh;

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

    if (instance_id != 0xFFFFFFFF)
    {
        instance = instances[instance_id];
        geometry = geometries[instance.submesh_id];
        mesh = meshes[instance.mesh_id];
    }

    bool visible = instance_id != 0xFFFFFFFF;

    if (group_index == 0)
    {
        gs_recheck_count = 0;
        gs_visible_instance_count = 0;
        gs_visible_cluster_count = 0;
    }

    GroupMemoryBarrierWithGroupSync();

#if CULL_MAIN_PASS
    if (visible && (mesh.flags & MESH_SKIP_FRUSTUM_CULL) == 0)
    {
        float4 sphere_vs = mul(camera.matrix_v, mul(mesh.matrix_m, float4(geometry.bounding_sphere.xyz, 1.0)));
        sphere_vs.w = geometry.bounding_sphere.w * mesh.scale.w;
        visible = sphere_vs.w > 0.0;
        visible = visible && frustum_cull(sphere_vs, camera);
    }

    uint recheck_offset = 0xFFFFFFFF;
    if (visible && (mesh.flags & MESH_SKIP_OCCLUSION_CULL) == 0)
    {
        float4 prev_sphere_vs = mul(camera.prev_matrix_v, mul(mesh.prev_matrix_m, float4(geometry.bounding_sphere.xyz, 1.0)));
        prev_sphere_vs.w = geometry.bounding_sphere.w * mesh.scale.w;
        if (!occlusion_cull(
                prev_sphere_vs,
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
        float4 sphere_vs = mul(camera.matrix_v, mul(mesh.matrix_m, float4(geometry.bounding_sphere.xyz, 1.0)));
        sphere_vs.w = geometry.bounding_sphere.w * mesh.scale.w;
        visible = occlusion_cull(
            sphere_vs,
            hzb,
            hzb_sampler,
            camera.matrix_p,
            camera.near,
            camera.type);
    }
#endif

    uint visible_instance_offset = 0xFFFFFFFF;
    uint visible_cluster_offset = 0xFFFFFFFF;

    if (visible)
    {
        InterlockedAdd(gs_visible_instance_count, 1, visible_instance_offset);

        if (geometry.is_clustered())
        {
            InterlockedAdd(gs_visible_cluster_count, 1, visible_cluster_offset);
        }
    }

    GroupMemoryBarrierWithGroupSync();

    if (group_index == 0)
    {
        if (gs_visible_instance_count != 0)
        {
            InterlockedAdd(cull_state[0].visible_instance_count, gs_visible_instance_count, gs_visible_instance_offset);

            uint dispatch_group_count = get_dispatch_group_count(gs_visible_instance_offset, gs_visible_instance_count, 64);
            if (dispatch_group_count > 0)
            {
                RWStructuredBuffer<dispatch_command> visible_instance_indirect_args = ResourceDescriptorHeap[constant.visible_instance_indirect_args];
                InterlockedAdd(visible_instance_indirect_args[0].x, dispatch_group_count);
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
        RWStructuredBuffer<uint> visible_instances = ResourceDescriptorHeap[constant.visible_instances];
        visible_instances[gs_visible_instance_offset + visible_instance_offset] = instance_id;

        instance_command_info command_info;
        command_info.draw_offset = 0;
        
        uint batch_index = instance.get_render_batch();

        if (geometry.is_clustered())
        {
            RWStructuredBuffer<uint2> cluster_queue = ResourceDescriptorHeap[constant.cluster_queue];
            cluster_queue[gs_visible_cluster_offset + visible_cluster_offset] = uint2(geometry.cluster_root, instance_id);

            RWStructuredBuffer<uint> cluster_draw_counts = ResourceDescriptorHeap[constant.cluster_draw_counts];
            InterlockedAdd(cluster_draw_counts[batch_index], 1, command_info.batch_offset);

            command_info.draw_count = 0;
        }
        else
        {
            RWStructuredBuffer<uint> mesh_draw_counts = ResourceDescriptorHeap[constant.mesh_draw_counts];
            InterlockedAdd(mesh_draw_counts[batch_index], 1, command_info.batch_offset);

            command_info.draw_count = 1;
        }
        
        RWStructuredBuffer<instance_command_info> command_infos = ResourceDescriptorHeap[constant.instance_command_infos];
        command_infos[instance_id] = command_info;
    }
}