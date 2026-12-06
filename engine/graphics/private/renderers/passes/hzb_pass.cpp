#include "graphics/renderers/passes/hzb_pass.hpp"
#include <format>

namespace violet
{
namespace
{
struct hzb_reduce_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/hzb.hlsl";
    static constexpr std::string_view entry_point = "hzb_reduce";

    struct constant_data
    {
        std::uint32_t src;
        std::uint32_t dst_mip0;
        std::uint32_t dst_mip1;
        std::uint32_t dst_mip2;
        std::uint32_t dst_mip3;
        std::uint32_t hzb_sampler;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};

struct hzb_copy_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/hzb.hlsl";
    static constexpr std::string_view entry_point = "hzb_copy";

    using constant_data = hzb_reduce_cs::constant_data;

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};
} // namespace

void hzb_pass::add(render_graph& graph, const parameter& parameter)
{
    rdg_scope scope(graph, "HZB");

    std::uint32_t level_offset = 0;

    if (parameter.hzb->get_extent() == parameter.depth_buffer->get_extent())
    {
        add_copy_pass(graph, parameter);
        level_offset = 1;
    }

    add_reduce_pass(graph, parameter, level_offset);
}

void hzb_pass::add_copy_pass(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        rdg_texture_srv src;
        rdg_texture_uav dst;
    };

    graph.add_pass<pass_data>(
        "Copy Depth Buffer",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.src = pass.add_texture_srv(parameter.depth_buffer, RHI_PIPELINE_STAGE_COMPUTE);
            data.dst = pass.add_texture_uav(
                parameter.hzb,
                RHI_PIPELINE_STAGE_COMPUTE,
                RHI_TEXTURE_DIMENSION_2D,
                0,
                1);
        },
        [](const pass_data& data, rdg_command& command)
        {
            command.set_pipeline({
                .compute_shader = render_device::instance().get_shader<hzb_copy_cs>(),
            });
            command.set_constant(
                hzb_copy_cs::constant_data{
                    .src = data.src.get_bindless(),
                    .dst_mip0 = data.dst.get_bindless(),
                });
            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            rhi_extent extent = data.dst.get_extent();
            command.dispatch_2d(extent.width, extent.height, 16, 16);
        });
}

void hzb_pass::add_reduce_pass(
    render_graph& graph,
    const parameter& parameter,
    std::uint32_t level_offset)
{
    struct pass_data
    {
        rdg_texture_srv src;
        rdg_texture_uav dst_mips[4];
        rhi_sampler* hzb_sampler;
        reduction_mode mode;
    };

    auto* hzb_sampler = render_device::instance().get_sampler({
        .mag_filter = RHI_FILTER_LINEAR,
        .min_filter = RHI_FILTER_LINEAR,
        .address_mode_u = RHI_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .address_mode_v = RHI_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .address_mode_w = RHI_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .min_level = 0.0f,
        .max_level = -1.0f,
        .reduction_mode = parameter.mode == REDUCTION_MODE_MAX ? RHI_SAMPLER_REDUCTION_MODE_MAX :
                                                                 RHI_SAMPLER_REDUCTION_MODE_MIN,
    });

    std::uint32_t level_count = parameter.hzb->get_level_count();

    for (std::uint32_t level = level_offset; level < level_count; level += 4)
    {
        graph.add_pass<pass_data>(
            std::format("Level {} ~ {}", level, std::min(level + 3, level_count - 1)),
            RDG_PASS_COMPUTE,
            [&](pass_data& data, rdg_pass& pass)
            {
                if (level == 0)
                {
                    data.src =
                        pass.add_texture_srv(parameter.depth_buffer, RHI_PIPELINE_STAGE_COMPUTE);
                }
                else
                {
                    data.src = pass.add_texture_srv(
                        parameter.hzb,
                        RHI_PIPELINE_STAGE_COMPUTE,
                        RHI_TEXTURE_DIMENSION_2D,
                        level - 1,
                        1);
                }

                for (std::uint32_t i = 0; i < 4; ++i)
                {
                    if (level + i < level_count)
                    {
                        data.dst_mips[i] = pass.add_texture_uav(
                            parameter.hzb,
                            RHI_PIPELINE_STAGE_COMPUTE,
                            RHI_TEXTURE_DIMENSION_2D,
                            level + i,
                            1);
                    }
                    else
                    {
                        data.dst_mips[i].reset();
                    }
                }

                data.hzb_sampler = hzb_sampler;
                data.mode = parameter.mode;
            },
            [](const pass_data& data, rdg_command& command)
            {
                std::vector<std::wstring> defines;
                if (data.mode == REDUCTION_MODE_MAX)
                {
                    defines.emplace_back(L"-DHZB_REDUCTION_MAX");
                }

                command.set_pipeline({
                    .compute_shader = render_device::instance().get_shader<hzb_reduce_cs>(defines),
                });
                command.set_constant(
                    hzb_reduce_cs::constant_data{
                        .src = data.src.get_bindless(),
                        .dst_mip0 = data.dst_mips[0].get_bindless(),
                        .dst_mip1 = data.dst_mips[1] ? data.dst_mips[1].get_bindless() : 0,
                        .dst_mip2 = data.dst_mips[2] ? data.dst_mips[2].get_bindless() : 0,
                        .dst_mip3 = data.dst_mips[3] ? data.dst_mips[3].get_bindless() : 0,
                        .hzb_sampler = data.hzb_sampler->get_bindless(),
                    });
                command.set_parameter(0, RDG_PARAMETER_BINDLESS);

                rhi_extent extent = data.dst_mips[0].get_extent();
                command.dispatch_2d(extent.width, extent.height);
            });
    }
}
} // namespace violet