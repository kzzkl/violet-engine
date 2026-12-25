#include "ray_tracing/path_tracing_common.hlsli"
#include "shader_configs/material_config.hlsli"

ConstantBuffer<scene_data> scene : register(b0, space1);
ConstantBuffer<camera_data> camera : register(b0, space2);

StructuredBuffer<rt_instance> instances : register(t0, space3);

[shader("closesthit")]
void rchit_main(inout hit_payload payload, in BuiltInTriangleIntersectionAttributes attributes)
{
    uint instance_id = InstanceID() + GeometryIndex();
    rt_instance instance = instances[instance_id];

    StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];    
    StructuredBuffer<section_data> sections = ResourceDescriptorHeap[scene.section_buffer];

    mesh mesh = load_mesh(instance, attributes.barycentrics, PrimitiveIndex(), meshes, sections);

    material_context context;
    context.camera = camera;
    context.scene = scene;

    material_data material = load_material<material_data>(scene.material_buffer, mesh.material_address);

    material::varying varying = material.data.evaluate_varying(context, mesh);
    surface surface = material.data.evaluate_surface(context, varying);

    payload.albedo = surface.albedo;
    payload.emissive = surface.emissive;
    payload.roughness = surface.roughness;
    payload.metallic = surface.metallic;
    payload.normal_ws = surface.normal_ws;
    payload.hit_t = RayTCurrent();
    payload.hit = true;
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

    StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];    
    StructuredBuffer<section_data> sections = ResourceDescriptorHeap[scene.section_buffer];

    mesh mesh = load_mesh(instance, attributes.barycentrics, PrimitiveIndex(), meshes, sections);

    material_context context;
    context.camera = camera;
    context.scene = scene;

    material::varying varying = material.data.evaluate_varying(context, mesh);

    Texture2D<float4> opacity_mask = ResourceDescriptorHeap[material.common.get_opacity_mask()];
    SamplerState linear_repeat_sampler = get_linear_repeat_sampler();

    float mask = opacity_mask.SampleLevel(linear_repeat_sampler, varying.uv, 0).a;

    if (mask * 255.0 < material.common.get_opacity_cutoff())
    {
        IgnoreHit();
    }
}
#endif