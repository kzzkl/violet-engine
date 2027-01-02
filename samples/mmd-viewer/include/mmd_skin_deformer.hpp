#pragma once

#include "graphics/skin_deformer.hpp"
#include "pmx.hpp"

namespace violet
{
class mmd_skin_deformer : public skin_deformer
{
public:
    mmd_skin_deformer(const pmx& pmx);

    void skinning(rdg_command& command, const skinning_parameter& parameter) override;

    std::uint32_t get_attribute_mask() const override
    {
        return (1 << GEOMETRY_ATTRIBUTE_POSITION) | (1 << GEOMETRY_ATTRIBUTE_NORMAL) |
               (1 << GEOMETRY_ATTRIBUTE_TANGENT);
    }

    std::uint32_t get_attribute_offset(geometry_attribute_type attribute) const override
    {
        switch (attribute)
        {
        case GEOMETRY_ATTRIBUTE_POSITION:
            return m_position_offset;
        case GEOMETRY_ATTRIBUTE_NORMAL:
            return m_normal_offset;
        case GEOMETRY_ATTRIBUTE_TANGENT:
            return m_tangent_offset;
        default:
            return 0;
        }
    }

    std::uint32_t get_attribute_buffer_size() const override
    {
        return m_attribute_buffer_size;
    }

    rhi_compute_pipeline* get_pipeline() const override
    {
        return m_pipeline;
    }

private:
    std::string m_name;

    rhi_ptr<rhi_buffer> m_skin_buffer;
    rhi_ptr<rhi_buffer> m_bdef_buffer;
    rhi_ptr<rhi_buffer> m_sdef_buffer;

    std::uint32_t m_position_offset{0};
    std::uint32_t m_normal_offset{0};
    std::uint32_t m_tangent_offset{0};
    std::uint32_t m_attribute_buffer_size{0};

    std::uint32_t m_vertex_count{0};

    rhi_compute_pipeline* m_pipeline{nullptr};
};
} // namespace violet