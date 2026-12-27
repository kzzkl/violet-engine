#include "components/camera_component.hpp"
#include "components/mesh_component.hpp"
#include "components/scene_component.hpp"
#include "components/transform_component.hpp"
#include "graphics/geometries/plane_geometry.hpp"
#include "graphics/geometries/sphere_geometry.hpp"
#include "graphics/materials/pbr_material.hpp"
#include "graphics/materials/unlit_material.hpp"
#include "graphics/renderers/deferred_renderer.hpp"
#include "sample/mesh_loader.hpp"
#include "sample/sample_system.hpp"
#include "tools/geometry_tool.hpp"
#include <algorithm>
#include <array>
#include <imgui.h>
#include <numeric>

namespace violet
{
namespace
{
class mesh_simplifier_demo : public sample_system
{
public:
    mesh_simplifier_demo()
        : sample_system("mesh_simplifier_demo")
    {
    }

    bool initialize(const dictionary& config) override
    {
        if (!sample_system::initialize(config))
        {
            return false;
        }

        auto& world = get_world();
        auto& main_camera = world.get_component<camera_component>(get_camera());
        if (auto* renderer = dynamic_cast<deferred_renderer*>(main_camera.renderer.get()))
        {
            renderer->set_visibility_rendering_enabled(false);
        }

        std::string model_path = config.contains("model") ? config["model"].get<std::string>() : "";
        initialize_scene(model_path);

        return true;
    }

private:
    struct retired_geometry
    {
        std::unique_ptr<geometry> resource;
        std::uint32_t frames_remaining{0};
    };

    static std::uint32_t count_triangles(const geometry& geom)
    {
        std::uint32_t index_count = 0;
        for (const auto& section : geom.get_sections())
        {
            index_count += section.index_count;
        }

        return index_count / 3;
    }

    static std::unique_ptr<geometry> create_geometry_copy(const geometry& source)
    {
        geometry_builder builder;
        builder.set_positions(source.get_positions())
            .set_indexes(source.get_indexes())
            .reserve_sections(source.get_section_count());

        if (source.has_attribute(GEOMETRY_ATTRIBUTE_NORMAL))
        {
            builder.set_normals(source.get_normals());
        }

        if (source.has_attribute(GEOMETRY_ATTRIBUTE_TANGENT))
        {
            builder.set_tangents(source.get_tangents());
        }

        if (source.has_attribute(GEOMETRY_ATTRIBUTE_UV))
        {
            builder.set_uvs(source.get_uvs());
        }

        for (const auto& section : source.get_sections())
        {
            builder.add_section({
                .vertex_offset = section.vertex_offset,
                .index_offset = section.index_offset,
                .index_count = section.index_count,
                .bounding_box = section.bounding_box,
                .bounding_sphere = section.bounding_sphere,
            });
        }

        auto copy = std::make_unique<geometry>();
        copy->initialize(builder);

        return copy;
    }

    static std::unique_ptr<geometry> create_edge_geometry(std::span<const vec3f> edge_vertices)
    {
        static constexpr std::array<vec3f, 2> dummy_positions = {
            vec3f{0.0f, 0.0f, 0.0f},
            vec3f{0.0f, 0.0f, 0.0f},
        };

        std::span<const vec3f> positions =
            edge_vertices.empty() ? std::span<const vec3f>(dummy_positions) : edge_vertices;

        std::vector<vec3f> normals(positions.size(), vec3f{0.0f, 1.0f, 0.0f});
        std::vector<std::uint32_t> indexes(positions.size());
        std::iota(indexes.begin(), indexes.end(), 0);

        geometry_builder builder;
        builder.set_positions(positions).set_normals(normals).set_indexes(indexes).add_section({
            .index_count = static_cast<std::uint32_t>(indexes.size()),
        });

        auto edge_geometry = std::make_unique<geometry>();
        edge_geometry->initialize(builder);

        return edge_geometry;
    }

