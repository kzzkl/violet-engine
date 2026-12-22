#include "common.hlsli"

#include "ray_tracing/path_tracing_common.hlsli"

#include "utils.hlsli"

#include "materials/pbr_material.hlsli"
#include "shading_models/pbr_shading_model.hlsli"

struct constant_data
{
    uint render_target;
};
PushConstant(constant_data, constant);

ConstantBuffer<camera_data> camera : register(b0, space2);
RaytracingAccelerationStructure scene_tlas : register(t1, space3);

[shader("raygeneration")]
void rgen_main()
{
    // Get the current pixel coordinates and image dimensions
    uint2 launch_id = DispatchRaysIndex().xy;     // Current pixel (x,y)
    uint2 launch_size = DispatchRaysDimensions().xy; // Image size (width,height)

    // Set ray tracing flags (0 = no special flags)
    const uint ray_flags = 0;

    float2 uv = get_compute_uv(launch_id, launch_size.x, launch_size.y);
    float3 view = normalize(reconstruct_position(1.0, uv, camera.matrix_vp_inv).xyz - camera.position);

    // Create the primary ray
    RayDesc ray;
    // Transform camera origin (0,0,0) from view space to world space
    ray.Origin = camera.position;
    // Transform ray direction from view space to world space
    ray.Direction = view;
    ray.TMin = 0.001;    // Minimum distance to avoid self-intersection
    ray.TMax = INFINITE; // Maximum distance (infinite for primary rays)

    // Initialize ray payload with default values
    hit_payload payload;
    payload.color = 0.0;
    payload.weight = 1.0;
    payload.depth = 0;

    // Cast the ray into the scene using the acceleration structure
    // Parameters: AS, flags, instance mask, sbt offset, sbt stride, miss offset, ray, payload
    TraceRay(scene_tlas, ray_flags, 0xff, 0, 1, 0, ray, payload);

    // Get the final color from the ray tracing result
    float3 color = payload.color;

    RWTexture2D<float4> render_target = ResourceDescriptorHeap[constant.render_target];

    // Write the result to the output image
    render_target[launch_id] = float4(color, 1.0);
}

// Miss shader - called when ray doesn't hit any geometry
[shader("miss")]
void rmiss_main(inout hit_payload payload)
{
    // Set background color when ray misses all geometry
    // In a full implementation, this could sample from:
    // - Skybox textures
    // - Procedural sky gradients
    // - Environment maps
    payload.color = float3(0.5, 0.5, 0.5); // Gray background
}
