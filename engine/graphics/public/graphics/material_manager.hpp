#pragma once

#include "common/allocator.hpp"
#include "graphics/gpu_buffer_uploader.hpp"
#include "graphics/material.hpp"
#include "graphics/render_graph/rdg_pipeline.hpp"
#include "graphics/resources/persistent_buffer.hpp"
#include "graphics/shading_model.hpp"
#include <array>
#include <mutex>
#include <unordered_map>

namespace violet
{
enum material_pipeline_type
{
    MATERIAL_PIPELINE_TYPE_RASTER,
    MATERIAL_PIPELINE_TYPE_RESOLVE,
    MATERIAL_PIPELINE_TYPE_RAY_TRACING,
};

template <material_pipeline_type T>
class material_pipeline
{
public:
    static constexpr material_pipeline_type type = T;

    virtual ~material_pipeline() = default;
};

template <typename T, material_pipeline_type Type>
concept is_material_pipeline = requires { requires T::type == Type; };

class material_pipeline_raster : public material_pipeline<MATERIAL_PIPELINE_TYPE_RASTER>
{
public:
    virtual rdg_raster_pipeline get_pipeline(
        std::span<const std::wstring> defines,
        const material_render_state& render_state,
        shader_variant_flags variant_flags) const = 0;
};

class material_pipeline_resolve : public material_pipeline<MATERIAL_PIPELINE_TYPE_RESOLVE>
{
public:
    virtual rdg_compute_pipeline get_pipeline(
        std::span<const std::wstring> defines,
        shader_variant_flags variant_flags) const = 0;
};

class material_pipeline_ray_tracing : public material_pipeline<MATERIAL_PIPELINE_TYPE_RAY_TRACING>
{
public:
    struct shader
    {
        render_id shader_id;
        std::span<const std::wstring> defines;

        shader_variant_flags variant_flags;
    };

    virtual rdg_ray_tracing_pipeline get_pipeline(std::span<const shader> shaders) const = 0;
};

class material_manager
{
public:
    material_manager(std::size_t material_buffer_size = 64ull * 1024);
    ~material_manager();

    material_id add_material(material* material);
    void remove_material(material_id material_id);

    const material* get_material(material_id material_id) const
    {
        return m_materials[material_id.get_index()].material;
    }

    render_id set_material_shader(material_id material_id, const material_shader& shader);

    render_id get_material_shader_id(material_id material_id) const
    {
        return m_materials[material_id.get_index()].shader_id;
    }

    render_id set_material_render_state(
        material_id material_id,
        const material_render_state& render_state);

    render_id get_material_render_state_id(material_id material_id) const
    {
        return m_materials[material_id.get_index()].render_state_id;
    }

    void set_shading_model(
        render_id shading_model_id,
        std::unique_ptr<shading_model>&& shading_model);
    shading_model* get_shading_model(render_id shading_model_id) const noexcept;

    render_id get_max_shading_model_id() const noexcept
    {
        return m_shading_models.empty() ? 0 : static_cast<render_id>(m_shading_models.size() - 1);
    }

    render_id get_resolve_id(material_id material_id) const
    {
        return get_resolve_id(m_materials[material_id.get_index()].shader_id);
    }

    render_id get_resolve_id(render_id shader_id) const
    {
        return m_shaders[shader_id].resolve_id;
    }

    std::uint32_t get_resolve_id_capacity() const noexcept
    {
        return static_cast<std::uint32_t>(m_resolves.size());
    }

    std::uint32_t get_ray_tracing_group_index(render_id shader_id) const
    {
        return m_shaders[shader_id].ray_tracing_group_index;
    }

    void upload(gpu_buffer_uploader& uploader);
    void update_constant(material_id material_id, const void* data, std::size_t size);

    void mark_dirty(material_id material_id);

    std::uint32_t get_material_constant_address(material_id material_id) const
    {
        return m_materials[material_id.get_index()].constant_allocation.offset;
    }

    raw_buffer* get_material_buffer() const noexcept
    {
        return m_material_buffer.get();
    }

