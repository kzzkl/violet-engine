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
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <imgui.h>
#include <span>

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

ImVec4 get_fps_color(float fps) noexcept
{
    if (fps >= 60.0f)
    {
        return ImVec4(0.35f, 0.88f, 0.52f, 1.0f);
    }

    if (fps >= 30.0f)
    {
        return ImVec4(0.96f, 0.76f, 0.28f, 1.0f);
    }

    return ImVec4(0.95f, 0.36f, 0.36f, 1.0f);
}

ImU32 get_fps_fill_color(float fps) noexcept
{
    if (fps >= 60.0f)
    {
        return IM_COL32(72, 210, 128, 52);
    }

    if (fps >= 30.0f)
    {
        return IM_COL32(242, 188, 66, 68);
    }

    return IM_COL32(238, 84, 84, 88);
}

ImU32 get_fps_dot_color(float fps) noexcept
{
    if (fps >= 60.0f)
    {
        return IM_COL32(90, 224, 132, 255);
    }

    if (fps >= 30.0f)
    {
        return IM_COL32(245, 194, 71, 255);
    }

    return IM_COL32(242, 92, 92, 255);
}

float choose_nice_fps_ceiling(float peak_fps) noexcept
{
    static constexpr std::array<float, 11> tiers = {
        60.0f,
        90.0f,
        120.0f,
        144.0f,
        180.0f,
        240.0f,
        300.0f,
        360.0f,
        480.0f,
        600.0f,
        1000.0f,
    };

    const float target = peak_fps * 1.12f;
    for (float tier : tiers)
    {
        if (target <= tier)
        {
            return tier;
        }
    }

    return std::ceil(target / 250.0f) * 250.0f;
}

float choose_nice_frame_time_ceiling(float peak_ms) noexcept
{
    static constexpr std::array<float, 10> tiers = {
        10.0f,
        20.0f,
        35.0f,
        50.0f,
        75.0f,
        100.0f,
        150.0f,
        200.0f,
        300.0f,
        500.0f,
    };

    const float target = peak_ms * 1.12f;
    for (float tier : tiers)
    {
        if (target <= tier)
        {
            return tier;
        }
    }

    return std::ceil(target / 100.0f) * 100.0f;
}

void set_hover_tooltip(const char* text)
{
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("%s", text);
    }
}

