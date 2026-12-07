#ifndef CULL_HLSLI
#define CULL_HLSLI

#include "common.hlsli"
#include "utils.hlsli"

bool frustum_cull(float3 bounds_center_vs, float3 bounds_extent_vs, camera_data camera)
{
    float max_z = bounds_center_vs.z + bounds_extent_vs.z;
    bool visible = max_z > camera.near;

    if (camera.type == CAMERA_PERSPECTIVE)
    {
        visible = visible && camera.frustum[1] * max_z > camera.frustum[0] * (abs(bounds_center_vs.x) - bounds_extent_vs.x);
        visible = visible && camera.frustum[3] * max_z > camera.frustum[2] * (abs(bounds_center_vs.y) - bounds_extent_vs.y);

        return visible;
    }

    float half_height = camera.orthographic_size;
    float half_width = half_height * camera.aspect;

    return visible &&
           bounds_center_vs.x + bounds_extent_vs.x > -half_width &&
           bounds_center_vs.x - bounds_extent_vs.x < half_width &&
           bounds_center_vs.y + bounds_extent_vs.y > -half_height &&
           bounds_center_vs.y - bounds_extent_vs.y < half_height;
}

bool frustum_cull(float4 sphere_vs, camera_data camera)
{
    bool visible = sphere_vs.z + sphere_vs.w > camera.near;

    if (camera.type == CAMERA_PERSPECTIVE)
    {
        visible = visible && sphere_vs.z * camera.frustum[1] - abs(sphere_vs.x) * camera.frustum[0] > -sphere_vs.w;
        visible = visible && sphere_vs.z * camera.frustum[3] - abs(sphere_vs.y) * camera.frustum[2] > -sphere_vs.w;
    }
    else
    {
        float half_height = camera.orthographic_size;
        float half_width = half_height * camera.aspect;

        visible = visible && (sphere_vs.x + sphere_vs.w) > -half_width && (sphere_vs.x - sphere_vs.w) < half_width;
        visible = visible && (sphere_vs.y + sphere_vs.w) > -half_height && (sphere_vs.y - sphere_vs.w) < half_height;
    }

    return visible;
}

bool occlusion_cull(
    float3 bounds_center_vs,
    float3 bounds_extent_vs,
    Texture2D<float> hzb,
    SamplerState hzb_sampler,
    float4x4 matrix_p,
    float near,
    uint camera_type)
{
    float3 bounds_min_vs = bounds_center_vs - bounds_extent_vs;
    float3 bounds_max_vs = bounds_center_vs + bounds_extent_vs;

    float nearest_z = bounds_min_vs.z;
    if (nearest_z < near)
    {
        return true;
    }

    float4 aabb;
    if (camera_type == CAMERA_ORTHOGRAPHIC)
    {
        aabb = project_aabb_orthographic(bounds_min_vs, bounds_max_vs, matrix_p[0][0], matrix_p[1][1]);
    }
    else
    {
        aabb = project_aabb_perspective(bounds_min_vs, bounds_max_vs, matrix_p[0][0], matrix_p[1][1]);
    }

    aabb = aabb.xwzy * float4(0.5, -0.5, 0.5, -0.5) + 0.5;
    aabb = saturate(aabb);

    uint hzb_width, hzb_height;
    hzb.GetDimensions(hzb_width, hzb_height);

    float2 size_px = float2(abs(aabb.z - aabb.x) * hzb_width, abs(aabb.w - aabb.y) * hzb_height);
    if (size_px.x <= 0.0 || size_px.y <= 0.0)
    {
        return true;
    }

    float level = ceil(log2(max(size_px.x, size_px.y)));
    float depth = hzb.SampleLevel(hzb_sampler, (aabb.xy + aabb.zw) * 0.5, level);

    if (camera_type == CAMERA_ORTHOGRAPHIC)
    {
        return nearest_z * matrix_p[2][2] + matrix_p[2][3] > depth;
    }

    return near / nearest_z > depth;
}

bool occlusion_cull(
    float4 sphere_vs,
    Texture2D<float> hzb,
    SamplerState hzb_sampler,
    float4x4 matrix_p,
    float near,
    uint camera_type)
{
    if (sphere_vs.z - sphere_vs.w < near)
    {
        return true;
    }

    float4 aabb;

    if (camera_type == CAMERA_ORTHOGRAPHIC)
    {
        if (!project_sphere_orthographic(sphere_vs, matrix_p[0][0], matrix_p[1][1], aabb))
        {
            return true;
        }
    }
    else
    {
        if (!project_sphere_perspective(sphere_vs, matrix_p[0][0], matrix_p[1][1], near, aabb))
        {
            return true;
        }
    }

    aabb = aabb.xwzy * float4(0.5, -0.5, 0.5, -0.5) + 0.5;

    uint hzb_width;
    uint hzb_height;
    hzb.GetDimensions(hzb_width, hzb_height);

    float aabb_width = abs(aabb.z - aabb.x) * hzb_width;
    float aabb_height = abs(aabb.w - aabb.y) * hzb_height;

    float level = ceil(log2(max(aabb_width, aabb_height)));
    float depth = hzb.SampleLevel(hzb_sampler, (aabb.xy + aabb.zw) * 0.5, level);

    if (camera_type == CAMERA_ORTHOGRAPHIC)
    {
        return (sphere_vs.z - sphere_vs.w) * matrix_p[2][2] + matrix_p[2][3] > depth;
    }

    // Only works correctly on reverse depth projection matrices with an infinite far plane.
    return near / (sphere_vs.z - sphere_vs.w) > depth;
}

#endif