#include "common.hlsli"
#include "virtual_shadow_map/vsm_common.hlsli"
#include "virtual_shadow_map/vsm_cull.hlsli"
#include "cluster.hlsli"

struct constant_data
{
    uint vsm_info;
    uint batch_ranges;
    uint visible_items;
    uint draw_infos;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);

#ifdef BUILD_CLUSTER_DRAW_INFOS
using batch_range = cluster_batch_range;
using visible_item = vsm_visible_cluster;
#else
using batch_range = section_batch_range;
using visible_item = vsm_visible_mesh;
#endif

[shader("compute")]
[numthreads(64, 1, 1)]
void cs_main(uint3 dtid : SV_DispatchThreadID, uint group_index : SV_GroupIndex)
{
    StructuredBuffer<vsm_info> vsm_info = ResourceDescriptorHeap[constant.vsm_info];

#ifdef BUILD_CLUSTER_DRAW_INFOS
    if (dtid.x >= vsm_info[0].visible_cluster_count)
#else
    if (dtid.x >= vsm_info[0].visible_mesh_count)
#endif
    {
        return;
    }

    StructuredBuffer<visible_item> visible_items = ResourceDescriptorHeap[constant.visible_items];
    visible_item visible_item = visible_items[dtid.x];

    StructuredBuffer<instance_data> instances = ResourceDescriptorHeap[scene.instance_buffer];
    instance_data instance = instances[visible_item.instance_id];

    StructuredBuffer<batch_range> batch_ranges = ResourceDescriptorHeap[constant.batch_ranges];
    batch_range batch_range = batch_ranges[instance.shadow_batch_id];

#ifdef BUILD_CLUSTER_DRAW_INFOS
    StructuredBuffer<cluster_data> clusters = ResourceDescriptorHeap[scene.cluster_buffer];
    cluster_data cluster = clusters[visible_item.cluster_id];

    vsm_cluster_draw_info draw_info;
    draw_info.instance_id = visible_item.instance_id;
    draw_info.mesh_id = instance.mesh_id;
    draw_info.material_address = instance.material_address;
    draw_info.cluster_id = visible_item.cluster_id;
    draw_info.stream_offset = cluster.stream_offset;
    draw_info.vsm_id = visible_item.vsm_id;

    RWStructuredBuffer<vsm_cluster_draw_info> draw_infos = ResourceDescriptorHeap[constant.draw_infos];
    draw_infos[batch_range.instance_offset + visible_item.instance_offset] = draw_info;
#else
    vsm_mesh_draw_info draw_info;
    draw_info.instance_id = visible_item.instance_id;
    draw_info.mesh_id = instance.mesh_id;
    draw_info.material_address = instance.material_address;
    draw_info.section_id = instance.section_id;
    draw_info.vsm_id = visible_item.vsm_id;

    RWStructuredBuffer<vsm_mesh_draw_info> draw_infos = ResourceDescriptorHeap[constant.draw_infos];
    draw_infos[batch_range.instance_offset + visible_item.instance_offset] = draw_info;
#endif
}