void draw_frame_history_graph(
    const char* id,
    const char* title,
    std::span<const float> history_ms,
    std::size_t slot_capacity,
    bool is_fps_mode,
    float avg_value,
    float low_1_percent_value,
    float graph_height)
{
    static constexpr std::size_t max_graph_samples = 160;
    const std::size_t clamped_capacity =
        std::clamp<std::size_t>(slot_capacity, 2, max_graph_samples);
    const std::size_t sample_count = std::min(history_ms.size(), clamped_capacity);

    float peak_value = std::max(avg_value, low_1_percent_value);
    for (std::size_t i = 0; i < sample_count; ++i)
    {
        const float ms = history_ms[i];
        const float value = is_fps_mode ? (ms > 0.0f ? 1000.0f / ms : 0.0f) : ms;
        peak_value = std::max(peak_value, value);
    }

    const float max_scale = is_fps_mode ? choose_nice_fps_ceiling(peak_value) :
                                          choose_nice_frame_time_ceiling(peak_value);

    ImGui::TextUnformatted(title);
    const std::string scale_text = is_fps_mode ? std::format("0 - {:.0f} FPS", max_scale) :
                                                 std::format("0 - {:.0f} ms", max_scale);
    const float scale_width = ImGui::CalcTextSize(scale_text.c_str()).x;
    const float min_right_x =
        ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + ImGui::GetStyle().ItemSpacing.x;
    const float right_x = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - scale_width;
    if (right_x >= min_right_x)
    {
        ImGui::SameLine(right_x);
        ImGui::TextDisabled("%s", scale_text.c_str());
    }

    const float plot_width = std::max(ImGui::GetContentRegionAvail().x, 120.0f);
    ImGui::InvisibleButton(id, ImVec2(plot_width, graph_height));

    const ImVec2 canvas_min = ImGui::GetItemRectMin();
    const ImVec2 canvas_max = ImGui::GetItemRectMax();
    const float inner_top = canvas_min.y + 3.0f;
    const float inner_bottom = canvas_max.y - 3.0f;
    const float inner_height = std::max(inner_bottom - inner_top, 1.0f);

    auto value_to_y = [&](float value) -> float
    {
        const float normalized = std::clamp(value / max_scale, 0.0f, 1.0f);
        return inner_bottom - (normalized * inner_height);
    };

    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    draw_list->AddRectFilled(canvas_min, canvas_max, IM_COL32(18, 20, 26, 232), 3.0f);

    // Subtle horizontal grid lines (25%, 50%, 75%) and axis labels.
    const float font_size = ImGui::GetFontSize();
    const ImU32 grid_color = IM_COL32(255, 255, 255, 24);
    const ImU32 axis_label_color = IM_COL32(170, 178, 194, 170);

    for (int step = 1; step <= 3; ++step)
    {
        const float fraction = static_cast<float>(step) * 0.25f;
        const float tick_value = max_scale * fraction;
        const float y = value_to_y(tick_value);
        draw_list->AddLine(
            ImVec2(canvas_min.x + 1.0f, y),
            ImVec2(canvas_max.x - 1.0f, y),
            grid_color);

        const std::string label =
            is_fps_mode ? std::format("{:.0f}", tick_value) : std::format("{:.0f}ms", tick_value);
        const float label_y = std::clamp(
            y - (font_size * 0.5f),
            canvas_min.y + 2.0f,
            canvas_max.y - font_size - 2.0f);
        draw_list->AddText(ImVec2(canvas_min.x + 5.0f, label_y), axis_label_color, label.c_str());
    }

    // Target frame-time budget guides (120 / 60 / 30 FPS) when visible in Frame Time mode.
    if (!is_fps_mode)
    {
        static constexpr std::array<float, 3> budget_ms = {
            8.333f,
            16.667f,
            33.333f,
        };

        for (float ms : budget_ms)
        {
            if (ms > max_scale * 0.12f && ms < max_scale * 0.92f)
            {
                const float y = value_to_y(ms);
                draw_list->AddLine(
                    ImVec2(canvas_min.x + 1.0f, y),
                    ImVec2(canvas_max.x - 1.0f, y),
                    IM_COL32(150, 175, 210, 52));
            }
        }
    }

    // Plot curve and filled area anchored to the right edge (newest on right).
    const float slot_step = plot_width / static_cast<float>(clamped_capacity - 1);
    const std::size_t first_slot = clamped_capacity - sample_count;

    std::array<ImVec2, max_graph_samples> points{};
    std::array<float, max_graph_samples> sample_fps{};

    for (std::size_t i = 0; i < sample_count; ++i)
    {
        const float ms = history_ms[i];
        const float fps = ms > 0.0f ? 1000.0f / ms : 0.0f;
        const float value = is_fps_mode ? fps : ms;
        const float x = canvas_min.x + (static_cast<float>(first_slot + i) * slot_step);

        points[i] = ImVec2(x, value_to_y(value));
        sample_fps[i] = fps;
    }

    if (sample_count >= 2)
    {
        // Disable fill AA on adjacent translucent strips to avoid vertical seam artifacts and cut
        // vertex cost.
        const ImDrawListFlags previous_flags = draw_list->Flags;
        draw_list->Flags &= ~ImDrawListFlags_AntiAliasedFill;

        for (std::size_t i = 0; i + 1 < sample_count; ++i)
        {
            const float segment_fps = std::min(sample_fps[i], sample_fps[i + 1]);
            draw_list->AddQuadFilled(
                points[i],
                points[i + 1],
                ImVec2(points[i + 1].x, inner_bottom),
                ImVec2(points[i].x, inner_bottom),
                get_fps_fill_color(segment_fps));
        }

        draw_list->Flags = previous_flags;

        const ImU32 line_color =
            is_fps_mode ? IM_COL32(104, 232, 168, 255) : IM_COL32(250, 202, 102, 255);
        draw_list->AddPolyline(
            points.data(),
            static_cast<int>(sample_count),
            line_color,
            ImDrawFlags_None,
            1.75f);
    }
    else if (sample_count == 1)
    {
        draw_list->AddCircleFilled(points[0], 3.0f, get_fps_dot_color(sample_fps[0]));
    }

    // Avg and 1% Low horizontal reference lines + non-overlapping right-aligned labels.
    if (sample_count > 0 && avg_value > 0.0f)
    {
        const ImU32 avg_line_color = IM_COL32(86, 196, 255, 175);
        const ImU32 low_line_color = IM_COL32(255, 160, 64, 175);
        const ImU32 avg_text_color = IM_COL32(126, 214, 255, 240);
        const ImU32 low_text_color = IM_COL32(255, 182, 96, 240);

        const float avg_y = value_to_y(avg_value);
        const float low_y = value_to_y(low_1_percent_value);

        draw_list->AddLine(
            ImVec2(canvas_min.x + 1.0f, avg_y),
            ImVec2(canvas_max.x - 1.0f, avg_y),
            avg_line_color,
            1.0f);
        draw_list->AddLine(
            ImVec2(canvas_min.x + 1.0f, low_y),
            ImVec2(canvas_max.x - 1.0f, low_y),
            low_line_color,
            1.0f);

        const std::string avg_label = is_fps_mode ? std::format("Avg {:.1f}", avg_value) :
                                                    std::format("Avg {:.1f}ms", avg_value);
        const std::string low_label = is_fps_mode ?
                                          std::format("1%L {:.1f}", low_1_percent_value) :
                                          std::format("1%L {:.1f}ms", low_1_percent_value);

        const float min_label_y = canvas_min.y + 2.0f;
        const float max_label_y = canvas_max.y - font_size - 2.0f;

        float avg_label_y = std::clamp(avg_y - (font_size * 0.5f), min_label_y, max_label_y);
        float low_label_y = std::clamp(low_y - (font_size * 0.5f), min_label_y, max_label_y);

        if (std::abs(low_label_y - avg_label_y) < font_size + 1.0f)
        {
            if (low_y >= avg_y)
            {
                low_label_y = std::min(max_label_y, avg_label_y + font_size + 1.0f);
                if (low_label_y - avg_label_y < font_size + 1.0f)
                {
                    avg_label_y = std::max(min_label_y, low_label_y - font_size - 1.0f);
                }
            }
            else
            {
                low_label_y = std::max(min_label_y, avg_label_y - font_size - 1.0f);
                if (avg_label_y - low_label_y < font_size + 1.0f)
                {
                    avg_label_y = std::min(max_label_y, low_label_y + font_size + 1.0f);
                }
            }
        }

        const ImVec2 avg_text_size = ImGui::CalcTextSize(avg_label.c_str());
        const ImVec2 low_text_size = ImGui::CalcTextSize(low_label.c_str());

        draw_list->AddText(
            ImVec2(canvas_max.x - avg_text_size.x - 5.0f, avg_label_y),
            avg_text_color,
            avg_label.c_str());
        draw_list->AddText(
            ImVec2(canvas_max.x - low_text_size.x - 5.0f, low_label_y),
            low_text_color,
            low_label.c_str());
    }

    // Interactive hover inspection.
    if (ImGui::IsItemHovered() && sample_count > 0)
    {
        const float mouse_x =
            std::clamp(ImGui::GetIO().MousePos.x - canvas_min.x, 0.0f, plot_width);
        const int hovered_slot = static_cast<int>(std::lround(mouse_x / slot_step));
        const int hovered_index = hovered_slot - static_cast<int>(first_slot);

        if (hovered_index >= 0 && hovered_index < static_cast<int>(sample_count))
        {
            const std::size_t idx = static_cast<std::size_t>(hovered_index);
            const ImVec2 pt = points[idx];
            const float ms = history_ms[idx];
            const float fps = sample_fps[idx];
            const std::size_t frames_ago = sample_count - 1 - idx;

            draw_list->AddLine(
                ImVec2(pt.x, canvas_min.y + 1.0f),
                ImVec2(pt.x, canvas_max.y - 1.0f),
                IM_COL32(255, 255, 255, 130),
                1.0f);
            draw_list->AddCircleFilled(pt, 4.5f, IM_COL32(255, 255, 255, 230));
            draw_list->AddCircleFilled(pt, 3.0f, get_fps_dot_color(fps));

            ImGui::BeginTooltip();
            if (frames_ago == 0)
            {
                ImGui::TextDisabled("Latest frame");
            }
            else
            {
                ImGui::TextDisabled("-%zu frames", frames_ago);
            }
            ImGui::TextColored(get_fps_color(fps), "FPS: %.1f", fps);
            ImGui::Text("Frame Time: %.2f ms", ms);
            ImGui::EndTooltip();
        }
    }

    draw_list->AddRect(canvas_min, canvas_max, IM_COL32(82, 90, 108, 190), 3.0f);
}
} // namespace

