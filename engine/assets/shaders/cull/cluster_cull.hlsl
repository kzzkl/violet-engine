#include "cluster.hlsli"
#include "cull/cull.hlsli"
#include "cull/cull_common.hlsli"

ConstantBuffer<scene_data> scene : register(b0, space1);
ConstantBuffer<camera_data> camera : register(b0, space2);

struct constant_data
{
    uint hzb;
    uint hzb_sampler;

    float threshold;

    uint cluster_node_buffer;
    uint cluster_queue;
    uint cluster_queue_state;

    uint cull_state;
    uint instance_command_infos;
    uint visible_clusters;

    uint max_cluster_nodes;
    uint max_draw_instances;
};
PushConstant(constant_data, constant);

groupshared uint gs_queue_offset;
groupshared uint gs_cluster_node_mask;
groupshared uint3 gs_cluster_node[MAX_CLUSTER_NODE_PER_GROUP]; // x: child_offset, y: child_count, z: instance_id
groupshared uint gs_recheck_mask[MAX_CLUSTER_NODE_PER_GROUP];

groupshared uint gs_visible_cluster_offset;
groupshared uint gs_visible_cluster_count;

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

void process_cluster_node(uint group_index)
{
    StructuredBuffer<cluster_node_data> cluster_nodes = ResourceDescriptorHeap[constant.cluster_node_buffer];
    RWStructuredBuffer<cluster_queue_state_data> cluster_queue_state = ResourceDescriptorHeap[constant.cluster_queue_state];

    StructuredBuffer<instance_data> instances = ResourceDescriptorHeap[scene.instance_buffer];
    StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];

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

    instance_data instance = instances[instance_id];
    mesh_data mesh = meshes[instance.mesh_id];

    cluster_node_data cluster_node = cluster_nodes[cluster_node_id];

    Texture2D<float> hzb = ResourceDescriptorHeap[constant.hzb];
    SamplerState hzb_sampler = SamplerDescriptorHeap[constant.hzb_sampler];

    float4 sphere_vs = mul(camera.matrix_v, mul(mesh.matrix_m, float4(cluster_node.bounding_sphere.xyz, 1.0)));
    sphere_vs.w = cluster_node.bounding_sphere.w * mesh.scale.w;

    bool visible = true;

#if CULL_RECHECK
    visible = occlusion_cull(sphere_vs, hzb, hzb_sampler, camera.matrix_p, camera.near, camera.type);
#else
    visible = cluster_node.check_lod(camera, mesh, constant.threshold);
    visible = visible && frustum_cull(sphere_vs, camera);

    if (visible)
    {
#if CULL_MAIN_PASS
        float4 prev_sphere_vs = mul(camera.prev_matrix_v, mul(mesh.prev_matrix_m, float4(cluster_node.bounding_sphere.xyz, 1.0)));
        prev_sphere_vs.w = sphere_vs.w;
        if (!occlusion_cull(
            prev_sphere_vs,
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
        visible = occlusion_cull(sphere_vs, hzb, hzb_sampler, camera.matrix_p, camera.near, camera.type);
#endif
    }
#endif

    if (visible)
    {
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

bool process_cluster(uint3 dtid, out uint cluster_id, out uint instance_id)
{
    RWStructuredBuffer<uint2> cluster_queue = ResourceDescriptorHeap[constant.cluster_queue];
    RWStructuredBuffer<cluster_queue_state_data> cluster_queue_state = ResourceDescriptorHeap[constant.cluster_queue_state];
    StructuredBuffer<cluster_data> clusters = ResourceDescriptorHeap[scene.cluster_buffer];

    StructuredBuffer<instance_data> instances = ResourceDescriptorHeap[scene.instance_buffer];
    StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];
    StructuredBuffer<geometry_data> geometries = ResourceDescriptorHeap[scene.geometry_buffer];

    bool recheck;
    unpack_cluster_item(cluster_queue[dtid.x + get_cluster_offset()], cluster_id, instance_id, recheck);

    instance_data instance = instances[instance_id];
    mesh_data mesh = meshes[instance.mesh_id];
    geometry_data geometry = geometries[instance.submesh_id];

    cluster_data cluster = clusters[cluster_id];
    if (!cluster.ready())
    {
        return false;
    }

    bool visible = true;

    Texture2D<float> hzb = ResourceDescriptorHeap[constant.hzb];
    SamplerState hzb_sampler = SamplerDescriptorHeap[constant.hzb_sampler];
    
    float4 sphere_vs = mul(camera.matrix_v, mul(mesh.matrix_m, float4(cluster.bounding_sphere.xyz, 1.0)));
    sphere_vs.w = cluster.bounding_sphere.w * mesh.scale.w;

#if CULL_MAIN_PASS
    visible = cluster.check_lod(camera, mesh, constant.threshold);
    visible = visible && frustum_cull(sphere_vs, camera);

    if (visible)
    {
        float4 prev_sphere_vs = mul(camera.prev_matrix_v, mul(mesh.prev_matrix_m, float4(cluster.bounding_sphere.xyz, 1.0)));
        prev_sphere_vs.w = sphere_vs.w;
        if (!occlusion_cull(
                prev_sphere_vs,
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
        visible = visible && frustum_cull(sphere_vs, camera);
    }

    visible = visible && occlusion_cull(sphere_vs, hzb, hzb_sampler, camera.matrix_p, camera.near, camera.type);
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
    if (gs_cluster_node_mask != 0)
    {
        process_cluster_node(group_index);
    }

    GroupMemoryBarrierWithGroupSync();

    if (ready)
    {
        cluster_queue[queue_index] = pack_cluster_node_item(cluster_id, instance_id, gs_recheck_mask[group_index]);
    }
#else
#if CULL_RECHECK
    if (gs_cluster_node_mask != 0 && gs_recheck_mask[group_index] != 0)
#else
    if (gs_cluster_node_mask != 0)
#endif
    {
        process_cluster_node(group_index);
    }
#endif
}

void cluster_cull(uint3 dtid, uint group_index)
{
    RWStructuredBuffer<cluster_queue_state_data> cluster_queue_state = ResourceDescriptorHeap[constant.cluster_queue_state];

    uint cluster_id;
    uint instance_id;
    bool visible = false;

    if (dtid.x < cluster_queue_state[0].cluster_queue_rear)
    {
        visible = process_cluster(dtid, cluster_id, instance_id);
    }

    if (group_index == 0)
    {
        gs_visible_cluster_count = 0;
    }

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
    }

    GroupMemoryBarrierWithGroupSync();

    visible_cluster_index += gs_visible_cluster_offset;
    if (visible && visible_cluster_index < constant.max_draw_instances)
    {
        RWStructuredBuffer<visible_cluster> visible_clusters = ResourceDescriptorHeap[constant.visible_clusters];

        visible_cluster visible_cluster;
        visible_cluster.instance_id = instance_id;
        visible_cluster.cluster_id = cluster_id;
        
        RWStructuredBuffer<instance_command_info> command_infos = ResourceDescriptorHeap[constant.instance_command_infos];
        InterlockedAdd(command_infos[instance_id].draw_count, 1, visible_cluster.draw_index);
        visible_clusters[visible_cluster_index] = visible_cluster;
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