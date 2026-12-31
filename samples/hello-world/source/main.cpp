#include "components/atmosphere_component.hpp"
#include "components/camera_component.hpp"
#include "components/first_person_control_component.hpp"
#include "components/light_component.hpp"
#include "components/mesh_component.hpp"
#include "components/scene_component.hpp"
#include "components/transform_component.hpp"
#include "graphics/debug_drawer.hpp"
#include "graphics/extensions/ray_tracing_extension.hpp"
#include "graphics/geometries/box_geometry.hpp"
#include "graphics/materials/pbr_material.hpp"
#include "graphics/materials/unlit_material.hpp"
#include "graphics/renderers/deferred_renderer.hpp"
#include "graphics/renderers/features/atmosphere_feature.hpp"
#include "graphics/renderers/features/bloom_feature.hpp"
#include "graphics/renderers/features/cluster_feature.hpp"
#include "graphics/renderers/features/eye_adaptation_feature.hpp"
#include "graphics/renderers/features/gtao_feature.hpp"
#include "graphics/renderers/features/shadow_feature.hpp"
#include "graphics/renderers/features/ssgi_feature.hpp"
#include "graphics/renderers/features/taa_feature.hpp"
#include "graphics/renderers/features/tone_mapping_feature.hpp"
#include "graphics/renderers/features/vsm_feature.hpp"
#include "graphics/renderers/path_tracing_renderer.hpp"
#include "math/euler.hpp"
#include "sample/imgui_renderer.hpp"
#include "sample/sample_system.hpp"
#include <imgui.h>
#include <string>
#include <vector>

namespace violet
{
namespace
{
template <typename T, typename F>
void copy_shared_feature(renderer& source, renderer& destination, F&& copy)
{
    T* source_feature = source.get_feature<T>();
    T* destination_feature = destination.get_feature<T>();

    if (source_feature == nullptr || destination_feature == nullptr)
    {
        return;
    }

    copy(*source_feature, *destination_feature);

    if (source_feature->is_enable())
    {
        destination_feature->enable();
    }
    else
    {
        destination_feature->disable();
    }
}

void copy_shared_settings(renderer& source, renderer& destination)
{
    copy_shared_feature<atmosphere_feature>(
        source,
        destination,
        [](const atmosphere_feature& source_feature, atmosphere_feature& destination_feature)
        {
            destination_feature.enable_multi_scattering = source_feature.enable_multi_scattering;
            destination_feature.enable_shadow = source_feature.enable_shadow;
            destination_feature.ibl_update_interval = source_feature.ibl_update_interval;
        });

    copy_shared_feature<eye_adaptation_feature>(
        source,
        destination,
        [](const eye_adaptation_feature& source_feature,
           eye_adaptation_feature& destination_feature)
        {
            destination_feature.exposure_bias = source_feature.exposure_bias;
            destination_feature.center_weight = source_feature.center_weight;
            destination_feature.min_ev = source_feature.min_ev;
            destination_feature.max_ev = source_feature.max_ev;
            destination_feature.low_percent = source_feature.low_percent;
            destination_feature.high_percent = source_feature.high_percent;
            destination_feature.min_brightness = source_feature.min_brightness;
            destination_feature.max_brightness = source_feature.max_brightness;
            destination_feature.speed_down = source_feature.speed_down;
            destination_feature.speed_up = source_feature.speed_up;
        });

    copy_shared_feature<bloom_feature>(
        source,
        destination,
        [](const bloom_feature& source_feature, bloom_feature& destination_feature)
        {
            destination_feature.threshold = source_feature.threshold;
            destination_feature.intensity = source_feature.intensity;
            destination_feature.knee = source_feature.knee;
            destination_feature.radius = source_feature.radius;
        });

    copy_shared_feature<tone_mapping_feature>(
        source,
        destination,
        [](const tone_mapping_feature& source_feature, tone_mapping_feature& destination_feature)
        {
            destination_feature.mode = source_feature.mode;
            destination_feature.dithering = source_feature.dithering;
        });
}

void tooltip_if_disabled(bool disabled, const char* message)
{
    if (disabled && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        ImGui::SetTooltip("%s", message);
    }
}

class hello_world : public sample_system
{
public:
    hello_world()
        : sample_system("hello_world")
    {
    }

