#include "cluster.hlsli"
#include "virtual_shadow_map/vsm_cull.hlsli"
#include "material.hlsli"

struct constant_data
{
    uint vsm_info;
    uint vsm_buffer;
    uint vsm_bounds_buffer;
    uint virtual_page_table;
    uint physical_page_table;
    
    uint hzb;
    uint hzb_sampler;

    float threshold;

    uint cluster_node_buffer;
    uint cluster_queue;
    uint cluster_queue_state;

    uint cluster_batch_ranges;

    uint visible_clusters;
    uint visible_cluster_indirect_args;

    uint max_cluster_nodes;
    uint max_draw_instances;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);

groupshared uint gs_queue_offset;
groupshared uint gs_cluster_node_mask;
groupshared uint3 gs_cluster_node[MAX_CLUSTER_NODE_PER_GROUP]; // x: child_offset, y: child_count, z: instance_id
groupshared uint gs_vsms[MAX_CLUSTER_NODE_PER_GROUP];

groupshared uint gs_visible_cluster_offset;
groupshared uint gs_visible_cluster_count;

groupshared uint gs_cluster_batch_mask[2048 / 32];
groupshared uint gs_cluster_batch_instance_offsets[64];
groupshared uint gs_cluster_batch_instance_counts[64];
groupshared uint gs_cluster_batch_ids[64];
groupshared uint gs_cluster_batch_count;

struct cluster_node_item
{
    uint vsm_id;
    uint cluster_node_id;
    uint instance_id;

    static cluster_node_item unpack(uint2 packed_data)
    {
        cluster_node_item item;
        item.vsm_id = packed_data.x >> 24;
        item.cluster_node_id = packed_data.x & 0xFFFFFF;
        item.instance_id = packed_data.y;
        return item;
    }

    uint2 pack()
    {
        return uint2(vsm_id << 24 | cluster_node_id, instance_id);
    }
};

struct cluster_item
{
    uint vsm_id;
    uint cluster_id;
    uint instance_id;

    static cluster_item unpack(uint2 packed_data)
    {
        cluster_item item;
        item.vsm_id = packed_data.x >> 24;
        item.cluster_id = packed_data.x & 0xFFFFFF;
        item.instance_id = packed_data.y;
        return item;
    }

