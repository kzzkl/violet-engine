#include "common.hlsli"
#include "virtual_shadow_map/vsm_common.hlsli"

struct constant_data
{
    uint vsm_info;
    uint visible_virtual_page_list;
    uint vsm_buffer;
    uint virtual_page_table;
    uint physical_page_table;
    uint vsm_bounds_buffer;
    uint lru_state;
    uint lru_buffer;
    uint lru_curr_index;
    uint render_physical_page_list;
    uint render_physical_page_texels_indirect_args;
    uint render_page_budget;
};
PushConstant(constant_data, constant);

groupshared uint gs_allocate_page_count;
groupshared uint gs_allocate_page_index[64];
groupshared uint gs_render_physical_page_list_offset;

[shader("compute")]
[numthreads(64, 1, 1)]
void cs_main(uint3 dtid : SV_DispatchThreadID, uint group_index : SV_GroupIndex)
{
    RWStructuredBuffer<vsm_info> vsm_info = ResourceDescriptorHeap[constant.vsm_info];

    bool valid = dtid.x < vsm_info[0].visible_virtual_page_count;

    if (group_index == 0)
    {
        gs_allocate_page_count = 0;
    }
    GroupMemoryBarrierWithGroupSync();

    StructuredBuffer<uint> visible_virtual_page_list = ResourceDescriptorHeap[constant.visible_virtual_page_list];
    RWStructuredBuffer<uint> virtual_page_table = ResourceDescriptorHeap[constant.virtual_page_table];

    uint virtual_page_index = 0;
    uint vsm_id = 0;
    uint2 virtual_page_coord = 0;
    vsm_virtual_page virtual_page = (vsm_virtual_page)0;
    
    if (valid)
    {
        virtual_page_index = visible_virtual_page_list[dtid.x];
        get_virtual_page_coord(virtual_page_index, vsm_id, virtual_page_coord);
        virtual_page = vsm_virtual_page::unpack(virtual_page_table[virtual_page_index]);

        if (!virtual_page.resident())
        {
            StructuredBuffer<vsm_data> vsms = ResourceDescriptorHeap[constant.vsm_buffer];

            RWStructuredBuffer<uint4> physical_page_table = ResourceDescriptorHeap[constant.physical_page_table];
            RWStructuredBuffer<vsm_lru_state> lru_states = ResourceDescriptorHeap[constant.lru_state];
            StructuredBuffer<uint> lru_buffer = ResourceDescriptorHeap[constant.lru_buffer];

            bool allocate = true;
            if (constant.render_page_budget != 0)
            {
                uint render_virtual_page_index = 0;
                InterlockedAdd(vsm_info[0].render_virtual_page_count, 1, render_virtual_page_index);

                allocate = render_virtual_page_index < constant.render_page_budget;
            }
            allocate = allocate || (virtual_page.flags & VIRTUAL_PAGE_FLAG_COARSE);

            uint lru_index = 0;
            if (allocate)
            {
                InterlockedAdd(lru_states[constant.lru_curr_index].head, 1, lru_index);
            }

            if (allocate && lru_index < lru_states[constant.lru_curr_index].tail)
            {
                uint free_physical_page_index = lru_buffer[get_lru_offset(constant.lru_curr_index) + lru_index];
                
                vsm_physical_page physical_page = vsm_physical_page::unpack(physical_page_table[free_physical_page_index]);
                if (physical_page.resident())
                {
                    vsm_data old_vsm = vsms[physical_page.vsm_id];
                    uint2 old_virtual_page_coord = physical_page.virtual_page_coord - old_vsm.page_coord;

                    if (old_virtual_page_coord.x >= 0 &&
                        old_virtual_page_coord.x < VIRTUAL_PAGE_TABLE_SIZE &&
                        old_virtual_page_coord.y >= 0 &&
                        old_virtual_page_coord.y < VIRTUAL_PAGE_TABLE_SIZE)
                    {
                        uint old_virtual_page_index = get_virtual_page_index(physical_page.vsm_id, old_virtual_page_coord);

                        vsm_virtual_page old_virtual_page = vsm_virtual_page::unpack(virtual_page_table[old_virtual_page_index]);
                        old_virtual_page.flags &= ~VIRTUAL_PAGE_FLAG_RESIDENT;
                        virtual_page_table[old_virtual_page_index] = old_virtual_page.pack();
                    }
                }

                virtual_page.physical_page_coord = get_physical_page_coord(free_physical_page_index);
                virtual_page.flags |= VIRTUAL_PAGE_FLAG_RENDERING;
                virtual_page_table[virtual_page_index] = virtual_page.pack();

                physical_page.virtual_page_coord = virtual_page_coord + vsms[vsm_id].page_coord;
                physical_page.vsm_id = vsm_id;
                physical_page.flags = PHYSICAL_PAGE_FLAG_RESIDENT | PHYSICAL_PAGE_FLAG_REQUEST | PHYSICAL_PAGE_FLAG_HZB_DIRTY;
                physical_page_table[free_physical_page_index] = physical_page.pack();

                uint allocate_page_index = 0;
                InterlockedAdd(gs_allocate_page_count, 1, allocate_page_index);
                gs_allocate_page_index[allocate_page_index] = free_physical_page_index;
            }
            else
            {
                virtual_page.flags = VIRTUAL_PAGE_FLAG_VISIBLE | VIRTUAL_PAGE_FLAG_UNMAPPED;
                virtual_page_table[virtual_page_index] = virtual_page.pack();
            }
        }
    }

    GroupMemoryBarrierWithGroupSync();

    if (group_index == 0)
    {
        RWStructuredBuffer<dispatch_command> render_physical_page_texels_indirect_args = ResourceDescriptorHeap[constant.render_physical_page_texels_indirect_args];
        InterlockedAdd(render_physical_page_texels_indirect_args[0].z, gs_allocate_page_count, gs_render_physical_page_list_offset);
    }

    GroupMemoryBarrierWithGroupSync();

    if (group_index < gs_allocate_page_count)
    {
        RWStructuredBuffer<uint> render_physical_page_list = ResourceDescriptorHeap[constant.render_physical_page_list];
        render_physical_page_list[gs_render_physical_page_list_offset + group_index] = gs_allocate_page_index[group_index];
    }

    RWStructuredBuffer<vsm_bounds> vsm_bounds = ResourceDescriptorHeap[constant.vsm_bounds_buffer];

    if (valid && virtual_page.valid())
    {
        InterlockedMin(vsm_bounds[vsm_id].required_bounds.x, virtual_page_coord.x);
        InterlockedMin(vsm_bounds[vsm_id].required_bounds.y, virtual_page_coord.y);
        InterlockedMax(vsm_bounds[vsm_id].required_bounds.z, virtual_page_coord.x);
        InterlockedMax(vsm_bounds[vsm_id].required_bounds.w, virtual_page_coord.y);
    }

    if (virtual_page.flags & VIRTUAL_PAGE_FLAG_RENDERING)
    {
        InterlockedMin(vsm_bounds[vsm_id].invalidated_bounds.x, virtual_page_coord.x);
        InterlockedMin(vsm_bounds[vsm_id].invalidated_bounds.y, virtual_page_coord.y);
        InterlockedMax(vsm_bounds[vsm_id].invalidated_bounds.z, virtual_page_coord.x);
        InterlockedMax(vsm_bounds[vsm_id].invalidated_bounds.w, virtual_page_coord.y);
    }
}