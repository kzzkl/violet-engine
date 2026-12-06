#include "common.hlsli"
#include "cull/cull_common.hlsli"

struct constant_data
{
    uint cull_state;
    uint recheck_instance_indirect_args;
    uint visible_mesh_indirect_args;
    uint visible_cluster_indirect_args;
    uint cull_stage;
};
PushConstant(constant_data, constant);

[shader("compute")]
[numthreads(1, 1, 1)]
void cs_main()
{
    dispatch_command command;
    command.x = 0;
    command.y = 1;
    command.z = 1;

    RWStructuredBuffer<cull_state> cull_state = ResourceDescriptorHeap[constant.cull_state];
    cull_state[0].visible_mesh_count = 0;
    cull_state[0].visible_cluster_count = 0;
    cull_state[0].mesh_draw_count = 0;
    cull_state[0].cluster_draw_count = 0;

    if (constant.cull_stage == CULL_STAGE_MAIN_PASS)
    {
        cull_state[0].recheck_count = 0;

        RWStructuredBuffer<dispatch_command> recheck_instance_indirect_args = ResourceDescriptorHeap[constant.recheck_instance_indirect_args];
        recheck_instance_indirect_args[0] = command;
    }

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
}