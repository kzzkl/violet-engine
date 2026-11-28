#include "tools/geometry_tool.hpp"
#include "algorithm/hash.hpp"
#include "common/utility.hpp"
#include "math/vector.hpp"
#include "mesh_simplifier/mesh_simplifier.hpp"
#include "mikktspace.h"
#include <queue>
#include <unordered_map>

#ifndef VIOLET_USE_MESH_OPTIMIZER
#define VIOLET_USE_MESH_OPTIMIZER 1
#endif

#if VIOLET_USE_MESH_OPTIMIZER
#include "cluster/cluster_builder_meshopt.hpp"
#else
#include "cluster/cluster_builder.hpp"
#endif

namespace violet
{
namespace
{
#if VIOLET_USE_MESH_OPTIMIZER
using cluster_builder_type = cluster_builder_meshopt;
#else
using cluster_builder_type = cluster_builder;
#endif

enum cluster_flag : std::uint8_t
{
    CLUSTER_HAS_NORMAL = 1 << 0,
    CLUSTER_HAS_TANGENT = 1 << 1,
    CLUSTER_HAS_TEXCOORD = 1 << 2,
};
using cluster_flags = std::uint32_t;

std::uint32_t get_cluster_data(
    const cluster_builder_type& builder,
    const cluster_builder_type::cluster& cluster,
    std::byte* data = nullptr)
{
    std::uint32_t size = static_cast<std::uint32_t>(sizeof(cluster_header));
    size = align_up(size, 16);

    cluster_header header = {
        .vertex_count = cluster.vertex_count,
        .index_count = cluster.index_count,
    };
    header.attribute_offsets.fill(0xFFFF);

    // Indexes
    header.index_offset = size;
    size += cluster.index_count * sizeof(std::uint32_t);
    size = align_up(size, 16);

    // Positions
    header.attribute_offsets[0] = static_cast<std::uint16_t>(size);
    size += cluster.vertex_count * sizeof(vec3f);
    size = align_up(size, 16);

    if (!builder.get_normals().empty())
    {
        header.attribute_offsets[1] = static_cast<std::uint16_t>(size);
        size += cluster.vertex_count * sizeof(vec3f);
        size = align_up(size, 16);
    }

    if (!builder.get_tangents().empty())
    {
        header.attribute_offsets[2] = static_cast<std::uint16_t>(size);
        size += cluster.vertex_count * sizeof(vec4f);
        size = align_up(size, 16);
    }

    if (!builder.get_uvs().empty())
    {
        header.attribute_offsets[3] = static_cast<std::uint16_t>(size);
        size += cluster.vertex_count * sizeof(vec2f);
        size = align_up(size, 16);
    }

    if (data != nullptr)
    {
        std::memcpy(data, &header, sizeof(cluster_header));

        const auto& indexes = builder.get_indexes();
        std::memcpy(
            data + header.index_offset,
            indexes.data() + cluster.index_offset,
            cluster.index_count * sizeof(std::uint32_t));

        const auto& positions = builder.get_positions();
        std::memcpy(
            data + header.attribute_offsets[0],
            positions.data() + cluster.vertex_offset,
            cluster.vertex_count * sizeof(vec3f));

        const auto& normals = builder.get_normals();
        if (!normals.empty())
        {
            std::memcpy(
                data + header.attribute_offsets[1],
                normals.data() + cluster.vertex_offset,
                cluster.vertex_count * sizeof(vec3f));
        }

        const auto& tangents = builder.get_tangents();
        if (!tangents.empty())
        {
            std::memcpy(
                data + header.attribute_offsets[2],
                tangents.data() + cluster.vertex_offset,
                cluster.vertex_count * sizeof(vec4f));
        }

        const auto& uvs = builder.get_uvs();
        if (!uvs.empty())
        {
            std::memcpy(
                data + header.attribute_offsets[3],
                uvs.data() + cluster.vertex_offset,
                cluster.vertex_count * sizeof(vec2f));
        }
    }

    return size;
}
} // namespace

std::vector<vec4f> geometry_tool::generate_tangents(
    std::span<const vec3f> positions,
    std::span<const vec3f> normals,
    std::span<const vec2f> uvs,
    std::span<const std::uint32_t> indexes)
{
    struct tangent_context : public SMikkTSpaceContext
    {
        std::span<const vec3f> positions;
        std::span<const vec3f> normals;
        std::span<const vec2f> uvs;
        std::span<const std::uint32_t> indexes;

        std::vector<vec4f>& tangents;
    };

    SMikkTSpaceInterface interface = {};
    interface.m_getNumFaces = [](const SMikkTSpaceContext* context) -> int
    {
        const auto* ctx = static_cast<const tangent_context*>(context);
        return static_cast<int>(ctx->indexes.size() / 3);
    };
    interface.m_getNumVerticesOfFace = [](const SMikkTSpaceContext* context, const int face) -> int
    {
        return 3;
    };
    interface.m_getPosition =
        [](const SMikkTSpaceContext* context, float* out, const int face, const int vert)
    {
        const auto* ctx = static_cast<const tangent_context*>(context);
        const vec3f& position = ctx->positions[ctx->indexes[(face * 3) + vert]];
        out[0] = position.x;
        out[1] = position.y;
        out[2] = position.z;
    };
    interface.m_getNormal =
        [](const SMikkTSpaceContext* context, float* out, const int face, const int vert)
    {
        const auto* ctx = static_cast<const tangent_context*>(context);
        const vec3f& normal = ctx->normals[ctx->indexes[(face * 3) + vert]];
        out[0] = normal.x;
        out[1] = normal.y;
        out[2] = normal.z;
    };
    interface.m_getTexCoord =
        [](const SMikkTSpaceContext* context, float* out, const int face, const int vert)
    {
        const auto* ctx = static_cast<const tangent_context*>(context);
        const vec2f& uv = ctx->uvs[ctx->indexes[(face * 3) + vert]];
        out[0] = uv.x;
        out[1] = uv.y;
    };
    interface.m_setTSpaceBasic = [](const SMikkTSpaceContext* context,
                                    const float* in,
                                    const float sign,
                                    const int face,
                                    const int vert)
    {
        const auto* ctx = static_cast<const tangent_context*>(context);
        vec4f& tangent = ctx->tangents[ctx->indexes[(face * 3) + vert]];
        tangent.x = in[0];
        tangent.y = in[1];
        tangent.z = in[2];
        tangent.w = sign;
    };

    std::vector<vec4f> result(positions.size());

    tangent_context context = {
        .positions = positions,
        .normals = normals,
        .uvs = uvs,
        .indexes = indexes,
        .tangents = result,
    };
    context.m_pInterface = &interface;

    if (!genTangSpaceDefault(&context))
    {
        return {};
    }

    return result;
}

std::vector<vec3f> geometry_tool::generate_smooth_normals(
    std::span<const vec3f> positions,
    std::span<const vec3f> normals,
    std::span<const vec4f> tangents,
    std::span<const std::uint32_t> indexes)
{
    struct vertex_normal
    {
        vec3f normal;
        float weight;
    };

    struct vec3_hash
    {
        std::size_t operator()(const vec3f& v) const noexcept
        {
            return hash::xx_hash(&v, sizeof(vec3f));
        }
    };

    std::unordered_map<vec3f, std::vector<vertex_normal>, vec3_hash> map;

    auto calculate_weight = [](const vec3f& a, const vec3f& b) -> float
    {
        return std::acos(vector::dot(a, b) / (vector::length(a) * vector::length(b)));
    };

    for (std::size_t i = 0; i < indexes.size(); i += 3)
    {
        vec3f v0 = positions[indexes[i + 0]];
        vec3f v1 = positions[indexes[i + 1]];
        vec3f v2 = positions[indexes[i + 2]];

        vec3f vec0 = v1 - v0;
        vec3f vec1 = v2 - v0;

        vec3f normal = vector::normalize(vector::cross(vec1, vec0));

        map[v0].push_back({normal, calculate_weight(v1 - v0, v2 - v0)});
        map[v1].push_back({normal, calculate_weight(v0 - v1, v2 - v1)});
        map[v2].push_back({normal, calculate_weight(v0 - v2, v1 - v2)});
    }

    std::vector<vec3f> result(positions.size());
    for (std::size_t i = 0; i < positions.size(); ++i)
    {
        vec3f smooth_normal = {};
        float total_weight = 0.0f;
        for (auto& [normal, weight] : map[positions[i]])
        {
            smooth_normal = smooth_normal + normal * weight;
            total_weight += weight;
        }

        if (vector::length(smooth_normal) != 0.0f)
        {
            smooth_normal = smooth_normal / total_weight;
            smooth_normal = vector::normalize(smooth_normal);
        }
        else
        {
            smooth_normal = normals[i];
        }

        vec3f tangent = {tangents[i].x, tangents[i].y, tangents[i].z};
        vec3f bitangent = vector::cross(normals[i], tangent) * tangents[i].w;

        result[i].x = vector::dot(smooth_normal, tangent);
        result[i].y = vector::dot(smooth_normal, bitangent);
        result[i].z = vector::dot(smooth_normal, normals[i]);
    }

    return result;
}

geometry_tool::simplify_output geometry_tool::simplify(const simplify_input& input)
{
    mesh_simplifier simplifier;
    simplifier.set_positions(input.positions);
    simplifier.set_indexes(input.indexes);

    std::vector<float> attribute_weights;

    std::vector<std::pair<const float*, std::uint32_t>> attribute_list;
    if (!input.normals.empty())
    {
        attribute_list.emplace_back(reinterpret_cast<const float*>(input.normals.data()), 3);
        attribute_weights.insert(attribute_weights.end(), 3, 1.0f);
    }

    if (!input.tangents.empty())
    {
        attribute_list.emplace_back(reinterpret_cast<const float*>(input.tangents.data()), 4);
        attribute_weights.insert(attribute_weights.end(), {0.0625f, 0.0625f, 0.0625f, 0.5f});
    }

    if (!input.uvs.empty())
    {
        attribute_list.emplace_back(reinterpret_cast<const float*>(input.uvs.data()), 2);
        attribute_weights.insert(attribute_weights.end(), 2, 1.0f / 128.0f);
    }

    std::uint32_t attribute_count = 0;
    for (auto [data, count] : attribute_list)
    {
        attribute_count += count;
    }

    std::vector<float> attributes(input.positions.size() * attribute_count);

    if (!attribute_list.empty())
    {
        std::uint32_t attribute_offset = 0;
        for (std::size_t i = 0; i < input.positions.size(); ++i)
        {
            for (auto [data, count] : attribute_list)
            {
                std::memcpy(
                    attributes.data() + attribute_offset,
                    data + (i * count),
                    count * sizeof(float));
                attribute_offset += count;
            }
        }

        simplifier.set_attributes(
            attributes,
            attribute_weights,
            [&](float* attributes)
            {
                if (!input.normals.empty())
                {
                    auto& normal = *reinterpret_cast<vec3f*>(attributes);
                    normal = vector::normalize(normal);
                    attributes += 3;
                }

                if (!input.tangents.empty())
                {
                    auto& tangent = *reinterpret_cast<vec3f*>(attributes);
                    tangent = vector::normalize(tangent);
                    attributes += 3;

                    auto& sign = *attributes;
                    sign = sign < 0.0f ? -1.0f : 1.0f;
                    attributes += 1;
                }
            });
    }

    for (const auto& locked_position : input.locked_positions)
    {
        simplifier.lock_position(locked_position);
    }

    simplifier.simplify(input.target_triangle_count);

    simplify_output output = {
        .vertex_count = simplifier.get_vertex_count(),
        .index_count = simplifier.get_index_count(),
        .edge_vertices = simplifier.get_edge_vertices(),
    };

    if (!attribute_list.empty())
    {
        const float* attribute_data = attributes.data();
        for (std::size_t i = 0; i < output.vertex_count; ++i)
        {
            if (!input.normals.empty())
            {
                std::memcpy(input.normals.data() + i, attribute_data, sizeof(vec3f));
                attribute_data += 3;
            }

            if (!input.tangents.empty())
            {
                std::memcpy(input.tangents.data() + i, attribute_data, sizeof(vec4f));
                attribute_data += 4;
            }

            if (!input.uvs.empty())
            {
                std::memcpy(input.uvs.data() + i, attribute_data, sizeof(vec2f));
                attribute_data += 2;
            }
        }
    }

    return output;
}

geometry_tool::cluster_output geometry_tool::generate_clusters(const cluster_input& input)
{
    cluster_output output;

    for (std::size_t submesh_index = 0; submesh_index < input.submeshes.size(); ++submesh_index)
    {
        const auto& submesh = input.submeshes[submesh_index];

        std::unordered_map<std::uint32_t, std::uint32_t> vertex_remap;

        std::vector<vec3f> positions;
        std::vector<vec3f> normals;
        std::vector<vec4f> tangents;
        std::vector<vec2f> uvs;

        std::vector<std::uint32_t> indexes;
        indexes.reserve(submesh.index_count);

        for (std::uint32_t i = 0; i < submesh.index_count; ++i)
        {
            std::uint32_t vertex_index =
                input.indexes[submesh.index_offset + i] + submesh.vertex_offset;

            auto iter = vertex_remap.find(vertex_index);
            if (iter == vertex_remap.end())
            {
                positions.push_back(input.positions[vertex_index]);

                if (!input.normals.empty())
                {
                    normals.push_back(input.normals[vertex_index]);
                }

                if (!input.tangents.empty())
                {
                    tangents.push_back(input.tangents[vertex_index]);
                }

                if (!input.uvs.empty())
                {
                    uvs.push_back(input.uvs[vertex_index]);
                }

                vertex_remap[vertex_index] = static_cast<std::uint32_t>(positions.size() - 1);
                vertex_index = static_cast<std::uint32_t>(positions.size() - 1);
            }
            else
            {
                vertex_index = iter->second;
            }

            indexes.push_back(vertex_index);
        }

        cluster_builder_type builder;

        builder.set_positions(positions);
        builder.set_indexes(indexes);

        if (!normals.empty())
        {
            builder.set_normals(normals);
        }

        if (!tangents.empty())
        {
            builder.set_tangents(tangents);
        }

        if (!uvs.empty())
        {
            builder.set_uvs(uvs);
        }

        builder.build();

        const auto& groups = builder.get_groups();
        const auto& clusters = builder.get_clusters();

        cluster_output::submesh submesh_output;

        std::size_t data_size = 0;
        std::size_t data_offset = output.data.size();

        std::vector<cluster_header> cluster_headers(clusters.size());

        std::vector<std::uint32_t> cluster_data_offsets(clusters.size());
        std::vector<std::uint32_t> cluster_data_sizes(clusters.size());

        for (std::size_t i = 0; i < clusters.size(); ++i)
        {
            cluster_data_offsets[i] = static_cast<std::uint32_t>(data_size);
            cluster_data_sizes[i] = get_cluster_data(builder, clusters[i]);

            data_size += cluster_data_sizes[i];
        }
        output.data.resize(output.data.size() + data_size);

        for (std::size_t i = 0; i < clusters.size(); ++i)
        {
            std::byte* data = output.data.data() + data_offset + cluster_data_offsets[i];
            get_cluster_data(builder, clusters[i], data);
        }

        submesh_output.clusters.reserve(clusters.size());
        for (const auto& group : groups)
        {
            for (std::uint32_t i = 0; i < group.cluster_count; ++i)
            {
                const auto& cluster = clusters[group.cluster_offset + i];

                submesh_output.clusters.push_back({
                    .data_offset = static_cast<std::uint32_t>(data_offset) +
                                   cluster_data_offsets[group.cluster_offset + i],
                    .data_size = cluster_data_sizes[group.cluster_offset + i],
                    .bounding_box = cluster.bounding_box,
                    .bounding_sphere = cluster.bounding_sphere,
                    .lod_bounds = cluster.lod_bounds,
                    .lod_error = cluster.lod_error,
                    .parent_lod_bounds = group.lod_bounds,
                    .parent_lod_error = group.max_parent_lod_error,
                    .lod = group.lod,
                });
            }
        }

        const auto& cluster_nodes = builder.get_cluster_nodes();
        std::uint32_t bvh_node_count = 0;

        submesh_output.cluster_nodes.reserve(cluster_nodes.size());

        std::queue<std::uint32_t> queue;
        queue.push(static_cast<std::uint32_t>(cluster_nodes.size() - 1));
        while (!queue.empty())
        {
            const auto& cluster_node = cluster_nodes[queue.front()];
            queue.pop();

            submesh_output.cluster_nodes.push_back({
                .bounding_box = cluster_node.bounding_box,
                .bounding_sphere = cluster_node.bounding_sphere,
                .lod_bounds = cluster_node.lod_bounds,
                .min_lod_error = cluster_node.min_lod_error,
                .max_parent_lod_error = cluster_node.max_parent_lod_error,
                .is_leaf = cluster_node.is_leaf,
                .depth = cluster_node.depth,
            });

            ++bvh_node_count;

            if (cluster_node.is_leaf)
            {
                const auto& group = groups[cluster_node.children[0]];
                submesh_output.cluster_nodes.back().child_offset = group.cluster_offset;
                submesh_output.cluster_nodes.back().child_count = group.cluster_count;
            }
            else
            {
                submesh_output.cluster_nodes.back().child_offset =
                    static_cast<std::uint32_t>(queue.size() + bvh_node_count);
                submesh_output.cluster_nodes.back().child_count =
                    static_cast<std::uint32_t>(cluster_node.children.size());

                for (std::uint32_t child : cluster_node.children)
                {
                    queue.push(child);
                }
            }
        }

        output.submeshes.push_back(std::move(submesh_output));
    }

    return output;
}
} // namespace violet