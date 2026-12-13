#pragma once

#include "algorithm/hash.hpp"
#include "graphics/geometry.hpp"
#include "graphics/gpu_array.hpp"
#include "graphics/gpu_buffer_uploader.hpp"
#include "graphics/material.hpp"
#include <span>
#include <unordered_map>

namespace violet
{
enum geometry_batch_domain : std::uint32_t
{
    GEOMETRY_BATCH_DOMAIN_MESH = 0,
    GEOMETRY_BATCH_DOMAIN_CLUSTER = 1,
};

template <typename Key>
struct pipeline_batch
{
    bool is_empty() const noexcept
    {
        return geometry_batches.empty();
    }

    Key key;
    std::vector<render_id> geometry_batches;
};

struct geometry_batch_key
{
    rhi_buffer* index_buffer{nullptr};
    render_id pipeline_batch_id;

    std::size_t hash() const
    {
        std::size_t hash = 0;
        hash = hash::combine(hash, hash::xx_hash(index_buffer));
        hash = hash::combine(hash, hash::xx_hash(pipeline_batch_id));
        return hash;
    }

    bool operator==(const geometry_batch_key&) const = default;
};

struct geometry_batch
{
    geometry_batch_key key;
    std::uint32_t instance_count;

    struct section
    {
        render_id section_batch_id;
        std::uint32_t instance_count;
    };

    struct
    {
        std::unordered_map<section_id, section> sections;
    } mesh;

    struct
    {
        render_id cluster_batch_id{INVALID_RENDER_ID};
    } cluster;

    bool is_clustered() const noexcept
    {
        return key.index_buffer == nullptr;
    }
};

template <typename T, typename Key>
class render_batch_table
{
public:
    using batch_type = T;
    using batch_key = Key;

    render_id acquire(const batch_key& key)
    {
        auto iter = m_batch_map.find(key);
        if (iter != m_batch_map.end())
        {
            return iter->second;
        }

        render_id batch_id = INVALID_RENDER_ID;

        if (!m_free_batches.empty())
        {
            batch_id = m_free_batches.back();
            m_free_batches.pop_back();

            m_batches[batch_id] = {};
        }
        else
        {
            batch_id = static_cast<render_id>(m_batches.size());
            m_batches.emplace_back();
        }

        m_batch_map.emplace(key, batch_id);

        m_batches[batch_id].key = key;

        return batch_id;
    }

    void release(render_id batch_id)
    {
        release(m_batches[batch_id].key);
    }

    void release(batch_key key)
    {
        auto iter = m_batch_map.find(key);
        if (iter == m_batch_map.end())
        {
            return;
        }

        render_id batch_id = iter->second;
        m_batch_map.erase(iter);

        m_batches[batch_id] = {};

        m_free_batches.push_back(batch_id);
    }

    std::vector<batch_type>& get_batches() noexcept
    {
        return m_batches;
    }

    const std::vector<batch_type>& get_batches() const noexcept
    {
        return m_batches;
    }

    batch_type& operator[](render_id batch_id)
    {
        return m_batches[batch_id];
    }

    const batch_type& operator[](render_id batch_id) const
    {
        return m_batches[batch_id];
    }

private:
    struct batch_hash
    {
        std::size_t operator()(const batch_key& key) const
        {
            return key.hash();
        }
    };

    std::vector<batch_type> m_batches;
    std::vector<std::uint32_t> m_free_batches;
    std::unordered_map<batch_key, render_id, batch_hash> m_batch_map;
};

class render_batcher
{
public:
    struct instance_info
    {
        render_id instance_id;

        geometry_id geometry_id;
        section_id section_id;

        material_id material_id;
    };

    static constexpr std::uint32_t max_pipeline_count = 2048;

    render_batcher(std::string_view name);

    virtual ~render_batcher() = default;

    std::vector<render_id> add_instances(std::span<const instance_info> instances);
    void remove_instances(std::span<const render_id> instances);

    void update(gpu_buffer_uploader& uploader);

    std::uint32_t get_instance_count() const
    {
        return m_mesh_instance_count + m_cluster_instance_count;
    }

