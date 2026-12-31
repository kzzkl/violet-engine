#include "common.hlsli"

struct constant_data
{
    uint meshes;
    uint mesh_count;
    uint tlas_instances;
    uint tlas_high_water_mark;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);

struct tlas_instance
{
    row_major float3x4 matrix_m;
    uint custom_index_and_mask;
    uint sbt_offset_and_flags;
    uint blas_address_lo;
    uint blas_address_hi;
};

struct rt_mesh_data
{
    uint mesh_id;
    uint instance_offset;
    uint sbt_record_offset;
    uint flags;
    uint blas_address_lo;
    uint blas_address_hi;
};

[shader("compute")]
[numthreads(64, 1, 1)]
void cs_main(uint3 dtid : SV_DispatchThreadID, uint group_index : SV_GroupIndex)
{
    if (dtid.x >= constant.tlas_high_water_mark)
    {
        return;
    }

    tlas_instance instance = (tlas_instance)0;

    if (dtid.x < constant.mesh_count)
    {
        StructuredBuffer<rt_mesh_data> rt_meshes = ResourceDescriptorHeap[constant.meshes];
        rt_mesh_data rt_mesh = rt_meshes[dtid.x];

        StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];
        mesh_data mesh = meshes[rt_mesh.mesh_id];

        instance.matrix_m = mesh.matrix_m;
        instance.custom_index_and_mask = (rt_mesh.instance_offset & 0x00FFFFFF) | (0xFF << 24);
        instance.sbt_offset_and_flags = (rt_mesh.sbt_record_offset & 0x00FFFFFF) | ((rt_mesh.flags & 0xFF) << 24);
        instance.blas_address_lo = rt_mesh.blas_address_lo;
        instance.blas_address_hi = rt_mesh.blas_address_hi;
    }

    RWStructuredBuffer<tlas_instance> tlas_instances = ResourceDescriptorHeap[constant.tlas_instances];
    tlas_instances[dtid.x] = instance;
}