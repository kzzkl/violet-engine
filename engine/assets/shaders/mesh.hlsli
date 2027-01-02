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
    row_major float3x4 matrix_m;

    uint attribute_offsets[GEOMETRY_ATTRIBUTE_COUNT];
    uint attribute_buffer;

    uint deform_buffer;
    uint deform_attribute_mask;

    uint flags;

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

#if RENDER_PATH == RENDER_PATH_RASTER
    template <typename T>
    static mesh load(T draw_info, uint vertex_id, scene_data scene)
    {
        mesh mesh;
        mesh.deform_buffer = 0xFFFFFFFF;
        mesh.deform_attribute_mask = 0;

        StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];
        mesh_data data = meshes[draw_info.mesh_id];

        mesh.matrix_m = data.matrix_m;
        mesh.flags = data.flags;
        mesh.material_address = draw_info.material_address;

        StructuredBuffer<section_data> sections = ResourceDescriptorHeap[scene.section_buffer];
        mesh.initialize_section(vertex_id, sections[draw_info.section_id]);

        if (data.deform_id != 0xFFFFFFFF)
        {
            StructuredBuffer<deform_data> deforms = ResourceDescriptorHeap[scene.deform_buffer];
            mesh.initialize_deform(deforms[data.deform_id]);
        }

        return mesh;
    }

    template <typename T>
    static mesh load_cluster(T draw_info, uint vertex_id, scene_data scene, out bool is_degenerate)
    {
        mesh mesh;
        mesh.deform_buffer = 0xFFFFFFFF;
        mesh.deform_attribute_mask = 0;

        StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];
        mesh_data data = meshes[draw_info.mesh_id];

        mesh.matrix_m = data.matrix_m;
        mesh.flags = data.flags;
        mesh.material_address = draw_info.material_address;

        is_degenerate = !mesh.initialize_cluster(vertex_id, draw_info.stream_offset, scene.cluster_stream);

        return mesh;
    }
#endif

#if RENDER_PATH == RENDER_PATH_VISIBILITY_RESOLVE
    static mesh load_visibility(uint instance_id, uint primitive_id, scene_data scene)
    {
        mesh mesh;
        mesh.deform_buffer = 0xFFFFFFFF;
        mesh.deform_attribute_mask = 0;

        StructuredBuffer<instance_data> instances = ResourceDescriptorHeap[scene.instance_buffer];
        instance_data instance = instances[instance_id];

        StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];
        mesh_data data = meshes[instance.mesh_id];

        mesh.matrix_m = data.matrix_m;
        mesh.flags = data.flags;
        mesh.material_address = instance.material_address;

        StructuredBuffer<section_data> sections = ResourceDescriptorHeap[scene.section_buffer];
        section_data section = sections[instance.section_id];

        if (section.is_clustered())
        {
            uint cluster_id = primitive_id >> 8;
            primitive_id &= 0xFF;

            StructuredBuffer<cluster_data> clusters = ResourceDescriptorHeap[scene.cluster_buffer];
            cluster_data cluster = clusters[cluster_id];

            mesh.initialize_cluster(primitive_id, cluster.stream_offset, scene.cluster_stream);
        }
        else
        {
            mesh.initialize_section(primitive_id, section);
        }

        if (data.deform_id != 0xFFFFFFFF)
        {
            StructuredBuffer<deform_data> deforms = ResourceDescriptorHeap[scene.deform_buffer];
            mesh.initialize_deform(deforms[data.deform_id]);
        }

        return mesh;
    }
#endif

#if RENDER_PATH == RENDER_PATH_RAY_TRACE
    static mesh load_ray_trace(
        uint mesh_id,
        uint section_id,
        uint material_address,
        uint primitive_id,
        float2 barycentrics,
        scene_data scene)
    {
        mesh mesh;
        mesh.deform_buffer = 0xFFFFFFFF;
        mesh.deform_attribute_mask = 0;

        StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];
        mesh_data data = meshes[mesh_id];

        mesh.matrix_m = data.matrix_m;
        mesh.flags = data.flags;
        mesh.material_address = material_address;

        mesh.barycentrics = float3(
            1 - barycentrics.x - barycentrics.y,
            barycentrics.x,
            barycentrics.y);

        StructuredBuffer<section_data> sections = ResourceDescriptorHeap[scene.section_buffer];
        section_data section = sections[section_id];

        mesh.initialize_section(primitive_id, section);

        return mesh;
    }
#endif

    void initialize_section(uint index, section_data section)
    {
        [unroll]
        for (uint i = 0; i < GEOMETRY_ATTRIBUTE_COUNT; ++i)
        {
            attribute_offsets[i] = section.get_attribute_offset(i);
        }

        attribute_buffer = section.vertex_buffer;

#if RENDER_PATH == RENDER_PATH_RASTER
        vertex_id = index;
#elif RENDER_PATH == RENDER_PATH_VISIBILITY_RESOLVE || RENDER_PATH == RENDER_PATH_RAY_TRACE
        StructuredBuffer<uint> index_buffer = ResourceDescriptorHeap[section.index_buffer];

        uint index_offset = section.index_offset + index * 3;
        triangle_indexes = uint3(
            index_buffer[index_offset],
            index_buffer[index_offset + 1],
            index_buffer[index_offset + 2]);
#endif
    }

    bool initialize_cluster(uint index, uint stream_offset, uint stream_buffer)
    {
        ByteAddressBuffer cluster_stream = ResourceDescriptorHeap[stream_buffer];
        cluster_stream_header cluster_header = cluster_stream.Load<cluster_stream_header>(stream_offset);

        if (index >= cluster_header.index_count)
        {
            return false;
        }

        [unroll]
        for (uint i = 0; i < GEOMETRY_ATTRIBUTE_COUNT; ++i)
        {
            uint attribute_offset = cluster_header.get_attribute_offset((geometry_attribute)i);
            attribute_offsets[i] = attribute_offset == 0xFFFF ? 0xFFFFFFFF : attribute_offset + stream_offset;
        }

        attribute_buffer = stream_buffer;

#if RENDER_PATH == RENDER_PATH_RASTER
        vertex_id = cluster_stream.Load<uint>(cluster_header.get_index_offset() + stream_offset + index * sizeof(uint));
#elif RENDER_PATH == RENDER_PATH_VISIBILITY_RESOLVE
        triangle_indexes = cluster_stream.Load<uint3>(cluster_header.get_index_offset() + stream_offset + index * sizeof(uint3));
#endif

        return true;
    }

    void initialize_deform(deform_data deform)
    {
        deform_buffer = deform.vertex_buffer;
        deform_attribute_mask = deform.attribute_mask;

        [unroll]
        for (uint i = 0; i < GEOMETRY_ATTRIBUTE_COUNT; ++i)
        {
            if (deform.attribute_mask & (1u << i))
            {
                attribute_offsets[i] = deform.attribute_offsets[i];
            }
        }
    }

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
        return float4(mul(matrix_m, float4(get_position(), 1.0)), 1.0);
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
        return float4x4(matrix_m, float4(0.0, 0.0, 0.0, 1.0));
    }

    bool is_attribute_valid(geometry_attribute attribute)
    {
        return attribute_offsets[attribute] != 0xFFFFFFFF;
    }

    uint get_attribute_offset(geometry_attribute attribute)
    {
        return attribute_offsets[attribute];
    }

    uint get_attribute_buffer(geometry_attribute attribute)
    {
        return (deform_attribute_mask & (1u << attribute)) != 0 ? deform_buffer : attribute_buffer;
    }

    bool is_static()
    {
        return flags & MESH_STATIC;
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

#endif