#include "cluster.hlsli"
#include "cull/cull.hlsli"
#include "cull/cull_common.hlsli"

struct constant_data
{
    uint hzb;
    uint hzb_sampler;

    float threshold;

    uint cluster_node_buffer;
    uint cluster_queue;
    uint cluster_queue_state;

    uint cull_state;

    uint cluster_batch_ranges;

    uint mesh_prev_matrices;

    uint visible_clusters;
    uint visible_cluster_indirect_args;

    uint max_cluster_nodes;
    uint max_draw_instances;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);
ConstantBuffer<camera_data> camera : register(b0, space2);

groupshared uint gs_queue_offset;
groupshared uint gs_cluster_node_mask;
groupshared uint3 gs_cluster_node[MAX_CLUSTER_NODE_PER_GROUP]; // x: child_offset, y: child_count, z: instance_id
groupshared uint gs_recheck_mask[MAX_CLUSTER_NODE_PER_GROUP];

groupshared uint gs_visible_cluster_offset;
groupshared uint gs_visible_cluster_count;

groupshared uint gs_cluster_batch_mask[MAX_PIPELINE_COUNT / 32];
groupshared uint gs_cluster_batch_instance_offsets[64];
groupshared uint gs_cluster_batch_instance_counts[64];
groupshared uint gs_cluster_batch_ids[64];
groupshared uint gs_cluster_batch_count;

#ifndef CULL_CLUSTER_NODE
#define CULL_CLUSTER_NODE 0
#endif

#ifndef CULL_MAIN_PASS
#define CULL_MAIN_PASS 0
#endif

#ifndef CULL_RECHECK
#define CULL_RECHECK 0
#endif

uint2 pack_cluster_node_item(uint id, uint instance_id, uint recheck_mask)
{
    return uint2(recheck_mask << 24 | id, instance_id);
}

void unpack_cluster_node_item(uint2 item, out uint id, out uint instance_id, out uint recheck_mask)
{
    id = item.x & 0xFFFFFF;
    instance_id = item.y;
    recheck_mask = item.x >> 24;
}

uint2 pack_cluster_item(uint id, uint instance_id, bool recheck)
{
    return uint2((recheck ? 1u : 0u) << 31 | id, instance_id);
}

void unpack_cluster_item(uint2 item, out uint id, out uint instance_id, out bool recheck)
{
    id = item.x & 0x7FFFFFFF;
    instance_id = item.y;
    recheck = (item.x >> 31) == 1;
}

uint get_cluster_node_offset()
{
    return 0;
}

uint get_cluster_offset()
{
    return constant.max_cluster_nodes;
}

float4x4 get_mesh_prev_matrix(mesh_data mesh)
{
    if (mesh.prev_matrix_m == 0xFFFFFFFF)
    {
        return mesh.get_matrix_m();
    }

    StructuredBuffer<float4x4> mesh_prev_matrices = ResourceDescriptorHeap[constant.mesh_prev_matrices];
    return mesh_prev_matrices[mesh.prev_matrix_m];
}

void process_cluster_node(uint group_index)
{
    uint parent_index = group_index / MAX_CLUSTER_NODE_PER_GROUP;
    uint child_index = group_index % MAX_CLUSTER_NODE_PER_GROUP;

    if ((gs_cluster_node_mask & (1u << parent_index)) == 0)
    {
        return;
    }

#if CULL_RECHECK
    if ((gs_recheck_mask[parent_index] & (1u << child_index)) == 0)
    {
        return;
    }
#endif

    uint3 item = gs_cluster_node[parent_index];
    uint child_offset = item.x;
    uint child_count = item.y;
    uint instance_id = item.z;

    if (child_index >= child_count)
    {
        return;
    }

    uint cluster_node_id = child_index + child_offset;

    StructuredBuffer<instance_data> instances = ResourceDescriptorHeap[scene.instance_buffer];
    instance_data instance = instances[instance_id];

    StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];
    mesh_data mesh = meshes[instance.mesh_id];

    StructuredBuffer<cluster_node_data> cluster_nodes = ResourceDescriptorHeap[constant.cluster_node_buffer];
    cluster_node_data cluster_node = cluster_nodes[cluster_node_id];

    Texture2D<float> hzb = ResourceDescriptorHeap[constant.hzb];
    SamplerState hzb_sampler = SamplerDescriptorHeap[constant.hzb_sampler];

    float3 bounds_center;
    float3 bounds_extent;
    transform_aabb(
        mul(camera.matrix_v, mesh.get_matrix_m()),
        cluster_node.bounds_center,
        cluster_node.bounds_extent,
        bounds_center,
        bounds_extent);

    bool visible = true;

