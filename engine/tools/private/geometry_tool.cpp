#include "tools/geometry_tool.hpp"
#include "algorithm/hash.hpp"
#include "common/utility.hpp"
#include "math/box.hpp"
#include "math/vector.hpp"
#include "mikktspace.h"
#include <cmath>
#include <queue>
#include <unordered_map>

#ifndef VIOLET_USE_MESH_OPTIMIZER
#define VIOLET_USE_MESH_OPTIMIZER 1
#endif

#if VIOLET_USE_MESH_OPTIMIZER
#include "cluster/cluster_builder_meshopt.hpp"
#include "mesh_simplifier/mesh_simplifier_meshopt.hpp"
#else
#include "cluster/cluster_builder.hpp"
#include "mesh_simplifier/mesh_simplifier.hpp"
#endif

namespace violet
{
namespace
{
#if VIOLET_USE_MESH_OPTIMIZER
using cluster_builder_type = cluster_builder_meshopt;
using mesh_simplifier_type = mesh_simplifier_meshopt;
#else
using cluster_builder_type = cluster_builder;
using mesh_simplifier_type = mesh_simplifier;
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
    simplify_output output;

    if (input.positions.empty() || input.indexes.empty())
    {
        output.sections.resize(input.sections.size());
        return output;
    }

    std::vector<simplify_input::section> input_sections = input.sections;
    if (input_sections.empty())
    {
        input_sections.push_back({
            .vertex_offset = 0,
            .index_offset = 0,
            .index_count = static_cast<std::uint32_t>(input.indexes.size()),
        });
    }

    std::vector<float> attribute_weights;
    if (!input.normals.empty())
    {
        attribute_weights.insert(attribute_weights.end(), 3, 1.0f);
    }

    if (!input.tangents.empty())
    {
        attribute_weights.insert(attribute_weights.end(), {0.0625f, 0.0625f, 0.0625f, 0.5f});
    }

    if (!input.uvs.empty())
    {
        attribute_weights.insert(attribute_weights.end(), 2, 1.0f / 128.0f);
    }

    auto attribute_count = static_cast<std::uint32_t>(attribute_weights.size());

    std::size_t total_index_count = 0;
    for (const auto& section : input_sections)
    {
        total_index_count += section.index_count;
    }

    if (total_index_count == 0)
    {
        output.sections.resize(input_sections.size());
        return output;
    }

    auto sanitize_position = [](const vec3f& v) -> vec3f
    {
        return {
            std::isnan(v.x) ? 0.0f : v.x,
            std::isnan(v.y) ? 0.0f : v.y,
            std::isnan(v.z) ? 0.0f : v.z,
        };
    };

    auto sanitize_normal = [](const vec3f& v) -> vec3f
    {
        if (std::isnan(v.x) || std::isnan(v.y) || std::isnan(v.z))
        {
            return {0.0f, 1.0f, 0.0f};
        }

        return v;
    };

    auto sanitize_tangent = [](const vec4f& v) -> vec4f
    {
        float w = std::isnan(v.w) ? 1.0f : v.w;
        if (std::isnan(v.x) || std::isnan(v.y) || std::isnan(v.z))
        {
            return {1.0f, 0.0f, 0.0f, w};
        }

        return {v.x, v.y, v.z, w};
    };

    auto sanitize_uv = [](const vec2f& v) -> vec2f
    {
        return {
            std::isnan(v.x) ? 0.0f : v.x,
            std::isnan(v.y) ? 0.0f : v.y,
        };
    };

    // Unpack each section into disjoint vertex index ranges so cross-section boundaries
    // become attribute seams rather than shared vertices across materials.
    std::vector<vec3f> positions;
    std::vector<float> attributes;
    std::vector<std::uint32_t> indexes;
    std::vector<std::uint32_t> vertex_sections;

    positions.reserve(input.positions.size());
    attributes.reserve(input.positions.size() * attribute_count);
    indexes.reserve(total_index_count);
    vertex_sections.reserve(input.positions.size());

