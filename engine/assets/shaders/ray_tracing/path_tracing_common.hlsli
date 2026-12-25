#ifndef PATH_TRACING_COMMON_HLSLI
#define PATH_TRACING_COMMON_HLSLI

#include "common.hlsli"
#define RENDER_PATH RENDER_PATH_RAY_TRACE

#include "mesh.hlsli"

struct hit_payload
{
    float3 albedo;
    float3 emissive;
    float roughness;
    float metallic;

    float3 normal_ws;
    float hit_t;
    bool hit;
};

struct rt_instance
{
    uint mesh_id;
    uint section_id;
    uint material_address;
};

uint pcg_hash(uint input)
{
    uint state = input * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state)
                * 277803737u;
    return (word >> 22u) ^ word;
}

float uint_to_float01(uint x)
{
    return asfloat(0x3f800000u | (x >> 9u)) - 1.0;
}

struct rng_state
{
    uint state;

    static rng_state create(uint2 pixel_coord, uint frame_index)
    {
        uint seed = pcg_hash(pixel_coord.x);
        seed = pcg_hash(seed ^ pixel_coord.y);
        seed = pcg_hash(seed ^ frame_index);

        rng_state state;
        state.state = seed;
        return state;
    }

    float next()
    {
        state = state * 747796405u + 2891336453u;

        uint word = ((state >> ((state >> 28u) + 4u)) ^ state)
                    * 277803737u;

        uint result = (word >> 22u) ^ word;

        return uint_to_float01(result);
    }
};

void build_onb(float3 N, out float3 T, out float3 B)
{
    float3 up = abs(N.z) < 0.999 ? float3(0, 0, 1) : float3(1, 0, 0);

    T = normalize(cross(up, N));
    B = cross(N, T);
}

mesh load_mesh(
    rt_instance instance,
    float2 barycentrics,
    uint primitive_index,
    StructuredBuffer<mesh_data> meshes,
    StructuredBuffer<section_data> sections)
{
    section_data section = sections[instance.section_id];

    mesh mesh;
    mesh.data = meshes[instance.mesh_id];
    mesh.material_address = instance.material_address;
    mesh.barycentrics = float3(
        1 - barycentrics.x - barycentrics.y,
        barycentrics.x,
        barycentrics.y);

    [unroll]
    for (uint i = 0; i < GEOMETRY_ATTRIBUTE_COUNT; ++i)
    {
        mesh.attribute_offsets[i] = section.get_attribute_offset(i);
        mesh.attribute_buffers[i] = section.is_attribute_valid(i) ? section.get_attribute_buffer(i) : 0xFFFFFFFF;
    }

    StructuredBuffer<uint> index_buffer = ResourceDescriptorHeap[section.index_buffer];

    uint index_offset = section.index_offset + primitive_index * 3;
    mesh.triangle_indexes = uint3(
        index_buffer[index_offset],
        index_buffer[index_offset + 1],
        index_buffer[index_offset + 2]);

    return mesh;
}

#endif