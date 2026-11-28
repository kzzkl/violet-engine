#ifndef CULL_COMMON_HLSL
#define CULL_COMMON_HLSL

struct cull_state
{
    uint visible_instance_count;
    uint visible_cluster_count;
    uint recheck_count;

    uint mesh_draw_count;
    uint cluster_draw_count;
};

static const uint CULL_STAGE_MAIN_PASS = 0;
static const uint CULL_STAGE_POST_PASS = 1;

struct instance_command_info
{
    uint batch_offset;
    uint draw_offset;
    uint draw_count;
};

struct visible_cluster
{
    uint instance_id;
    uint cluster_id;
    uint draw_index;
};

#endif