#if CULL_RECHECK
    visible = occlusion_cull(bounds_center, bounds_extent, hzb, hzb_sampler, camera.matrix_p, camera.near, camera.type);
#else
    visible = cluster_node.check_lod(camera, mesh, constant.threshold);
    visible = visible && frustum_cull(bounds_center, bounds_extent, camera);

    if (visible)
    {
#if CULL_MAIN_PASS
        transform_aabb(
            mul(camera.prev_matrix_v, get_mesh_prev_matrix(mesh)),
            cluster_node.bounds_center,
            cluster_node.bounds_extent,
            bounds_center,
            bounds_extent);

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
            InterlockedOr(gs_recheck_mask[parent_index], 1u << child_index);
        }
#else
        visible = occlusion_cull(bounds_center, bounds_extent, hzb, hzb_sampler, camera.matrix_p, camera.near, camera.type);
#endif
    }
#endif

    if (visible)
    {
        RWStructuredBuffer<cluster_queue_state_data> cluster_queue_state = ResourceDescriptorHeap[constant.cluster_queue_state];
        RWStructuredBuffer<uint2> cluster_queue = ResourceDescriptorHeap[constant.cluster_queue];

        if (cluster_node.is_leaf == 0)
        {
            uint cluster_node_queue_rear = 0;
            InterlockedAdd(cluster_queue_state[0].cluster_node_queue_rear, 1, cluster_node_queue_rear);
            cluster_queue[cluster_node_queue_rear] = pack_cluster_node_item(cluster_node_id, instance_id, 0);
        }
        else
        {
            uint cluster_queue_rear = 0;
            InterlockedAdd(cluster_queue_state[0].cluster_queue_rear, cluster_node.child_count, cluster_queue_rear);
            cluster_queue_rear += get_cluster_offset();

            for (uint i = 0; i < cluster_node.child_count; ++i)
            {
                cluster_queue[cluster_queue_rear + i] = pack_cluster_item(cluster_node.child_offset + i, instance_id, false);
            }
        }
    }
}

bool process_cluster(uint3 dtid, out uint cluster_id, out uint instance_id, out uint cluster_batch_id)
{
    RWStructuredBuffer<uint2> cluster_queue = ResourceDescriptorHeap[constant.cluster_queue];
    RWStructuredBuffer<cluster_queue_state_data> cluster_queue_state = ResourceDescriptorHeap[constant.cluster_queue_state];
    StructuredBuffer<cluster_data> clusters = ResourceDescriptorHeap[scene.cluster_buffer];

    StructuredBuffer<instance_data> instances = ResourceDescriptorHeap[scene.instance_buffer];
    StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];

    bool recheck;
    unpack_cluster_item(cluster_queue[dtid.x + get_cluster_offset()], cluster_id, instance_id, recheck);

    instance_data instance = instances[instance_id];
    cluster_batch_id = instance.render_batch_id;

    mesh_data mesh = meshes[instance.mesh_id];

    cluster_data cluster = clusters[cluster_id];
    if (!cluster.ready())
    {
        return false;
    }

    bool visible = true;

    Texture2D<float> hzb = ResourceDescriptorHeap[constant.hzb];
    SamplerState hzb_sampler = SamplerDescriptorHeap[constant.hzb_sampler];

    float3 bounds_center;
    float3 bounds_extent;
    transform_aabb(
        mul(camera.matrix_v, mesh.get_matrix_m()),
        cluster.bounds_center,
        cluster.bounds_extent,
        bounds_center,
        bounds_extent);

