#pragma once

#include "core/engine.hpp"
#include "graphics/geometry.hpp"
#include "graphics/material.hpp"
#include "graphics/resources/texture.hpp"
#include "sample/frame_stats.hpp"

namespace violet
{
class rdg_profiling;
class sample_system : public system
{
public:
    enum load_option
    {
        LOAD_OPTION_NONE = 0,
        LOAD_OPTION_DYNAMIC_MESH = 1 << 0,
        LOAD_OPTION_GENERATE_CLUSTERS = 1 << 1,
        LOAD_OPTION_GENERATE_PROXY = 1 << 2,
        LOAD_OPTION_GENERATE_MIPMAPS = 1 << 3,
        LOAD_OPTION_COMPRESS_TEXTURES = 1 << 4,
        LOAD_OPTION_GENERATE_DISTANCE_FIELD = 1 << 5,
    };
    using load_options = std::uint32_t;

    sample_system(std::string_view name);

    void install_required(application& app) override;
    bool initialize(const dictionary& config) override;

protected:
    entity load_model(std::string_view model_path, load_options options = LOAD_OPTION_NONE);

    std::vector<entity> load_models(const dictionary& config);

    entity get_sky() const noexcept
    {
        return m_sky;
    }

    entity get_camera() const noexcept
    {
        return m_camera;
    }

    geometry* get_geometry(std::size_t index) const noexcept
    {
        return m_geometries[index].get();
    }

    const std::vector<std::unique_ptr<geometry>>& get_geometries() const noexcept
    {
        return m_geometries;
    }

    const std::vector<std::unique_ptr<material>>& get_materials() const noexcept
    {
        return m_materials;
    }

    frame_stats& get_frame_stats() noexcept
    {
        return m_frame_stats;
    }

    const frame_stats& get_frame_stats() const noexcept
    {
        return m_frame_stats;
    }

    void reset_frame_stats();

    void imgui_profiling(rdg_profiling* profiling);
    void imgui_frame_stats(bool* open = nullptr);

private:
    enum class frame_stats_graph_mode
    {
        FPS,
        FRAME_TIME,
        BOTH,
    };

    virtual void tick() {}

    void update_frame_stats();
    void initialize_render();
    void initialize_scene(std::string_view skybox_path);

    entity m_sky;
    entity m_camera;

    std::vector<std::unique_ptr<geometry>> m_geometries;
    std::vector<std::unique_ptr<material>> m_materials;
    std::vector<std::unique_ptr<texture_2d>> m_textures;

    rhi_ptr<rhi_swapchain> m_swapchain;

    application* m_app{nullptr};

    frame_stats m_frame_stats;
    std::uint32_t m_skip_frame_stats_samples{1};
    frame_stats_graph_mode m_frame_stats_graph_mode{frame_stats_graph_mode::BOTH};
};
} // namespace violet