sample_system::sample_system(std::string_view name)
    : system(name)
{
}

void sample_system::install_required(application& app)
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
                update_frame_stats();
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

void sample_system::reset_frame_stats()
{
    m_frame_stats.reset();
    m_skip_frame_stats_samples = 1;
}

void sample_system::update_frame_stats()
{
    if (m_skip_frame_stats_samples > 0)
    {
        --m_skip_frame_stats_samples;
        return;
    }

    const auto frame_delta_ns =
        get_timer().get_delta<std::chrono::nanoseconds>(timer::PRE_FRAME_START, timer::FRAME_START);
    const double frame_time_ms = static_cast<double>(frame_delta_ns.count()) * 1e-6;
    m_frame_stats.push_frame(frame_time_ms);
}

void sample_system::imgui_frame_stats(bool* open)
{
    if (open != nullptr && !(*open))
    {
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();
    constexpr float default_width = 420.0f;
    const float default_x = std::max(16.0f, io.DisplaySize.x - default_width - 16.0f);
    ImGui::SetNextWindowPos(ImVec2(default_x, 16.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(default_width, 0.0f), ImGuiCond_FirstUseEver);

    if (!ImGui::Begin("Frame Rate", open))
    {
        ImGui::End();
        return;
    }

    const auto& snapshot = m_frame_stats.get_snapshot();
    const bool has_data = snapshot.sample_count > 0;

    // Headline live FPS / frame time and sample metadata.
    if (has_data)
    {
        ImGui::TextColored(get_fps_color(snapshot.fps), "%.1f FPS", snapshot.fps);
        ImGui::SameLine();
        ImGui::TextDisabled("(%.2f ms)", snapshot.frame_time_ms);

        const std::string meta = m_frame_stats.is_paused() ?
                                     std::format("PAUSED | {} frames", snapshot.sample_count) :
                                     std::format(
                                         "{} frames ({:.1f}s)",
                                         snapshot.sample_count,
                                         snapshot.window_duration_seconds);
        const float meta_width = ImGui::CalcTextSize(meta.c_str()).x;
        const float min_meta_x =
            ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + ImGui::GetStyle().ItemSpacing.x;
        const float meta_x = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - meta_width;
        if (meta_x >= min_meta_x)
        {
            ImGui::SameLine(meta_x);
            if (m_frame_stats.is_paused())
            {
                ImGui::TextColored(ImVec4(0.96f, 0.76f, 0.28f, 1.0f), "%s", meta.c_str());
            }
            else
            {
                ImGui::TextDisabled("%s", meta.c_str());
            }
        }
    }
    else
    {
        ImGui::TextDisabled("Collecting frame data...");
    }

    // Controls row: Graph Mode, Stats Window, Pause, Reset.
    {
        const char* graph_mode_items[] = {"FPS", "Frame Time", "Both"};
        int graph_mode = static_cast<int>(m_frame_stats_graph_mode);
        ImGui::SetNextItemWidth(105.0f);
        if (ImGui::Combo(
                "##GraphMode",
                &graph_mode,
                graph_mode_items,
                IM_ARRAYSIZE(graph_mode_items)))
        {
            m_frame_stats_graph_mode = static_cast<frame_stats_graph_mode>(graph_mode);
        }
        set_hover_tooltip("Select displayed history graph (FPS, Frame Time ms, or Both).");

        ImGui::SameLine();

        static constexpr std::array<double, 4> window_options = {2.0, 5.0, 10.0, 30.0};
        static constexpr std::array<const char*, 4> window_labels = {"2s", "5s", "10s", "30s"};
        int window_index = 2;
        const double current_window = m_frame_stats.get_stats_window_seconds();
        for (std::size_t i = 0; i < window_options.size(); ++i)
        {
            if (std::abs(current_window - window_options[i]) < 0.25)
            {
                window_index = static_cast<int>(i);
                break;
            }
        }

        ImGui::SetNextItemWidth(64.0f);
        if (ImGui::Combo(
                "##StatsWindow",
                &window_index,
                window_labels.data(),
                static_cast<int>(window_labels.size())))
        {
            m_frame_stats.set_stats_window_seconds(
                window_options[static_cast<std::size_t>(window_index)]);
        }
        set_hover_tooltip("Rolling time window for Avg, 1% Low, 0.1% Low, Min, and Max.");

        ImGui::SameLine();
        if (ImGui::Button(m_frame_stats.is_paused() ? "Resume" : "Pause"))
        {
            m_frame_stats.set_paused(!m_frame_stats.is_paused());
        }

        ImGui::SameLine();
        if (ImGui::Button("Reset"))
        {
            m_frame_stats.reset();
        }
    }

    ImGui::Separator();

    // Summary metrics table.
    if (ImGui::BeginTable(
            "FrameStatsTable",
            3,
            ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH |
                ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableSetupColumn("Metric", ImGuiTableColumnFlags_WidthStretch, 1.1f);
        ImGui::TableSetupColumn("FPS", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Frame Time", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableHeadersRow();

        auto draw_row = [&](const char* label,
                            const char* tooltip,
                            float fps_value,
                            float ms_value,
                            ImVec4 fps_color)
        {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(label);
            set_hover_tooltip(tooltip);

            ImGui::TableNextColumn();
            if (has_data)
            {
                ImGui::TextColored(fps_color, "%.1f", fps_value);
            }
            else
            {
                ImGui::TextDisabled("--");
            }

            ImGui::TableNextColumn();
            if (has_data)
            {
                ImGui::Text("%.2f ms", ms_value);
            }
            else
            {
                ImGui::TextDisabled("--");
            }
        };

        draw_row(
            "Current (1s)",
            "Harmonic average FPS over the last 1.0 second (frame_count / elapsed_time).",
            snapshot.fps,
            snapshot.frame_time_ms,
            get_fps_color(snapshot.fps));

        draw_row(
            "Average",
            "Harmonic average FPS and mean frame time across the selected statistical window.",
            snapshot.avg_fps,
            snapshot.avg_frame_time_ms,
            ImVec4(0.49f, 0.84f, 1.0f, 1.0f));

        draw_row(
            "1% Low",
            "Average FPS / frame time of the slowest 1% frames in the statistical window.",
            snapshot.low_1_percent_fps,
            snapshot.low_1_percent_frame_time_ms,
            ImVec4(1.0f, 0.71f, 0.38f, 1.0f));

        draw_row(
            "0.1% Low",
            "Average FPS / frame time of the slowest 0.1% frames in the window (highlights hitches).",
            snapshot.low_0_1_percent_fps,
            snapshot.low_0_1_percent_frame_time_ms,
            get_fps_color(snapshot.low_0_1_percent_fps));

        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted("Min / Max");
        set_hover_tooltip(
            "Slowest and fastest single frame recorded within the statistical window.");

        ImGui::TableNextColumn();
        if (has_data)
        {
            ImGui::Text("%.1f / %.1f", snapshot.min_fps, snapshot.max_fps);
        }
        else
        {
            ImGui::TextDisabled("--");
        }

        ImGui::TableNextColumn();
        if (has_data)
        {
            ImGui::Text("%.2f / %.2f ms", snapshot.min_frame_time_ms, snapshot.max_frame_time_ms);
        }
        else
        {
            ImGui::TextDisabled("--");
        }

        ImGui::EndTable();
    }

    ImGui::Spacing();

    // Rolling history graphs.
    static constexpr std::size_t graph_sample_capacity = 160;
    std::array<float, graph_sample_capacity> history_ms{};
    const std::size_t history_count = m_frame_stats.copy_recent_frame_times(history_ms);
    const std::span<const float> history_span(history_ms.data(), history_count);

    const float graph_height =
        m_frame_stats_graph_mode == frame_stats_graph_mode::BOTH ? 108.0f : 152.0f;

    if (m_frame_stats_graph_mode == frame_stats_graph_mode::FPS ||
        m_frame_stats_graph_mode == frame_stats_graph_mode::BOTH)
    {
        draw_frame_history_graph(
            "##FPSHistoryGraph",
            "FPS History",
            history_span,
            graph_sample_capacity,
            true,
            snapshot.avg_fps,
            snapshot.low_1_percent_fps,
            graph_height);
    }

    if (m_frame_stats_graph_mode == frame_stats_graph_mode::BOTH)
    {
        ImGui::Spacing();
    }

    if (m_frame_stats_graph_mode == frame_stats_graph_mode::FRAME_TIME ||
        m_frame_stats_graph_mode == frame_stats_graph_mode::BOTH)
    {
        draw_frame_history_graph(
            "##FrameTimeHistoryGraph",
            "Frame Time History",
            history_span,
            graph_sample_capacity,
            false,
            snapshot.avg_frame_time_ms,
            snapshot.low_1_percent_frame_time_ms,
            graph_height);
    }

    ImGui::End();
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
