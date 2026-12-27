#include "components/atmosphere_component.hpp"
#include "components/camera_component.hpp"
#include "components/first_person_control_component.hpp"
#include "components/light_component.hpp"
#include "components/mesh_component.hpp"
#include "components/scene_component.hpp"
#include "components/transform_component.hpp"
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
#include <vector>

namespace violet
{
namespace
{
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

        auto& main_camera = world.get_component<camera_component>(get_camera());
        // main_camera.renderer = std::make_unique<imgui_renderer<path_tracing_renderer>>();
        main_camera.renderer->set_profiling(true);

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
    void tick() override
    {
        auto& world = get_world();

        ImGui::Begin("Hello World");

        static float smoothed_fps = 0.0f;
        smoothed_fps = std::lerp(smoothed_fps, 1.0f / ImGui::GetIO().DeltaTime, 0.05f);

        ImGui::Text("FPS: %.1f", smoothed_fps);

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

            static bool visibility_rendering_enabled = true;
            if (ImGui::Checkbox("Visibility Rendering", &visibility_rendering_enabled))
            {
                auto& main_camera = world.get_component<camera_component>(get_camera());
                auto* renderer = dynamic_cast<deferred_renderer*>(main_camera.renderer.get());

                if (renderer)
                {
                    renderer->set_visibility_rendering_enabled(visibility_rendering_enabled);
                }
            }
        }