    std::uint32_t get_instance_count(geometry_batch_domain domain) const
    {
        return domain == GEOMETRY_BATCH_DOMAIN_MESH ? m_mesh_instance_count :
                                                      m_cluster_instance_count;
    }

    const std::vector<geometry_batch>& get_geometry_batches() const
    {
        return m_geometry_batches.get_batches();
    }

    std::uint32_t get_geometry_batch_offset(render_id geometry_batch_id) const
    {
        return m_geometry_batch_offsets[geometry_batch_id];
    }

    rhi_buffer* get_geometry_batch_offset_buffer() const
    {
        return m_geometry_batch_offset_buffer.get();
    }

    rhi_buffer* get_section_batch_buffer() const
    {
        return m_section_batches.get_buffer();
    }

    std::uint32_t get_section_batch_capacity() const
    {
        return m_section_batches.get_capacity();
    }

    rhi_buffer* get_cluster_batch_buffer() const
    {
        return m_cluster_batches.get_buffer();
    }

    std::uint32_t get_cluster_batch_capacity() const
    {
        return m_cluster_batches.get_capacity();
    }

protected:
    enum dirty_flag
    {
        DIRTY_FLAG_NONE = 0,
        DIRTY_FLAG_PIPELINE_BATCH = 1 << 0,
        DIRTY_FLAG_GEOMETRY_BATCH = 1 << 1,
    };
    using dirty_flags = std::uint32_t;

    void mark_dirty(dirty_flags flags)
    {
        m_dirty_flags |= flags;
    }

private:
    virtual render_id acquire_pipeline_batch(const instance_info& instance) = 0;
    render_id acquire_geometry_batch(const instance_info& instance, render_id pipeline_batch_id);

    virtual void on_geometry_batch_acquired(render_id geometry_batch_id) = 0;
    virtual void on_geometry_batch_released(render_id geometry_batch_id) = 0;

    virtual void on_pipeline_batches_updated() {}

    struct instance_data
    {
        render_id geometry_batch_id{INVALID_RENDER_ID};

        operator bool() const noexcept
        {
            return geometry_batch_id != INVALID_RENDER_ID;
        }
    };

    std::vector<instance_data> m_instances;

    render_batch_table<geometry_batch, geometry_batch_key> m_geometry_batches;

    std::vector<std::uint32_t> m_geometry_batch_offsets;
    rhi_ptr<rhi_buffer> m_geometry_batch_offset_buffer;

    struct section_batch_data
    {
        struct field
        {
            static constexpr rhi_pipeline_stage_flags stages = RHI_PIPELINE_STAGE_COMPUTE;
            static constexpr rhi_access_flags access = RHI_ACCESS_SHADER_READ;

            std::uint32_t section_id;
            std::uint32_t geometry_batch_id;
        };

        using fields = gpu_element_fields<field>;

        std::uint32_t section_id;
        std::uint32_t geometry_batch_id;
    };
    gpu_sparse_array<section_batch_data> m_section_batches;

    struct cluster_batch_data
    {
        struct field
        {
            static constexpr rhi_pipeline_stage_flags stages = RHI_PIPELINE_STAGE_COMPUTE;
            static constexpr rhi_access_flags access = RHI_ACCESS_SHADER_READ;

            std::uint32_t geometry_batch_id;
        };

        using fields = gpu_element_fields<field>;

        std::uint32_t geometry_batch_id;
    };
    gpu_sparse_array<cluster_batch_data> m_cluster_batches;

    std::uint32_t m_mesh_instance_count{0};
    std::uint32_t m_cluster_instance_count{0};

    dirty_flags m_dirty_flags{DIRTY_FLAG_NONE};

    std::string m_name;
};

template <typename PipelineBatchKey>
class basic_batcher : public render_batcher
{
public:
    using pipeline_batch_type = pipeline_batch<PipelineBatchKey>;
    using pipeline_batch_key = PipelineBatchKey;

    basic_batcher(std::string_view name)
        : render_batcher(name)
    {
    }

    const pipeline_batch_type& get_pipeline_batch(render_id pipeline_batch_id) const
    {
        return m_pipeline_batches[pipeline_batch_id];
    }

