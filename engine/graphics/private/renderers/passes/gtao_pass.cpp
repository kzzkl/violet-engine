#include "graphics/renderers/passes/gtao_pass.hpp"
#include "graphics/resources/hilbert_lut.hpp"
#include <algorithm>

namespace violet
{
namespace
{
constexpr std::uint32_t MAX_HZB_MIP_LEVELS = 5;

struct prefilter_depth_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/gtao/prefilter_depth.hlsl";

    struct constant_data
    {
        vec2f depth_to_view;
        float radius;
        float falloff;
        std::uint32_t depth_buffer;
        std::uint32_t dst_mip0;
        std::uint32_t dst_mip1;
        std::uint32_t dst_mip2;
        std::uint32_t dst_mip3;
        std::uint32_t dst_mip4;
        std::uint32_t perspective;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct gtao_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/gtao/gtao.hlsl";

    struct constant_data
    {
        vec4f ndc_to_view;
        std::uint32_t hzb;
        std::uint32_t normal_buffer;
        std::uint32_t ao_buffer;
        std::uint32_t hilbert_lut;
        std::uint32_t slice_count;
        std::uint32_t step_count;
        float radius;
        float falloff;
        std::uint32_t frame;
        std::uint32_t perspective;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = camera},
    };
};
} // namespace

void gtao_pass::add(render_graph& graph, const render_context& context, const parameter& parameter)
{
    rdg_scope scope(graph, "GTAO");

    m_hzb = graph.add_texture(
        "GTAO HZB",
        parameter.depth_buffer->get_extent(),
        RHI_FORMAT_R16_FLOAT,
        RHI_TEXTURE_STORAGE | RHI_TEXTURE_SHADER_RESOURCE,
        std::min(rhi_get_level_count(parameter.depth_buffer->get_extent()), MAX_HZB_MIP_LEVELS));

    prefilter_depth(graph, context, parameter);
    evaluate_ao(graph, context, parameter);
}

void gtao_pass::prefilter_depth(
    render_graph& graph,
    const render_context& context,
    const parameter& parameter)
{
    struct pass_data
    {
        vec2f depth_to_view;
        float radius;
        float falloff;
        rdg_texture_srv depth_buffer;
        rdg_texture_uav hzb_mips[5];
        bool perspective;
    };

    graph.add_pass<pass_data>(
        "Build HZB",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            const mat4f& matrix_p = context.get_camera().matrix_p;
            data.perspective = context.get_camera().type == CAMERA_PERSPECTIVE;

            if (data.perspective)
            {
                data.depth_to_view.x = -matrix_p[3][2];
                data.depth_to_view.y = matrix_p[2][2];
            }
            else
            {
                data.depth_to_view.x = 1.0f / matrix_p[2][2];
                data.depth_to_view.y = -matrix_p[3][2] / matrix_p[2][2];
            }

            data.radius = parameter.radius;
            data.falloff = parameter.falloff;

            data.depth_buffer =
                pass.add_texture_srv(parameter.depth_buffer, RHI_PIPELINE_STAGE_COMPUTE);

            for (std::uint32_t level = 0; level < MAX_HZB_MIP_LEVELS; ++level)
            {
                if (level < m_hzb->get_level_count())
                {
                    data.hzb_mips[level] = pass.add_texture_uav(
                        m_hzb,
                        RHI_PIPELINE_STAGE_COMPUTE,
                        RHI_TEXTURE_DIMENSION_2D,
                        level,
                        1);
                }
                else
                {
                    data.hzb_mips[level].reset();
                }
            }
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<prefilter_depth_cs>(),
            });
            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.set_constant(
                prefilter_depth_cs::constant_data{
                    .depth_to_view = data.depth_to_view,
                    .radius = data.radius,
                    .falloff = data.falloff,
                    .depth_buffer = data.depth_buffer.get_bindless(),
                    .dst_mip0 = data.hzb_mips[0] ? data.hzb_mips[0].get_bindless() : 0,
                    .dst_mip1 = data.hzb_mips[1] ? data.hzb_mips[1].get_bindless() : 0,
                    .dst_mip2 = data.hzb_mips[2] ? data.hzb_mips[2].get_bindless() : 0,
                    .dst_mip3 = data.hzb_mips[3] ? data.hzb_mips[3].get_bindless() : 0,
                    .dst_mip4 = data.hzb_mips[4] ? data.hzb_mips[4].get_bindless() : 0,
                    .perspective = data.perspective ? 1u : 0u,
                });

            rhi_extent extent = data.depth_buffer.get_extent();
            command.dispatch_2d((extent.width + 1) / 2, (extent.height + 1) / 2);
        });
}

void gtao_pass::evaluate_ao(
    render_graph& graph,
    const render_context& context,
    const parameter& parameter)
{
    struct pass_data
    {
        vec4f ndc_to_view;
        rdg_texture_srv hzb;
        rdg_texture_srv normal_buffer;
        rdg_texture_uav ao_buffer;
        std::uint32_t slice_count;
        std::uint32_t step_count;
        float radius;
        float falloff;
        bool perspective;
    };

    graph.add_pass<pass_data>(
        "Evaluate AO",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            const mat4f& matrix_p = context.get_camera().matrix_p;
            data.perspective = context.get_camera().type == CAMERA_PERSPECTIVE;

            data.ndc_to_view.x = 2.0f / matrix_p[0][0];
            data.ndc_to_view.y = -2.0f / matrix_p[1][1];

            if (context.get_camera().type == CAMERA_PERSPECTIVE)
            {
                data.ndc_to_view.z = (-1.0f - matrix_p[2][0]) / matrix_p[0][0];
                data.ndc_to_view.w = (1.0f - matrix_p[2][1]) / matrix_p[1][1];
            }
            else
            {
                data.ndc_to_view.z = (-1.0f - matrix_p[3][0]) / matrix_p[0][0];
                data.ndc_to_view.w = (1.0f - matrix_p[3][1]) / matrix_p[1][1];
            }

            data.hzb = pass.add_texture_srv(m_hzb, RHI_PIPELINE_STAGE_COMPUTE);
            data.normal_buffer =
                pass.add_texture_srv(parameter.normal_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.ao_buffer = pass.add_texture_uav(parameter.ao_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.slice_count = parameter.slice_count;
            data.step_count = parameter.step_count;
            data.radius = parameter.radius;
            data.falloff = parameter.falloff;
        },
        [&context](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<gtao_cs>(),
            });

            command.set_constant(
                gtao_cs::constant_data{
                    .ndc_to_view = data.ndc_to_view,
                    .hzb = data.hzb.get_bindless(),
                    .normal_buffer = data.normal_buffer.get_bindless(),
                    .ao_buffer = data.ao_buffer.get_bindless(),
                    .hilbert_lut = device.get_texture<hilbert_lut>()->get_srv()->get_bindless(),
                    .slice_count = data.slice_count,
                    .step_count = data.step_count,
                    .radius = data.radius,
                    .falloff = data.falloff,
                    .frame = device.get_frame_count(),
                    .perspective = data.perspective ? 1u : 0u,
                });

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);
            command.set_parameter(1, context.get_camera_parameter());

            rhi_extent extent = data.ao_buffer.get_extent();
            command.dispatch_2d(extent.width, extent.height);
        });
}
} // namespace violet
