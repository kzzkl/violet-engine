#pragma once

#include "graphics/renderer.hpp"

namespace violet
{
class path_tracing_renderer : public renderer
{
public:
    path_tracing_renderer();

    std::uint32_t get_sample_count() const noexcept
    {
        return m_sample_count;
    }

    void reset_accumulation() noexcept
    {
        m_sample_count = 0;
    }

protected:
    void on_render(render_graph& graph, const render_context& context) override;

    rdg_texture* get_render_target() const noexcept
    {
        return m_render_target;
    }

private:
    void prepare(render_graph& graph, const render_context& context);

    void build_tlas(render_graph& graph, const render_context& context);

    void add_sky_lut_pass(render_graph& graph, const render_context& context);

    void add_ray_tracing_pass(render_graph& graph, const render_context& context);

    void add_eye_adaptation_pass(render_graph& graph);
    void add_bloom_pass(render_graph& graph);
    void add_tone_mapping_pass(render_graph& graph);

    void add_present_pass(render_graph& graph, const render_context& context);

    rdg_texture* m_render_target{nullptr};
    rhi_extent m_render_extent;

    rhi_ptr<rhi_texture> m_accum_texture;
    std::uint32_t m_sample_count{0};

    mat4f m_prev_matrix_vp;

    rdg_texture* m_sky_view_lut{nullptr};
    rdg_texture* m_aerial_perspective_lut{nullptr};
    rdg_texture* m_prefilter_map{nullptr};
    rdg_buffer* m_irradiance_sh{nullptr};

    bool m_ibl_dirty{false};
};
} // namespace violet
