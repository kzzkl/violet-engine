#pragma once

#include "mmd_loader.hpp"
#include "sample/sample_system.hpp"

namespace violet
{
class mmd_debug;
class mmd_viewer : public sample_system
{
public:
    mmd_viewer();
    virtual ~mmd_viewer();

    void install_required(application& app) override;
    bool initialize(const dictionary& config) override;

private:
    void initialize_render();
    void initialize_scene(
        const std::filesystem::path& pmx_path,
        const std::filesystem::path& vmd_path,
        const std::filesystem::path& skybox_path);

    void override_material(const dictionary& info, const std::filesystem::path& root_path);

    void load_gf2_material(const dictionary& info, const std::filesystem::path& root_path);

    void tick() override
    {
        update_sdf();
        draw_imgui();
    }

    void update_sdf();
    void draw_imgui();

    mmd_loader::scene_data m_model;

    entity m_face;
    std::function<void(const vec3f&, const vec3f&)> m_sdf_callback;

    std::vector<std::unique_ptr<texture_2d>> m_internal_toons;

    bool m_show_frame_stats{false};
};
} // namespace violet