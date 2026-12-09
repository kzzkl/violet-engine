#ifndef UTILS_HLSLI
#define UTILS_HLSLI

void transform_aabb(
    float4x4 matrix,
    float3 bounds_center,
    float3 bounds_extent,
    out float3 result_center,
    out float3 result_extent)
{
    result_center = mul(matrix, float4(bounds_center, 1.0)).xyz;
    result_extent = mul(abs((float3x3)matrix), bounds_extent);
}

float4 project_aabb_perspective(float3 bounds_min, float3 bounds_max, float p00, float p11)
{
    float2 inv_z = 1.0 / float2(bounds_min.z, bounds_max.z);

    float2 lo_xy = float2(bounds_min.x, bounds_min.y);
    float2 hi_xy = float2(bounds_max.x, bounds_max.y);

    float2 lo = min(lo_xy * inv_z.x, lo_xy * inv_z.y);
    float2 hi = max(hi_xy * inv_z.x, hi_xy * inv_z.y);

    return float4(lo * float2(p00, p11), hi * float2(p00, p11));
}

float4 project_aabb_orthographic(float3 bounds_min, float3 bounds_max, float p00, float p11)
{
    return float4(bounds_min.xy * float2(p00, p11), bounds_max.xy * float2(p00, p11));
}

// 2D Polyhedral Bounds of a Clipped, Perspective-Projected 3D Sphere. Michael Mara, Morgan McGuire. 2013
bool project_sphere_perspective(float4 sphere_vs, float p00, float p11, float near, out float4 aabb)
{
    if (sphere_vs.z < sphere_vs.w + near)
    {
        return false;
    }

    float3 cr = sphere_vs.xyz * sphere_vs.w;
    float czr2 = sphere_vs.z * sphere_vs.z - sphere_vs.w * sphere_vs.w;

    float vx = sqrt(sphere_vs.x * sphere_vs.x + czr2);
    float min_x = (vx * sphere_vs.x - cr.z) / (vx * sphere_vs.z + cr.x);
    float max_x = (vx * sphere_vs.x + cr.z) / (vx * sphere_vs.z - cr.x);

    float vy = sqrt(sphere_vs.y * sphere_vs.y + czr2);
    float min_y = (vy * sphere_vs.y - cr.z) / (vy * sphere_vs.z + cr.y);
    float max_y = (vy * sphere_vs.y + cr.z) / (vy * sphere_vs.z - cr.y);

    aabb = float4(min_x * p00, min_y * p11, max_x * p00, max_y * p11);

    return true;
}

bool project_sphere_orthographic(float4 sphere_vs, float p00, float p11, out float4 aabb)
{
    float left = sphere_vs.x - sphere_vs.w;
    float right = sphere_vs.x + sphere_vs.w;
    float bottom = sphere_vs.y - sphere_vs.w;
    float top = sphere_vs.y + sphere_vs.w;

    aabb =  float4(left * p00, bottom * p11, right * p00, top * p11);

    return true;
}

float3 to_color(uint index)
{
    uint hash = index + 1;
    hash ^= hash >> 16;
    hash *= 0x85ebca6b;
    hash ^= hash >> 13;
    hash *= 0xc2b2ae35;
    hash ^= hash >> 16;
    return float3((hash >> 16) & 0xFF, (hash >> 8) & 0xFF, hash & 0xFF) / 255.0;
}

#endif