        if (ImGui::CollapsingHeader("Geometry"))
        {
            static bool enable_proxy = false;
            if (ImGui::Checkbox("Show Proxy", &enable_proxy))
            {
                world.get_view().write<mesh_component>().each(
                    [&](mesh_component& mesh)
                    {
                        if (enable_proxy)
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
        }

        if (ImGui::CollapsingHeader("Camera"))
        {
            auto& main_camera = world.get_component<camera_component>(get_camera());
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

        if (ImGui::CollapsingHeader("Sky"))
        {
            bool transform_dirty = false;
            bool ligth_dirty = false;
            bool skybox_dirty = false;

            static float color[3] = {1.0f, 1.0f, 1.0f};
            if (ImGui::ColorEdit3("Sun Color", color))
            {
                ligth_dirty = true;
            }

            static float intensity = 10.0f;
            if (ImGui::SliderFloat("Sun Intensity", &intensity, 0.0f, 30.0f))
            {
                ligth_dirty = true;
            }

            static bool cast_shadow = true;
            if (ImGui::Checkbox("Sun Cast Shadow", &cast_shadow))
            {
                ligth_dirty = true;
            }

            if (ligth_dirty)
            {
                auto& light = world.get_component<light_component>(get_sky());
                light.color = {color[0], color[1], color[2]};
                light.color *= intensity;
                light.cast_shadow = cast_shadow;
            }

            static vec3f euler = euler::from_quaternion(
                world.get_component<const transform_component>(get_sky()).get_rotation());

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

            static bool enable_multi_scattering = true;
            if (ImGui::Checkbox("Multi Scattering", &enable_multi_scattering))
            {
                auto& main_camera = world.get_component<camera_component>(get_camera());
                auto* atmosphere = main_camera.renderer->get_feature<atmosphere_feature>();
                atmosphere->enable_multi_scattering = enable_multi_scattering;
            }

            static bool enable_atmosphere_shadow = false;
            if (ImGui::Checkbox("Atmosphere Shadow", &enable_atmosphere_shadow))
            {
                auto& main_camera = world.get_component<camera_component>(get_camera());
                auto* atmosphere = main_camera.renderer->get_feature<atmosphere_feature>();
                atmosphere->enable_shadow = enable_atmosphere_shadow;
            }

            static vec3f ground_color = {0.3f, 0.3f, 0.3f};
            if (ImGui::ColorEdit3("Ground Color", &ground_color.x))
            {
                auto& atmosphere = world.get_component<atmosphere_component>(get_sky());
                atmosphere.ground_color = ground_color;
            }
        }

        if (ImGui::CollapsingHeader("Shadow"))
        {
            auto& main_camera = world.get_component<camera_component>(get_camera());
            auto* shadow = main_camera.renderer->get_feature<shadow_feature>();

            static auto sample_mode = static_cast<std::int32_t>(shadow->sample_mode);
            static const char* sample_mode_items[] = {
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

            ImGui::Checkbox("Render Coarse Page", &shadow->render_coarse_page);
        }

        if (ImGui::CollapsingHeader("Tone Mapping"))
        {
            auto& main_camera = world.get_component<camera_component>(get_camera());
            auto* tone_mapping = main_camera.renderer->get_feature<tone_mapping_feature>();

            static bool enable_tone_mapping = tone_mapping->is_enable();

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
                static int mode = static_cast<int>(tone_mapping->mode);
                const char* mode_items[] = {
                    "AgX",
                    "AgX Punchy",
                    "ACES",
                    "Khronos PBR Neutral",
                };

                if (ImGui::Combo("Mode##ToneMapping", &mode, mode_items, IM_ARRAYSIZE(mode_items)))
                {
                    tone_mapping->mode = static_cast<tone_mapping_mode>(mode);
                }

                ImGui::Checkbox("Dithering", &tone_mapping->dithering);
            }
        }

        if (ImGui::CollapsingHeader("TAA"))
        {
            auto& main_camera = world.get_component<camera_component>(get_camera());
            auto* taa = main_camera.renderer->get_feature<taa_feature>();

            static bool enable_taa = taa->is_enable();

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

        if (ImGui::CollapsingHeader("GTAO"))
        {
            auto& main_camera = world.get_component<camera_component>(get_camera());
            auto* gtao = main_camera.renderer->get_feature<gtao_feature>();

            static bool enable_gtao = gtao->is_enable();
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
                ImGui::SliderInt("Slice Count", reinterpret_cast<int*>(&gtao->slice_count), 1, 5);
                ImGui::SliderInt("Step Count", reinterpret_cast<int*>(&gtao->step_count), 1, 5);
                ImGui::SliderFloat("Radius", &gtao->radius, 0.0f, 10.0f);
                ImGui::SliderFloat("Falloff", &gtao->falloff, 0.1f, 1.0f);
            }
        }

        if (ImGui::CollapsingHeader("SSGI"))
        {
            auto& main_camera = world.get_component<camera_component>(get_camera());
            auto* ssgi = main_camera.renderer->get_feature<ssgi_feature>();

            static bool enable_ssgi = ssgi->is_enable();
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
                ImGui::SliderInt(
                    "Sample Count##SSGI",
                    reinterpret_cast<int*>(&ssgi->sample_count),
                    1,
                    16);

                ImGui::SliderFloat("Thickness##SSGI", &ssgi->thickness, 0.0f, 1.0f);
                ImGui::SliderInt(
                    "Iteration Count##SSGI",
                    reinterpret_cast<int*>(&ssgi->iteration_count),
                    1,
                    128);

                ImGui::Checkbox("Bilateral Denoise##SSGI", &ssgi->bilateral_denoise);
            }
        }

        if (ImGui::CollapsingHeader("Eye Adaptation"))
        {
            auto& main_camera = world.get_component<camera_component>(get_camera());
            auto* eye_adaptation = main_camera.renderer->get_feature<eye_adaptation_feature>();

            static bool enable_eye_adaptation = eye_adaptation->is_enable();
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
                ImGui::SliderFloat("Min Brightness", &eye_adaptation->min_brightness, 0.001f, 0.1f);
                ImGui::SliderFloat("Max Brightness", &eye_adaptation->max_brightness, 1.0f, 100.0f);
                ImGui::SliderFloat("Speed Down", &eye_adaptation->speed_down, 0.1f, 10.0f);
                ImGui::SliderFloat("Speed Up", &eye_adaptation->speed_up, 0.1f, 10.0f);
            }
        }

        if (ImGui::CollapsingHeader("Bloom"))
        {
            auto& main_camera = world.get_component<camera_component>(get_camera());
            auto* bloom = main_camera.renderer->get_feature<bloom_feature>();

            static bool enable_bloom = bloom->is_enable();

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

        if (ImGui::CollapsingHeader("Cluster"))
        {
            auto& main_camera = world.get_component<camera_component>(get_camera());
            auto* cluster = main_camera.renderer->get_feature<cluster_feature>();

            ImGui::SliderFloat("Cluster Threshold", &cluster->threshold, 0.0f, 1000.0f);
        }

        if (ImGui::CollapsingHeader("Profiling"))
        {
            auto& main_camera = world.get_component<camera_component>(get_camera());
            imgui_profiling(main_camera.renderer->get_profiling());
        }

        if (ImGui::CollapsingHeader("Debug"))
        {
            auto& main_camera = world.get_component<camera_component>(get_camera());
            auto* renderer = static_cast<deferred_renderer*>(main_camera.renderer.get());

            static int debug_mode = static_cast<int>(renderer->get_debug_mode());
            const char* debug_mode_items[] = {
                "None",
                "Cluster",
                "Triangle",
                "VSM Page",
                "VSM Page Cache",
                "VSM Cull",
                "Shadow Mask",
                "Bloom",
                "Bloom Prefilter",
                "Eye Adaptation",
                "SSGI",
                "SDF Page",
                "Mesh SDF",
                "Global SDF",
            };

            if (ImGui::Combo(
                    "Debug Mode",
                    &debug_mode,
                    debug_mode_items,
                    IM_ARRAYSIZE(debug_mode_items)))
            {
                renderer->set_debug_mode(static_cast<deferred_renderer::debug_mode>(debug_mode));
            }

            static int debug_info = 0;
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
                auto* vsm = renderer->get_feature<vsm_feature>();
                vsm->set_debug_info(debug_info == 1);
            }

            if (debug_info == 1)
            {
                auto* vsm = renderer->get_feature<vsm_feature>();
                auto debug_info = vsm->get_debug_info();

                static std::uint32_t max_rendered = 0;
                max_rendered = std::max(max_rendered, debug_info.rendered);

                static std::uint32_t max_unmapped = 0;
                max_unmapped = std::max(max_unmapped, debug_info.unmapped);

                ImGui::Text("Cache Hit: %d", debug_info.cache_hit);
                ImGui::Text("Unmapped: %d, max: %d", debug_info.unmapped, max_unmapped);
                ImGui::Text("Rendered: %d, max: %d", debug_info.rendered, max_rendered);
                ImGui::Text("Meshes: %d", debug_info.mesh_draw_count);
                ImGui::Text("Clusters: %d", debug_info.cluster_draw_count);
            }
        }

        ImGui::End();
    }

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