    const std::vector<pipeline_batch_type>& get_pipeline_batches() const
    {
        return m_pipeline_batches.get_batches();
    }

private:
    render_id acquire_pipeline_batch(const instance_info& instance) override
    {
        render_id pipeline_batch_id = m_pipeline_batches.acquire(get_pipeline_batch_key(instance));

        const auto& pipeline_batch = m_pipeline_batches[pipeline_batch_id];
        if (pipeline_batch.geometry_batches.empty())
        {
            on_pipeline_batch_acquired(pipeline_batch_id);
            mark_dirty(DIRTY_FLAG_PIPELINE_BATCH);
        }

        return pipeline_batch_id;
    }

    void on_geometry_batch_acquired(render_id geometry_batch_id) override
    {
        const auto& geometry_batch = get_geometry_batches()[geometry_batch_id];
        auto& pipeline_batch = m_pipeline_batches[geometry_batch.key.pipeline_batch_id];
        pipeline_batch.geometry_batches.push_back(geometry_batch_id);
    }

    void on_geometry_batch_released(render_id geometry_batch_id) override
    {
        const auto& geometry_batch = get_geometry_batches()[geometry_batch_id];
        auto& pipeline_batch = m_pipeline_batches[geometry_batch.key.pipeline_batch_id];

        auto iter = std::ranges::find(pipeline_batch.geometry_batches, geometry_batch_id);
        assert(iter != pipeline_batch.geometry_batches.end());

        *iter = pipeline_batch.geometry_batches.back();
        pipeline_batch.geometry_batches.pop_back();

        if (pipeline_batch.geometry_batches.empty())
        {
            on_pipeline_batch_released(geometry_batch.key.pipeline_batch_id);
            m_pipeline_batches.release(pipeline_batch.key);
            mark_dirty(DIRTY_FLAG_PIPELINE_BATCH);
        }
    }

    virtual void on_pipeline_batch_acquired(render_id pipeline_batch_id) {}
    virtual void on_pipeline_batch_released(render_id pipeline_batch_id) {}

    virtual pipeline_batch_key get_pipeline_batch_key(const instance_info& instance) const = 0;

    render_batch_table<pipeline_batch_type, pipeline_batch_key> m_pipeline_batches;
};

struct primary_batch_key
{
    render_id shader_id;
    render_id render_state_id;
    surface_type surface;

    geometry_batch_domain domain;

    std::size_t hash() const
    {
        std::size_t hash = 0;
        hash = hash::combine(hash, hash::xx_hash(shader_id));
        hash = hash::combine(hash, hash::xx_hash(render_state_id));
        hash = hash::combine(hash, hash::xx_hash(surface));
        hash = hash::combine(hash, hash::xx_hash(domain));
        return hash;
    }

    bool operator==(const primary_batch_key&) const = default;
};

class primary_batcher : public basic_batcher<primary_batch_key>
{
public:
    primary_batcher();

    bool has_surface(surface_type type) const noexcept
    {
        return m_surfaces.size() > type && m_surfaces[type] != 0;
    }

    const std::vector<render_id>& get_resolve_ids() const noexcept
    {
        return m_resolve_ids;
    }

private:
    void on_pipeline_batch_acquired(render_id pipeline_batch_id) override;
    void on_pipeline_batch_released(render_id pipeline_batch_id) override;

    void on_pipeline_batches_updated() override;

    pipeline_batch_key get_pipeline_batch_key(const instance_info& instance) const override;

    std::vector<std::uint32_t> m_surfaces;
    std::vector<render_id> m_resolve_ids;
};

struct shadow_batch_key
{
    rhi_cull_mode cull_mode;
    bool opacity_cutoff;

    surface_type surface;
    geometry_batch_domain domain;

    std::size_t hash() const
    {
        std::size_t hash = 0;
        hash = hash::combine(hash, hash::xx_hash(cull_mode));
        hash = hash::combine(hash, hash::xx_hash(opacity_cutoff));
        hash = hash::combine(hash, hash::xx_hash(surface));
        hash = hash::combine(hash, hash::xx_hash(domain));
        return hash;
    }

    bool operator==(const shadow_batch_key&) const = default;
};

class shadow_batcher : public basic_batcher<shadow_batch_key>
{
public:
    shadow_batcher();

private:
    shadow_batch_key get_pipeline_batch_key(const instance_info& instance) const override;
};
} // namespace violet