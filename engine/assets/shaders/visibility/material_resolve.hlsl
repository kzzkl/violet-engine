#ifndef MATERIAL_RESOLVE_HLSLI
#define MATERIAL_RESOLVE_HLSLI

#define USE_RASTER_INTERPOLATION 0

#include "shader_configs/material_config.hlsli"
#include "material.hlsli"
#include "visibility/visibility_utils.hlsli"
#include "gbuffer.hlsli"

struct constant_data
{
    uint gbuffers[8];

    uint visibility_buffer;
    uint worklist_buffer;
    uint material_offset_buffer;
    uint resolve_id;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);
ConstantBuffer<camera_data> camera : register(b0, space2);

[shader("compute")]
[numthreads(8, 8, 1)]
void cs_main(uint3 gtid : SV_GroupThreadID, uint3 gid : SV_GroupID)
{
    StructuredBuffer<uint> material_offsets = ResourceDescriptorHeap[constant.material_offset_buffer];
    StructuredBuffer<uint> worklist = ResourceDescriptorHeap[constant.worklist_buffer];

    uint resolve_id = constant.resolve_id;
    uint tile_index = worklist[material_offsets[resolve_id] + gid.x];
    
    Texture2D<uint2> visibility_buffer = ResourceDescriptorHeap[constant.visibility_buffer];

    uint width;
    uint height;
    visibility_buffer.GetDimensions(width, height);

    uint2 coord = uint2(tile_index >> 16, tile_index & 0xFFFF) * 8 + gtid.xy;
    if (coord.x >= width || coord.y >= height)
    {
        return;
    }

    uint instance_id;
    uint primitive_id;
    unpack_visibility(visibility_buffer[coord], instance_id, primitive_id);

    if (instance_id == 0xFFFFFFFF)
    {
        return;
    }

    StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];

    StructuredBuffer<instance_data> instances = ResourceDescriptorHeap[scene.instance_buffer];
    instance_data instance = instances[instance_id];

    material_context context;
    context.camera = camera;
    context.scene = scene;

    mesh mesh;
    mesh.data = meshes[instance.mesh_id];
    mesh.material_address = instance.material_address;

    StructuredBuffer<geometry_data> geometries = ResourceDescriptorHeap[scene.geometry_buffer];
    geometry_data geometry = geometries[instance.submesh_id];

    uint3 triangle_indexes;

    if (geometry.is_clustered())
    {
        uint cluster_id = primitive_id >> 8;
        primitive_id &= 0xFF;

        StructuredBuffer<cluster_data> clusters = ResourceDescriptorHeap[scene.cluster_buffer];
        cluster_data cluster = clusters[cluster_id];

        ByteAddressBuffer cluster_stream = ResourceDescriptorHeap[scene.cluster_stream];
        cluster_stream_header cluster_header = cluster_stream.Load<cluster_stream_header>(cluster.stream_offset);

        [unroll]
        for (uint i = 0; i < GEOMETRY_ATTRIBUTE_COUNT; ++i)
        {
            uint attribute_offset = cluster_header.get_attribute_offset((geometry_attribute)i);
            mesh.attribute_offsets[i] = attribute_offset + cluster.stream_offset;
            mesh.attribute_buffers[i] = attribute_offset == 0xFFFF ? 0xFFFFFFFF : scene.cluster_stream;
        }

        triangle_indexes = cluster_stream.Load<uint3>(cluster_header.get_index_offset() + cluster.stream_offset + primitive_id * sizeof(uint3));
    }
    else
    {
        [unroll]
        for (uint i = 0; i < GEOMETRY_ATTRIBUTE_COUNT; ++i)
        {
            mesh.attribute_offsets[i] = geometry.get_attribute_offset(i);
            mesh.attribute_buffers[i] = geometry.is_attribute_valid(i) ? geometry.get_attribute_buffer(i) : 0xFFFFFFFF;
        }

        StructuredBuffer<uint> index_buffer = ResourceDescriptorHeap[geometry.index_buffer];

        uint index_offset = geometry.index_offset + primitive_id * 3;
        triangle_indexes = uint3(
            index_buffer[index_offset],
            index_buffer[index_offset + 1],
            index_buffer[index_offset + 2]);
    }

    mesh.initialize_interpolation(triangle_indexes, float2(coord), float2(width, height), camera.matrix_vp, context.ddx, context.ddy);

    material_data material = load_material<material_data>(scene.material_buffer, mesh.get_material_address());
    if (material.common.get_resolve_id() != resolve_id)
    {
        return;
    }

    material::varying varying = material.data.evaluate_varying(context, mesh);
    surface surface = material.data.evaluate_surface(context, varying);

    gbuffer gbuffer;
    gbuffer.albedo = surface.albedo;
    gbuffer.roughness = surface.roughness;
    gbuffer.metallic = surface.metallic;
    gbuffer.emissive = surface.emissive;
    gbuffer.normal = surface.normal_ws;
    gbuffer.shading_model = material.common.get_shading_model();

    RWTexture2D<float4> gbuffer_albedo = ResourceDescriptorHeap[constant.gbuffers[GBUFFER_ALBEDO]];
    RWTexture2D<float2> gbuffer_material = ResourceDescriptorHeap[constant.gbuffers[GBUFFER_MATERIAL]];
    RWTexture2D<float3> gbuffer_emissive = ResourceDescriptorHeap[constant.gbuffers[GBUFFER_EMISSIVE]];
    RWTexture2D<uint> gbuffer_normal = ResourceDescriptorHeap[constant.gbuffers[GBUFFER_NORMAL]];

    gbuffer.pack(gbuffer_albedo[coord], gbuffer_material[coord], gbuffer_normal[coord], gbuffer_emissive[coord]);
}
#endif