#if CULL_MAIN_PASS
    visible = cluster.check_lod(camera, mesh, constant.threshold);
    visible = visible && frustum_cull(bounds_center, bounds_extent, camera);

    if (visible)
    {
        transform_aabb(
            mul(camera.prev_matrix_v, get_mesh_prev_matrix(mesh)),
            cluster.bounds_center,
            cluster.bounds_extent,
            bounds_center,
            bounds_extent);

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
            cluster_queue[dtid.x + get_cluster_offset()] = pack_cluster_item(cluster_id, instance_id, true);
        }
    }
#else
    if (dtid.x < cluster_queue_state[0].cluster_recheck_size)
    {
        visible = recheck;
    }
    else
    {
        visible = cluster.check_lod(camera, mesh, constant.threshold);
        visible = visible && frustum_cull(bounds_center, bounds_extent, camera);
    }

    visible = visible && occlusion_cull(bounds_center, bounds_extent, hzb, hzb_sampler, camera.matrix_p, camera.near, camera.type);
#endif

    return visible;
}

void cluster_node_cull(uint group_index)
{
    RWStructuredBuffer<uint2> cluster_queue = ResourceDescriptorHeap[constant.cluster_queue];
    RWStructuredBuffer<cluster_queue_state_data> cluster_queue_state = ResourceDescriptorHeap[constant.cluster_queue_state];

    if (group_index == 0)
    {
        gs_cluster_node_mask = 0;
        InterlockedAdd(cluster_queue_state[0].cluster_node_queue_front, MAX_CLUSTER_NODE_PER_GROUP, gs_queue_offset);
    }
    GroupMemoryBarrierWithGroupSync();
    
    uint queue_index = gs_queue_offset + group_index;

    bool ready = group_index < MAX_CLUSTER_NODE_PER_GROUP && queue_index < cluster_queue_state[0].cluster_node_queue_prev_rear;

    uint cluster_id;
    uint instance_id;

    if (ready)
    {
        StructuredBuffer<cluster_node_data> cluster_nodes = ResourceDescriptorHeap[constant.cluster_node_buffer];

        uint recheck_mask;
        unpack_cluster_node_item(cluster_queue[queue_index], cluster_id, instance_id, recheck_mask);

        cluster_node_data cluster_node = cluster_nodes[cluster_id];
        gs_cluster_node[group_index] = uint3(cluster_node.child_offset, cluster_node.child_count, instance_id);

        InterlockedOr(gs_cluster_node_mask, 1u << group_index);

#if CULL_MAIN_PASS
        gs_recheck_mask[group_index] = 0;
#else
        gs_recheck_mask[group_index] = recheck_mask;
#endif
    }

    GroupMemoryBarrierWithGroupSync();

#if CULL_MAIN_PASS
    process_cluster_node(group_index);

    GroupMemoryBarrierWithGroupSync();

    if (ready)
    {
        cluster_queue[queue_index] = pack_cluster_node_item(cluster_id, instance_id, gs_recheck_mask[group_index]);
    }
#else
    process_cluster_node(group_index);
#endif
}

bool mark_cluster_batch(uint cluster_batch_id)
{
    uint word_index = cluster_batch_id >> 5;
    uint bit_index = cluster_batch_id & 31;

    uint mask;
    InterlockedOr(gs_cluster_batch_mask[word_index], 1u << bit_index, mask);

    return (mask & (1u << bit_index)) == 0;
}

