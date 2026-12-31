#pragma once

#include "imgui_pass.hpp"

namespace violet
{
template <typename T>
class imgui_renderer : public T
{
protected:
    void on_render(render_graph& graph, const render_context& context) override
    {
        T::on_render(graph, context);

        m_imgui_pass.add(
            graph,
            context,
            {
                .render_target = T::get_render_target(),
            });
    }

private:
    imgui_pass m_imgui_pass;
};
} // namespace violet