    bool initialize(const dictionary& config) override
    {
        if (!sample_system::initialize(config))
        {
            return false;
        }

        auto& world = get_world();

        m_roots = load_models(config);

        for (const auto& geometry : get_geometries())
        {
            m_cluster_available |= geometry->is_clustered();
            m_proxy_available |= geometry->get_proxy() != nullptr;
            m_distance_field_available |= geometry->get_sdf() != nullptr;
        }

        const bool ray_tracing_enabled =
            render_device::instance().has_extension<ray_tracing_extension>();

        bool ray_tracing_geometry_available = true;
        if (ray_tracing_enabled)
        {
            for (const auto& geometry : get_geometries())
            {
                if (geometry->get_blas() == nullptr &&
                    (geometry->get_proxy() == nullptr ||
                     geometry->get_proxy()->get_blas() == nullptr))
                {
                    ray_tracing_geometry_available = false;
                    break;
                }
            }
        }

        m_path_tracing_available = ray_tracing_enabled && ray_tracing_geometry_available;
        if (!m_path_tracing_available)
        {
            m_path_tracing_unavailable_reason =
                !ray_tracing_enabled ?
                    "Requires graphics.enable_ray_tracing = true and a ray-tracing capable GPU." :
                    "Clustered geometry requires generated proxies. Enable "
                    "hello_world.default_settings.generate_proxy in hello-world.json.";
        }

        auto& main_camera = world.get_component<camera_component>(get_camera());
        main_camera.renderer = create_renderer(m_renderer_type);

        m_box_geometry =
            std::make_unique<box_geometry>(1.0f, 1.0f, 1.0f, 1, 1, 1, GEOMETRY_FLAG_BLAS);

        m_pbr_material = std::make_unique<pbr_material>();
        m_pbr_material->set_metallic(0.7f);
        m_pbr_material->set_roughness(0.2f);

        m_unlit_material = std::make_unique<unlit_material>();
        m_unlit_material->set_color({1.0f, 1.0f, 1.0f});

        // Plane.
        entity plane = world.create();
        world.add_component<transform_component, mesh_component, scene_component>(plane);

        auto& plane_mesh = world.get_component<mesh_component>(plane);
        plane_mesh.geometry = m_box_geometry.get();
        plane_mesh.flags |= MESH_STATIC;
        plane_mesh.materials.push_back(m_pbr_material.get());

        auto& plane_transform = world.get_component<transform_component>(plane);
        plane_transform.set_position({0.0f, -1.0f, 0.0f});
        plane_transform.set_scale({100.0f, 0.05f, 100.0f});

        // for (std::uint32_t i = 0; i < 1; ++i)
        // {
        //     for (std::uint32_t j = 0; j < 1; ++j)
        //     {
        //         entity box = world.create();
        //         world.add_component<transform_component, mesh_component, scene_component>(box);

        //         auto& box_mesh = world.get_component<mesh_component>(box);
        //         box_mesh.geometry = m_box_geometry.get();
        //         box_mesh.flags |= MESH_STATIC;
        //         box_mesh.sections.push_back({
        //             .material = m_pbr_material.get(),
        //         });

        //         vec3f position = {
        //             static_cast<float>(i) * 2.0f,
        //             2.0f,
        //             static_cast<float>(j) * 2.0f,
        //         };

        //         auto& box_transform = world.get_component<transform_component>(box);
        //         box_transform.set_position(position);
        //     }
        // }

        return true;
    }

private:
    enum class renderer_type
    {
        RASTERIZER,
        PATH_TRACING,
    };

    std::unique_ptr<renderer> create_renderer(renderer_type type)
    {
        std::unique_ptr<renderer> result;

        if (type == renderer_type::PATH_TRACING)
        {
            result = std::make_unique<imgui_renderer<path_tracing_renderer>>();
        }
        else
        {
            result = std::make_unique<imgui_renderer<deferred_renderer>>();
        }

        result->set_profiling(true);
        return result;
    }

    void switch_renderer(camera_component& camera, renderer_type type)
    {
        if (type == m_renderer_type ||
            (type == renderer_type::PATH_TRACING && !m_path_tracing_available))
        {
            return;
        }

        std::unique_ptr<renderer> new_renderer = create_renderer(type);

        if (camera.renderer != nullptr)
        {
            copy_shared_settings(*camera.renderer, *new_renderer);
        }

        camera.renderer = std::move(new_renderer);
        m_renderer_type = type;
        reset_frame_stats();
    }