    for (std::size_t section_index = 0; section_index < input_sections.size(); ++section_index)
    {
        const auto& section = input_sections[section_index];

        std::unordered_map<std::uint32_t, std::uint32_t> local_remap;
        local_remap.reserve(section.index_count);

        for (std::uint32_t i = 0; i < section.index_count; ++i)
        {
            std::uint32_t src_index =
                input.indexes[section.index_offset + i] + section.vertex_offset;

            auto [iter, inserted] =
                local_remap.emplace(src_index, static_cast<std::uint32_t>(positions.size()));
            if (inserted)
            {
                positions.push_back(sanitize_position(input.positions[src_index]));
                vertex_sections.push_back(static_cast<std::uint32_t>(section_index));

                if (!input.normals.empty())
                {
                    vec3f normal = sanitize_normal(input.normals[src_index]);
                    attributes.push_back(normal.x);
                    attributes.push_back(normal.y);
                    attributes.push_back(normal.z);
                }

                if (!input.tangents.empty())
                {
                    vec4f tangent = sanitize_tangent(input.tangents[src_index]);
                    attributes.push_back(tangent.x);
                    attributes.push_back(tangent.y);
                    attributes.push_back(tangent.z);
                    attributes.push_back(tangent.w);
                }

                if (!input.uvs.empty())
                {
                    vec2f uv = sanitize_uv(input.uvs[src_index]);
                    attributes.push_back(uv.x);
                    attributes.push_back(uv.y);
                }
            }

            indexes.push_back(iter->second);
        }
    }

    mesh_simplifier_type simplifier;
    simplifier.set_positions(positions);
    simplifier.set_indexes(indexes);

    if (attribute_count > 0)
    {
        simplifier.set_attributes(
            attributes,
            attribute_weights,
            [&](float* vertex_attributes)
            {
                if (!input.normals.empty())
                {
                    auto& normal = *reinterpret_cast<vec3f*>(vertex_attributes);
                    normal = vector::normalize(normal);
                    vertex_attributes += 3;
                }

                if (!input.tangents.empty())
                {
                    auto& tangent = *reinterpret_cast<vec3f*>(vertex_attributes);
                    tangent = vector::normalize(tangent);
                    vertex_attributes += 3;

                    auto& sign = *vertex_attributes;
                    sign = sign < 0.0f ? -1.0f : 1.0f;
                    vertex_attributes += 1;
                }
            });
    }

    for (const auto& locked_position : input.locked_positions)
    {
        simplifier.lock_position(locked_position);
    }

    float target_error = input.target_error;
    if (input.relative_error && target_error < std::numeric_limits<float>::max())
    {
        box3f bounds = box::create(positions);
        float scale = vector::max(box::get_extent(bounds));
        if (scale > 0.0f)
        {
            target_error *= scale;
        }
    }

    output.error = simplifier.simplify(input.target_triangle_count, target_error);
    output.edge_vertices = simplifier.get_edge_vertices();

    std::uint32_t simplified_vertex_count = simplifier.get_vertex_count();
    std::uint32_t simplified_index_count = simplifier.get_index_count();
    const auto& vertex_remap = simplifier.get_vertex_remap();

    std::vector<std::uint32_t> compacted_vertex_sections(simplified_vertex_count, 0xFFFFFFFF);
    for (std::size_t old_vertex = 0; old_vertex < vertex_remap.size(); ++old_vertex)
    {
        std::uint32_t new_vertex = vertex_remap[old_vertex];
        if (new_vertex != 0xFFFFFFFF)
        {
            compacted_vertex_sections[new_vertex] = vertex_sections[old_vertex];
        }
    }

    std::vector<std::vector<std::uint32_t>> section_indexes(input_sections.size());
    for (std::uint32_t i = 0; i < simplified_index_count; i += 3)
    {
        std::uint32_t i0 = indexes[i + 0];
        std::uint32_t i1 = indexes[i + 1];
        std::uint32_t i2 = indexes[i + 2];

        std::uint32_t section_index = compacted_vertex_sections[i0];
        assert(section_index < input_sections.size());

        auto& bucket = section_indexes[section_index];
        bucket.push_back(i0);
        bucket.push_back(i1);
        bucket.push_back(i2);
    }

    output.positions.reserve(simplified_vertex_count);
    if (!input.normals.empty())
    {
        output.normals.reserve(simplified_vertex_count);
    }
    if (!input.tangents.empty())
    {
        output.tangents.reserve(simplified_vertex_count);
    }
    if (!input.uvs.empty())
    {
        output.uvs.reserve(simplified_vertex_count);
    }
    output.indexes.reserve(simplified_index_count);
    output.sections.reserve(input_sections.size());

