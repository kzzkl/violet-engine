#include "graphics/render_scene/render_scene_mesh.hpp"
#include "components/mesh_component.hpp"
#include "gpu_buffer_uploader.hpp"
#include "graphics/geometry_manager.hpp"

namespace violet
{
namespace
{
constexpr std::uint32_t UNCHANGED_PREV_MATRIX_INDEX = INVALID_RENDER_ID;
constexpr std::uint32_t INVALID_PREV_MATRIX_INDEX = UNCHANGED_PREV_MATRIX_INDEX - 1;
} // namespace

render_scene_mesh::material_snapshot::material_snapshot(material* material)
    : id(material->get_material_id()),
      source(material)
{
}

render_scene_mesh::geometry_snapshot::geometry_snapshot(geometry* geometry)
    : source(geometry)
{
    id = geometry != nullptr ? geometry->get_geometry_id() : INVALID_GEOMETRY_ID;
    sections.clear();

    if (geometry == nullptr)
    {
        return;
    }

    sections.reserve(geometry->get_section_count());

    for (std::uint32_t i = 0; i < geometry->get_section_count(); ++i)
    {
        sections.push_back({
            .id = geometry->get_section_id(i),
            .bounding_sphere = geometry->get_section(i).bounding_sphere,
        });
    }
}

render_scene_mesh::render_scene_mesh()
{
    m_geometries.resize(128);
    m_materials.resize(128);
}

render_id render_scene_mesh::add_mesh()
{
    render_id mesh_id = m_meshes.add();
    m_meshes[mesh_id].prev_matrix_m = INVALID_PREV_MATRIX_INDEX;

    return mesh_id;
}

void render_scene_mesh::remove_mesh(render_id mesh_id)
{
    auto& mesh = m_meshes[mesh_id];

    while (!mesh.instances.empty())
    {
        remove_instance(mesh.instances.back());
    }

    render_id moved_mesh_id = m_meshes.remove(mesh_id);
    if (moved_mesh_id != mesh_id)
    {
        for (render_id instance_id : m_meshes[moved_mesh_id].instances)
        {
            m_instances.mark_dirty(instance_id);
        }
    }
}

void render_scene_mesh::set_mesh_flags(render_id mesh_id, std::uint32_t flags)
{
    auto& mesh = m_meshes[mesh_id];

    if (mesh.flags == flags)
    {
        return;
    }

    mesh.flags = flags;

    m_meshes.mark_dirty(mesh_id);
}

void render_scene_mesh::set_mesh_matrix(
    render_id mesh_id,
    const mat4f& matrix_m,
    const vec3f& scale)
{
    auto& mesh = m_meshes[mesh_id];

    if (mesh.prev_matrix_m == INVALID_PREV_MATRIX_INDEX)
    {
        mesh.prev_matrix_m = UNCHANGED_PREV_MATRIX_INDEX;
    }
    else if (mesh.prev_matrix_m == UNCHANGED_PREV_MATRIX_INDEX)
    {
        mesh.prev_matrix_m = m_mesh_prev_matrices.add();

        m_mesh_prev_matrices[mesh.prev_matrix_m] = {
            .prev_matrix_m = mesh.matrix_m,
            .mesh_id = mesh_id,
        };
    }

    mesh.matrix_m = matrix_m;
    mesh.scale = vector::max(scale);
    m_meshes.mark_dirty(mesh_id);
}

void render_scene_mesh::set_mesh_geometry(render_id mesh_id, geometry* geometry)
{
    auto& mesh = m_meshes[mesh_id];

    geometry_id new_geometry_id =
        geometry == nullptr ? INVALID_GEOMETRY_ID : geometry->get_geometry_id();
    geometry_id old_geometry_id =
        mesh.geometry == UINT32_MAX ? INVALID_GEOMETRY_ID : m_geometries[mesh.geometry].id;

    if (new_geometry_id == old_geometry_id)
    {
        return;
    }

    for (render_id instance_id : mesh.instances)
    {
        mark_batch_dirty(instance_id);
    }

    auto* snapshot = get_geometry_snapshot(geometry);
    mesh.geometry = snapshot->id.get_index();

    for (render_id instance_id : mesh.instances)
    {
        auto& instance = m_instances[instance_id];

        if (instance.section_index >= geometry->get_section_count())
        {
            instance.section_index = UINT32_MAX;
        }

        m_instances.mark_dirty(instance_id);

        mark_batch_dirty(instance_id);
    }
}

render_id render_scene_mesh::add_instance(render_id mesh_id)
{
    render_id instance_id = m_instances.add();

    if (m_instance_flags.size() <= instance_id)
    {
        m_instance_flags.resize(math::next_power_of_two(instance_id + 1), INSTANCE_FLAG_NONE);
    }
    m_instance_flags[instance_id] |= INSTANCE_FLAG_VALID;

    m_instances[instance_id] = {
        .mesh_id = mesh_id,
    };

    auto& mesh = m_meshes[mesh_id];
    mesh.instances.push_back(instance_id);

    return instance_id;
}

void render_scene_mesh::remove_instance(render_id instance_id)
{
    auto& instance = m_instances[instance_id];
    auto& mesh = m_meshes[instance.mesh_id];

    m_instance_flags[instance_id] &= ~INSTANCE_FLAG_VALID;

    if ((mesh.flags & MESH_STATIC) && mesh.geometry != UINT32_MAX)
    {
        auto& geometry = m_geometries[mesh.geometry];

        if (instance.section_index < geometry.sections.size())
        {
            m_invalidation_regions.push_back(
                sphere::transform(
                    geometry.sections[instance.section_index].bounding_sphere,
                    mesh.matrix_m,
                    mesh.scale));
        }
    }

    auto iter = std::ranges::find(mesh.instances, instance_id);
    *iter = mesh.instances.back();
    mesh.instances.pop_back();

    instance = {};
    m_instances.remove(instance_id);

    mark_batch_dirty(instance_id);
}

void render_scene_mesh::set_instance_geometry(render_id instance_id, std::uint32_t section_index)
{
    auto& instance = m_instances[instance_id];

    if (instance.section_index == section_index)
    {
        return;
    }

    const auto& mesh = m_meshes[instance.mesh_id];

    if (mesh.geometry == UINT32_MAX)
    {
        instance.section_index = section_index;
        m_instances.mark_dirty(instance_id);
        return;
    }

    const auto& geometry = m_geometries[mesh.geometry];

    if (mesh.flags & MESH_STATIC)
    {
        if (instance.section_index < geometry.sections.size())
        {
            m_invalidation_regions.push_back(
                sphere::transform(
                    geometry.sections[instance.section_index].bounding_sphere,
                    mesh.matrix_m,
                    mesh.scale));
        }

        if (section_index < geometry.sections.size())
        {
            m_invalidation_regions.push_back(
                sphere::transform(
                    geometry.sections[section_index].bounding_sphere,
                    mesh.matrix_m,
                    mesh.scale));
        }
    }

    instance.section_index = section_index;

    m_instances.mark_dirty(instance_id);

    mark_batch_dirty(instance_id);
}

void render_scene_mesh::set_instance_material(render_id instance_id, material* material)
{
    assert(material != nullptr);

    auto& instance = m_instances[instance_id];

    material_id new_material_id = material->get_material_id();
    material_id old_material_id =
        instance.material == UINT32_MAX ? INVALID_MATERIAL_ID : m_materials[instance.material].id;

    if (new_material_id == old_material_id)
    {
        return;
    }

    auto* snapshot = get_material_snapshot(material);
    instance.material = snapshot->id.get_index();

    m_instances.mark_dirty(instance_id);

    mark_batch_dirty(instance_id);
}

void render_scene_mesh::upload(render_scene_context& context, gpu_buffer_uploader& uploader)
{
    update_material();
    update_batch(uploader);
    update_meshes(context, uploader);
    update_instances(context, uploader);
}

render_scene_mesh::geometry_snapshot* render_scene_mesh::get_geometry_snapshot(geometry* geometry)
{
    assert(geometry != nullptr);

    std::uint32_t geometry_index = geometry->get_geometry_id().get_index();

    if (m_geometries.size() <= geometry_index)
    {
        m_geometries.resize(math::next_power_of_two(geometry_index + 1));
    }

    auto& snapshot = m_geometries[geometry_index];
    if (snapshot.id != geometry->get_geometry_id())
    {
        snapshot = geometry_snapshot(geometry);
    }

    return &snapshot;
}

render_scene_mesh::material_snapshot* render_scene_mesh::get_material_snapshot(material* material)
{
    assert(material != nullptr);

    std::uint32_t material_index = material->get_material_id().get_index();

    if (m_materials.size() <= material_index)
    {
        m_materials.resize(math::next_power_of_two(material_index + 1));
    }

    auto& snapshot = m_materials[material_index];
    if (snapshot.id != material->get_material_id())
    {
        snapshot = material_snapshot(material);
    }

    return &snapshot;
}

void render_scene_mesh::update_material()
{
    auto* material_manager = render_device::instance().get_material_manager();

    material_manager->each_dirty_material(
        [&](material* material, material::dirty_flags dirty_flags)
        {
            auto& snapshot = m_materials[material->get_material_id().get_index()];
            if (!snapshot.id)
            {
                return;
            }

            assert(snapshot.id == material->get_material_id());

            if (snapshot.instances.empty())
            {
                return;
            }

            if (dirty_flags & material::DIRTY_FLAG_PIPELINE)
            {
                for (render_id instance_id : snapshot.instances)
                {
                    mark_batch_dirty(instance_id);
                }
            }
        });
}

void render_scene_mesh::update_meshes(render_scene_context& context, gpu_buffer_uploader& uploader)
{
    m_meshes.update(
        [](const mesh& mesh) -> mesh::gpu_type
        {
            return {
                .matrix_m = mesh.matrix_m,
                .scale = mesh.scale,
                .flags = mesh.flags,
                .prev_matrix_m = mesh.prev_matrix_m,
            };
        },
        [&](rhi_buffer* buffer, const void* data, std::size_t size, std::size_t offset)
        {
            rhi_buffer_region region = {
                .offset = offset,
                .size = size,
            };

            uploader.upload(
                buffer,
                data,
                size,
                region,
                RHI_PIPELINE_STAGE_VERTEX | RHI_PIPELINE_STAGE_COMPUTE,
                RHI_ACCESS_SHADER_READ);
        });

    m_mesh_prev_matrices.each(
        [&](render_id id, const mesh_prev_matrix& matrix)
        {
            auto& mesh = m_meshes[matrix.mesh_id];
            mesh.prev_matrix_m = INVALID_RENDER_ID;
            m_meshes.mark_dirty(matrix.mesh_id);
        });

    m_mesh_prev_matrices.update(
        [](const mesh_prev_matrix& matrix) -> mesh_prev_matrix::gpu_type
        {
            return {
                .prev_matrix_m = matrix.prev_matrix_m,
            };
        },
        [&](rhi_buffer* buffer, const void* data, std::size_t size, std::size_t offset)
        {
            rhi_buffer_region region = {
                .offset = offset,
                .size = size,
            };

            uploader.upload(
                buffer,
                data,
                size,
                region,
                RHI_PIPELINE_STAGE_COMPUTE,
                RHI_ACCESS_SHADER_READ);
        });

    m_mesh_prev_matrices.clear();

    context.scene_data.mesh_buffer = m_meshes.get_buffer()->get_srv()->get_bindless();
    context.scene_data.mesh_count = m_meshes.get_size();
}

void render_scene_mesh::update_instances(
    render_scene_context& context,
    gpu_buffer_uploader& uploader)
{
    material_manager* material_manager = render_device::instance().get_material_manager();

    m_instances.update(
        [&](const instance& instance) -> instance::gpu_type
        {
            const auto& mesh = m_meshes[instance.mesh_id];
            const auto* geometry = m_geometries[mesh.geometry].source;
            const auto* material = m_materials[instance.material].source;

            return {
                .mesh_id = m_meshes.get_index(instance.mesh_id),
                .section_id = instance.section_index == UINT32_MAX ?
                                  UINT32_MAX :
                                  geometry->get_section_id(instance.section_index),
                .material_address =
                    material_manager->get_material_constant_address(material->get_material_id()),
                .render_batch_id = instance.render_batch_id,
                .shadow_batch_id = instance.shadow_batch_id,
            };
        },
        [&](rhi_buffer* buffer, const void* data, std::size_t size, std::size_t offset)
        {
            rhi_buffer_region region = {
                .offset = offset,
                .size = size,
            };

            uploader.upload(
                buffer,
                data,
                size,
                region,
                RHI_PIPELINE_STAGE_VERTEX | RHI_PIPELINE_STAGE_COMPUTE,
                RHI_ACCESS_SHADER_READ);
        });

    context.scene_data.instance_buffer = m_instances.get_buffer()->get_srv()->get_bindless();
    context.scene_data.instance_count = m_instances.get_size();
}

void render_scene_mesh::update_batch(gpu_buffer_uploader& uploader)
{
    if (m_pending_batch_instances.empty())
    {
        return;
    }

    m_primary_batcher.remove_instances(m_pending_batch_instances);
    m_shadow_batcher.remove_instances(m_pending_batch_instances);

    std::vector<render_batcher::instance_info> added_instances;
    added_instances.reserve(m_pending_batch_instances.size());

    for (auto instance_id : m_pending_batch_instances)
    {
        if (m_instance_flags[instance_id] & INSTANCE_FLAG_VALID)
        {
            const auto& instance = m_instances[instance_id];

            const auto& geometry = m_geometries[m_meshes[instance.mesh_id].geometry];
            const auto& material = m_materials[instance.material];

            added_instances.push_back({
                .instance_id = instance_id,
                .geometry_id = geometry.id,
                .section_id = geometry.sections[instance.section_index].id,
                .material_id = material.id,
            });
        }

        m_instance_flags[instance_id] &= ~INSTANCE_FLAG_BATCH_DIRTY;
    }

    auto render_batch_ids = m_primary_batcher.add_instances(added_instances);
    auto shadow_batch_ids = m_shadow_batcher.add_instances(added_instances);

    for (std::size_t i = 0; i < added_instances.size(); ++i)
    {
        auto& instance = m_instances[added_instances[i].instance_id];
        instance.render_batch_id = render_batch_ids[i];
        instance.shadow_batch_id = shadow_batch_ids[i];
    }

    m_primary_batcher.update(uploader);
    m_shadow_batcher.update(uploader);

    m_pending_batch_instances.clear();
}

void render_scene_mesh::mark_batch_dirty(render_id instance_id)
{
    if (m_instance_flags[instance_id] & INSTANCE_FLAG_BATCH_DIRTY)
    {
        return;
    }

    m_instance_flags[instance_id] |= INSTANCE_FLAG_BATCH_DIRTY;

    m_pending_batch_instances.push_back(instance_id);
}
} // namespace violet