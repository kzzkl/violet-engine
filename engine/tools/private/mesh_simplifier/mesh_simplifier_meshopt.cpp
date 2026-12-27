#include "mesh_simplifier/mesh_simplifier_meshopt.hpp"
#include "algorithm/hash.hpp"
#include <algorithm>
#include <bit>
#include <meshoptimizer.h>
#include <unordered_set>

namespace violet
{
namespace
{
struct vertex_hash
{
    std::uint32_t operator()(const vec3f& v) const noexcept
    {
        auto to_bits = [](float value) noexcept -> std::uint32_t
        {
            return std::bit_cast<std::uint32_t>(value == 0.0f ? 0.0f : value);
        };

        return hash::murmur_32({to_bits(v.x), to_bits(v.y), to_bits(v.z)});
    }
};

std::uint64_t make_half_edge(std::uint32_t v0, std::uint32_t v1) noexcept
{
    return (static_cast<std::uint64_t>(v0) << 32) | v1;
}
} // namespace

float mesh_simplifier_meshopt::simplify(std::uint32_t target_triangle_count, float target_error)
{
    m_vertex_count = 0;
    m_index_count = 0;
    m_edge_vertices.clear();
    m_vertex_remap.clear();

    if (m_positions.empty() || m_indexes.empty())
    {
        return 0.0f;
    }

    assert(m_indexes.size() % 3 == 0);

    std::size_t target_index_count = std::min<std::size_t>(
        static_cast<std::size_t>(target_triangle_count) * 3,
        m_indexes.size());

    if (target_index_count == m_indexes.size())
    {
        compact(m_indexes.size(), false);
        collect_edge_vertices();
        return 0.0f;
    }

    std::vector<std::uint8_t> vertex_locks;
    if (!m_locked_positions.empty())
    {
        std::unordered_set<vec3f, vertex_hash> locked_positions;
        locked_positions.reserve(m_locked_positions.size());

        for (const vec3f& position : m_locked_positions)
        {
            locked_positions.insert(position);
        }

        vertex_locks.resize(m_positions.size(), 0);
        for (std::size_t i = 0; i < m_positions.size(); ++i)
        {
            if (locked_positions.contains(m_positions[i]))
            {
                vertex_locks[i] = meshopt_SimplifyVertex_Lock;
            }
        }
    }

    std::size_t attribute_count = get_attribute_count();
    float* attributes_data = attribute_count > 0 ? m_attributes.data() : nullptr;
    std::size_t attributes_stride = attribute_count * sizeof(float);
    const float* attribute_weights_data =
        attribute_count > 0 ? m_attribute_weights.data() : nullptr;
    const std::uint8_t* vertex_lock_data = vertex_locks.empty() ? nullptr : vertex_locks.data();

    float result_error = 0.0f;
    std::size_t index_count = meshopt_simplifyWithUpdate(
        m_indexes.data(),
        m_indexes.size(),
        &m_positions[0].x,
        m_positions.size(),
        sizeof(vec3f),
        attributes_data,
        attributes_stride,
        attribute_weights_data,
        attribute_count,
        vertex_lock_data,
        target_index_count,
        std::max(target_error, 0.0f),
        meshopt_SimplifyErrorAbsolute,
        &result_error);

    compact(index_count, true);
    collect_edge_vertices();

    return result_error;
}

void mesh_simplifier_meshopt::compact(std::size_t index_count, bool correct_attributes)
{
    if (index_count == 0)
    {
        return;
    }

    m_vertex_remap.assign(m_positions.size(), 0xFFFFFFFF);
    std::size_t vertex_count = meshopt_optimizeVertexFetchRemap(
        m_vertex_remap.data(),
        m_indexes.data(),
        index_count,
        m_positions.size());

    meshopt_remapIndexBuffer(
        m_indexes.data(),
        m_indexes.data(),
        index_count,
        m_vertex_remap.data());
    meshopt_remapVertexBuffer(
        m_positions.data(),
        m_positions.data(),
        m_positions.size(),
        sizeof(vec3f),
        m_vertex_remap.data());

    std::size_t attribute_count = get_attribute_count();
    if (attribute_count > 0)
    {
        meshopt_remapVertexBuffer(
            m_attributes.data(),
            m_attributes.data(),
            m_positions.size(),
            attribute_count * sizeof(float),
            m_vertex_remap.data());

        if (correct_attributes && m_correct_attributes)
        {
            for (std::size_t i = 0; i < vertex_count; ++i)
            {
                m_correct_attributes(m_attributes.data() + (i * attribute_count));
            }
        }
    }

    m_vertex_count = static_cast<std::uint32_t>(vertex_count);
    m_index_count = static_cast<std::uint32_t>(index_count);
}

void mesh_simplifier_meshopt::collect_edge_vertices()
{
    if (m_index_count == 0)
    {
        return;
    }

    std::vector<std::uint64_t> half_edges;
    half_edges.reserve(m_index_count);

    for (std::uint32_t i = 0; i < m_index_count; i += 3)
    {
        std::uint32_t i0 = m_indexes[i + 0];
        std::uint32_t i1 = m_indexes[i + 1];
        std::uint32_t i2 = m_indexes[i + 2];

        half_edges.push_back(make_half_edge(i0, i1));
        half_edges.push_back(make_half_edge(i1, i2));
        half_edges.push_back(make_half_edge(i2, i0));
    }

    std::ranges::sort(half_edges);

    for (std::uint32_t i = 0; i < m_index_count; i += 3)
    {
        std::uint32_t tri[3] = {
            m_indexes[i + 0],
            m_indexes[i + 1],
            m_indexes[i + 2],
        };

        for (std::uint32_t j = 0; j < 3; ++j)
        {
            std::uint32_t v0 = tri[j];
            std::uint32_t v1 = tri[(j + 1) % 3];

            if (!std::ranges::binary_search(half_edges, make_half_edge(v1, v0)))
            {
                m_edge_vertices.push_back(m_positions[v0]);
                m_edge_vertices.push_back(m_positions[v1]);
            }
        }
    }
}
} // namespace violet