    void tick() override
    {
        auto& world = get_world();
        auto& main_camera = world.get_component<camera_component>(get_camera());

        ImGui::Begin("Hello World");

        const auto& stats = get_frame_stats().get_snapshot();
        if (stats.sample_count > 0)
        {
            ImGui::Text("FPS: %.1f (%.2f ms)", stats.fps, stats.frame_time_ms);
            ImGui::TextDisabled(
                "Avg: %.1f | 1%% Low: %.1f | 0.1%% Low: %.1f",
                stats.avg_fps,
                stats.low_1_percent_fps,
                stats.low_0_1_percent_fps);
        }
        else
        {
            ImGui::TextDisabled("FPS: --");
        }

        ImGui::Checkbox("Frame Rate Panel", &m_show_frame_stats);

        ImGui::SeparatorText("Renderer");

        const char* renderer_items[] = {
            "Rasterizer (Deferred)",
            "Path Tracing",
        };

        if (ImGui::BeginCombo(
                "Renderer",
                renderer_items[static_cast<std::size_t>(m_renderer_type)]))
        {
            if (ImGui::Selectable(
                    renderer_items[static_cast<std::size_t>(renderer_type::RASTERIZER)],
                    m_renderer_type == renderer_type::RASTERIZER))
            {
                switch_renderer(main_camera, renderer_type::RASTERIZER);
            }

            ImGui::BeginDisabled(!m_path_tracing_available);
            if (ImGui::Selectable(
                    renderer_items[static_cast<std::size_t>(renderer_type::PATH_TRACING)],
                    m_renderer_type == renderer_type::PATH_TRACING))
            {
                switch_renderer(main_camera, renderer_type::PATH_TRACING);
            }
            tooltip_if_disabled(
                !m_path_tracing_available,
                m_path_tracing_unavailable_reason.c_str());
            ImGui::EndDisabled();

            ImGui::EndCombo();
        }

        if (!m_path_tracing_available)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(Path Tracing unavailable)");
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s", m_path_tracing_unavailable_reason.c_str());
            }
        }

        renderer* active_renderer = main_camera.renderer.get();
        auto* raster_renderer = dynamic_cast<deferred_renderer*>(active_renderer);
        auto* path_renderer = dynamic_cast<path_tracing_renderer*>(active_renderer);

        ImGui::SeparatorText("Scene");

        if (ImGui::CollapsingHeader("Transform"))
        {
            static float rotate = 0.0f;
            bool rotate_dirty = ImGui::SliderFloat("Rotate", &rotate, 0.0, 360.0);

            static float translate = 0.0f;
            bool translate_dirty = ImGui::SliderFloat("Translate", &translate, -5.0f, 5.0);

            static vec3f scale = 1.0f;
            bool scale_dirty = ImGui::SliderFloat3("Scale", &scale.x, 1.0f, 10.0f);

            for (entity root : m_roots)
            {
                auto& transform = world.get_component<transform_component>(root);

                if (rotate_dirty)
                {
                    transform.set_rotation(
                        quaternion::from_axis_angle(
                            vec3f{0.0f, 1.0f, 0.0f},
                            math::to_radians(rotate)));
                }

                if (translate_dirty)
                {
                    transform.set_position({translate, 0.0f, 0.0f});
                }

                if (scale_dirty)
                {
                    transform.set_scale(scale);
                }
            }
        }

        if (ImGui::CollapsingHeader("Material"))
        {
            static float metallic = m_pbr_material->get_metallic();
            static float roughness = m_pbr_material->get_roughness();
            static float albedo[] = {1.0f, 1.0f, 1.0f};

            if (ImGui::SliderFloat("Metallic", &metallic, 0.0f, 1.0f))
            {
                m_pbr_material->set_metallic(metallic);
            }

            if (ImGui::SliderFloat("Roughness", &roughness, 0.0f, 1.0f))
            {
                m_pbr_material->set_roughness(roughness);
            }

            if (ImGui::ColorEdit3("Albedo", albedo))
            {
                m_pbr_material->set_albedo({albedo[0], albedo[1], albedo[2]});
            }
        }

