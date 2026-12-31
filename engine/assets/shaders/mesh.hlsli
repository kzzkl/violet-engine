#ifndef MESH_HLSLI
#define MESH_HLSLI

#include "common.hlsli"
#include "cluster.hlsli"

#ifndef RENDER_PATH
#define RENDER_PATH RENDER_PATH_RASTER
#endif

#ifndef USE_CLUSTER_RENDERING
#define USE_CLUSTER_RENDERING 0
#endif

struct barycentric_deriv
{
    float3 lambda;
    float3 ddx;
    float3 ddy;
};

float3 interpolate_with_deriv(barycentric_deriv deriv, float v0, float v1, float v2)
{
    const float3 merged_v = float3(v0, v1, v2);
    float3 ret;
    ret.x = dot(merged_v, deriv.lambda);
    ret.y = dot(merged_v, deriv.ddx);
    ret.z = dot(merged_v, deriv.ddy);
    return ret;
}

struct mesh
{
    mesh_data data;

    uint attribute_offsets[GEOMETRY_ATTRIBUTE_COUNT];
    uint attribute_buffers[GEOMETRY_ATTRIBUTE_COUNT];

    uint material_address;

#if RENDER_PATH == RENDER_PATH_RASTER
    uint vertex_id;
#elif RENDER_PATH == RENDER_PATH_VISIBILITY_RESOLVE
    uint3 triangle_indexes;
    barycentric_deriv deriv;
    float3 position;
    float2 uv;
#elif RENDER_PATH == RENDER_PATH_RAY_TRACE
    uint3 triangle_indexes;
    float3 barycentrics;
#endif

    float3 get_position()
    {
#if RENDER_PATH == RENDER_PATH_VISIBILITY_RESOLVE
        return position;
#else
        return fetch_attribute<float3>(GEOMETRY_ATTRIBUTE_POSITION);
#endif
    }

    float4 get_position_ws()
    {
        return data.transform_position(get_position());
    }

    float3 get_normal()
    {
        return fetch_attribute<float3>(GEOMETRY_ATTRIBUTE_NORMAL);
    }

    float4 get_tangent()
    {
        return fetch_attribute<float4>(GEOMETRY_ATTRIBUTE_TANGENT);
    }

    float2 get_uv()
    {
#if RENDER_PATH == RENDER_PATH_VISIBILITY_RESOLVE
        return uv;
#else
        return fetch_attribute<float2>(GEOMETRY_ATTRIBUTE_UV);
#endif
    }

    template <typename T>
    T fetch_attribute(geometry_attribute attribute)
    {
        if (!is_attribute_valid(attribute))
        {
            return (T)0;
        }

        ByteAddressBuffer vertex_buffer = ResourceDescriptorHeap[get_attribute_buffer(attribute)];
        uint attribute_offset = get_attribute_offset(attribute);

#if RENDER_PATH == RENDER_PATH_RASTER
        return vertex_buffer.Load<T>(attribute_offset + vertex_id * sizeof(T));
#elif RENDER_PATH == RENDER_PATH_VISIBILITY_RESOLVE
        T p0 = vertex_buffer.Load<T>(attribute_offset + triangle_indexes.x * sizeof(T));
        T p1 = vertex_buffer.Load<T>(attribute_offset + triangle_indexes.y * sizeof(T));
        T p2 = vertex_buffer.Load<T>(attribute_offset + triangle_indexes.z * sizeof(T));
        return interpolate<T>(p0, p1, p2);
#elif RENDER_PATH == RENDER_PATH_RAY_TRACE
        T p0 = vertex_buffer.Load<T>(attribute_offset + triangle_indexes.x * sizeof(T));
        T p1 = vertex_buffer.Load<T>(attribute_offset + triangle_indexes.y * sizeof(T));
        T p2 = vertex_buffer.Load<T>(attribute_offset + triangle_indexes.z * sizeof(T));
        return p0 * barycentrics.x + p1 * barycentrics.y + p2 * barycentrics.z;
#endif
    }

#if RENDER_PATH == RENDER_PATH_VISIBILITY_RESOLVE
    template <typename T>
    T interpolate(T p0, T p1, T p2)
    {
        return p0;
    }
#endif

    uint get_material_address()
    {
        return material_address;
    }

