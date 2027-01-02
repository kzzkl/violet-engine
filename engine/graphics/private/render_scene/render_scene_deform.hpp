#pragma once

#include "graphics/geometry_arena.hpp"
#include "graphics/gpu_array.hpp"
#include "graphics/graphics_commom.hpp"
#include "graphics/render_scene/render_scene_module.hpp"
#include "graphics/skin_deformer.hpp"

namespace violet
{
class render_scene_deform : public render_scene_module
{
public:
    render_scene_deform();

    render_id add_skeleton();
    void remove_skeleton(render_id skeleton_id);
    void set_skeleton_bone_count(render_id skeleton_id, std::uint32_t bone_count);
    mat4f* get_skeleton_bones(render_id skeleton_id);

    render_id add_deform(render_id mesh_id);
    void remove_deform(render_id deform_id);

    void set_deform_geometry(render_id deform_id, geometry* geometry);
    void set_deform_skeleton(render_id deform_id, render_id skeleton_id);
    void set_skin_deformer(render_id deform_id, skin_deformer* deformer);

    void add_skinning_task(render_id deform_id, bool reset_history);

    void upload(render_scene_context& context, gpu_buffer_uploader& uploader) override;
    void update(render_scene_context& context, render_graph& graph) override;

    void reset() override
    {
        m_skinning_tasks.clear();
    }

private:
    struct skeleton_data
    {
        buffer_allocation bone_allocation;
    };

    struct deform_data
    {
        struct field
        {
            std::uint32_t attribute_offsets[MAX_VERTEX_ATTRIBUTE_COUNT];
            std::uint32_t attribute_mask;
            std::uint32_t vertex_buffer;
            std::uint32_t prev_position_offset;
        };

        using fields = gpu_element_fields<field>;

        render_id mesh_id;
        render_id skeleton_id;

        geometry* geometry;

        skin_deformer* skin_deformer;

        geometry_arena_allocation arena;
        std::uint32_t arena_size{0};
    };

    std::vector<skeleton_data> m_skeletons;
    index_allocator m_skeleton_allocator;

    std::vector<render_id> m_dirty_skeletons;

    std::vector<mat4f> m_bones;
    buffer_allocator m_bone_allocator;

    rhi_ptr<rhi_buffer> m_bone_buffer;

    gpu_sparse_array<deform_data> m_deforms;

    geometry_arena_pool<page_allocator> m_skinned_vertex_pool;

    struct skinning_task
    {
        render_id deform_id;
        bool reset_history;

        std::uint32_t dst_buffer_index;
    };
    std::vector<skinning_task> m_skinning_tasks;
};
} // namespace violet