void cluster_cull(uint3 dtid, uint group_index)
{
    RWStructuredBuffer<cluster_queue_state_data> cluster_queue_state = ResourceDescriptorHeap[constant.cluster_queue_state];

    uint cluster_id;
    uint instance_id;
    uint cluster_batch_id;
    bool visible = false;

    if (dtid.x < cluster_queue_state[0].cluster_queue_rear)
    {
        visible = process_cluster(dtid, cluster_id, instance_id, cluster_batch_id);
    }

    if (group_index == 0)
    {
        gs_visible_cluster_count = 0;
        gs_cluster_batch_count = 0;
    }

    gs_cluster_batch_mask[group_index] = 0;
    gs_cluster_batch_instance_counts[group_index] = 0;

    GroupMemoryBarrierWithGroupSync();

    uint visible_cluster_index = 0xFFFFFFFF;
    if (visible)
    {
        InterlockedAdd(gs_visible_cluster_count, 1, visible_cluster_index);
    }

    GroupMemoryBarrierWithGroupSync();

    if (group_index == 0 && gs_visible_cluster_count != 0)
    {
        RWStructuredBuffer<cull_state> cull_state = ResourceDescriptorHeap[constant.cull_state];
        InterlockedAdd(cull_state[0].visible_cluster_count, gs_visible_cluster_count, gs_visible_cluster_offset);

        if (gs_visible_cluster_offset + gs_visible_cluster_count > constant.max_draw_instances)
        {
            gs_visible_cluster_count = constant.max_draw_instances - min(gs_visible_cluster_offset, constant.max_draw_instances);
        }

        uint dispatch_group_count = get_dispatch_group_count(gs_visible_cluster_offset, gs_visible_cluster_count, 64);
        if (dispatch_group_count > 0)
        {
            RWStructuredBuffer<dispatch_command> visible_mesh_indirect_args = ResourceDescriptorHeap[constant.visible_cluster_indirect_args];
            InterlockedAdd(visible_mesh_indirect_args[0].x, dispatch_group_count);
        }
    }

    GroupMemoryBarrierWithGroupSync();

    visible_cluster_index += gs_visible_cluster_offset;

    visible = visible && visible_cluster_index < constant.max_draw_instances;

    if (visible)
    {
        if (mark_cluster_batch(cluster_batch_id))
        {
            uint cluster_batch_index;
            InterlockedAdd(gs_cluster_batch_count, 1, cluster_batch_index);
            gs_cluster_batch_ids[cluster_batch_index] = cluster_batch_id;
        }
    }

    GroupMemoryBarrierWithGroupSync();

    uint instance_offset = 0xFFFFFFFF;
    uint cluster_batch_index;

    if (visible)
    {
        for (uint i = 0; i < gs_cluster_batch_count; ++i)
        {
            if (cluster_batch_id == gs_cluster_batch_ids[i])
            {
                cluster_batch_index = i;
                InterlockedAdd(gs_cluster_batch_instance_counts[cluster_batch_index], 1, instance_offset);
                break;
            }
        }
    }

    GroupMemoryBarrierWithGroupSync();

    if (group_index < gs_cluster_batch_count)
    {
        RWStructuredBuffer<cluster_batch_range> cluster_batch_ranges = ResourceDescriptorHeap[constant.cluster_batch_ranges];

        InterlockedAdd(
            cluster_batch_ranges[gs_cluster_batch_ids[group_index]].instance_count,
            gs_cluster_batch_instance_counts[group_index],
            gs_cluster_batch_instance_offsets[group_index]);
    }

    GroupMemoryBarrierWithGroupSync();

    if (visible)
    {
        visible_cluster visible;
        visible.instance_id = instance_id;
        visible.cluster_id = cluster_id;
        visible.instance_offset = instance_offset + gs_cluster_batch_instance_offsets[cluster_batch_index];

        RWStructuredBuffer<visible_cluster> visible_clusters = ResourceDescriptorHeap[constant.visible_clusters];
        visible_clusters[visible_cluster_index] = visible;
    }
}

[shader("compute")]
[numthreads(CLUSTER_CULL_GROUP_SIZE, 1, 1)]
void cs_main(uint3 dtid : SV_DispatchThreadID, uint group_index : SV_GroupIndex)
{
#if CULL_CLUSTER_NODE
    cluster_node_cull(group_index);
#else
    cluster_cull(dtid, group_index);
#endif
}