    float4x4 get_model_matrix()
    {
        return data.get_matrix_m();
    }

    bool is_attribute_valid(geometry_attribute attribute)
    {
        return attribute_buffers[attribute] != 0xFFFFFFFF;
    }

    uint get_attribute_buffer(geometry_attribute attribute)
    {
        return attribute_buffers[attribute];
    }

    uint get_attribute_offset(geometry_attribute attribute)
    {
        return attribute_offsets[attribute];
    }

    bool is_static()
    {
        return data.flags & MESH_STATIC;
    }
};

#if RENDER_PATH == RENDER_PATH_VISIBILITY_RESOLVE
template <>
float mesh::interpolate<float>(float p0, float p1, float p2)
{
    return interpolate_with_deriv(deriv, p0, p1, p2).x;
}

template <>
float2 mesh::interpolate<float2>(float2 p0, float2 p1, float2 p2)
{
    float2 result;
    result.x = interpolate_with_deriv(deriv, p0.x, p1.x, p2.x).x;
    result.y = interpolate_with_deriv(deriv, p0.y, p1.y, p2.y).x;
    return result;
}

template <>
float3 mesh::interpolate<float3>(float3 p0, float3 p1, float3 p2)
{
    float3 result;
    result.x = interpolate_with_deriv(deriv, p0.x, p1.x, p2.x).x;
    result.y = interpolate_with_deriv(deriv, p0.y, p1.y, p2.y).x;
    result.z = interpolate_with_deriv(deriv, p0.z, p1.z, p2.z).x;
    return result;
}

template <>
float4 mesh::interpolate<float4>(float4 p0, float4 p1, float4 p2)
{
    float4 result;
    result.x = interpolate_with_deriv(deriv, p0.x, p1.x, p2.x).x;
    result.y = interpolate_with_deriv(deriv, p0.y, p1.y, p2.y).x;
    result.z = interpolate_with_deriv(deriv, p0.z, p1.z, p2.z).x;
    result.w = interpolate_with_deriv(deriv, p0.w, p1.w, p2.w).x;
    return result;
}
#endif

#if RENDER_PATH == RENDER_PATH_RASTER

template <typename T>
mesh load_mesh(T draw_info, uint vertex_id, uint mesh_buffer, uint section_buffer)
{
    mesh mesh;

    mesh.material_address = draw_info.material_address;

    StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[mesh_buffer];
    mesh.data = meshes[draw_info.mesh_id];

    StructuredBuffer<section_data> sections = ResourceDescriptorHeap[section_buffer];
    section_data section = sections[draw_info.section_id];

    [unroll]
    for (uint i = 0; i < GEOMETRY_ATTRIBUTE_COUNT; ++i)
    {
        mesh.attribute_offsets[i] = section.get_attribute_offset(i);
        mesh.attribute_buffers[i] = section.is_attribute_valid(i) ? section.get_attribute_buffer(i) : 0xFFFFFFFF;
    }

    mesh.vertex_id = vertex_id;

    return mesh;
}

template <typename T>
mesh load_cluster(T draw_info, uint vertex_id, uint mesh_buffer, uint cluster_stream_buffer, out bool is_degenerate)
{
    mesh mesh;

    mesh.material_address = draw_info.material_address;

    StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[mesh_buffer];
    mesh.data = meshes[draw_info.mesh_id];

    ByteAddressBuffer cluster_stream = ResourceDescriptorHeap[cluster_stream_buffer];
    cluster_stream_header cluster_header = cluster_stream.Load<cluster_stream_header>(draw_info.stream_offset);

    [unroll]
    for (uint i = 0; i < GEOMETRY_ATTRIBUTE_COUNT; ++i)
    {
        uint attribute_offset = cluster_header.get_attribute_offset((geometry_attribute)i);
        mesh.attribute_offsets[i] = attribute_offset + draw_info.stream_offset;
        mesh.attribute_buffers[i] = attribute_offset == 0xFFFF ? 0xFFFFFFFF : cluster_stream_buffer;
    }

    mesh.vertex_id = cluster_stream.Load<uint>(cluster_header.get_index_offset() + draw_info.stream_offset + vertex_id * sizeof(uint));

    is_degenerate = vertex_id >= cluster_header.index_count;

    return mesh;
}
#endif

#endif