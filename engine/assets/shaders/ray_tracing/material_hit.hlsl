#include "common.hlsli"
#define RENDER_PATH RENDER_PATH_RAY_TRACE

#include "shader_configs/material_config.hlsli"
#include "ray_tracing/path_tracing_common.hlsli"
#include "mesh.hlsli"

ConstantBuffer<scene_data> scene : register(b0, space1);
ConstantBuffer<camera_data> camera : register(b0, space2);

struct rt_instance
{
    uint mesh_id;
    uint section_id;
    uint material_address;
};

StructuredBuffer<rt_instance> instances : register(t0, space3);

mesh load_mesh(uint instance_id, in BuiltInTriangleIntersectionAttributes attributes)
{
    rt_instance instance = instances[instance_id];

    StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];
    
    StructuredBuffer<section_data> sections = ResourceDescriptorHeap[scene.section_buffer];
    section_data section = sections[instance.section_id];

    mesh mesh;
    mesh.data = meshes[instance.mesh_id];
    mesh.material_address = instance.material_address;
    mesh.barycentrics = float3(
        1 - attributes.barycentrics.x - attributes.barycentrics.y,
        attributes.barycentrics.x,
        attributes.barycentrics.y);

    [unroll]
    for (uint i = 0; i < GEOMETRY_ATTRIBUTE_COUNT; ++i)
    {
        mesh.attribute_offsets[i] = section.get_attribute_offset(i);
        mesh.attribute_buffers[i] = section.is_attribute_valid(i) ? section.get_attribute_buffer(i) : 0xFFFFFFFF;
    }

    StructuredBuffer<uint> index_buffer = ResourceDescriptorHeap[section.index_buffer];

    uint index_offset = section.index_offset + PrimitiveIndex() * 3;
    mesh.triangle_indexes = uint3(
        index_buffer[index_offset],
        index_buffer[index_offset + 1],
        index_buffer[index_offset + 2]);

    return mesh;
}

[shader("closesthit")]
void rchit_main(inout hit_payload payload, in BuiltInTriangleIntersectionAttributes attributes)
{
    uint instance_id = InstanceID() + GeometryIndex();

    mesh mesh = load_mesh(instance_id, attributes);

    material_context context;
    context.camera = camera;
    context.scene = scene;

    material_data material = load_material<material_data>(scene.material_buffer, mesh.material_address);

    material::varying varying = material.data.evaluate_varying(context, mesh);
    surface surface = material.data.evaluate_surface(context, varying);

    // For now, just set a simple solid red color for all hits
    // In a full implementation, this would:
    // 1. Sample material properties (albedo, normal, etc.)
    // 2. Calculate lighting (direct + indirect)
    // 3. Potentially cast secondary rays (reflection, refraction)
    // payload.color = float3(1, 0, 0); // Red color
    payload.color = surface.albedo;
}

#ifdef SHADER_VARIANT_OPACITY_CUTOFF
[shader("anyhit")]
void rahit_main(inout hit_payload payload, in BuiltInTriangleIntersectionAttributes attributes)
{
    uint instance_id = InstanceID() + GeometryIndex();

    rt_instance instance = instances[instance_id];

    material_data material = load_material<material_data>(scene.material_buffer, instance.material_address);

    if (material.common.get_opacity_mask() == 0)
    {
        return;
    }

    mesh mesh = load_mesh(instance_id, attributes);

    material_context context;
    context.camera = camera;
    context.scene = scene;

    material::varying varying = material.data.evaluate_varying(context, mesh);

    Texture2D<float4> opacity_mask = ResourceDescriptorHeap[material.common.get_opacity_mask()];
    SamplerState point_repeat_sampler = get_point_repeat_sampler();

    float mask = opacity_mask.SampleLevel(point_repeat_sampler, varying.uv, 0).a;

    if (mask * 255.0 < material.common.get_opacity_cutoff())
    {
        IgnoreHit();
    }
}
#endif