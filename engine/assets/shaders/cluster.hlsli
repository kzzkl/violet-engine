#ifndef CLUSTER_HLSLI
#define CLUSTER_HLSLI

#include "common.hlsli"

static const uint CLUSTER_CULL_GROUP_SIZE = 64;
static const uint MAX_CLUSTER_NODE_PER_GROUP = 8;

static const uint CLUSTER_VERTEX_COUNT = 128 * 3;

struct cluster_queue_state_data
{
    uint cluster_queue_rear;
    uint cluster_node_queue_front;
    uint cluster_node_queue_rear;
    uint cluster_node_queue_prev_rear;

    uint cluster_recheck_size;
};

float get_projected_error(camera_data camera, float error, float depth)
{
    error *= camera.texel_size_inv;
    return camera.type == CAMERA_PERSPECTIVE ? error / depth : error;
}

struct cluster_data
{
    float4 lod_bounds;
    float3 bounds_center;
    float lod_error;
    float3 bounds_extent;
    uint stream_offset;

    bool check_lod(camera_data camera, mesh_data mesh, float threshold)
    {
        float3 center = mul(camera.matrix_v, mesh.transform_position(lod_bounds.xyz)).xyz;
        float radius = lod_bounds.w * mesh.scale;

        float near = length(center) - radius;
    
        // if camera inside lod sphere, use lod 0.
        if (near < camera.near)
        {
            return lod_error == -1.0;
        }

        float error = get_projected_error(camera, lod_error * mesh.scale, near);
        return error <= threshold;
    }

    bool ready()
    {
        return stream_offset != 0xFFFFFFFF;
    }
};

struct cluster_node_data
{
    float4 lod_bounds;
    float min_lod_error;
    float max_parent_lod_error;
    uint is_leaf;
    uint child_offset;
    float3 bounds_center;
    uint child_count;
    float3 bounds_extent;
    uint padding0;

    bool check_lod(camera_data camera, mesh_data mesh, float threshold)
    {
        float3 center = mul(camera.matrix_v, mesh.transform_position(lod_bounds.xyz)).xyz;
        float radius = lod_bounds.w * mesh.scale;

        float d = length(center);

        float near = d - radius;
        float far = d + radius;

        if (near < camera.near)
        {
            return true;
        }

        float min_error = get_projected_error(camera, min_lod_error * mesh.scale, far);
        float max_error = get_projected_error(camera, max_parent_lod_error * mesh.scale, near);

        return min_error <= threshold && threshold < max_error;
    }
};

struct cluster_stream_header
{
    uint4 attribute_offsets;
    uint index_offset;

    uint vertex_count;
    uint index_count;

    uint get_attribute_offset(geometry_attribute attribute)
    {
        uint packed = attribute_offsets[(uint)attribute >> 1u];
        uint shift = (attribute & 1) * 16;
        return (packed >> shift) & 0xFFFF;
    }

    uint get_index_offset()
    {
        return index_offset;
    }
};

#endif