    void retire_geometry(std::unique_ptr<geometry>&& resource)
    {
        if (resource == nullptr)
        {
            return;
        }

        m_retired_geometries.push_back({
            .resource = std::move(resource),
            .frames_remaining = render_device::instance().get_frame_resource_count() + 1,
        });
    }

    void cleanup_retired_geometries()
    {
        std::erase_if(
            m_retired_geometries,
            [](retired_geometry& item)
            {
                if (item.frames_remaining > 0)
                {
                    --item.frames_remaining;
                }

                return item.frames_remaining == 0;
            });
    }

    void initialize_scene(std::string_view model_path)
    {
        auto& world = get_world();

        // Model.
        m_line_material = std::make_unique<unlit_material>();
        m_line_material->set_cull_mode(RHI_CULL_MODE_NONE);
        m_line_material->set_polygon_mode(RHI_POLYGON_MODE_LINE);
        m_line_material->set_primitive_topology(RHI_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);

        m_default_material = std::make_unique<pbr_material>();

        if (!model_path.empty())
        {
            mesh_loader loader;
            mesh_loader::scene_data scene_data;
            if (loader.load(model_path, scene_data) && !scene_data.geometries.empty())
            {
                const auto& geometry_data = scene_data.geometries[0];

                geometry_builder builder;
                builder.set_positions(geometry_data.positions)
                    .set_indexes(geometry_data.indexes)
                    .reserve_sections(geometry_data.sections.size());

                if (!geometry_data.normals.empty())
                {
                    builder.set_normals(geometry_data.normals);
                }

                if (!geometry_data.tangents.empty())
                {
                    builder.set_tangents(geometry_data.tangents);
                }

                if (!geometry_data.uvs.empty())
                {
                    builder.set_uvs(geometry_data.uvs);
                }

                for (const auto& section : geometry_data.sections)
                {
                    builder.add_section({
                        .vertex_offset = section.vertex_offset,
                        .index_offset = section.index_offset,
                        .index_count = section.index_count,
                        .bounding_box = section.bounding_box,
                        .bounding_sphere = section.bounding_sphere,
                    });
                }

                m_original_geometry = std::make_unique<geometry>();
                m_original_geometry->initialize(builder);

                std::size_t texture_offset = m_textures.size();
                for (const auto& texture_data : scene_data.textures)
                {
                    m_textures.push_back(
                        std::make_unique<texture_2d>("Scene Texture", texture_data));
                }

                for (const auto& material_data : scene_data.materials)
                {
                    auto material = std::make_unique<pbr_material>();
                    material->set_cull_mode(material_data.cull_mode);
                    material->set_opacity_cutoff(material_data.opacity_cutoff);
                    material->set_albedo(material_data.albedo);
                    material->set_roughness(material_data.roughness);
                    material->set_metallic(material_data.metallic);
                    material->set_emissive(material_data.emissive);

                    if (material_data.albedo_texture != -1)
                    {
                        material->set_albedo(
                            m_textures[material_data.albedo_texture + texture_offset].get());
                    }

                    if (material_data.roughness_metallic_texture != -1)
                    {
                        material->set_roughness_metallic(
                            m_textures[material_data.roughness_metallic_texture + texture_offset]
                                .get());
                    }

                    if (material_data.emissive_texture != -1)
                    {
                        material->set_emissive(
                            m_textures[material_data.emissive_texture + texture_offset].get());
                    }

                    if (material_data.normal_texture != -1)
                    {
                        material->set_normal(
                            m_textures[material_data.normal_texture + texture_offset].get());
                    }

                    m_materials.push_back(std::move(material));
                }

                m_model_materials.resize(
                    m_original_geometry->get_section_count(),
                    m_default_material.get());

                auto mesh_iter = std::ranges::find_if(
                    scene_data.meshes,
                    [](const mesh_loader::mesh_data& mesh_data)
                    {
                        return mesh_data.geometry == 0;
                    });

                if (mesh_iter != scene_data.meshes.end())
                {
                    for (std::size_t i = 0; i < m_model_materials.size(); ++i)
                    {
                        if (i < mesh_iter->materials.size() &&
                            mesh_iter->materials[i] < m_materials.size())
                        {
                            m_model_materials[i] = m_materials[mesh_iter->materials[i]].get();
                        }
                    }
                }
                else if (!m_materials.empty())
                {
                    std::ranges::fill(m_model_materials, m_materials[0].get());
                }
            }
            else
            {
                m_original_geometry = std::make_unique<sphere_geometry>(0.5f);
                m_model_materials.assign(
                    m_original_geometry->get_section_count(),
                    m_default_material.get());
            }
        }
        else
        {
            // m_original_geometry = std::make_unique<sphere_geometry>(0.5f, 32, 16);
            // m_original_geometry = std::make_unique<box_geometry>(0.5f, 0.5f, 0.5f, 3, 3, 3);
            m_original_geometry = std::make_unique<plane_geometry>(1.0f, 1.0f, 2, 2);
            m_model_materials.assign(
                m_original_geometry->get_section_count(),
                m_default_material.get());
        }

        m_original_triangle_count = count_triangles(*m_original_geometry);
        m_simplified_triangle_count = m_original_triangle_count;

        m_simplified_geometry = create_geometry_copy(*m_original_geometry);

        m_model = world.create();
        world.add_component<transform_component, mesh_component, scene_component>(m_model);

        auto& mesh = world.get_component<mesh_component>(m_model);
        mesh.geometry = m_original_geometry.get();
        mesh.materials = m_model_materials;

        m_edge_material = std::make_unique<unlit_material>();
        m_edge_material->set_cull_mode(RHI_CULL_MODE_NONE);
        m_edge_material->set_polygon_mode(RHI_POLYGON_MODE_LINE);
        m_edge_material->set_primitive_topology(RHI_PRIMITIVE_TOPOLOGY_LINE_LIST);
        m_edge_material->set_color({1.0f, 0.0f, 0.0f});

        m_edge_geometry = create_edge_geometry({});

        m_edge_entity = world.create();
        world.add_component<transform_component, mesh_component, scene_component>(m_edge_entity);

        auto& edge_mesh = world.get_component<mesh_component>(m_edge_entity);
        edge_mesh.geometry = m_edge_geometry.get();
        edge_mesh.flags = MESH_SKIP_FRUSTUM_CULL | MESH_SKIP_OCCLUSION_CULL;
        edge_mesh.materials.push_back(m_edge_material.get());
        edge_mesh.visible = false;
    }

