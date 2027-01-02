#pragma once

#include "components/mesh_component.hpp"
#include "ecs/component.hpp"
#include "graphics/render_scene/render_scene.hpp"
#include "graphics/render_scene/render_scene_mesh.hpp"
#include "graphics/render_scene/render_scene_sdf.hpp"
#include "render_scene/render_scene_deform.hpp"

namespace violet
{
class mesh_component_meta
{
public:
    mesh_component_meta() = default;

    mesh_component_meta(const mesh_component_meta&) = delete;

    mesh_component_meta(mesh_component_meta&& other) noexcept
        : scene(other.scene),
          mesh_id(other.mesh_id)
    {
        std::swap(other.instance_ids, instance_ids);

        other.scene = nullptr;
        other.mesh_id = INVALID_RENDER_ID;
    }

    ~mesh_component_meta()
    {
        for (render_id instance_id : instance_ids)
        {
            scene->get_module<render_scene_mesh>().remove_instance(instance_id);
        }

        if (mesh_id != INVALID_RENDER_ID)
        {
            scene->get_module<render_scene_mesh>().remove_mesh(mesh_id);
        }

        if (sdf_mesh_id != INVALID_RENDER_ID)
        {
            scene->get_module<render_scene_sdf>().remove_mesh(sdf_mesh_id);
        }

        if (deform_id != INVALID_RENDER_ID)
        {
            scene->get_module<render_scene_deform>().remove_deform(deform_id);
        }
    }

    mesh_component_meta& operator=(const mesh_component_meta&) = delete;
    mesh_component_meta& operator=(mesh_component_meta&& other) noexcept
    {
        if (this == &other)
        {
            return *this;
        }

        for (render_id instance_id : instance_ids)
        {
            scene->get_module<render_scene_mesh>().remove_instance(instance_id);
        }

        if (mesh_id != INVALID_RENDER_ID)
        {
            scene->get_module<render_scene_mesh>().remove_mesh(mesh_id);
        }

        scene = other.scene;
        mesh_id = other.mesh_id;
        std::swap(other.instance_ids, instance_ids);

        other.instance_ids.clear();
        other.scene = nullptr;
        other.mesh_id = INVALID_RENDER_ID;

        return *this;
    }

    render_scene* scene{nullptr};

    render_id mesh_id{INVALID_RENDER_ID};
    std::vector<render_id> instance_ids;

    render_id rt_mesh_id{INVALID_RENDER_ID};
    render_id sdf_mesh_id{INVALID_RENDER_ID};

    render_id deform_id{INVALID_RENDER_ID};
};

template <>
struct component_trait<mesh_component_meta>
{
    using main_component = mesh_component;
};
} // namespace violet