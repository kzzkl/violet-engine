#pragma once

#include "core/engine.hpp"
#include "graphics/morph_deformer.hpp"
#include "graphics/render_graph/render_graph.hpp"

namespace violet
{
class geometry;
class skinning_system : public system
{
public:
    skinning_system();

    bool initialize(const dictionary& config) override;

    void update();

private:
    struct morphing_data
    {
        morph_deformer* morph_deformer;
        const float* weights;

        std::uint32_t weight_count;
        std::uint32_t weight_offset;

        rhi_buffer* morph_vertex_buffer;
    };

    struct skinning_data
    {
        rhi_shader* shader;
        std::uint32_t vertex_count;

        structured_buffer* skeleton;

        geometry* original_geometry;
        geometry* skinned_geometry;

        std::vector<rhi_buffer*> additional_buffers;
    };

    void update_skeleton();
    void update_skin();
    void update_morph();

    void morphing(render_graph& graph);
    void skinning(render_graph& graph);

    std::vector<morphing_data> m_morphing_queue;
    std::vector<skinning_data> m_skinning_queue;

    std::vector<rhi_ptr<rhi_buffer>> m_morph_weights;

    std::uint32_t m_system_version{0};
};
} // namespace violet