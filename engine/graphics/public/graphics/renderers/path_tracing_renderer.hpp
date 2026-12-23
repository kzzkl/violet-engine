#pragma once

#include "graphics/renderer.hpp"

namespace violet
{
class path_tracing_renderer : public renderer
{
public:
    path_tracing_renderer();

protected:
    void on_render(render_graph& graph) override;

    rdg_texture* get_render_target() const noexcept
    {
        return m_render_target;
    }

private:
    void build_tlas(render_graph& graph);
    void add_ray_tracing_pass(render_graph& graph);

    void add_present_pass(render_graph& graph);

    rdg_texture* m_render_target{nullptr};
    rhi_extent m_render_extent;
};
} // namespace violet