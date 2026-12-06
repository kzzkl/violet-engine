#include "common.hlsli"
#include "virtual_shadow_map/vsm_common.hlsli"

struct constant_data
{
    uint visible_virtual_page_list;
    uint virtual_page_table;
    uint physical_shadow_map;
};
PushConstant(constant_data, constant);

[shader("compute")]
[numthreads(16, 16, 1)]
void cs_main(uint3 dtid : SV_DispatchThreadID)
{
    StructuredBuffer<uint> visible_virtual_page_list = ResourceDescriptorHeap[constant.visible_virtual_page_list];
    uint virtual_page_index = visible_virtual_page_list[dtid.z];

    StructuredBuffer<uint> virtual_page_table = ResourceDescriptorHeap[constant.virtual_page_table];
    vsm_virtual_page virtual_page = vsm_virtual_page::unpack(virtual_page_table[virtual_page_index]);

    uint physical_page_index = get_physical_page_index(virtual_page.physical_page_coord);
    uint2 physical_texel = get_physical_page_coord(physical_page_index) * PAGE_RESOLUTION + dtid.xy;

    RWTexture2DArray<uint> physical_shadow_map = ResourceDescriptorHeap[constant.physical_shadow_map];

    uint3 final_texel = uint3(physical_texel, FINAL_SHADOW_MAP_LAYER);
    uint3 static_texel = uint3(physical_texel, STATIC_SHADOW_MAP_LAYER);

    physical_shadow_map[final_texel] = max(physical_shadow_map[final_texel], physical_shadow_map[static_texel]);
}