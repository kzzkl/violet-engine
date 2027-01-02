#include "skinning_system.hpp"
#include "components/mesh_component_meta.hpp"
#include "components/morph_component.hpp"
#include "components/skeleton_component.hpp"
#include "components/skeleton_component_meta.hpp"
#include "components/skinned_component.hpp"
#include "components/skinned_component_meta.hpp"
#include "components/transform_component.hpp"
#include "graphics/render_scene/render_scene_mesh.hpp"
#include "render_scene/render_scene_deform.hpp"

namespace violet
{
skinning_system::skinning_system()
    : system("skinning")
{
}

bool skinning_system::initialize(const dictionary& config)
{
    auto& world = get_world();
    world.register_component<skinned_component>();
    world.register_component<skinned_component_meta>();
    world.register_component<skeleton_component>();
    world.register_component<skeleton_component_meta>();
    world.register_component<morph_component>();

    auto& device = render_device::instance();
    if (m_morph_weights.size() < device.get_frame_resource_count())
    {
        m_morph_weights.resize(device.get_frame_resource_count());
    }

    return true;
}

void skinning_system::update()
{
    update_skeleton();
    update_skin();
    update_morph();

    m_system_version = get_world().get_version();
}

void skinning_system::update_skeleton()
{
    auto& world = get_world();

    world.get_view()
        .read<transform_world_component>()
        .read<skeleton_component>()
        .write<mesh_component_meta>()
        .write<skeleton_component_meta>()
        .each(
            [&world](
                const transform_world_component& transform,
                const skeleton_component& skeleton,
                mesh_component_meta& mesh_meta,
                skeleton_component_meta& skeleton_meta)
            {
                if (skeleton.bones.empty())
                {
                    return;
                }

                auto& deform_module = mesh_meta.scene->get_module<render_scene_deform>();

                if (skeleton_meta.skeleton_id == INVALID_RENDER_ID)
                {
                    skeleton_meta.skeleton_id = deform_module.add_skeleton();
                }

                if (skeleton.bones.size() != skeleton_meta.bone_count)
                {
                    skeleton_meta.bone_count = static_cast<std::uint32_t>(skeleton.bones.size());
                    deform_module.set_skeleton_bone_count(
                        skeleton_meta.skeleton_id,
                        skeleton_meta.bone_count);
                }

                mat4f_simd root_transform_inv = matrix::inverse(math::load(transform.matrix));

                mat4f* bone_ptr = deform_module.get_skeleton_bones(skeleton_meta.skeleton_id);
                for (const auto& bone : skeleton.bones)
                {
                    const auto& bone_transform =
                        world.get_component<const transform_world_component>(bone.entity);

                    mat4f_simd bone_matrix =
                        matrix::mul(math::load(bone_transform.matrix), root_transform_inv);
                    bone_matrix = matrix::mul(math::load(bone.binding_pose_inv), bone_matrix);

                    math::store(bone_matrix, *bone_ptr);
                    ++bone_ptr;
                }
            });
}

void skinning_system::update_skin()
{
    auto& world = get_world();

    world.get_view()
        .read<mesh_component>()
        .read<skinned_component>()
        .write<mesh_component_meta>()
        .each(
            [&](const mesh_component& mesh,
                const skinned_component& skinned,
                mesh_component_meta& mesh_meta)
            {
                if (mesh_meta.scene == nullptr || skinned.skin_deformer == nullptr ||
                    skinned.skeleton == INVALID_ENTITY)
                {
                    return;
                }

                auto& deform_module = mesh_meta.scene->get_module<render_scene_deform>();

                if (mesh_meta.deform_id == INVALID_RENDER_ID)
                {
                    mesh_meta.deform_id = deform_module.add_deform(mesh_meta.mesh_id);
                }

                deform_module.set_deform_geometry(mesh_meta.deform_id, mesh.geometry);

                const auto& skeleton_meta =
                    world.get_component<const skeleton_component_meta>(skinned.skeleton);

                deform_module.set_deform_skeleton(mesh_meta.deform_id, skeleton_meta.skeleton_id);

                deform_module.set_skin_deformer(mesh_meta.deform_id, skinned.skin_deformer);

                auto& mesh_module = mesh_meta.scene->get_module<render_scene_mesh>();
                mesh_module.set_mesh_deform(mesh_meta.mesh_id, mesh_meta.deform_id);
            },
            [this](auto& view)
            {
                return view.template any_updated<mesh_component, skinned_component>(
                    m_system_version);
            });

    world.get_view().read<skinned_component>().read<mesh_component_meta>().each(
        [&](const skinned_component& skinned, const mesh_component_meta& mesh_meta)
        {
            if (mesh_meta.scene == nullptr || skinned.skin_deformer == nullptr ||
                skinned.skeleton == INVALID_ENTITY)
            {
                return;
            }

            auto& deform_module = mesh_meta.scene->get_module<render_scene_deform>();
            deform_module.add_skinning_task(mesh_meta.deform_id, skinned.reset_history);
        });
}

void skinning_system::update_morph()
{
    // auto& world = get_world();

    // m_morphing_queue.clear();

    // std::uint32_t weight_offset = 0;

    // world.get_view().write<skinned_component_meta>().read<morph_component>().each(
    //     [&](skinned_component_meta& skinned_meta, const morph_component& morph)
    //     {
    //         morph_target_buffer* morph_target_buffer =
    //             skinned_meta.original_geometry->get_morph()->get_morph_target_buffer();

    //         if (morph_target_buffer == nullptr || morph.weights.empty())
    //         {
    //             return;
    //         }

    //         morphing_data data = {
    //             .morph_target_buffer = morph_target_buffer,
    //             .weights = morph.weights.data(),
    //             .weight_count = static_cast<std::uint32_t>(morph.weights.size()),
    //             .weight_offset = weight_offset,
    //             .morph_vertex_buffer =
    //                 skinned_meta.skinned_geometry->get_additional_buffer("morph"),
    //         };
    //         m_morphing_queue.push_back(data);

    //         weight_offset += data.weight_count;
    //     });
}

void skinning_system::morphing(render_graph& graph)
{
    if (m_morphing_queue.empty())
    {
        return;
    }

    std::uint32_t morph_weight_count =
        m_morphing_queue.back().weight_offset + m_morphing_queue.back().weight_count;

    auto& device = render_device::instance();
    auto& morph_weight_buffer = m_morph_weights[device.get_frame_resource_index()];

    if (morph_weight_buffer == nullptr ||
        morph_weight_buffer->get_size() < morph_weight_count * sizeof(float))
    {
        morph_weight_buffer = device.create_buffer(
            "Morph Weights",
            {
                .size = math::next_power_of_two(
                    morph_weight_count * static_cast<std::uint32_t>(sizeof(float))),
                .flags = RHI_BUFFER_STORAGE | RHI_BUFFER_HOST_VISIBLE,
            });
    }

    auto* morph_weight_ptr = static_cast<float*>(morph_weight_buffer->get_buffer_pointer());
    for (const auto& morphing_data : m_morphing_queue)
    {
        std::memcpy(
            morph_weight_ptr + morphing_data.weight_offset,
            morphing_data.weights,
            morphing_data.weight_count * sizeof(float));
    }

    graph.add_pass(
        "Morphing",
        [this, morph_weight = morph_weight_buffer.get()](rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<morphing_cs>(),
            });
            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            for (const auto& morphing_data : m_morphing_queue)
            {
                morphing_data.morph_deformer->update_morph(
                    command.get_rhi(),
                    morphing_data.morph_vertex_buffer,
                    morph_weight,
                    morphing_data.weight_offset);
            }
        });
}

