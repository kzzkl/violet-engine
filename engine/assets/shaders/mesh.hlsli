#ifndef MESH_HLSLI
#define MESH_HLSLI

#include "common.hlsli"
#include "cluster.hlsli"

#ifndef USE_RASTER_INTERPOLATION
#define USE_RASTER_INTERPOLATION 1
#endif

#ifndef USE_CLUSTER_RENDERING
#define USE_CLUSTER_RENDERING 0
#endif

// http://filmicworlds.com/blog/visibility-buffer-rendering-with-material-graphs/
struct barycentric_deriv
{
    float3 lambda;
    float3 ddx;
    float3 ddy;
};

barycentric_deriv calculate_full_bary(float4 pt0, float4 pt1, float4 pt2, float2 ndc, float2 extent)
{
    barycentric_deriv ret = (barycentric_deriv)0;

    float3 inv_w = rcp(float3(pt0.w, pt1.w, pt2.w));

    float2 ndc0 = pt0.xy * inv_w.x;
    float2 ndc1 = pt1.xy * inv_w.y;
    float2 ndc2 = pt2.xy * inv_w.z;

    float inv_det = rcp(determinant(float2x2(ndc2 - ndc1, ndc0 - ndc1)));
    ret.ddx = float3(ndc1.y - ndc2.y, ndc2.y - ndc0.y, ndc0.y - ndc1.y) * inv_det * inv_w;
    ret.ddy = float3(ndc2.x - ndc1.x, ndc0.x - ndc2.x, ndc1.x - ndc0.x) * inv_det * inv_w;
    float ddx_sum = dot(ret.ddx, float3(1, 1, 1));
    float ddy_sum = dot(ret.ddy, float3(1, 1, 1));

    float2 delta_vec = ndc - ndc0;
    float interp_inv_w = inv_w.x + delta_vec.x * ddx_sum + delta_vec.y * ddy_sum;
    float interp_w = rcp(interp_inv_w);

    ret.lambda.x = interp_w * (inv_w[0] + delta_vec.x * ret.ddx.x + delta_vec.y * ret.ddy.x);
    ret.lambda.y = interp_w * (0.0f + delta_vec.x * ret.ddx.y + delta_vec.y * ret.ddy.y);
    ret.lambda.z = interp_w * (0.0f + delta_vec.x * ret.ddx.z + delta_vec.y * ret.ddy.z);

    ret.ddx *= 2.0 / extent.x;
    ret.ddy *= 2.0 / extent.y;
    ddx_sum *= 2.0 / extent.x;
    ddy_sum *= 2.0 / extent.y;

    ret.ddy *= -1.0;
    ddy_sum *= -1.0;

    float interp_w_ddx = 1.0 / (interp_inv_w + ddx_sum);
    float interp_w_ddy = 1.0 / (interp_inv_w + ddy_sum);

    ret.ddx = interp_w_ddx*(ret.lambda*interp_inv_w + ret.ddx) - ret.lambda;
    ret.ddy = interp_w_ddy*(ret.lambda*interp_inv_w + ret.ddy) - ret.lambda;  

    return ret;
}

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

#if USE_RASTER_INTERPOLATION
    uint vertex_id;
#else
    uint3 triangle_indexes;
    barycentric_deriv deriv;

    float3 position;
    float2 uv;

    void initialize_interpolation(
        uint3 primitive_indexes,
        float2 coord,
        float2 extent,
        float4x4 matrix_vp,
        out float2 ddx,
        out float2 ddy);
#endif

    float3 get_position()
    {
#if USE_RASTER_INTERPOLATION
        return fetch_attribute<float3>(GEOMETRY_ATTRIBUTE_POSITION);
#else
        return position;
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
#if USE_RASTER_INTERPOLATION
        return fetch_attribute<float2>(GEOMETRY_ATTRIBUTE_UV);
#else
        return uv;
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

#if USE_RASTER_INTERPOLATION
        return vertex_buffer.Load<T>(attribute_offset + vertex_id * sizeof(T));
#else
        T p0 = vertex_buffer.Load<T>(attribute_offset + triangle_indexes.x * sizeof(T));
        T p1 = vertex_buffer.Load<T>(attribute_offset + triangle_indexes.y * sizeof(T));
        T p2 = vertex_buffer.Load<T>(attribute_offset + triangle_indexes.z * sizeof(T));
        return interpolate<T>(p0, p1, p2);
#endif
    }

#if !USE_RASTER_INTERPOLATION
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

#if USE_RASTER_INTERPOLATION
#else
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

void mesh::initialize_interpolation(uint3 primitive_indexes, float2 coord, float2 extent, float4x4 matrix_vp, out float2 ddx, out float2 ddy)
{
    triangle_indexes = primitive_indexes;

    float4x4 matrix_m = get_model_matrix();

    ByteAddressBuffer position_buffer = ResourceDescriptorHeap[get_attribute_buffer(GEOMETRY_ATTRIBUTE_POSITION)];
    uint position_offset = get_attribute_offset(GEOMETRY_ATTRIBUTE_POSITION);

    float3 p0 = position_buffer.Load<float3>(position_offset + triangle_indexes.x * sizeof(float3));
    float4 p0_cs = mul(matrix_vp, mul(matrix_m, float4(p0, 1.0)));

    float3 p1 = position_buffer.Load<float3>(position_offset + triangle_indexes.y * sizeof(float3));
    float4 p1_cs = mul(matrix_vp, mul(matrix_m, float4(p1, 1.0)));

    float3 p2 = position_buffer.Load<float3>(position_offset + triangle_indexes.z * sizeof(float3));
    float4 p2_cs = mul(matrix_vp, mul(matrix_m, float4(p2, 1.0)));

    float2 pixel_ndc = (coord + 0.5) / extent * float2(2.0, -2.0) + float2(-1.0, 1.0);
    deriv = calculate_full_bary(p0_cs, p1_cs, p2_cs, pixel_ndc, extent);

    position = interpolate<float3>(p0, p1, p2);

    if (is_attribute_valid(GEOMETRY_ATTRIBUTE_UV))
    {
        ByteAddressBuffer uv_buffer = ResourceDescriptorHeap[get_attribute_buffer(GEOMETRY_ATTRIBUTE_UV)];
        uint uv_offset = get_attribute_offset(GEOMETRY_ATTRIBUTE_UV);

        float2 p0_uv = uv_buffer.Load<float2>(uv_offset + triangle_indexes.x * sizeof(float2));
        float2 p1_uv = uv_buffer.Load<float2>(uv_offset + triangle_indexes.y * sizeof(float2));
        float2 p2_uv = uv_buffer.Load<float2>(uv_offset + triangle_indexes.z * sizeof(float2));

        float3 interpolate_x = interpolate_with_deriv(deriv, p0_uv.x, p1_uv.x, p2_uv.x);
        float3 interpolate_y = interpolate_with_deriv(deriv, p0_uv.y, p1_uv.y, p2_uv.y);

        uv.x = interpolate_x.x;
        uv.y = interpolate_y.x;

        ddx = float2(interpolate_x.y, interpolate_y.y);
        ddy = float2(interpolate_x.z, interpolate_y.z);
    }
    else
    {
        uv = 0;
    }
}
#endif

#if USE_RASTER_INTERPOLATION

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