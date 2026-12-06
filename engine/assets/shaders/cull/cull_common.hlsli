#ifndef CULL_COMMON_HLSL
#define CULL_COMMON_HLSL

struct cull_state
{
    uint visible_mesh_count;
    uint visible_cluster_count;
    uint recheck_count;

    uint mesh_draw_count;
    uint cluster_draw_count;
};

static const uint CULL_STAGE_MAIN_PASS = 0;
static const uint CULL_STAGE_POST_PASS = 1;

static const uint MAX_PIPELINE_COUNT = 2048;

struct section_batch
{
    uint section_id;
    uint geometry_batch_id;
};

struct section_batch_range
{
    uint instance_count;
    uint instance_offset;
};

struct visible_mesh
{
    uint instance_id;
    uint instance_offset;
};

struct cluster_batch
{
    uint geometry_batch_id;
};

struct cluster_batch_range
{
    uint instance_count;
    uint instance_offset;
};

struct visible_cluster
{
    uint instance_id;
    uint cluster_id;
    uint instance_offset;
};

#endif