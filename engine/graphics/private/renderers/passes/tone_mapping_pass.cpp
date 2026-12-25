#include "graphics/renderers/passes/tone_mapping_pass.hpp"
#include "graphics/resources/spatiotemporal_blue_noise.hpp"

namespace violet
{
namespace
{
struct tone_mapping_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/tone_mapping.hlsl";

    struct constant_data
    {
        std::uint32_t hdr;
        std::uint32_t ldr;

        std::uint32_t blue_noise;
        std::uint32_t blue_noise_slice;
        vec2f blue_noise_size_inv;
        std::uint32_t mode;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};
} // namespace

void tone_mapping_pass::add(render_graph& graph, const parameter& parameter)
{
    struct pass_data
    {
        rdg_texture_srv hdr_texture;
        rdg_texture_uav ldr_texture;

        tone_mapping_mode mode;
        bool dithering;
        std::uint32_t frame;
    };

    graph.add_pass<pass_data>(
        "Tone Mapping Pass",
        RDG_PASS_COMPUTE,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.hdr_texture =
                pass.add_texture_srv(parameter.hdr_texture, RHI_PIPELINE_STAGE_COMPUTE);
            data.ldr_texture =
                pass.add_texture_uav(parameter.ldr_texture, RHI_PIPELINE_STAGE_COMPUTE);

            data.mode = parameter.mode;
            data.dithering = parameter.dithering;
            data.frame = parameter.frame;
        },
        [](const pass_data& data, rdg_command& command)
        {
            auto& device = render_device::instance();

            command.set_pipeline({
                .compute_shader = device.get_shader<tone_mapping_cs>(),
            });

            tone_mapping_cs::constant_data constant = {
                .hdr = data.hdr_texture.get_bindless(),
                .ldr = data.ldr_texture.get_bindless(),
                .mode = static_cast<std::uint32_t>(data.mode),
            };

            if (data.dithering)
            {
                auto* blue_noise_texture = device.get_texture<spatiotemporal_blue_noise>();

                rhi_extent blue_noise_extent = blue_noise_texture->get_rhi()->get_extent();

                std::uint32_t blue_noise_layer_count =
                    blue_noise_texture->get_rhi()->get_layer_count();

                constant.blue_noise =
                    blue_noise_texture->get_srv(RHI_TEXTURE_DIMENSION_2D_ARRAY)->get_bindless();
                constant.blue_noise_slice = data.frame % blue_noise_layer_count;
                constant.blue_noise_size_inv = vec2f(
                    1.0f / static_cast<float>(blue_noise_extent.width),
                    1.0f / static_cast<float>(blue_noise_extent.height));
            }

            command.set_constant(constant);

            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            rhi_extent extent = data.hdr_texture.get_texture()->get_extent();
            command.dispatch_2d(extent.width, extent.height);
        });
}
} // namespace violet