        if (ImGui::CollapsingHeader("Geometry"))
        {
            if (!m_proxy_available)
            {
                ImGui::BeginDisabled();
            }

            if (ImGui::Checkbox("Show Proxy", &m_show_proxy))
            {
                world.get_view().write<mesh_component>().each(
                    [&](mesh_component& mesh)
                    {
                        if (m_show_proxy)
                        {
                            if (mesh.geometry->get_proxy() != nullptr)
                            {
                                mesh.geometry = mesh.geometry->get_proxy();
                            }
                        }
                        else
                        {
                            if (mesh.geometry->get_proxy_source() != nullptr)
                            {
                                mesh.geometry = mesh.geometry->get_proxy_source();
                            }
                        }
                    });
            }

            if (!m_proxy_available)
            {
                tooltip_if_disabled(
                    true,
                    "Show Proxy requires proxy geometry. Enable "
                    "hello_world.default_settings.generate_proxy in hello-world.json.");
                ImGui::SameLine();
                ImGui::TextDisabled("(requires generate_proxy)");
                ImGui::EndDisabled();
            }
        }

        if (ImGui::CollapsingHeader("Camera"))
        {
            auto& controller = world.get_component<first_person_control_component>(get_camera());
            ImGui::SliderFloat("Move Speed", &controller.move_speed, 0.0f, 10000.0f);

            const char* camera_types[] = {"Perspective", "Orthographic"};
            static int camera_type = static_cast<int>(main_camera.type);
            if (ImGui::Combo("Camera Type", &camera_type, camera_types, IM_ARRAYSIZE(camera_types)))
            {
                if (camera_type == CAMERA_PERSPECTIVE)
                {
                    main_camera.type = CAMERA_PERSPECTIVE;
                    main_camera.near_z = 0.01f;
                    main_camera.far_z = std::numeric_limits<float>::infinity();
                }
                else
                {
                    main_camera.type = CAMERA_ORTHOGRAPHIC;
                    main_camera.near_z = 0.0f;
                    main_camera.far_z = 1000.0f;
                }
            }

            if (camera_type == CAMERA_PERSPECTIVE)
            {
                static float fov = math::to_degrees(main_camera.perspective.fov);
                ImGui::SliderFloat("FOV", &fov, 1.0f, 120.0f);
                main_camera.perspective.fov = math::to_radians(fov);
            }
            else if (camera_type == CAMERA_ORTHOGRAPHIC)
            {
                ImGui::SliderFloat(
                    "Orthographic Size",
                    &main_camera.orthographic.size,
                    1.0f,
                    100.0f);
            }

            const auto& camera_transform =
                world.get_component<const transform_component>(get_camera());
            vec3f camera_position = camera_transform.get_position();
            ImGui::Text(
                "x: %f, y: %f, z: %f",
                camera_position.x,
                camera_position.y,
                camera_position.z);
        }

        if (ImGui::CollapsingHeader("Lighting"))
        {
            bool light_dirty = false;

            static float color[3] = {1.0f, 1.0f, 1.0f};
            if (ImGui::ColorEdit3("Sun Color", color))
            {
                light_dirty = true;
            }

            static float intensity = 10.0f;
            if (ImGui::SliderFloat("Sun Intensity", &intensity, 0.0f, 30.0f))
            {
                light_dirty = true;
            }

            if (light_dirty)
            {
                auto& light = world.get_component<light_component>(get_sky());
                light.color = {color[0], color[1], color[2]};
                light.color *= intensity;
            }

            static vec3f euler = euler::from_quaternion(
                world.get_component<const transform_component>(get_sky()).get_rotation());

            bool transform_dirty = false;

            if (ImGui::SliderFloat("Sun Rotate X", &euler.x, -math::HALF_PI, math::HALF_PI))
            {
                transform_dirty = true;
            }

            if (ImGui::SliderFloat("Sun Rotate Y", &euler.y, -math::PI, math::PI))
            {
                transform_dirty = true;
            }

            if (transform_dirty)
            {
                auto& transform = world.get_component<transform_component>(get_sky());
                transform.set_rotation(quaternion::from_euler(euler));
            }

            static vec3f ground_color = {0.3f, 0.3f, 0.3f};
            if (ImGui::ColorEdit3("Ground Color", &ground_color.x))
            {
                auto& atmosphere = world.get_component<atmosphere_component>(get_sky());
                atmosphere.ground_color = ground_color;
            }
        }

        ImGui::SeparatorText("Shared Rendering");