void skinning_system::skinning(render_graph& graph)
{
    if (m_skinning_queue.empty())
    {
        return;
    }

    graph.add_pass(
        "Skinning",
        [&](rdg_command& command)
        {
            // auto& device = render_device::instance();
            // auto* geometry_manager = device.get_geometry_manager();

            // for (const auto& skinning_data : m_skinning_queue)
            // {
            //     geometry* original_geometry = skinning_data.original_geometry;
            //     geometry* skinned_geometry = skinning_data.skinned_geometry;

            //     skinning_cs::constant_data constant = {
            //         .position_input_address = geometry_manager->get_buffer_address(
            //             original_geometry->get_geometry_id(),
            //             GEOMETRY_ATTRIBUTE_POSITION),
            //         .normal_input_address = geometry_manager->get_buffer_address(
            //             original_geometry->get_geometry_id(),
            //             GEOMETRY_ATTRIBUTE_NORMAL),
            //         .tangent_input_address = geometry_manager->get_buffer_address(
            //             original_geometry->get_geometry_id(),
            //             GEOMETRY_ATTRIBUTE_TANGENT),
            //         .position_output_address = geometry_manager->get_buffer_address(
            //             skinned_geometry->get_geometry_id(),
            //             GEOMETRY_ATTRIBUTE_POSITION),
            //         .normal_output_address = geometry_manager->get_buffer_address(
            //             skinned_geometry->get_geometry_id(),
            //             GEOMETRY_ATTRIBUTE_NORMAL),
            //         .tangent_output_address = geometry_manager->get_buffer_address(
            //             skinned_geometry->get_geometry_id(),
            //             GEOMETRY_ATTRIBUTE_TANGENT),
            //         // .vertex_buffer =
            //         //     geometry_manager->get_vertex_buffer()->get_uav()->get_bindless(),
            //         .skeleton = skinning_data.skeleton->get_uav()->get_bindless(),
            //     };

            //     for (std::size_t i = 0; i < skinning_data.additional_buffers.size(); ++i)
            //     {
            //         if (skinning_data.additional_buffers[i] != nullptr)
            //         {
            //             constant.additional[i] =
            //                 skinning_data.additional_buffers[i]->get_srv()->get_bindless();
            //         }
            //     }

            //     command.set_pipeline({
            //         .compute_shader = skinning_data.shader,
            //     });
            //     command.set_constant(&constant, sizeof(skinning_cs::constant_data));
            //     command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            //     command.dispatch((skinning_data.vertex_count + 63) / 64, 1, 1);

            //     rhi_buffer_barrier barrier = {
            //         // .buffer = geometry_manager->get_vertex_buffer()->get_rhi(),
            //         .src_stages = RHI_PIPELINE_STAGE_COMPUTE,
            //         .src_access = RHI_ACCESS_SHADER_WRITE,
            //         .dst_stages = RHI_PIPELINE_STAGE_VERTEX,
            //         .dst_access = RHI_ACCESS_SHADER_READ,
            //     };

            //     std::vector<rhi_buffer_barrier> buffer_barriers;
            //     buffer_barriers.reserve(3);

            //     barrier.offset = constant.position_output_address;
            //     barrier.size = geometry_manager->get_buffer_size(
            //         skinned_geometry->get_geometry_id(),
            //         GEOMETRY_ATTRIBUTE_POSITION);
            //     buffer_barriers.push_back(barrier);

            //     barrier.offset = constant.normal_output_address;
            //     barrier.size = geometry_manager->get_buffer_size(
            //         skinned_geometry->get_geometry_id(),
            //         GEOMETRY_ATTRIBUTE_NORMAL);
            //     buffer_barriers.push_back(barrier);

            //     barrier.offset = constant.tangent_output_address;
            //     barrier.size = geometry_manager->get_buffer_size(
            //         skinned_geometry->get_geometry_id(),
            //         GEOMETRY_ATTRIBUTE_TANGENT);
            //     buffer_barriers.push_back(barrier);

            //     command.get_rhi()->set_pipeline_barrier(
            //         buffer_barriers.data(),
            //         static_cast<std::uint32_t>(buffer_barriers.size()),
            //         nullptr,
            //         0);
            // }
        });
}
} // namespace violet