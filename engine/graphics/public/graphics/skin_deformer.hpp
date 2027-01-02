#pragma once

#include "graphics/geometry.hpp"
#include "graphics/render_graph/rdg_command.hpp"
#include "graphics/render_graph/rdg_reference.hpp"
#include "graphics/resources/buffer.hpp"
#include "math/types.hpp"
#include <array>
#include <string_view>

namespace violet
{
class skin_deformer
{
public:
    struct skinning_parameter
    {
        rhi_buffer* src_buffer;
        std::array<std::uint32_t, GEOMETRY_ATTRIBUTE_COUNT> src_offsets;

        rdg_buffer_uav dst_buffer;
        std::uint32_t dst_offset;

        rhi_buffer* bone_buffer;
        std::uint32_t bone_offset;
    };

    virtual ~skin_deformer() = default;

    virtual void skinning(rdg_command& command, const skinning_parameter& parameter) = 0;

    virtual std::uint32_t get_attribute_mask() const = 0;
    virtual std::uint32_t get_attribute_offset(geometry_attribute_type attribute) const = 0;
    virtual std::uint32_t get_attribute_buffer_size() const = 0;

    virtual rhi_compute_pipeline* get_pipeline() const = 0;
};

struct skin_weight
{
    vec4u joints;
    vec4f weights;
};

class lbs_skin_deformer : public skin_deformer
{
public:
    void skinning(rdg_command& command, const skinning_parameter& parameter) override;

    static constexpr std::size_t max_input_count = 4;

    template <std::ranges::contiguous_range R>
    void set_input(std::size_t slot, std::string_view name, R&& data)
    {
        assert(slot < max_input_count);
        if (data.empty())
        {
            m_inputs[slot] = nullptr;
            return;
        }
        m_inputs[slot] = std::make_unique<structured_buffer>(
            std::string(name),
            std::forward<R>(data),
            RHI_BUFFER_STORAGE);
    }

private:
    rhi_shader* m_shader{nullptr};

    std::array<std::unique_ptr<structured_buffer>, max_input_count> m_inputs;
};
} // namespace violet