#include "sample/sample_system.hpp"
#include "common/log.hpp"
#include "components/atmosphere_component.hpp"
#include "components/camera_component.hpp"
#include "components/first_person_control_component.hpp"
#include "components/hierarchy_component.hpp"
#include "components/light_component.hpp"
#include "components/mesh_component.hpp"
#include "components/scene_component.hpp"
#include "components/skybox_component.hpp"
#include "components/transform_component.hpp"
#include "control/control_system.hpp"
#include "graphics/extensions/ray_tracing_extension.hpp"
#include "graphics/graphics_system.hpp"
#include "graphics/materials/pbr_material.hpp"
#include "graphics/render_graph/rdg_profiling.hpp"
#include "graphics/renderers/deferred_renderer.hpp"
#include "graphics/texture_loader.hpp"
#include "math/quaternion.hpp"
#include "sample/imgui_renderer.hpp"
#include "sample/imgui_system.hpp"
#include "sample/mesh_loader.hpp"
#include "tools/texture_tool.hpp"
#include "window/window_system.hpp"
#include <imgui.h>

namespace violet
{
namespace
{
sample_system::load_options get_load_options(
    const dictionary& settings,
    sample_system::load_options options)
{
    auto set_option = [&](const char* key, sample_system::load_option option)
    {
        if (!settings.contains(key))
        {
            return;
        }

        if (settings[key].get<bool>())
        {
            options |= static_cast<sample_system::load_options>(option);
        }
        else
        {
            options &= ~static_cast<sample_system::load_options>(option);
        }
    };

    set_option("generate_cluster", sample_system::LOAD_OPTION_GENERATE_CLUSTERS);
    set_option("generate_proxy", sample_system::LOAD_OPTION_GENERATE_PROXY);
    set_option("generate_texture_mipmap", sample_system::LOAD_OPTION_GENERATE_MIPMAPS);
    set_option("generate_distance_field", sample_system::LOAD_OPTION_GENERATE_DISTANCE_FIELD);
    set_option("compress_texture", sample_system::LOAD_OPTION_COMPRESS_TEXTURES);
    set_option("dynamic_mesh", sample_system::LOAD_OPTION_DYNAMIC_MESH);

    return options;
}

vec3f get_vec3(const dictionary& settings, const char* key, const vec3f& fallback)
{
    if (!settings.contains(key))
    {
        return fallback;
    }

    const auto& value = settings[key];

    if (!value.is_array() || value.size() != 3u)
    {
        log::warn("Invalid '{}' in model settings, expected [x, y, z].", key);
        return fallback;
    }

    return {
        value[0].get<float>(),
        value[1].get<float>(),
        value[2].get<float>(),
    };
}

vec3f get_model_scale(const dictionary& settings)
{
    if (settings.contains("scale") && settings["scale"].is_number())
    {
        return {settings["scale"].get<float>()};
    }

    return get_vec3(settings, "scale", vec3f{1.0f, 1.0f, 1.0f});
}

vec4f get_model_rotation(const dictionary& settings)
{
    if (!settings.contains("rotation"))
    {
        return quaternion::identity<float>();
    }

    const auto& value = settings["rotation"];

    // [x, y, z, w] is a quaternion, [x, y, z] is euler angles in degrees.
    if (value.is_array() && value.size() == 4u)
    {
        return {
            value[0].get<float>(),
            value[1].get<float>(),
            value[2].get<float>(),
            value[3].get<float>(),
        };
    }

    vec3f euler = get_vec3(settings, "rotation", vec3f{0.0f, 0.0f, 0.0f});

    return quaternion::from_euler(
        vec3f{
            math::to_radians(euler.x),
            math::to_radians(euler.y),
            math::to_radians(euler.z),
        });
}

void imgui_profiling_event(
    const std::vector<rdg_profiling::node>& nodes,
    std::uint32_t index,
    float frame_time,
    std::string_view path)
{
    const auto& node = nodes[index];

    ImGui::TableNextRow();

    ImGui::TableNextColumn();

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_OpenOnArrow;

    if (node.children.empty())
    {
        flags |= ImGuiTreeNodeFlags_Leaf;
    }

    std::string name = std::format("{}##{}", node.name, path);
    bool open = ImGui::TreeNodeEx(name.c_str(), flags);

    ImGui::TableNextColumn();
    ImGui::Text("%.2f ms", node.time_ms);

    ImGui::TableNextColumn();

    float percent = frame_time > 0.0f ? node.time_ms / frame_time : 0.0f;
    ImGui::ProgressBar(percent, ImVec2(-FLT_MIN, 0), std::format("{:.2f}%", percent * 100).c_str());

    if (open)
    {
        for (std::uint32_t c : node.children)
        {
            imgui_profiling_event(nodes, c, frame_time, std::format("{}:{}", path, node.name));
        }

        ImGui::TreePop();
    }
}
} // namespace

sample_system::sample_system(std::string_view name)
    : system(name)
{
}

void sample_system::install(application& app)
{
    app.install<window_system>();
    app.install<graphics_system>();
    app.install<control_system>();
    app.install<imgui_system>();

    m_app = &app;
}

bool sample_system::initialize(const dictionary& config)
{
    auto& window = get_system<window_system>();
    window.on_resize().add_task().set_execute(
        [this]()
        {
            m_swapchain->resize();
        });
    window.on_destroy().add_task().set_execute(
        [this]()
        {
            m_app->exit();
        });

    task_graph& task_graph = get_task_graph();
    task_group& update = task_graph.get_group("Update");

    task_graph.add_task()
        .set_name(get_name())
        .set_group(update)
        .set_affinity(TASK_AFFINITY_MAIN)
        .set_execute(
            [this]()
            {
                tick();
            });

    initialize_render();
    initialize_scene(config.contains("skybox") ? config["skybox"] : "");

    m_swapchain->resize();

    return true;
}

entity sample_system::load_model(std::string_view model_path, load_options options)
{
    auto& world = get_world();

    mesh_loader::scene_data scene_data;

    mesh_loader loader;

    if (options & LOAD_OPTION_GENERATE_CLUSTERS)
    {
        loader.generate_clusters();
    }

    if (options & LOAD_OPTION_GENERATE_PROXY)
    {
        loader.generate_proxy(0.8f, 0.5f);
    }

    if (options & LOAD_OPTION_GENERATE_MIPMAPS)
    {
        loader.generate_mipmaps();
    }

    if (options & LOAD_OPTION_COMPRESS_TEXTURES)
    {
        loader.compress_textures();
    }

    if (options & LOAD_OPTION_GENERATE_DISTANCE_FIELD)
    {
        loader.generate_distance_field();
    }

    loader.save_cache();

    bool result = loader.load(model_path, scene_data);

    if (!result)
    {
        return INVALID_ENTITY;
    }

    std::size_t texture_offset = m_textures.size();
    for (auto& texture : scene_data.textures)
    {
        m_textures.push_back(std::make_unique<texture_2d>("Scene Texture", texture));
    }

    bool enable_ray_tracing = render_device::instance().has_extension<ray_tracing_extension>();

    std::size_t geometry_offset = m_geometries.size();
    for (const auto& geometry_data : scene_data.geometries)
    {
        geometry_flags flags = GEOMETRY_FLAG_NONE;
        flags |= geometry_data.cluster_data.empty() ? 0 : GEOMETRY_FLAG_CLUSTERED;
        flags |= geometry_data.distance_field != -1 ? GEOMETRY_FLAG_SDF : 0;

        geometry_builder builder;
        geometry_builder proxy_builder;

        builder.add_flags(flags).reserve_sections(geometry_data.sections.size());

        if (flags & GEOMETRY_FLAG_CLUSTERED)
        {
            builder.set_cluster_data(geometry_data.cluster_data);

            for (const auto& section_data : geometry_data.sections)
            {
                builder.add_section({
                    .clusters = section_data.clusters,
                    .cluster_nodes = section_data.cluster_nodes,
                    .bounding_box = section_data.bounding_box,
                    .bounding_sphere = section_data.bounding_sphere,
                });
            }
        }
        else
        {
            builder.set_positions(geometry_data.positions)
                .set_normals(geometry_data.normals)
                .set_tangents(geometry_data.tangents)
                .set_uvs(geometry_data.uvs)
                .set_indexes(geometry_data.indexes);

            for (const auto& section_data : geometry_data.sections)
            {
                builder.add_section({
                    .vertex_offset = section_data.vertex_offset,
                    .index_offset = section_data.index_offset,
                    .index_count = section_data.index_count,
                    .bounding_box = section_data.bounding_box,
                    .bounding_sphere = section_data.bounding_sphere,
                });
            }

            if (enable_ray_tracing)
            {
                builder.add_flags(GEOMETRY_FLAG_BLAS);
            }
        }

        if (geometry_data.proxy != -1)
        {
            const auto& proxy_data = scene_data.geometry_proxies[geometry_data.proxy];
            proxy_builder.set_positions(proxy_data.positions)
                .set_normals(proxy_data.normals)
                .set_tangents(proxy_data.tangents)
                .set_uvs(proxy_data.uvs)
                .set_indexes(proxy_data.indexes);

            for (const auto& section_data : proxy_data.sections)
            {
                proxy_builder.add_section({
                    .vertex_offset = section_data.vertex_offset,
                    .index_offset = section_data.index_offset,
                    .index_count = section_data.index_count,
                    .bounding_box = section_data.bounding_box,
                    .bounding_sphere = section_data.bounding_sphere,
                });
            }

            if (enable_ray_tracing)
            {
                proxy_builder.add_flags(GEOMETRY_FLAG_BLAS);
            }
        }

        auto model_geometry = std::make_unique<geometry>();
        model_geometry->initialize(builder, proxy_builder);

        if (geometry_data.distance_field != -1)
        {
            model_geometry->patch_sdf(
                [&](geometry_sdf& sdf)
                {
                    sdf.set_distance_field(
                        scene_data.distance_fields[geometry_data.distance_field]);
                });
        }

        m_geometries.push_back(std::move(model_geometry));
    }

    std::size_t material_offset = m_materials.size();
    for (const auto& material_data : scene_data.materials)
    {
        auto model_material = std::make_unique<pbr_material>();
        model_material->set_cull_mode(material_data.cull_mode);
        model_material->set_opacity_cutoff(material_data.opacity_cutoff);
        model_material->set_albedo(material_data.albedo);
        model_material->set_roughness(material_data.roughness);
        model_material->set_metallic(material_data.metallic);
        model_material->set_emissive(material_data.emissive);

        if (material_data.albedo_texture != -1)
        {
            model_material->set_albedo(
                m_textures[material_data.albedo_texture + texture_offset].get());
        }

        if (material_data.roughness_metallic_texture != -1)
        {
            model_material->set_roughness_metallic(
                m_textures[material_data.roughness_metallic_texture + texture_offset].get());
        }

        if (material_data.emissive_texture != -1)
        {
            model_material->set_emissive(
                m_textures[material_data.emissive_texture + texture_offset].get());
        }

        if (material_data.normal_texture != -1)
        {
            model_material->set_normal(
                m_textures[material_data.normal_texture + texture_offset].get());
        }

        m_materials.push_back(std::move(model_material));
    }

    entity root = world.create();
    world.add_component<transform_component, scene_component>(root);

    std::vector<entity> entities;

    for (const auto& node_data : scene_data.nodes)
    {
        entity entity = world.create();
        world.add_component<transform_component, parent_component, scene_component>(entity);

        auto& transform = world.get_component<transform_component>(entity);
        transform.set_position(node_data.position);
        transform.set_rotation(node_data.rotation);
        transform.set_scale(node_data.scale);

        entities.push_back(entity);
    }

    for (std::size_t i = 0; i < scene_data.nodes.size(); ++i)
    {
        const auto& node_data = scene_data.nodes[i];
        auto entity = entities[i];

        if (node_data.mesh != -1)
        {
            world.add_component<mesh_component>(entity);

            const auto& mesh_data = scene_data.meshes[node_data.mesh];

            auto& entity_mesh = world.get_component<mesh_component>(entity);
            entity_mesh.geometry = m_geometries[mesh_data.geometry + geometry_offset].get();
            entity_mesh.flags |= options & LOAD_OPTION_DYNAMIC_MESH ? 0 : MESH_STATIC;
            entity_mesh.materials.resize(entity_mesh.geometry->get_section_count());

            for (std::size_t j = 0; j < entity_mesh.materials.size(); ++j)
            {
                std::size_t material_index = mesh_data.materials[j] == 0xFFFFFFFF ?
                                                 0 :
                                                 mesh_data.materials[j] + material_offset;

                entity_mesh.materials[j] = m_materials[material_index].get();
            }
        }

        if (node_data.parent != -1)
        {
            world.get_component<parent_component>(entity).parent = entities[node_data.parent];
        }
        else
        {
            world.get_component<parent_component>(entity).parent = root;
        }
    }

    return root;
}

std::vector<entity> sample_system::load_models(const dictionary& config)
{
    auto& world = get_world();

    std::vector<entity> entities;

    load_options default_options = LOAD_OPTION_NONE;

    if (config.contains("default_settings"))
    {
        default_options = get_load_options(config["default_settings"], default_options);
    }

    if (config.contains("models") && config["models"].is_array())
    {
        for (const auto& model : config["models"])
        {
            if (!model.contains("path"))
            {
                log::warn("Skip model without path.");
                continue;
            }

            std::string model_path = model["path"].get<std::string>();

            load_options options = get_load_options(model, default_options);

            entity root = load_model(model_path, options);

            if (root == INVALID_ENTITY)
            {
                log::warn("Failed to load model: {}", model_path);
                continue;
            }

            auto& transform = world.get_component<transform_component>(root);
            transform.set_position(get_vec3(model, "position", vec3f{0.0f, 0.0f, 0.0f}));
            transform.set_rotation(get_model_rotation(model));
            transform.set_scale(get_model_scale(model));

            entities.push_back(root);
        }
    }

    return entities;
}

void sample_system::imgui_profiling(rdg_profiling* profiling)
{
    if (profiling == nullptr)
    {
        return;
    }

    if (ImGui::Begin("GPU Profiler"))
    {
        const auto& nodes = profiling->get_nodes();

        if (nodes.empty())
        {
            ImGui::TextDisabled("No profiling data yet.");
        }
        else if (
            ImGui::BeginTable(
                "ProfilerTable",
                3,
                ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable |
                    ImGuiTableFlags_Sortable))
        {
            ImGui::TableSetupColumn("Pass", ImGuiTableColumnFlags_NoHide);
            ImGui::TableSetupColumn("Time (ms)");
            ImGui::TableSetupColumn("Frame %");

            ImGui::TableHeadersRow();

            imgui_profiling_event(nodes, 0, nodes[0].time_ms, "");

            ImGui::EndTable();
        }
    }
    ImGui::End();
}

void sample_system::initialize_render()
{
    m_swapchain = render_device::instance().create_swapchain({
        .flags = RHI_TEXTURE_TRANSFER_DST | RHI_TEXTURE_RENDER_TARGET,
        .window_handle = get_system<window_system>().get_handle(),
    });

    auto default_material = std::make_unique<pbr_material>();
    default_material->set_cull_mode(RHI_CULL_MODE_NONE);
    default_material->set_albedo({1.0f, 1.0f, 1.0f});
    default_material->set_roughness(0.8f);
    default_material->set_metallic(0.2f);
    m_materials.push_back(std::move(default_material));
}

void sample_system::initialize_scene(std::string_view skybox_path)
{
    auto& world = get_world();

    m_sky = world.create();
    world.add_component<transform_component, light_component, scene_component>(m_sky);

    if (!skybox_path.empty())
    {
        world.add_component<skybox_component>(m_sky);
        auto& skybox = world.get_component<skybox_component>(m_sky);

        texture_data texture_data = {
            .format = RHI_FORMAT_R32G32B32A32_FLOAT,
        };
        texture_tool::load(skybox_path, texture_data);

        skybox.texture = texture_loader::load("Skybox", texture_data);
    }
    else
    {
        world.add_component<atmosphere_component>(m_sky);
    }

    auto& light_transform = world.get_component<transform_component>(m_sky);
    light_transform.set_rotation(
        quaternion::from_euler(vec3f{math::to_radians(145.0f), math::to_radians(145.0f), 0.0f}));

    auto& main_light = world.get_component<light_component>(m_sky);
    main_light.type = LIGHT_DIRECTIONAL;
    main_light.color = 10.0f;
    main_light.cast_shadow = true;

    m_camera = world.create();
    world.add_component<
        transform_component,
        camera_component,
        first_person_control_component,
        scene_component>(m_camera);

    auto& camera_transform = world.get_component<transform_component>(m_camera);
    camera_transform.set_position({0.0f, 0.0f, -10.0f});

    auto& main_camera = world.get_component<camera_component>(m_camera);
    main_camera.renderer = std::make_unique<imgui_renderer<deferred_renderer>>();
    main_camera.render_target = m_swapchain.get();
    main_camera.background =
        skybox_path.empty() ? BACKGROUND_TYPE_ATMOSPHERE : BACKGROUND_TYPE_SKYBOX;
}
} // namespace violet