        if (auto* atmosphere = active_renderer->get_feature<atmosphere_feature>())
        {
            if (ImGui::CollapsingHeader("Atmosphere"))
            {
                ImGui::Checkbox("Multi Scattering", &atmosphere->enable_multi_scattering);
                ImGui::Checkbox("Atmosphere Shadow", &atmosphere->enable_shadow);
            }
        }

        if (auto* eye_adaptation = active_renderer->get_feature<eye_adaptation_feature>())
        {
            if (ImGui::CollapsingHeader("Eye Adaptation"))
            {
                bool enable_eye_adaptation = eye_adaptation->is_enable();
                if (ImGui::Checkbox("Enable##EyeAdaptation", &enable_eye_adaptation))
                {
                    if (enable_eye_adaptation)
                    {
                        eye_adaptation->enable();
                    }
                    else
                    {
                        eye_adaptation->disable();
                    }
                }

                if (enable_eye_adaptation)
                {
                    ImGui::SliderFloat("Exposure Bias", &eye_adaptation->exposure_bias, 0.0f, 2.0f);
                    ImGui::SliderFloat("Center Weight", &eye_adaptation->center_weight, 0.0f, 1.0f);
                    ImGui::SliderFloat("Min EV", &eye_adaptation->min_ev, -10.0f, 0.0f);
                    ImGui::SliderFloat("Max EV", &eye_adaptation->max_ev, 0.0f, 10.0f);
                    ImGui::SliderFloat("Low Percent", &eye_adaptation->low_percent, 0.0f, 1.0f);
                    ImGui::SliderFloat("High Percent", &eye_adaptation->high_percent, 0.0f, 1.0f);
                    ImGui::SliderFloat(
                        "Min Brightness",
                        &eye_adaptation->min_brightness,
                        0.001f,
                        0.1f);
                    ImGui::SliderFloat(
                        "Max Brightness",
                        &eye_adaptation->max_brightness,
                        1.0f,
                        100.0f);
                    ImGui::SliderFloat("Speed Down", &eye_adaptation->speed_down, 0.1f, 10.0f);
                    ImGui::SliderFloat("Speed Up", &eye_adaptation->speed_up, 0.1f, 10.0f);
                }
            }
        }

        if (auto* bloom = active_renderer->get_feature<bloom_feature>())
        {
            if (ImGui::CollapsingHeader("Bloom"))
            {
                bool enable_bloom = bloom->is_enable();
                if (ImGui::Checkbox("Enable##Bloom", &enable_bloom))
                {
                    if (enable_bloom)
                    {
                        bloom->enable();
                    }
                    else
                    {
                        bloom->disable();
                    }
                }

                if (enable_bloom)
                {
                    ImGui::SliderFloat("Threshold##Bloom", &bloom->threshold, 0.0f, 2.0f);
                    ImGui::SliderFloat("Intensity##Bloom", &bloom->intensity, 0.0f, 2.0f);
                    ImGui::SliderFloat("Knee##Bloom", &bloom->knee, 0.0f, 1.0f);
                    ImGui::SliderFloat("Radius##Bloom", &bloom->radius, 0.2f, 1.0f);
                }
            }
        }

        if (auto* tone_mapping = active_renderer->get_feature<tone_mapping_feature>())
        {
            if (ImGui::CollapsingHeader("Tone Mapping"))
            {
                bool enable_tone_mapping = tone_mapping->is_enable();
                if (ImGui::Checkbox("Enable##ToneMapping", &enable_tone_mapping))
                {
                    if (enable_tone_mapping)
                    {
                        tone_mapping->enable();
                    }
                    else
                    {
                        tone_mapping->disable();
                    }
                }

                if (enable_tone_mapping)
                {
                    int mode = static_cast<int>(tone_mapping->mode);
                    const char* mode_items[] = {
                        "AgX",
                        "AgX Punchy",
                        "ACES",
                        "Khronos PBR Neutral",
                    };

                    if (ImGui::Combo(
                            "Mode##ToneMapping",
                            &mode,
                            mode_items,
                            IM_ARRAYSIZE(mode_items)))
                    {
                        tone_mapping->mode = static_cast<tone_mapping_mode>(mode);
                    }

                    ImGui::Checkbox("Dithering", &tone_mapping->dithering);
                }
            }
        }

