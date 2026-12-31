#pragma once

#include "graphics/cluster.hpp"
#include "graphics/distance_field/distance_field.hpp"
#include "graphics/resources/texture.hpp"

namespace violet
{
class mesh_loader
{
public:
    struct mesh_data
    {
        std::uint32_t geometry;
        std::vector<std::uint32_t> materials;
    };

    struct node_data
    {
        std::string name;

        std::int32_t mesh{-1};

        vec3f position{0.0f, 0.0f, 0.0f};
        vec4f rotation{0.0f, 0.0f, 0.0f, 1.0f};
        vec3f scale{1.0f, 1.0f, 1.0f};

        std::int32_t parent{-1};
    };

    struct material_data
    {
        vec3f albedo;
        float roughness;
        float metallic;
        vec3f emissive;

        std::int32_t albedo_texture{-1};
        std::int32_t roughness_metallic_texture{-1};
        std::int32_t emissive_texture{-1};
        std::int32_t normal_texture{-1};

        rhi_cull_mode cull_mode{RHI_CULL_MODE_BACK};
        float opacity_cutoff{0.0f};
    };

    struct section_data
    {
        std::uint32_t vertex_offset;
        std::uint32_t index_offset;
        std::uint32_t index_count;

        std::vector<cluster> clusters;
        std::vector<cluster_node> cluster_nodes;

        box3f bounding_box;
        sphere3f bounding_sphere;
    };

    struct geometry_data
    {
        std::vector<vec3f> positions;
        std::vector<vec3f> normals;
        std::vector<vec4f> tangents;
        std::vector<vec2f> uvs;
        std::vector<std::uint32_t> indexes;

        std::vector<std::byte> cluster_data;

        std::vector<section_data> sections;

        std::int32_t distance_field{-1};
        std::int32_t proxy{-1};
    };

    struct scene_data
    {
        std::vector<texture_data> textures;
        std::vector<material_data> materials;

        std::vector<geometry_data> geometries;
        std::vector<geometry_data> geometry_proxies;

        std::vector<distance_field> distance_fields;

        std::vector<mesh_data> meshes;
        std::vector<node_data> nodes;
    };

    mesh_loader& generate_clusters()
    {
        m_options |= OPTION_GENERATE_CLUSTERS;
        return *this;
    }

    mesh_loader& generate_proxy(float target_error, float simplify_ratio)
    {
        m_options |= OPTION_GENERATE_PROXY;
        m_proxy_target_error = target_error;
        m_proxy_simplify_ratio = simplify_ratio;
        return *this;
    }

    mesh_loader& generate_mipmaps()
    {
        m_options |= OPTION_GENERATE_MIPMAPS;
        return *this;
    }

    mesh_loader& compress_textures()
    {
        m_options |= OPTION_COMPRESS_TEXTURES;
        return *this;
    }

    mesh_loader& generate_distance_field()
    {
        m_options |= OPTION_GENERATE_DISTANCE_FIELD;
        return *this;
    }

    mesh_loader& save_cache()
    {
        m_save_cache = true;
        return *this;
    }

    bool load(std::string_view path, scene_data& scene_datas);

private:
    bool load_cache(std::string_view path, scene_data& scene_data);
    bool save_cache(std::string_view path, const scene_data& scene_data);

    enum option
    {
        OPTION_NONE = 0,
        OPTION_GENERATE_CLUSTERS = 1 << 0,
        OPTION_GENERATE_PROXY = 1 << 1,
        OPTION_GENERATE_MIPMAPS = 1 << 2,
        OPTION_COMPRESS_TEXTURES = 1 << 3,
        OPTION_GENERATE_DISTANCE_FIELD = 1 << 4,
    };
    using options = std::uint32_t;

    options m_options{OPTION_NONE};

    float m_proxy_target_error;
    float m_proxy_simplify_ratio;

    bool m_save_cache{false};
};
} // namespace violet