    template <typename Functor>
    void each_dirty_material(Functor&& functor) const
    {
        for (const auto& [material_id, dirty_flags] : m_dirty_materials[1])
        {
            functor(m_materials[material_id].material, dirty_flags);
        }
    }

    template <typename T>
        requires(is_material_pipeline<T, MATERIAL_PIPELINE_TYPE_RASTER>)
    rdg_raster_pipeline get_raster_pipeline(
        render_id shader_id,
        render_id render_state_id,
        shader_variant_flags variant_flags = 0)
    {
        assert((variant_flags & SHADER_VARIANT_BUILTIN_FLAG_MASK) == 0);

        static const std::uint32_t pipeline_id = material_pipeline_index::value<T>();

        material_pipeline_key key = {
            .pipeline_id = pipeline_id,
            .shader_id = shader_id,
            .render_state_id = render_state_id,
            .variant_flags = variant_flags,
        };

        auto iter = m_raster_pipelines.find(key);
        if (iter != m_raster_pipelines.end())
        {
            return iter->second;
        }

        const auto& shader = m_shaders[shader_id].shader;
        const auto& render_state = m_render_states[render_state_id];

        T pipeline;

        return m_raster_pipelines[key] = pipeline.get_pipeline(
                   shader.defines,
                   render_state,
                   variant_flags | shader.variant_flags);
    }

    template <typename T>
        requires(is_material_pipeline<T, MATERIAL_PIPELINE_TYPE_RASTER>)
    rdg_raster_pipeline get_raster_pipeline(
        material_id material_id,
        shader_variant_flags variant_flags = 0)
    {
        const auto& material = m_materials[material_id.get_index()];
        return get_raster_pipeline<T>(material.shader_id, material.render_state_id, variant_flags);
    }

    template <typename T>
        requires(is_material_pipeline<T, MATERIAL_PIPELINE_TYPE_RESOLVE>)
    rhi_compute_pipeline* get_resolve_pipeline(
        render_id resolve_id,
        std::uint32_t variant_flags = 0)
    {
        assert((variant_flags & SHADER_VARIANT_BUILTIN_FLAG_MASK) == 0);

        static const std::uint32_t pipeline_id = material_pipeline_index::value<T>();

        material_pipeline_key key = {
            .pipeline_id = pipeline_id,
            .shader_id = resolve_id,
            .render_state_id = INVALID_RENDER_ID,
            .variant_flags = variant_flags,
        };

        auto iter = m_resolve_pipelines.find(key);
        if (iter != m_resolve_pipelines.end())
        {
            return iter->second.get();
        }

        const auto& resolve = m_resolves[resolve_id];

        auto& device = render_device::instance();

        T pipeline;

        auto rdg = pipeline.get_pipeline(resolve.defines, variant_flags);
        auto rhi = device.create_pipeline({
            .compute_shader = rdg.compute_shader,
        });

        auto* result = rhi.get();

        m_resolve_pipelines[key] = std::move(rhi);

        return result;
    }

    template <typename T>
        requires(is_material_pipeline<T, MATERIAL_PIPELINE_TYPE_RAY_TRACING>)
    rhi_ray_tracing_pipeline* get_ray_tracing_pipeline()
    {
        static const std::uint32_t pipeline_id = material_pipeline_index::value<T>();

        auto iter = m_ray_tracing_pipelines.find(pipeline_id);
        if (iter != m_ray_tracing_pipelines.end())
        {
            return iter->second.get();
        }

        std::vector<material_pipeline_ray_tracing::shader> shaders;
        for (render_id shader_id = 0; shader_id < m_shaders.size(); ++shader_id)
        {
            const auto& shader = m_shaders[shader_id];

            if (shader.reference_count != 0)
            {
                shaders.push_back({
                    .shader_id = shader_id,
                    .defines = shader.shader.defines,
                    .variant_flags = shader.shader.variant_flags,
                });
            }
        }

        auto& device = render_device::instance();

        T pipeline;

        auto rdg = pipeline.get_pipeline(shaders);
        auto rhi = device.create_pipeline({
            .shaders = rdg.shaders.data(),
            .shader_count = static_cast<std::uint32_t>(rdg.shaders.size()),
            .groups = rdg.groups.data(),
            .group_count = static_cast<std::uint32_t>(rdg.groups.size()),
        });

        auto* result = rhi.get();

        m_ray_tracing_pipelines[pipeline_id] = std::move(rhi);

        return result;
    }

private:
    struct material_info
    {
        material* material{nullptr};