        if (raster_renderer != nullptr)
        {
            ImGui::SeparatorText("Rasterizer only");

            bool visibility_rendering = raster_renderer->is_visibility_rendering_enabled();
            if (ImGui::Checkbox("Visibility Rendering", &visibility_rendering))
            {
                raster_renderer->set_visibility_rendering_enabled(visibility_rendering);
            }

            if (auto* shadow = raster_renderer->get_feature<shadow_feature>())
            {
                if (ImGui::CollapsingHeader("Shadow"))
                {
                    auto& sun = world.get_component<light_component>(get_sky());
                    ImGui::Checkbox("Sun Cast Shadow", &sun.cast_shadow);

                    int sample_mode = static_cast<int>(shadow->sample_mode);
                    const char* sample_mode_items[] = {
                        "None",
                        "PCF",
                        // "PCSS",
                    };

                    if (ImGui::Combo(
                            "Sample Mode",
                            &sample_mode,
                            sample_mode_items,
                            IM_ARRAYSIZE(sample_mode_items)))
                    {
                        shadow->sample_mode = static_cast<shadow_sample_mode>(sample_mode);
                    }

                    ImGui::SliderFloat("Sample Radius", &shadow->sample_radius, 0.0f, 1.0f);
                    ImGui::SliderFloat(
                        "Slope Depth Bias Scale",
                        &shadow->slope_depth_bias_scale,
                        0.0f,
                        2.0f);
                    ImGui::SliderFloat("Normal Bias", &shadow->normal_bias, 0.0f, 2.0f);
                    ImGui::SliderFloat("Constant Bias", &shadow->constant_bias, 0.0f, 10.0f);

                    int render_page_budget = static_cast<int>(shadow->render_page_budget);
                    ImGui::SliderInt("Render Page Budget", &render_page_budget, 0, 64);
                    shadow->render_page_budget = static_cast<std::uint32_t>(render_page_budget);
                }
            }

            if (auto* gtao = raster_renderer->get_feature<gtao_feature>())
            {
                if (ImGui::CollapsingHeader("GTAO"))
                {
                    bool enable_gtao = gtao->is_enable();
                    if (ImGui::Checkbox("Enable##GTAO", &enable_gtao))
                    {
                        if (enable_gtao)
                        {
                            gtao->enable();
                        }
                        else
                        {
                            gtao->disable();
                        }
                    }

                    if (enable_gtao)
                    {
                        int slice_count = static_cast<int>(gtao->slice_count);
                        int step_count = static_cast<int>(gtao->step_count);

                        if (ImGui::SliderInt("Slice Count", &slice_count, 1, 5))
                        {
                            gtao->slice_count = static_cast<std::uint32_t>(slice_count);
                        }

                        if (ImGui::SliderInt("Step Count", &step_count, 1, 5))
                        {
                            gtao->step_count = static_cast<std::uint32_t>(step_count);
                        }

                        ImGui::SliderFloat("Radius", &gtao->radius, 0.0f, 10.0f);
                        ImGui::SliderFloat("Falloff", &gtao->falloff, 0.1f, 1.0f);
                    }
                }
            }

            if (auto* ssgi = raster_renderer->get_feature<ssgi_feature>())
            {
                if (ImGui::CollapsingHeader("SSGI"))
                {
                    bool enable_ssgi = ssgi->is_enable();
                    if (ImGui::Checkbox("Enable##SSGI", &enable_ssgi))
                    {
                        if (enable_ssgi)
                        {
                            ssgi->enable();
                        }
                        else
                        {
                            ssgi->disable();
                        }
                    }

                    if (enable_ssgi)
                    {
                        int sample_count = static_cast<int>(ssgi->sample_count);
                        if (ImGui::SliderInt("Sample Count##SSGI", &sample_count, 1, 16))
                        {
                            ssgi->sample_count = static_cast<std::uint32_t>(sample_count);
                        }

                        ImGui::SliderFloat("Thickness##SSGI", &ssgi->thickness, 0.0f, 1.0f);

                        int iteration_count = static_cast<int>(ssgi->iteration_count);
                        if (ImGui::SliderInt("Iteration Count##SSGI", &iteration_count, 1, 128))
                        {
                            ssgi->iteration_count = static_cast<std::uint32_t>(iteration_count);
                        }

                        ImGui::Checkbox("Bilateral Denoise##SSGI", &ssgi->bilateral_denoise);
                    }
                }
            }

            if (auto* taa = raster_renderer->get_feature<taa_feature>())
            {
                if (ImGui::CollapsingHeader("TAA"))
                {
                    bool enable_taa = taa->is_enable();
                    if (ImGui::Checkbox("Enable##TAA", &enable_taa))
                    {
                        if (enable_taa)
                        {
                            taa->enable();
                        }
                        else
                        {
                            taa->disable();
                        }
                    }
                }
            }

            if (auto* cluster = raster_renderer->get_feature<cluster_feature>())
            {
                if (m_cluster_available)
                {
                    if (ImGui::CollapsingHeader("Cluster"))
                    {
                        ImGui::SliderFloat("Cluster Threshold", &cluster->threshold, 0.0f, 1000.0f);
                    }
                }
                else
                {
                    ImGui::BeginDisabled();
                    const bool open = ImGui::CollapsingHeader("Cluster");
                    tooltip_if_disabled(
                        true,
                        "Cluster controls require cluster data. Enable "
                        "hello_world.default_settings.generate_cluster in hello-world.json.");
                    if (open)
                    {
                        ImGui::TextDisabled(
                            "Unavailable: enable hello_world.default_settings.generate_cluster.");
                        ImGui::SliderFloat("Cluster Threshold", &cluster->threshold, 0.0f, 1000.0f);
                    }
                    ImGui::EndDisabled();
                }
            }
        }

