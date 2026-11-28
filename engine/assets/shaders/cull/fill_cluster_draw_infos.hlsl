#include "common.hlsli"
#include "cull/cull_common.hlsli"
#include "cluster.hlsli"

struct constant_data
{
    uint cull_state;
    uint visible_clusters;
    uint cluster_draw_infos;
    uint instance_command_infos;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);

[shader("compute")]
[numthreads(64, 1, 1)]
void cs_main(uint3 dtid : SV_DispatchThreadID)
{
    StructuredBuffer<cull_state> cull_state = ResourceDescriptorHeap[constant.cull_state];

    if (dtid.x >= cull_state[0].visible_cluster_count)
    {
        return;
    }

    StructuredBuffer<visible_cluster> visible_clusters = ResourceDescriptorHeap[constant.visible_clusters];
    visible_cluster visible_cluster = visible_clusters[dtid.x];
    
    StructuredBuffer<instance_data> instances = ResourceDescriptorHeap[scene.instance_buffer];
    instance_data instance = instances[visible_cluster.instance_id];

    StructuredBuffer<cluster_data> clusters = ResourceDescriptorHeap[scene.cluster_buffer];
    cluster_data cluster = clusters[visible_cluster.cluster_id];

    cluster_draw_info draw_info;
    draw_info.instance_id = visible_cluster.instance_id;
    draw_info.mesh_id = instance.mesh_id;
    draw_info.material_address = instance.material_address;
    draw_info.cluster_id = visible_cluster.cluster_id;
    draw_info.stream_offset = cluster.stream_offset;

    StructuredBuffer<instance_command_info> command_infos = ResourceDescriptorHeap[constant.instance_command_infos];
    instance_command_info command_info = command_infos[visible_cluster.instance_id];

    RWStructuredBuffer<cluster_draw_info> cluster_draw_infos = ResourceDescriptorHeap[constant.cluster_draw_infos];
    cluster_draw_infos[command_info.draw_offset + visible_cluster.draw_index] = draw_info;
}