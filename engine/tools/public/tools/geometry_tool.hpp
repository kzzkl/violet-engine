#pragma once

#include "graphics/cluster.hpp"
#include "math/types.hpp"
#include <limits>
#include <span>
#include <vector>

namespace violet
{
class geometry_tool
{
public:
    static std::vector<vec4f> generate_tangents(
        std::span<const vec3f> positions,
        std::span<const vec3f> normals,
        std::span<const vec2f> uvs,
        std::span<const std::uint32_t> indexes);

    static std::vector<vec3f> generate_smooth_normals(
        std::span<const vec3f> positions,
        std::span<const vec3f> normals,
        std::span<const vec4f> tangents,
        std::span<const std::uint32_t> indexes);

    struct simplify_input
    {
        struct section
        {
            std::uint32_t vertex_offset;
            std::uint32_t index_offset;
            std::uint32_t index_count;
        };

        std::span<const vec3f> positions;
        std::span<const vec3f> normals;
        std::span<const vec4f> tangents;
        std::span<const vec2f> uvs;
        std::span<const std::uint32_t> indexes;
        std::vector<section> sections;
        std::span<const vec3f> locked_positions;

        std::uint32_t target_triangle_count{0};
        float target_error{std::numeric_limits<float>::max()};
        bool relative_error{false};
    };

    struct simplify_output
    {
        struct section
        {
            std::uint32_t vertex_offset;
            std::uint32_t index_offset;
            std::uint32_t index_count;
        };

        std::vector<vec3f> positions;
        std::vector<vec3f> normals;
        std::vector<vec4f> tangents;
        std::vector<vec2f> uvs;
        std::vector<std::uint32_t> indexes;
        std::vector<section> sections;

        std::vector<vec3f> edge_vertices;
        float error{0.0f};
    };

    static simplify_output simplify(const simplify_input& input);

    struct cluster_input
    {
        struct section
        {
            std::uint32_t vertex_offset;
            std::uint32_t index_offset;
            std::uint32_t index_count;
        };

        std::span<const vec3f> positions;
        std::span<const vec3f> normals;
        std::span<const vec4f> tangents;
        std::span<const vec2f> uvs;
        std::span<const std::uint32_t> indexes;
        std::vector<section> sections;
    };

    struct cluster_output
    {
        struct section
        {
            std::vector<cluster> clusters;
            std::vector<cluster_node> cluster_nodes;
        };

        std::vector<std::byte> data;
        std::vector<section> sections;
    };

    static cluster_output generate_clusters(const cluster_input& input);
};
} // namespace violet