    uint2 pack()
    {
        return uint2(vsm_id << 24 | cluster_id, instance_id);
    }
};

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

    if ((gs_cluster_node_mask & (1u << parent_index)) == 0)
    {
        return;
    }

    uint3 item = gs_cluster_node[parent_index];
    uint child_offset = item.x;
    uint child_count = item.y;
    uint instance_id = item.z;

    uint child_index = group_index % MAX_CLUSTER_NODE_PER_GROUP;
    if (child_index >= child_count)
    {
        return;
    }

    uint cluster_node_id = child_index + child_offset;
    cluster_node_data cluster_node = cluster_nodes[cluster_node_id];

    instance_data instance = instances[instance_id];
    mesh_data mesh = meshes[instance.mesh_id];

    bool is_static = (mesh.flags & MESH_STATIC) != 0;

    StructuredBuffer<vsm_data> vsms = ResourceDescriptorHeap[constant.vsm_buffer];
    StructuredBuffer<vsm_bounds> vsm_bounds = ResourceDescriptorHeap[constant.vsm_bounds_buffer];
    StructuredBuffer<uint> virtual_page_table = ResourceDescriptorHeap[constant.virtual_page_table];

    uint vsm_id = gs_vsms[parent_index];
    vsm_data vsm = vsms[vsm_id];
    uint4 page_bounds = is_static ? vsm_bounds[vsm_id].invalidated_bounds : vsm_bounds[vsm_id].required_bounds;

    camera_data camera;
    camera.type = CAMERA_ORTHOGRAPHIC;
    camera.matrix_v = vsm.matrix_v;
    camera.near = -vsm.view_z_radius;
    camera.texel_size_inv = vsm.texel_size_inv;
    bool visible = cluster_node.check_lod(camera, mesh, constant.threshold);

    if (visible)
    {
        float4x4 matrix_mv = mul(vsm.matrix_v, mesh.get_matrix_m());

        float3 bounds_center;
        float3 bounds_extent;
        transform_aabb(matrix_mv, cluster_node.bounds_center, cluster_node.bounds_extent, bounds_center, bounds_extent);

#ifdef USE_OCCLUSION
        StructuredBuffer<uint4> physical_page_table = ResourceDescriptorHeap[constant.physical_page_table];
        Texture2D<float> hzb = ResourceDescriptorHeap[constant.hzb];
        SamplerState hzb_sampler = ResourceDescriptorHeap[constant.hzb_sampler];
        if (!vsm_cull(vsm_id, page_bounds, bounds_center, bounds_extent, is_static, vsm.matrix_p, virtual_page_table, physical_page_table, hzb, hzb_sampler))
#else
        if (!vsm_cull(vsm_id, page_bounds, bounds_center, bounds_extent, is_static, vsm.matrix_p, virtual_page_table))
#endif
        {
            visible = false;
        }
    }

    if (visible)
    {
        RWStructuredBuffer<uint2> cluster_queue = ResourceDescriptorHeap[constant.cluster_queue];

        if (cluster_node.is_leaf == 0)
        {
            uint cluster_node_queue_rear = 0;
            InterlockedAdd(cluster_queue_state[0].cluster_node_queue_rear, 1, cluster_node_queue_rear);

            cluster_node_item item;
            item.vsm_id = vsm_id;
            item.cluster_node_id = cluster_node_id;
            item.instance_id = instance_id;
            cluster_queue[cluster_node_queue_rear] = item.pack();
        }
        else
        {
            uint cluster_queue_rear = 0;
            InterlockedAdd(cluster_queue_state[0].cluster_queue_rear, cluster_node.child_count, cluster_queue_rear);
            cluster_queue_rear += get_cluster_offset();

            for (uint i = 0; i < cluster_node.child_count; ++i)
            {
                cluster_item item;
                item.vsm_id = vsm_id;
                item.cluster_id = cluster_node.child_offset + i;
                item.instance_id = instance_id;
                cluster_queue[cluster_queue_rear + i] = item.pack();
            }
        }
    }
}

