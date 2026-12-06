#include "common.hlsli"
#include "virtual_shadow_map/vsm_common.hlsli"
#include "cluster.hlsli"

struct constant_data
{
    uint virtual_pages_indirect_args;
    uint visible_virtual_page_indirect_args;
    uint visible_virtual_page_texels_indirect_args;
    uint render_physical_page_texels_indirect_args;

    uint vsm_info;
    uint lru_state;
    uint lru_curr_index;
    uint cluster_queue_state;

    uint visible_mesh_indirect_args;
    uint visible_cluster_indirect_args;
};
PushConstant(constant_data, constant);

[shader("compute")]
[numthreads(1, 1, 1)]
void cs_main(uint3 dtid : SV_DispatchThreadID)
{
    dispatch_command command;

    RWStructuredBuffer<dispatch_command> virtual_pages_indirect_args = ResourceDescriptorHeap[constant.virtual_pages_indirect_args];
    command.x = VIRTUAL_PAGE_TABLE_SIZE / 8;
    command.y = VIRTUAL_PAGE_TABLE_SIZE / 8;
    command.z = 0;
    virtual_pages_indirect_args[0] = command;

    RWStructuredBuffer<dispatch_command> visible_virtual_page_indirect_args = ResourceDescriptorHeap[constant.visible_virtual_page_indirect_args];
    command.x = 0;
    command.y = 1;
    command.z = 1;
    visible_virtual_page_indirect_args[0] = command;

    if (constant.visible_mesh_indirect_args != 0)
    {
        RWStructuredBuffer<dispatch_command> visible_mesh_indirect_args = ResourceDescriptorHeap[constant.visible_mesh_indirect_args];
        visible_mesh_indirect_args[0] = command;
    }

    if (constant.visible_cluster_indirect_args != 0)
    {
        RWStructuredBuffer<dispatch_command> visible_cluster_indirect_args = ResourceDescriptorHeap[constant.visible_cluster_indirect_args];
        visible_cluster_indirect_args[0] = command;
    }

    command.x = PAGE_RESOLUTION / 16;
    command.y = PAGE_RESOLUTION / 16;
    command.z = 0;
    RWStructuredBuffer<dispatch_command> visible_virtual_page_texels_indirect_args = ResourceDescriptorHeap[constant.visible_virtual_page_texels_indirect_args];
    visible_virtual_page_texels_indirect_args[0] = command;
    RWStructuredBuffer<dispatch_command> render_physical_page_texels_indirect_args = ResourceDescriptorHeap[constant.render_physical_page_texels_indirect_args];
    render_physical_page_texels_indirect_args[0] = command;

    RWStructuredBuffer<vsm_info> info = ResourceDescriptorHeap[constant.vsm_info];
    info[0] = (vsm_info)0;

    RWStructuredBuffer<vsm_lru_state> lru_states = ResourceDescriptorHeap[constant.lru_state];
    lru_states[constant.lru_curr_index].head = 0;
    lru_states[constant.lru_curr_index].tail = 0;

    if (constant.cluster_queue_state != 0)
    {
        RWStructuredBuffer<cluster_queue_state_data> cluster_queue_states = ResourceDescriptorHeap[constant.cluster_queue_state];
        cluster_queue_states[0] = (cluster_queue_state_data)0;
    }
}