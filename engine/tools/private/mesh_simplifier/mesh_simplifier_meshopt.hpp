#pragma once

#include "math/types.hpp"
#include <cassert>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <span>
#include <vector>

namespace violet
{
class mesh_simplifier_meshopt
{
public:
    void set_positions(std::span<vec3f> positions) noexcept
    {
        m_positions = positions;
    }

    void set_indexes(std::span<std::uint32_t> indexes) noexcept
    {
        m_indexes = indexes;
    }

    template <typename Functor>
    void set_attributes(
        std::span<float> attributes,
        std::span<const float> attribute_weights,
        Functor&& correct_attributes)
    {
        for (float attribute : attributes)
        {
            assert(!std::isnan(attribute));
        }

        m_attributes = attributes;
        m_attribute_weights = attribute_weights;

        assert(m_positions.size() * get_attribute_count() == attributes.size());

        m_correct_attributes = std::forward<Functor>(correct_attributes);
    }

    void lock_position(const vec3f& position)
    {
        m_locked_positions.push_back(position);
    }

    float simplify(
        std::uint32_t target_triangle_count,
        float target_error = std::numeric_limits<float>::max());

    std::uint32_t get_vertex_count() const noexcept
    {
        return m_vertex_count;
    }

    std::uint32_t get_index_count() const noexcept
    {
        return m_index_count;
    }

    const std::vector<vec3f>& get_edge_vertices() const noexcept
    {
        return m_edge_vertices;
    }

    const std::vector<std::uint32_t>& get_vertex_remap() const noexcept
    {
        return m_vertex_remap;
    }

private:
    std::uint32_t get_attribute_count() const noexcept
    {
        return static_cast<std::uint32_t>(m_attribute_weights.size());
    }

    void compact(std::size_t index_count, bool correct_attributes);
    void collect_edge_vertices();

    std::span<vec3f> m_positions;
    std::span<std::uint32_t> m_indexes;

    std::span<float> m_attributes;
    std::span<const float> m_attribute_weights;

    std::function<void(float*)> m_correct_attributes;

    std::uint32_t m_vertex_count{0};
    std::uint32_t m_index_count{0};

    std::vector<vec3f> m_edge_vertices;
    std::vector<std::uint32_t> m_vertex_remap;
    std::vector<vec3f> m_locked_positions;
};
} // namespace violet