        render_id shader_id{INVALID_RENDER_ID};
        render_id render_state_id{INVALID_RENDER_ID};

        std::size_t constant_size{0};
        buffer_allocation constant_allocation{};
    };

    struct resolve_info
    {
        std::vector<std::wstring> defines;
        std::uint32_t reference_count{0};
    };

    struct resolve_key
    {
        std::vector<std::wstring> defines;

        bool operator==(const resolve_key& other) const = default;
    };

    struct resolve_hash
    {
        std::size_t operator()(const resolve_key& key) const
        {
            std::size_t hash = 0;

            for (const auto& define : key.defines)
            {
                hash ^= std::hash<std::wstring>{}(define) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
            }

            return hash;
        }
    };

    struct shader_info
    {
        material_shader shader;
        std::uint32_t reference_count{0};

        render_id resolve_id{INVALID_RENDER_ID};

        std::uint32_t ray_tracing_group_index{0xFFFFFFFF};
    };

    struct shader_key
    {
        render_id resolve_id;
        shader_variant_flags variant_flags;

        bool operator==(const shader_key& other) const = default;
    };

    struct shader_hash
    {
        std::size_t operator()(const shader_key& key) const
        {
            std::size_t hash = 0;
            hash = hash::combine(hash, hash::xx_hash(key.resolve_id));
            hash = hash::combine(hash, hash::xx_hash(key.variant_flags));
            return hash;
        }
    };

    using render_state_key = material_render_state;

    struct render_state_hash
    {
        std::size_t operator()(const render_state_key& key) const
        {
            return 0;
        }
    };

    struct material_pipeline_index : public type_index<material_pipeline_index, std::uint32_t, 1>
    {
    };

    struct material_pipeline_key
    {
        std::uint32_t pipeline_id;
        render_id shader_id;
        render_id render_state_id;
        shader_variant_flags variant_flags;

        bool operator==(const material_pipeline_key& other) const = default;
    };

    struct material_pipeline_hash
    {
        std::size_t operator()(const material_pipeline_key& key) const
        {
            return hash::xx_hash(key);
        }
    };

    render_id acquire_resolve(const std::vector<std::wstring>& defines);
    void release_resolve(render_id resolve_id);

    render_id acquire_shader(render_id resolve_id, const material_shader& shader);
    void release_shader(render_id shader_id);

    std::vector<material_info> m_materials;
    std::vector<material_id> m_free_material_ids;

    std::vector<resolve_info> m_resolves;
    std::unordered_map<resolve_key, render_id, resolve_hash> m_resolve_map;
    index_allocator m_resolve_allocator;

    std::vector<shader_info> m_shaders;
    std::unordered_map<shader_key, render_id, shader_hash> m_shader_map;
    index_allocator m_shader_allocator;

    std::vector<material_render_state> m_render_states;
    std::unordered_map<render_state_key, render_id, render_state_hash> m_render_state_map;
    index_allocator m_render_state_allocator;

    std::vector<std::unique_ptr<shading_model>> m_shading_models;

    std::unique_ptr<persistent_buffer> m_material_buffer;

    std::array<std::vector<std::pair<std::uint32_t, material::dirty_flags>>, 2> m_dirty_materials;

    std::unordered_map<material_pipeline_key, rdg_raster_pipeline, material_pipeline_hash>
        m_raster_pipelines;
    std::unordered_map<material_pipeline_key, rhi_ptr<rhi_compute_pipeline>, material_pipeline_hash>
        m_resolve_pipelines;

    std::unordered_map<std::uint32_t, rhi_ptr<rhi_ray_tracing_pipeline>> m_ray_tracing_pipelines;
    bool m_ray_tracing_dirty{false};

    mutable std::mutex m_mutex;
};
} // namespace violet