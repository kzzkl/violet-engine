#include "mmd_skin_deformer.hpp"
#include "common/utility.hpp"

namespace violet
{
namespace
{
struct mmd_skinning_cs : public shader_cs
{
    static constexpr std::string_view path = "assets/shaders/mmd_skinning.hlsl";

    struct constant_data
    {
        std::uint32_t src_buffer;
        std::uint32_t src_position_offset;
        std::uint32_t src_normal_offset;
        std::uint32_t src_tangent_offset;
        std::uint32_t dst_buffer;
        std::uint32_t dst_position_offset;
        std::uint32_t dst_normal_offset;
        std::uint32_t dst_tangent_offset;
        std::uint32_t bone_buffer;
        std::uint32_t bone_offset;
        std::uint32_t skin;
        std::uint32_t bdef;
        std::uint32_t sdef;
        std::uint32_t morph;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};
} // namespace

mmd_skin_deformer::mmd_skin_deformer(const pmx& pmx)
{
    auto& device = render_device::instance();

    std::string name_prefix = pmx.header.name_jp + " ";

    m_skin_buffer = device.create_buffer(
        name_prefix + "Skin",
        {
            .data = pmx.skin.data(),
            .size = pmx.skin.size() * sizeof(vec2u),
            .flags = RHI_BUFFER_STORAGE,
        });

    if (!pmx.bdef.empty())
    {
        m_bdef_buffer = device.create_buffer(
            name_prefix + "BDEF",
            {
                .data = pmx.bdef.data(),
                .size = pmx.bdef.size() * sizeof(pmx::bdef_data),
                .flags = RHI_BUFFER_STORAGE,
            });
    }

    if (!pmx.sdef.empty())
    {
        m_sdef_buffer = device.create_buffer(
            name_prefix + "SDEF",
            {
                .data = pmx.sdef.data(),
                .size = pmx.sdef.size() * sizeof(pmx::sdef_data),
                .flags = RHI_BUFFER_STORAGE,
            });
    }

    m_pipeline = device.get_pipeline({
        .compute_shader = device.get_shader<mmd_skinning_cs>(),
    });

    m_vertex_count = static_cast<std::uint32_t>(pmx.skin.size());

    // position
    m_position_offset = m_attribute_buffer_size;
    m_attribute_buffer_size += m_vertex_count * sizeof(vec3f);
    m_attribute_buffer_size = align_up(m_attribute_buffer_size, 16);

    // normal
    m_normal_offset = m_attribute_buffer_size;
    m_attribute_buffer_size += m_vertex_count * sizeof(vec3f);
    m_attribute_buffer_size = align_up(m_attribute_buffer_size, 16);

    // tangent
    m_tangent_offset = m_attribute_buffer_size;
    m_attribute_buffer_size += m_vertex_count * sizeof(vec4f);
    m_attribute_buffer_size = align_up(m_attribute_buffer_size, 16);
}

void mmd_skin_deformer::skinning(rdg_command& command, const skinning_parameter& parameter)
{
    command.set_constant(
        mmd_skinning_cs::constant_data{
            .src_buffer = parameter.src_buffer->get_srv()->get_bindless(),
            .src_position_offset = parameter.src_offsets[GEOMETRY_ATTRIBUTE_POSITION],
            .src_normal_offset = parameter.src_offsets[GEOMETRY_ATTRIBUTE_NORMAL],
            .src_tangent_offset = parameter.src_offsets[GEOMETRY_ATTRIBUTE_TANGENT],
            .dst_buffer = parameter.dst_buffer.get_bindless(),
            .dst_position_offset = parameter.dst_offset + m_position_offset,
            .dst_normal_offset = parameter.dst_offset + m_normal_offset,
            .dst_tangent_offset = parameter.dst_offset + m_tangent_offset,
            .bone_buffer = parameter.bone_buffer->get_srv()->get_bindless(),
            .bone_offset = parameter.bone_offset,
            .skin = m_skin_buffer->get_srv()->get_bindless(),
            .bdef = m_bdef_buffer == nullptr ? 0 : m_bdef_buffer->get_srv()->get_bindless(),
            .sdef = m_sdef_buffer == nullptr ? 0 : m_sdef_buffer->get_srv()->get_bindless(),
        });

    command.dispatch_1d(m_vertex_count);
}
} // namespace violet