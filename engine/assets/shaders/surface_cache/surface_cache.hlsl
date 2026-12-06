#include "shader_configs/material_config.hlsli"

struct constant_data
{
    float4x4 matrix_vp;

    uint section_id;
    uint section_buffer;

    uint vertex_buffer;

    uint cluster_stream;
    uint cluster_buffer;

    uint material_buffer;
    uint material_address;

};
PushConstant(constant_data, constant);

struct vs_output
{
    material::varying varying;

    uint material_address : MATERIAL_ADDRESS;

#ifdef SHADER_VARIANT_OPACITY_CUTOFF
    uint opacity_mask : OPACITY_MASK;
    uint opacity_cutoff : OPACITY_CUTOFF;
#endif
};

vs_output vs_main(uint vertex_id : SV_VertexID, uint cluster_id : SV_InstanceID)
{
    vs_output output;
    output.material_address = constant.material_address;

    mesh mesh;

    mesh.data.matrix_m = float4x4(
        1, 0, 0, 0,
        0, 1, 0, 0,
        0, 0, 1, 0,
        0, 0, 0, 1);
    mesh.data.prev_matrix_m = mesh.data.matrix_m;
    mesh.data.scale = float4(1.0, 1.0, 1.0, 1.0);
    mesh.data.flags = MESH_STATIC;

    mesh.material_address = constant.material_address;

#ifdef SHADER_VARIANT_CLUSTER
    StructuredBuffer<cluster_data> clusters = ResourceDescriptorHeap[constant.cluster_buffer];
    cluster_data cluster = clusters[cluster_id];

    ByteAddressBuffer cluster_stream = ResourceDescriptorHeap[constant.cluster_stream];
    cluster_stream_header cluster_header = cluster_stream.Load<cluster_stream_header>(cluster.stream_offset);

    if (vertex_id >= cluster_header.index_count)
    {
        output.varying.position_cs = float4(0.0, 0.0, 0.0, 1.0);
        return output;
    }

    [unroll]
    for (uint i = 0; i < GEOMETRY_ATTRIBUTE_COUNT; ++i)
    {
        uint attribute_offset = cluster_header.get_attribute_offset((geometry_attribute)i);

        mesh.attribute_offsets[i] = attribute_offset + cluster.stream_offset;
        mesh.attribute_buffers[i] = attribute_offset == 0xFFFF ? 0xFFFFFFFF : constant.cluster_stream;
    }

    mesh.vertex_id = cluster_stream.Load<uint>(
        cluster_header.get_index_offset() + cluster.stream_offset + vertex_id * sizeof(uint));
#else
    StructuredBuffer<section_data> sections = ResourceDescriptorHeap[constant.section_buffer];
    section_data section = sections[constant.section_id];

    [unroll]
    for (uint i = 0; i < GEOMETRY_ATTRIBUTE_COUNT; ++i)
    {
        mesh.attribute_offsets[i] = section.get_attribute_offset(i);
        mesh.attribute_buffers[i] =
            section.is_attribute_valid(i) ? section.get_attribute_buffer(i) : 0xFFFFFFFF;
    }

    mesh.vertex_id = vertex_id;
#endif

    material_data material = load_material<material_data>(constant.material_buffer, constant.material_address);

#ifdef SHADER_VARIANT_OPACITY_CUTOFF
    output.opacity_mask = material.common.get_opacity_mask();
    output.opacity_cutoff = material.common.get_opacity_cutoff();
#endif

    material_context context;
    context.camera.matrix_vp = constant.matrix_vp;
    output.varying = material.data.evaluate_varying(context, mesh);

    return output;
}

struct fs_output
{
    float4 albedo : SV_TARGET0;
};

fs_output fs_main(vs_output input)
{
#ifdef SHADER_VARIANT_OPACITY_CUTOFF
    Texture2D<float4> opacity_mask = ResourceDescriptorHeap[input.opacity_mask];
    SamplerState point_repeat_sampler = get_point_repeat_sampler();

    float mask = opacity_mask.Sample(point_repeat_sampler, input.varying.uv).a;
    clip(mask * 255.0 - input.opacity_cutoff);
#endif

    material_context context;

    material material_data = load_material_data<material>(constant.material_buffer, input.material_address);

    surface surface = material_data.evaluate_surface(context, input.varying);

    fs_output output;
    output.albedo = float4(surface.albedo, 1.0);
    return output;
}