        if (path_renderer != nullptr)
        {
            ImGui::SeparatorText("Path Tracing only");

            if (ImGui::CollapsingHeader("Path Tracing"))
            {
                ImGui::Text(
                    "Accumulated Samples: %u",
                    static_cast<unsigned int>(path_renderer->get_sample_count()));
                ImGui::SameLine();
                if (ImGui::Button("Reset Accumulation"))
                {
                    path_renderer->reset_accumulation();
                }
            }
        }

        ImGui::SeparatorText("Diagnostics");

        if (ImGui::CollapsingHeader("Profiling"))
        {
            if (auto* profiling = active_renderer->get_profiling())
            {
                imgui_profiling(profiling);
            }
        }

        if (raster_renderer != nullptr)
        {
            if (ImGui::CollapsingHeader("Debug"))
            {
                struct debug_mode_option
                {
                    const char* label;
                    deferred_renderer::debug_mode mode;
                    bool available;
                    const char* unavailable_reason;
                };

                const char* cluster_debug_unavailable_reason =
                    "Cluster visualization requires cluster data. Enable "
                    "hello_world.default_settings.generate_cluster in hello-world.json.";
                const char* sdf_debug_unavailable_reason =
                    "SDF visualization requires distance fields. Enable "
                    "hello_world.default_settings.generate_distance_field in hello-world.json.";

                const debug_mode_option debug_mode_options[] = {
                    {
                        .label = "None",
                        .mode = deferred_renderer::DEBUG_MODE_NONE,
                        .available = true,
                        .unavailable_reason = nullptr,
                    },
                    {
                        .label = "Cluster",
                        .mode = deferred_renderer::DEBUG_MODE_CLUSTER,
                        .available = m_cluster_available,
                        .unavailable_reason = cluster_debug_unavailable_reason,
                    },
                    {
                        .label = "Triangle",
                        .mode = deferred_renderer::DEBUG_MODE_TRIANGLE,
                        .available = true,
                        .unavailable_reason = nullptr,
                    },
                    {
                        .label = "VSM Page",
                        .mode = deferred_renderer::DEBUG_MODE_VSM_PAGE,
                        .available = true,
                        .unavailable_reason = nullptr,
                    },
                    {
                        .label = "VSM Page Cache",
                        .mode = deferred_renderer::DEBUG_MODE_VSM_PAGE_CACHE,
                        .available = true,
                        .unavailable_reason = nullptr,
                    },
                    {
                        .label = "VSM Cull",
                        .mode = deferred_renderer::DEBUG_MODE_VSM_CULL,
                        .available = true,
                        .unavailable_reason = nullptr,
                    },
                    {
                        .label = "Shadow Mask",
                        .mode = deferred_renderer::DEBUG_MODE_SHADING_SHADOW_MASK,
                        .available = true,
                        .unavailable_reason = nullptr,
                    },
                    {
                        .label = "Bloom",
                        .mode = deferred_renderer::DEBUG_MODE_BLOOM,
                        .available = true,
                        .unavailable_reason = nullptr,
                    },
                    {
                        .label = "Bloom Prefilter",
                        .mode = deferred_renderer::DEBUG_MODE_BLOOM_PREFILTER,
                        .available = true,
                        .unavailable_reason = nullptr,
                    },
                    {
                        .label = "Eye Adaptation",
                        .mode = deferred_renderer::DEBUG_MODE_EYE_ADAPTATION,
                        .available = true,
                        .unavailable_reason = nullptr,
                    },
                    {
                        .label = "SSGI",
                        .mode = deferred_renderer::DEBUG_MODE_SSGI,
                        .available = true,
                        .unavailable_reason = nullptr,
                    },
                    {
                        .label = "SDF Page",
                        .mode = deferred_renderer::DEBUG_MODE_SDF_PAGE,
                        .available = m_distance_field_available,
                        .unavailable_reason = sdf_debug_unavailable_reason,
                    },
                    {
                        .label = "Mesh SDF",
                        .mode = deferred_renderer::DEBUG_MODE_SDF_MESH_SDF,
                        .available = m_distance_field_available,
                        .unavailable_reason = sdf_debug_unavailable_reason,
                    },
                    {
                        .label = "Global SDF",
                        .mode = deferred_renderer::DEBUG_MODE_SDF_GLOBAL_SDF,
                        .available = m_distance_field_available,
                        .unavailable_reason = sdf_debug_unavailable_reason,
                    },
                };

                const deferred_renderer::debug_mode current_debug_mode =
                    raster_renderer->get_debug_mode();
                const char* current_debug_mode_label = debug_mode_options[0].label;
                for (const auto& option : debug_mode_options)
                {
                    if (option.mode == current_debug_mode)
                    {
                        current_debug_mode_label = option.label;
                        break;
                    }
                }

                if (ImGui::BeginCombo("Debug Mode", current_debug_mode_label))
                {
                    for (const auto& option : debug_mode_options)
                    {
                        if (!option.available)
                        {
                            ImGui::BeginDisabled();
                        }

                        if (ImGui::Selectable(option.label, option.mode == current_debug_mode))
                        {
                            raster_renderer->set_debug_mode(option.mode);
                        }

                        if (!option.available)
                        {
                            tooltip_if_disabled(true, option.unavailable_reason);
                            ImGui::EndDisabled();
                        }
                    }
                    ImGui::EndCombo();
                }

                auto* vsm = raster_renderer->get_feature<vsm_feature>();
                int debug_info = vsm->get_debug_info_buffer() != nullptr ? 1 : 0;
                const char* debug_info_items[] = {
                    "None",
                    "VSM",
                };

                if (ImGui::Combo(
                        "Debug Info",
                        &debug_info,
                        debug_info_items,
                        IM_ARRAYSIZE(debug_info_items)))
                {
                    vsm->set_debug_info(debug_info == 1);
                }

                if (debug_info == 1)
                {
                    auto info = vsm->get_debug_info();

                    static std::uint32_t max_rendered = 0;
                    max_rendered = std::max(max_rendered, info.rendered);

                    static std::uint32_t max_unmapped = 0;
                    max_unmapped = std::max(max_unmapped, info.unmapped);

                    ImGui::Text("Cache Hit: %d", info.cache_hit);
                    ImGui::Text("Unmapped: %d, max: %d", info.unmapped, max_unmapped);
                    ImGui::Text("Rendered: %d, max: %d", info.rendered, max_rendered);
                    ImGui::Text("Meshes: %d", info.mesh_draw_count);
                    ImGui::Text("Clusters: %d", info.cluster_draw_count);
                }
            }
        }

        ImGui::End();

        imgui_frame_stats(&m_show_frame_stats);
    }

    renderer_type m_renderer_type{renderer_type::RASTERIZER};
    bool m_path_tracing_available{false};
    std::string m_path_tracing_unavailable_reason;
    bool m_cluster_available{false};
    bool m_proxy_available{false};
    bool m_distance_field_available{false};
    bool m_show_proxy{false};
    bool m_show_frame_stats{false};

    std::vector<entity> m_roots;

    std::unique_ptr<geometry> m_box_geometry;

    std::unique_ptr<pbr_material> m_pbr_material;
    std::unique_ptr<unlit_material> m_unlit_material;
};
} // namespace
} // namespace violet

int main()
{
    using namespace violet;

    application app("assets/config/hello-world.json");
    app.install<hello_world>();
    app.run();

    return 0;
}