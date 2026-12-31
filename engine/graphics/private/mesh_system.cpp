#include "mesh_system.hpp"
#include "components/mesh_component_meta.hpp"
#include "components/scene_component.hpp"
#include "components/transform_component.hpp"
#include "graphics/render_scene/render_scene_ray_tracing.hpp"
#include "graphics/render_scene/render_scene_sdf.hpp"

namespace violet
{
mesh_system::mesh_system()
    : system("mesh")
{
}

bool mesh_system::initialize(const dictionary& config)
{
    auto& world = get_world();
    world.register_component<mesh_component>();
    world.register_component<mesh_component_meta>();

    return true;
}

void mesh_system::update(render_scene_manager& scene_manager)
{
    auto& world = get_world();

    world.get_view()
        .read<scene_component>()
        .read<mesh_component>()
        .read<transform_world_component>()
        .write<mesh_component_meta>()
        .each(
            [&](const scene_component& scene,
                const mesh_component& mesh,
                const transform_world_component& transform,
                mesh_component_meta& mesh_meta)
            {
                render_scene* render_scene = scene_manager.get_scene(scene.layer);

                if (mesh_meta.scene != render_scene)
                {
                    if (mesh_meta.scene != nullptr)
                    {
                        mesh_meta.scene->get_module<render_scene_mesh>().remove_mesh(
                            mesh_meta.mesh_id);

                        if (mesh_meta.sdf_mesh_id != INVALID_RENDER_ID)
                        {
                            mesh_meta.scene->get_module<render_scene_sdf>().remove_mesh(
                                mesh_meta.sdf_mesh_id);
                        }

                        if (mesh_meta.rt_mesh_id != INVALID_RENDER_ID)
                        {
                            mesh_meta.scene->get_module<render_scene_ray_tracing>().remove_mesh(
                                mesh_meta.rt_mesh_id);
                        }
                    }

                    mesh_meta.mesh_id = render_scene->get_module<render_scene_mesh>().add_mesh();
                    mesh_meta.instance_ids.clear();

                    if (mesh.geometry->get_sdf() != nullptr)
                    {
                        auto& sdf_module = render_scene->get_module<render_scene_sdf>();
                        mesh_meta.sdf_mesh_id = sdf_module.add_mesh();
                    }

                    if (mesh.geometry->get_blas() != nullptr ||
                        (mesh.geometry->get_proxy() != nullptr &&
                         mesh.geometry->get_proxy()->get_blas() != nullptr))
                    {
                        auto& ray_tracing_module =
                            render_scene->get_module<render_scene_ray_tracing>();
                        mesh_meta.rt_mesh_id = ray_tracing_module.add_mesh(mesh_meta.mesh_id);
                    }

                    mesh_meta.scene = render_scene;
                }

                render_scene->get_module<render_scene_mesh>().set_mesh_matrix(
                    mesh_meta.mesh_id,
                    transform.matrix,
                    transform.scale);

                if (mesh_meta.sdf_mesh_id != INVALID_RENDER_ID)
                {
                    render_scene->get_module<render_scene_sdf>().set_mesh_matrix(
                        mesh_meta.sdf_mesh_id,
                        transform.matrix,
                        transform.scale);
                }
            },
            [this](auto& view)
            {
                return view.template is_updated<scene_component>(m_system_version) ||
                       view.template is_updated<transform_world_component>(m_system_version);
            });

    world.get_view()
        .read<mesh_component>()
        .read<transform_world_component>()
        .write<mesh_component_meta>()
        .each(
            [](const mesh_component& mesh,
               const transform_world_component& transform,
               mesh_component_meta& mesh_meta)
            {
                if (mesh_meta.scene == nullptr)
                {
                    return;
                }

                auto& mesh_module = mesh_meta.scene->get_module<render_scene_mesh>();

                mesh_module.set_mesh_flags(mesh_meta.mesh_id, mesh.flags);
                mesh_module.set_mesh_geometry(mesh_meta.mesh_id, mesh.geometry);

                if (mesh.geometry->get_sdf() != nullptr)
                {
                    auto& sdf_module = mesh_meta.scene->get_module<render_scene_sdf>();
                    sdf_module.set_mesh(mesh_meta.sdf_mesh_id, mesh.geometry, mesh.materials);
                }

                if (mesh.geometry->get_blas() != nullptr ||
                    (mesh.geometry->get_proxy() != nullptr &&
                     mesh.geometry->get_proxy()->get_blas() != nullptr))
                {
                    auto& ray_tracing_module =
                        mesh_meta.scene->get_module<render_scene_ray_tracing>();

                    ray_tracing_module.set_mesh(
                        mesh_meta.rt_mesh_id,
                        mesh.geometry->get_blas() != nullptr ? mesh.geometry :
                                                               mesh.geometry->get_proxy(),
                        mesh.materials);
                }

                if (mesh.visible)
                {
                    assert(mesh.geometry->get_section_count() == mesh.materials.size());

                    std::uint32_t section_count = mesh.geometry->get_section_count();
                    auto instance_count = static_cast<std::uint32_t>(mesh_meta.instance_ids.size());

                    std::uint32_t update_count = std::min(section_count, instance_count);

                    for (std::uint32_t i = 0; i < update_count; ++i)
                    {
                        mesh_module.set_instance_geometry(mesh_meta.instance_ids[i], i);
                        mesh_module.set_instance_material(
                            mesh_meta.instance_ids[i],
                            mesh.materials[i]);
                    }

                    for (std::uint32_t i = update_count; i < section_count; ++i)
                    {
                        render_id instance = mesh_module.add_instance(mesh_meta.mesh_id);
                        mesh_module.set_instance_geometry(instance, i);
                        mesh_module.set_instance_material(instance, mesh.materials[i]);
                        mesh_meta.instance_ids.push_back(instance);
                    }

                    while (mesh_meta.instance_ids.size() > section_count)
                    {
                        mesh_module.remove_instance(mesh_meta.instance_ids.back());
                        mesh_meta.instance_ids.pop_back();
                    }
                }
                else
                {
                    for (render_id instance_id : mesh_meta.instance_ids)
                    {
                        mesh_module.remove_instance(instance_id);
                    }
                    mesh_meta.instance_ids.clear();
                }
            },
            [this](auto& view)
            {
                return view.template is_updated<mesh_component>(m_system_version);
            });

    m_system_version = world.get_version();
}
} // namespace violet