#include "render_scene/render_scene_deform.hpp"
#include "graphics/geometry_manager.hpp"
#include "graphics/render_graph/render_graph.hpp"

namespace violet
{
render_scene_deform::render_scene_deform()
    : m_bone_allocator(256ull * 1024),
      m_skinned_vertex_pool(
          "Skinned Vertex",
          128 * 1024 * 1024,
          16,
          64,
          RHI_BUFFER_STORAGE | RHI_BUFFER_TRANSFER_DST,
          true)
{
    m_skeletons.resize(1024);
    m_bones.resize(2048);

    auto& device = render_device::instance();
    m_bone_buffer = device.create_buffer(
        "Deform Bones",
        {
            .size = m_bones.size() * sizeof(mat4f),
            .flags = RHI_BUFFER_STORAGE | RHI_BUFFER_TRANSFER_DST,
        });
}

render_id render_scene_deform::add_skeleton()
{
    render_id skeleton_id = m_skeleton_allocator.allocate();

    if (m_skeletons.size() <= skeleton_id)
    {
        m_skeletons.resize(math::next_power_of_two(skeleton_id));
    }

    return skeleton_id;
}

void render_scene_deform::remove_skeleton(render_id skeleton_id)
{
    m_skeletons[skeleton_id] = {};
    m_skeleton_allocator.free(skeleton_id);
}

void render_scene_deform::set_skeleton_bone_count(render_id skeleton_id, std::uint32_t bone_count)
{
    auto& skeleton = m_skeletons[skeleton_id];

    if (m_bone_allocator.get_size(skeleton.bone_allocation) != bone_count)
    {
        if (skeleton.bone_allocation.offset != buffer_allocator::no_space)
        {
            m_bone_allocator.free(skeleton.bone_allocation);
        }

        if (bone_count != 0)
        {
            skeleton.bone_allocation = m_bone_allocator.allocate(bone_count);

            if (m_bones.size() <= skeleton.bone_allocation.offset + bone_count)
            {
                m_bones.resize(
                    math::next_power_of_two(skeleton.bone_allocation.offset + bone_count));
            }
        }
        else
        {
            skeleton.bone_allocation = {};
        }
    }
}

mat4f* render_scene_deform::get_skeleton_bones(render_id skeleton_id)
{
    m_dirty_skeletons.push_back(skeleton_id);
    return m_bones.data() + m_skeletons[skeleton_id].bone_allocation.offset;
}

render_id render_scene_deform::add_deform(render_id mesh_id)
{
    render_id deform_id = m_deforms.add();

    auto& deform_data = m_deforms[deform_id];
    deform_data = {
        .mesh_id = mesh_id,
    };

    return deform_id;
}

void render_scene_deform::remove_deform(render_id deform_id)
{
    auto& deform_data = m_deforms[deform_id];

    if (deform_data.arena)
    {
        m_skinned_vertex_pool.free(deform_data.arena);
    }

    m_deforms.remove(deform_id);
}

void render_scene_deform::set_deform_geometry(render_id deform_id, geometry* geometry)
{
    auto& deform_data = m_deforms[deform_id];
    deform_data.geometry = geometry;
}

void render_scene_deform::set_deform_skeleton(render_id deform_id, render_id skeleton_id)
{
    auto& deform_data = m_deforms[deform_id];
    deform_data.skeleton_id = skeleton_id;
}

void render_scene_deform::set_skin_deformer(render_id deform_id, skin_deformer* deformer)
{
    auto& deform_data = m_deforms[deform_id];
    deform_data.skin_deformer = deformer;

    std::uint32_t size = deform_data.skin_deformer->get_attribute_buffer_size();

    if (deform_data.arena_size < size)
    {
        if (deform_data.arena)
        {
            m_skinned_vertex_pool.free(deform_data.arena);
        }

        deform_data.arena = *m_skinned_vertex_pool.allocate(size);
        deform_data.arena_size = size;
    }
}

void render_scene_deform::add_skinning_task(render_id deform_id, bool reset_history)
{
    m_skinning_tasks.emplace_back(deform_id, reset_history);
}

void render_scene_deform::upload(render_scene_context& context, gpu_buffer_uploader& uploader)
{
    for (render_id skeleton_id : m_dirty_skeletons)
    {
        const auto& skeleton = m_skeletons[skeleton_id];
        std::uint32_t bone_offset = skeleton.bone_allocation.offset;
        std::uint32_t bone_count = m_bone_allocator.get_size(skeleton.bone_allocation);

        uploader.upload(
            m_bone_buffer.get(),
            m_bones.data() + bone_offset,
            sizeof(mat4f) * bone_count,
            {
                .offset = skeleton.bone_allocation.offset * sizeof(mat4f),
                .size = bone_count * sizeof(mat4f),
            },
            RHI_PIPELINE_STAGE_COMPUTE,
            RHI_ACCESS_SHADER_READ);
    }

    m_dirty_skeletons.clear();

    m_deforms.upload(
        uploader,
        [this](const deform_data& data, deform_data::fields& fields)
        {
            deform_data::field field = {
                .attribute_mask = data.skin_deformer->get_attribute_mask(),
                .vertex_buffer =
                    m_skinned_vertex_pool.get_buffer(data.arena)->get_srv()->get_bindless(),
            };

            for (std::uint32_t i = 0; i < MAX_VERTEX_ATTRIBUTE_COUNT; ++i)
            {
                field.attribute_offsets[i] =
                    data.arena.offset + data.skin_deformer->get_attribute_offset(
                                            static_cast<geometry_attribute_type>(i));
            }

            fields.set<deform_data::field>(field);
        });

    context.scene_data.deform_buffer = m_deforms.get_buffer()->get_srv()->get_bindless();
}

void render_scene_deform::update(render_scene_context& context, render_graph& graph)
{
    if (m_skinning_tasks.empty())
    {
        return;
    }

    std::ranges::sort(
        m_skinning_tasks,
        [this](const skinning_task& a, const skinning_task& b)
        {
            const auto& a_deform = m_deforms[a.deform_id];
            const auto& b_deform = m_deforms[b.deform_id];

            return a_deform.skin_deformer->get_pipeline() < b_deform.skin_deformer->get_pipeline();
        });

    std::vector<rdg_buffer*> dst_buffers;
    dst_buffers.reserve(m_skinned_vertex_pool.get_buffer_count());

    m_skinned_vertex_pool.each_buffer(
        [&](rhi_buffer* buffer)
        {
            dst_buffers.push_back(graph.add_buffer("Skinning Vertex Buffer", buffer));
        });

    struct pass_data
    {
        std::vector<rdg_buffer_uav> buffers;
    };

    graph.add_pass<pass_data>(
        "Skinning",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.buffers.reserve(dst_buffers.size());

            for (auto* buffer : dst_buffers)
            {
                data.buffers.push_back(pass.add_buffer_uav(buffer, RHI_PIPELINE_STAGE_COMPUTE));
            }
        },
        [this](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            const auto* geometry_manager = device.get_geometry_manager();

            skin_deformer::skinning_parameter parameter;
            parameter.bone_buffer = m_bone_buffer.get();

            rhi_compute_pipeline* pipeline = nullptr;

            for (auto& task : m_skinning_tasks)
            {
                auto& deform_data = m_deforms[task.deform_id];

                parameter.src_buffer =
                    geometry_manager->get_vertex_buffer(deform_data.geometry->get_geometry_id());

                std::uint32_t src_offset = geometry_manager->get_vertex_buffer_offset(
                    deform_data.geometry->get_geometry_id());
                for (std::uint32_t i = 0; i < MAX_VERTEX_ATTRIBUTE_COUNT; ++i)
                {
                    parameter.src_offsets[i] =
                        src_offset + deform_data.geometry->get_attribute_buffer_offset(
                                         static_cast<geometry_attribute_type>(i));
                }

                parameter.dst_buffer = data.buffers[task.dst_buffer_index];
                parameter.dst_offset = deform_data.arena.offset;

                parameter.bone_offset = m_skeletons[deform_data.skeleton_id].bone_allocation.offset;

                if (pipeline != deform_data.skin_deformer->get_pipeline())
                {
                    pipeline = deform_data.skin_deformer->get_pipeline();
                    command.set_pipeline(pipeline);
                    command.set_parameter(0, RDG_PARAMETER_BINDLESS);
                }

                deform_data.skin_deformer->skinning(command, parameter);
            }
        });
}
} // namespace violet