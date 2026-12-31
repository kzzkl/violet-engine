#ifndef MATERIAL_RESOLVE_HLSLI
#define MATERIAL_RESOLVE_HLSLI

#include "common.hlsli"
#define RENDER_PATH RENDER_PATH_VISIBILITY_RESOLVE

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

// http://filmicworlds.com/blog/visibility-buffer-rendering-with-material-graphs/
barycentric_deriv calculate_full_bary(float4 pt0, float4 pt1, float4 pt2, float2 ndc, float2 extent, out bool is_front_face)
{
    barycentric_deriv ret = (barycentric_deriv)0;

    float3 inv_w = rcp(float3(pt0.w, pt1.w, pt2.w));

    float2 ndc0 = pt0.xy * inv_w.x;
    float2 ndc1 = pt1.xy * inv_w.y;
    float2 ndc2 = pt2.xy * inv_w.z;

    float det = determinant(float2x2(ndc2 - ndc1, ndc0 - ndc1));
    float w_sign = (pt0.w < 0.0 ? -1.0 : 1.0) * (pt1.w < 0.0 ? -1.0 : 1.0) * (pt2.w < 0.0 ? -1.0 : 1.0);
    is_front_face = (det * w_sign) > 0.0;

    float inv_det = rcp(det);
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

void initialize_interpolation(
    inout mesh mesh,
    uint3 primitive_indexes,
    float2 coord,
    float2 extent,
    float4x4 matrix_vp,
    out float2 ddx,
    out float2 ddy,
    out bool is_front_face)
{
    mesh.triangle_indexes = primitive_indexes;

    float4x4 matrix_m = mesh.get_model_matrix();

    ByteAddressBuffer position_buffer = ResourceDescriptorHeap[mesh.get_attribute_buffer(GEOMETRY_ATTRIBUTE_POSITION)];
    uint position_offset = mesh.get_attribute_offset(GEOMETRY_ATTRIBUTE_POSITION);

    float3 p0 = position_buffer.Load<float3>(position_offset + primitive_indexes.x * sizeof(float3));
    float4 p0_cs = mul(matrix_vp, mul(matrix_m, float4(p0, 1.0)));

    float3 p1 = position_buffer.Load<float3>(position_offset + primitive_indexes.y * sizeof(float3));
    float4 p1_cs = mul(matrix_vp, mul(matrix_m, float4(p1, 1.0)));

    float3 p2 = position_buffer.Load<float3>(position_offset + primitive_indexes.z * sizeof(float3));
    float4 p2_cs = mul(matrix_vp, mul(matrix_m, float4(p2, 1.0)));

    float2 pixel_ndc = (coord + 0.5) / extent * float2(2.0, -2.0) + float2(-1.0, 1.0);
    mesh.deriv = calculate_full_bary(p0_cs, p1_cs, p2_cs, pixel_ndc, extent, is_front_face);

    mesh.position = mesh.interpolate<float3>(p0, p1, p2);

    if (mesh.is_attribute_valid(GEOMETRY_ATTRIBUTE_UV))
    {
        ByteAddressBuffer uv_buffer = ResourceDescriptorHeap[mesh.get_attribute_buffer(GEOMETRY_ATTRIBUTE_UV)];
        uint uv_offset = mesh.get_attribute_offset(GEOMETRY_ATTRIBUTE_UV);

        float2 p0_uv = uv_buffer.Load<float2>(uv_offset + primitive_indexes.x * sizeof(float2));
        float2 p1_uv = uv_buffer.Load<float2>(uv_offset + primitive_indexes.y * sizeof(float2));
        float2 p2_uv = uv_buffer.Load<float2>(uv_offset + primitive_indexes.z * sizeof(float2));

        float3 interpolate_x = interpolate_with_deriv(mesh.deriv, p0_uv.x, p1_uv.x, p2_uv.x);
        float3 interpolate_y = interpolate_with_deriv(mesh.deriv, p0_uv.y, p1_uv.y, p2_uv.y);

        mesh.uv.x = interpolate_x.x;
        mesh.uv.y = interpolate_y.x;

        ddx = float2(interpolate_x.y, interpolate_y.y);
        ddy = float2(interpolate_x.z, interpolate_y.z);
    }
    else
    {
        mesh.uv = 0;
    }
}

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

    StructuredBuffer<section_data> sections = ResourceDescriptorHeap[scene.section_buffer];
    section_data section = sections[instance.section_id];

    uint3 triangle_indexes;

    if (section.is_clustered())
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
            mesh.attribute_offsets[i] = section.get_attribute_offset(i);
            mesh.attribute_buffers[i] = section.is_attribute_valid(i) ? section.get_attribute_buffer(i) : 0xFFFFFFFF;
        }

        StructuredBuffer<uint> index_buffer = ResourceDescriptorHeap[section.index_buffer];

        uint index_offset = section.index_offset + primitive_id * 3;
        triangle_indexes = uint3(
            index_buffer[index_offset],
            index_buffer[index_offset + 1],
            index_buffer[index_offset + 2]);
    }

    bool is_front_face;
    initialize_interpolation(mesh, triangle_indexes, float2(coord), float2(width, height), camera.matrix_vp, context.ddx, context.ddy, is_front_face);

    material_data material = load_material<material_data>(scene.material_buffer, mesh.get_material_address());
    if (material.common.get_resolve_id() != resolve_id)
    {
        return;
    }

    material::varying varying = material.data.evaluate_varying(context, mesh);
    surface surface = material.data.evaluate_surface(context, varying);

    if (!is_front_face)
    {
        surface.normal_ws = -surface.normal_ws;
    }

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