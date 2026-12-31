#pragma once

#include "graphics/renderer.hpp"

namespace violet
{
class deferred_renderer : public renderer
{
public:
    enum debug_mode
    {
        DEBUG_MODE_NONE,
        DEBUG_MODE_CLUSTER,
        DEBUG_MODE_TRIANGLE,
        DEBUG_MODE_VSM_PAGE,
        DEBUG_MODE_VSM_PAGE_CACHE,
        DEBUG_MODE_VSM_CULL,
        DEBUG_MODE_SHADING_SHADOW_MASK,
        DEBUG_MODE_BLOOM,
        DEBUG_MODE_BLOOM_PREFILTER,
        DEBUG_MODE_EYE_ADAPTATION,
        DEBUG_MODE_SSGI,
        DEBUG_MODE_SDF_PAGE,
        DEBUG_MODE_SDF_MESH_SDF,
        DEBUG_MODE_SDF_GLOBAL_SDF,
    };

    deferred_renderer();

    void set_debug_mode(debug_mode mode) noexcept
    {
        m_debug_mode = mode;
    }

    debug_mode get_debug_mode() const noexcept
    {
        return m_debug_mode;
    }

    void set_visibility_rendering_enabled(bool enabled)
    {
        m_visibility_rendering_enabled = enabled;
    }

    bool is_visibility_rendering_enabled() const
    {
        return m_visibility_rendering_enabled;
    }

protected:
    void on_render(render_graph& graph, const render_context& context) override;

    rdg_texture* get_render_target() const noexcept
    {
        return m_render_target;
    }

private:
    struct resources
    {
        rhi_ptr<rhi_texture> hzb;
        rhi_ptr<rhi_texture> prev_scene_color;
    };

    void prepare(render_graph& graph, const render_context& context);
    void prepare_rhi_resources(render_graph& graph, const render_context& context);
    void prepare_rdg_resources(render_graph& graph, const render_context& context);

    void add_cull_pass(render_graph& graph, const render_context& context, bool main_pass);
    void add_gbuffer_pass(render_graph& graph, const render_context& context, bool main_pass);
    void add_gtao_pass(render_graph& graph, const render_context& context);
    void add_shadow_pass(render_graph& graph, const render_context& context);
    void add_shading_pass(render_graph& graph, const render_context& context);

    void add_culling_hzb_pass(render_graph& graph);
    void add_tracing_hzb_pass(render_graph& graph);

    void add_sdf_pass(render_graph& graph, const render_context& context);
    void add_ssgi_pass(render_graph& graph, const render_context& context);

    void add_sky_lut_pass(render_graph& graph, const render_context& context);
    void add_sky_pass(render_graph& graph, const render_context& context);

    void add_motion_vector_pass(render_graph& graph, const render_context& context);
    void add_taa_pass(render_graph& graph, const render_context& context);
    void add_eye_adaptation_pass(render_graph& graph);
    void add_bloom_pass(render_graph& graph);
    void add_tone_mapping_pass(render_graph& graph);
    void add_present_pass(render_graph& graph, const render_context& context);

    rhi_extent m_render_extent;
    resources m_resources;

    std::vector<rdg_texture*> m_gbuffers;
    rdg_texture* m_depth_buffer{nullptr};
    rdg_texture* m_ao_buffer{nullptr};

    rdg_texture* m_render_target{nullptr};
    rdg_texture* m_culling_hzb{nullptr};
    rdg_texture* m_tracing_hzb{nullptr};

    rdg_texture* m_prev_scene_color{nullptr};
    bool m_prev_scene_color_valid{false};
    rdg_texture* m_motion_vectors{nullptr};

    rdg_buffer* m_cluster_queue{nullptr};
    rdg_buffer* m_cluster_queue_state{nullptr};

    rdg_buffer* m_cull_state{nullptr};
    rdg_buffer* m_recheck_instances{nullptr};
    rdg_buffer* m_recheck_instance_indirect_args{nullptr};

    rdg_buffer* m_mesh_draw_commands{nullptr};
    rdg_buffer* m_mesh_draw_infos{nullptr};
    rdg_buffer* m_cluster_draw_commands{nullptr};
    rdg_buffer* m_cluster_draw_infos{nullptr};
    rdg_buffer* m_draw_counts{nullptr};

    rdg_buffer* m_shadow_light_buffer{nullptr};

    rdg_buffer* m_vsm_buffer{nullptr};
    rdg_buffer* m_vsm_virtual_page_table{nullptr};
    rdg_buffer* m_vsm_physical_page_table{nullptr};
    rdg_texture* m_vsm_physical_shadow_map{nullptr};
    rdg_texture* m_vsm_hzb{nullptr};

    rdg_texture* m_sky_view_lut{nullptr};
    rdg_texture* m_aerial_perspective_lut{nullptr};
    rdg_texture* m_prefilter_map{nullptr};
    rdg_buffer* m_irradiance_sh{nullptr};

    rdg_texture* m_indirect_diffuse{nullptr};

    bool m_visibility_rendering_enabled{true};

    debug_mode m_debug_mode{DEBUG_MODE_NONE};
    rdg_texture* m_debug_output{nullptr};

    bool m_ibl_dirty{false};
};
} // namespace violet