bool process_cluster(uint3 dtid, out uint cluster_id, out uint instance_id, out uint cluster_batch_id, out uint vsm_id)
{
    bool visible = true;

    StructuredBuffer<cluster_queue_state_data> cluster_queue_state = ResourceDescriptorHeap[constant.cluster_queue_state];

    if (dtid.x >= cluster_queue_state[0].cluster_queue_rear)
    {
        visible = false;
    }

    instance_data instance;
    mesh_data mesh;
    cluster_data cluster;

    if (visible)
    {
        RWStructuredBuffer<uint2> cluster_queue = ResourceDescriptorHeap[constant.cluster_queue];
        StructuredBuffer<cluster_data> clusters = ResourceDescriptorHeap[scene.cluster_buffer];

        StructuredBuffer<instance_data> instances = ResourceDescriptorHeap[scene.instance_buffer];
        StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];

        cluster_item item = cluster_item::unpack(cluster_queue[dtid.x + get_cluster_offset()]);
        cluster_id = item.cluster_id;
        instance_id = item.instance_id;
        vsm_id = item.vsm_id;

        instance = instances[item.instance_id];
        cluster_batch_id = instance.shadow_batch_id;

        mesh = meshes[instance.mesh_id];
        cluster = clusters[item.cluster_id];
    }
    else
    {
        cluster_id = 0;
        instance_id = 0;
        cluster_batch_id = 0;
        vsm_id = 0;
    }

    bool is_static = (mesh.flags & MESH_STATIC) != 0;

    uint4 page_bounds;

    vsm_data vsm;

    if (visible)
    {
        StructuredBuffer<vsm_data> vsms = ResourceDescriptorHeap[constant.vsm_buffer];
        StructuredBuffer<vsm_bounds> vsm_bounds = ResourceDescriptorHeap[constant.vsm_bounds_buffer];

        vsm = vsms[vsm_id];
        page_bounds = is_static ? vsm_bounds[vsm_id].invalidated_bounds : vsm_bounds[vsm_id].required_bounds;

        camera_data camera;
        camera.type = CAMERA_ORTHOGRAPHIC;
        camera.matrix_v = vsm.matrix_v;
        camera.near = -vsm.view_z_radius;
        camera.texel_size_inv = vsm.texel_size_inv;
        visible = cluster.check_lod(camera, mesh, constant.threshold);
    }

    if (visible)
    {
        float4x4 matrix_mv = mul(vsm.matrix_v, mesh.get_matrix_m());

        float3 bounds_center;
        float3 bounds_extent;
        transform_aabb(matrix_mv, cluster.bounds_center, cluster.bounds_extent, bounds_center, bounds_extent);

        StructuredBuffer<uint> virtual_page_table = ResourceDescriptorHeap[constant.virtual_page_table];

#ifdef USE_OCCLUSION
        StructuredBuffer<uint4> physical_page_table = ResourceDescriptorHeap[constant.physical_page_table];
        Texture2D<float> hzb = ResourceDescriptorHeap[constant.hzb];
        SamplerState hzb_sampler = ResourceDescriptorHeap[constant.hzb_sampler];
        if (!vsm_cull(vsm_id, page_bounds, bounds_center, bounds_extent, is_static, vsm.matrix_p, virtual_page_table, physical_page_table, hzb, hzb_sampler))
#else
        if (!vsm_cull(vsm_id, page_bounds, bounds_center, bounds_extent, is_static, vsm.matrix_p, virtual_page_table))
#endif
        {
            visible = false;
        }
    }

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

    if (ready)
    {
        StructuredBuffer<cluster_node_data> cluster_nodes = ResourceDescriptorHeap[constant.cluster_node_buffer];

        cluster_node_item item = cluster_node_item::unpack(cluster_queue[queue_index]);

        cluster_node_data cluster_node = cluster_nodes[item.cluster_node_id];
        gs_cluster_node[group_index] = uint3(cluster_node.child_offset, cluster_node.child_count, item.instance_id);
        gs_vsms[group_index] = item.vsm_id;

        InterlockedOr(gs_cluster_node_mask, 1u << group_index);
    }
    GroupMemoryBarrierWithGroupSync();

    if (gs_cluster_node_mask != 0)
    {
        process_cluster_node(group_index);
    }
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
    uint vsm_id;
    bool visible = false;

    if (dtid.x < cluster_queue_state[0].cluster_queue_rear)
    {
        visible = process_cluster(dtid, cluster_id, instance_id, cluster_batch_id, vsm_id);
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
        RWStructuredBuffer<vsm_info> vsm_info = ResourceDescriptorHeap[constant.vsm_info];
        InterlockedAdd(vsm_info[0].visible_cluster_count, gs_visible_cluster_count, gs_visible_cluster_offset);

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
        vsm_visible_cluster visible;
        visible.instance_id = instance_id;
        visible.cluster_id = cluster_id;
        visible.instance_offset = instance_offset + gs_cluster_batch_instance_offsets[cluster_batch_index];
        visible.vsm_id = vsm_id;

        RWStructuredBuffer<vsm_visible_cluster> visible_clusters = ResourceDescriptorHeap[constant.visible_clusters];
        visible_clusters[visible_cluster_index] = visible;
    }
}

[shader("compute")]
[numthreads(CLUSTER_CULL_GROUP_SIZE, 1, 1)]
void cs_main(uint3 dtid : SV_DispatchThreadID, uint group_index : SV_GroupIndex)
{
#if defined(CULL_CLUSTER_NODE)
    cluster_node_cull(group_index);
#elif defined(CULL_CLUSTER)
    cluster_cull(dtid, group_index);
#endif
}