    void generate_simplified_geometry()
    {
        auto& world = get_world();

        auto target_triangle_count = static_cast<std::uint32_t>(
            static_cast<float>(m_original_triangle_count) * m_simplify_ratio);

        geometry_tool::simplify_input input = {
            .positions = m_original_geometry->get_positions(),
            .normals = m_original_geometry->has_attribute(GEOMETRY_ATTRIBUTE_NORMAL) ?
                           m_original_geometry->get_normals() :
                           std::span<const vec3f>{},
            .tangents = m_original_geometry->has_attribute(GEOMETRY_ATTRIBUTE_TANGENT) ?
                            m_original_geometry->get_tangents() :
                            std::span<const vec4f>{},
            .uvs = m_original_geometry->has_attribute(GEOMETRY_ATTRIBUTE_UV) ?
                       m_original_geometry->get_uvs() :
                       std::span<const vec2f>{},
            .indexes = m_original_geometry->get_indexes(),
            .target_triangle_count = target_triangle_count,
        };

        input.sections.reserve(m_original_geometry->get_section_count());
        for (const auto& section : m_original_geometry->get_sections())
        {
            input.sections.push_back({
                .vertex_offset = section.vertex_offset,
                .index_offset = section.index_offset,
                .index_count = section.index_count,
            });
        }

        auto output = geometry_tool::simplify(input);
        if (output.positions.empty() || output.indexes.empty())
        {
            return;
        }

        geometry_builder builder;
        builder.set_positions(output.positions)
            .set_indexes(output.indexes)
            .reserve_sections(output.sections.size());

        if (!output.normals.empty())
        {
            builder.set_normals(output.normals);
        }

        if (!output.tangents.empty())
        {
            builder.set_tangents(output.tangents);
        }

        if (!output.uvs.empty())
        {
            builder.set_uvs(output.uvs);
        }

        for (const auto& section : output.sections)
        {
            builder.add_section({
                .vertex_offset = section.vertex_offset,
                .index_offset = section.index_offset,
                .index_count = section.index_count,
            });
        }

        auto simplified_geometry = std::make_unique<geometry>();
        simplified_geometry->initialize(builder);

        retire_geometry(std::move(m_simplified_geometry));
        m_simplified_geometry = std::move(simplified_geometry);
        m_simplified_triangle_count = count_triangles(*m_simplified_geometry);
        m_simplify_error = output.error;

        m_show_simplified = true;
        auto& mesh = world.get_component<mesh_component>(m_model);
        mesh.geometry = m_simplified_geometry.get();

        auto& edge_mesh = world.get_component<mesh_component>(m_edge_entity);
        if (!output.edge_vertices.empty())
        {
            auto edge_geometry = create_edge_geometry(output.edge_vertices);
            retire_geometry(std::move(m_edge_geometry));
            m_edge_geometry = std::move(edge_geometry);
            edge_mesh.geometry = m_edge_geometry.get();
            edge_mesh.visible = true;
        }
        else
        {
            edge_mesh.visible = false;
        }
    }