    for (std::size_t section_index = 0; section_index < input_sections.size(); ++section_index)
    {
        auto out_vertex_offset = static_cast<std::uint32_t>(output.positions.size());
        auto out_index_offset = static_cast<std::uint32_t>(output.indexes.size());

        const auto& bucket = section_indexes[section_index];
        if (!bucket.empty())
        {
            std::unordered_map<std::uint32_t, std::uint32_t> section_vertex_remap;
            section_vertex_remap.reserve(bucket.size());

            for (std::uint32_t vertex_index : bucket)
            {
                auto local_vertex_index =
                    static_cast<std::uint32_t>(output.positions.size()) - out_vertex_offset;

                auto [iter, inserted] =
                    section_vertex_remap.emplace(vertex_index, local_vertex_index);
                if (inserted)
                {
                    output.positions.push_back(positions[vertex_index]);

                    const float* attribute_data =
                        attributes.data() +
                        (static_cast<std::size_t>(vertex_index) * attribute_count);

                    if (!input.normals.empty())
                    {
                        vec3f normal;
                        std::memcpy(&normal, attribute_data, sizeof(vec3f));
                        output.normals.push_back(normal);
                        attribute_data += 3;
                    }

                    if (!input.tangents.empty())
                    {
                        vec4f tangent;
                        std::memcpy(&tangent, attribute_data, sizeof(vec4f));
                        output.tangents.push_back(tangent);
                        attribute_data += 4;
                    }

                    if (!input.uvs.empty())
                    {
                        vec2f uv;
                        std::memcpy(&uv, attribute_data, sizeof(vec2f));
                        output.uvs.push_back(uv);
                        attribute_data += 2;
                    }
                }

                output.indexes.push_back(iter->second);
            }
        }
        else if (input_sections[section_index].index_count > 0)
        {
            // Fallback to original section geometry if simplification collapsed all triangles.
            const auto& section = input_sections[section_index];

            std::unordered_map<std::uint32_t, std::uint32_t> section_vertex_remap;
            section_vertex_remap.reserve(section.index_count);

            for (std::uint32_t i = 0; i < section.index_count; ++i)
            {
                std::uint32_t src_index =
                    input.indexes[section.index_offset + i] + section.vertex_offset;
                auto local_vertex_index =
                    static_cast<std::uint32_t>(output.positions.size()) - out_vertex_offset;

                auto [iter, inserted] = section_vertex_remap.emplace(src_index, local_vertex_index);
                if (inserted)
                {
                    output.positions.push_back(sanitize_position(input.positions[src_index]));

                    if (!input.normals.empty())
                    {
                        output.normals.push_back(sanitize_normal(input.normals[src_index]));
                    }

                    if (!input.tangents.empty())
                    {
                        output.tangents.push_back(sanitize_tangent(input.tangents[src_index]));
                    }

                    if (!input.uvs.empty())
                    {
                        output.uvs.push_back(sanitize_uv(input.uvs[src_index]));
                    }
                }

                output.indexes.push_back(iter->second);
            }
        }

        output.sections.push_back({
            .vertex_offset = out_vertex_offset,
            .index_offset = out_index_offset,
            .index_count = static_cast<std::uint32_t>(output.indexes.size()) - out_index_offset,
        });
    }

    return output;
}

geometry_tool::cluster_output geometry_tool::generate_clusters(const cluster_input& input)
{
    cluster_output output;

    for (std::size_t section_index = 0; section_index < input.sections.size(); ++section_index)
    {
        const auto& section = input.sections[section_index];

        std::unordered_map<std::uint32_t, std::uint32_t> vertex_remap;

        std::vector<vec3f> positions;
        std::vector<vec3f> normals;
        std::vector<vec4f> tangents;
        std::vector<vec2f> uvs;

        std::vector<std::uint32_t> indexes;
        indexes.reserve(section.index_count);

        for (std::uint32_t i = 0; i < section.index_count; ++i)
        {
            std::uint32_t vertex_index =
                input.indexes[section.index_offset + i] + section.vertex_offset;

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

        cluster_output::section section_output;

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

        section_output.clusters.reserve(clusters.size());
        for (const auto& group : groups)
        {
            for (std::uint32_t i = 0; i < group.cluster_count; ++i)
            {
                const auto& cluster = clusters[group.cluster_offset + i];

                section_output.clusters.push_back({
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

        section_output.cluster_nodes.reserve(cluster_nodes.size());

        std::queue<std::uint32_t> queue;
        queue.push(static_cast<std::uint32_t>(cluster_nodes.size() - 1));
        while (!queue.empty())
        {
            const auto& cluster_node = cluster_nodes[queue.front()];
            queue.pop();

            section_output.cluster_nodes.push_back({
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
                section_output.cluster_nodes.back().child_offset = group.cluster_offset;
                section_output.cluster_nodes.back().child_count = group.cluster_count;
            }
            else
            {
                section_output.cluster_nodes.back().child_offset =
                    static_cast<std::uint32_t>(queue.size() + bvh_node_count);
                section_output.cluster_nodes.back().child_count =
                    static_cast<std::uint32_t>(cluster_node.children.size());

                for (std::uint32_t child : cluster_node.children)
                {
                    queue.push(child);
                }
            }
        }

        output.sections.push_back(std::move(section_output));
    }

    return output;
}
} // namespace violet