    void tick() override
    {
        cleanup_retired_geometries();

        auto& world = get_world();

        ImGui::Begin("Mesh Simplifier");

        ImGui::Text("Original Triangles: %u", m_original_triangle_count);
        ImGui::Text("Simplified Triangles: %u", m_simplified_triangle_count);
        ImGui::Text("Error: %.6f", m_simplify_error);

        if (ImGui::Checkbox("Simplified", &m_show_simplified))
        {
            auto& mesh = world.get_component<mesh_component>(m_model);
            mesh.geometry =
                m_show_simplified ? m_simplified_geometry.get() : m_original_geometry.get();
        }

        ImGui::SliderFloat("Simplify Ratio", &m_simplify_ratio, 0.0f, 1.0f);
        if (ImGui::Button("Simplify"))
        {
            generate_simplified_geometry();
        }

        if (ImGui::Checkbox("Edge", &m_show_edge))
        {
            auto& mesh = world.get_component<mesh_component>(m_model);
            mesh.visible = !m_show_edge;
        }

        if (ImGui::Checkbox("Line", &m_show_line))
        {
            auto& mesh = world.get_component<mesh_component>(m_model);
            if (m_show_line)
            {
                std::ranges::fill(mesh.materials, m_line_material.get());
            }
            else
            {
                mesh.materials = m_model_materials;
            }
        }

        ImGui::End();
    }

    entity m_model;
    entity m_edge_entity;

    std::unique_ptr<pbr_material> m_default_material;
    std::vector<std::unique_ptr<material>> m_materials;
    std::vector<material*> m_model_materials;

    std::unique_ptr<geometry> m_original_geometry;
    std::unique_ptr<geometry> m_simplified_geometry;

    std::unique_ptr<unlit_material> m_edge_material;
    std::unique_ptr<geometry> m_edge_geometry;

    std::unique_ptr<unlit_material> m_line_material;

    std::vector<std::unique_ptr<texture_2d>> m_textures;
    std::vector<retired_geometry> m_retired_geometries;

    std::uint32_t m_original_triangle_count{0};
    std::uint32_t m_simplified_triangle_count{0};
    float m_simplify_error{0.0f};
    float m_simplify_ratio{1.0f};
    bool m_show_simplified{false};
    bool m_show_edge{false};
    bool m_show_line{false};
};
} // namespace
} // namespace violet

int main()
{
    violet::application app("assets/config/mesh-simplifier.json");
    app.install<violet::mesh_simplifier_demo>();
    app.run();

    return 0;
}