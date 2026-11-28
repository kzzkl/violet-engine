#pragma once

#include "algorithm/hash.hpp"
#include "graphics/geometry.hpp"
#include "graphics/material.hpp"
#include <span>

namespace violet
{
class gpu_buffer_uploader;

class render_batcher
{
public:
    struct instance_change
    {
        render_id instance_id;

        geometry_id geometry_id;
        material_id material_id;
    };

    virtual ~render_batcher() = default;

    virtual std::vector<std::uint32_t> add_instances(
        std::span<const instance_change> instances) = 0;

    virtual void remove_instances(std::span<const render_id> instances) = 0;

    virtual void update(gpu_buffer_uploader& uploader) {}
};

enum render_batch_flag : std::uint32_t
{
    RENDER_BATCH_NONE = 0,
    RENDER_BATCH_CLUSTER = 1 << 0,
};
using render_batch_flags = std::uint32_t;

class primary_batcher : public render_batcher
{
public:
    struct pipeline_batch
    {
        bool is_empty() const noexcept
        {
            return geometry_batches.empty();
        }

        bool is_cluster() const noexcept
        {
            return flags & RENDER_BATCH_CLUSTER;
        }

        render_id shader_id;
        render_id render_state_id;
        render_id resolve_id;

        surface_type surface;
        render_batch_flags flags;

        std::vector<render_id> geometry_batches;
    };

    struct geometry_batch
    {
        rhi_buffer* index_buffer{nullptr};
        std::uint32_t instance_offset;
        std::uint32_t instance_count;
        std::uint32_t pipeline_batch_id;
    };

    primary_batcher();

    std::vector<std::uint32_t> add_instances(std::span<const instance_change> instances) override;

    void remove_instances(std::span<const render_id> instances) override;

    void update(gpu_buffer_uploader& uploader) override;

    const std::vector<pipeline_batch>& get_pipeline_batches() const noexcept
    {
        return m_pipeline_batches;
    }

    const std::vector<geometry_batch>& get_mesh_batches() const noexcept
    {
        return m_mesh_batches.batches;
    }

    rhi_buffer* get_mesh_batch_buffer() const noexcept
    {
        return m_mesh_batches.offset_buffer.get();
    }

    std::uint32_t get_mesh_instance_count() const noexcept
    {
        return m_mesh_batches.instance_count;
    }

    const std::vector<geometry_batch>& get_cluster_batches() const noexcept
    {
        return m_cluster_batches.batches;
    }

    rhi_buffer* get_cluster_batch_buffer() const noexcept
    {
        return m_cluster_batches.offset_buffer.get();
    }

    std::uint32_t get_cluster_instance_count() const noexcept
    {
        return m_cluster_batches.instance_count;
    }

    std::uint32_t get_instance_count() const noexcept
    {
        return static_cast<std::uint32_t>(m_instances.size());
    }

    bool has_surface(surface_type type) const noexcept
    {
        return m_surfaces.size() > type && m_surfaces[type] != 0;
    }

    template <typename F>
    void each_geometry_batch(const pipeline_batch& pipeline_batch, F&& fn) const
    {
        if (pipeline_batch.is_cluster())
        {
            for (const auto& geometry_batch_id : pipeline_batch.geometry_batches)
            {
                fn(geometry_batch_id, m_cluster_batches.batches[geometry_batch_id]);
            }
        }
        else
        {
            for (const auto& geometry_batch_id : pipeline_batch.geometry_batches)
            {
                fn(geometry_batch_id, m_mesh_batches.batches[geometry_batch_id]);
            }
        }
    }

private:
    struct pipeline_batch_key
    {
        render_id shader_id;
        render_id render_state_id;
        surface_type surface;
        render_batch_flags flags;

        bool operator==(const pipeline_batch_key&) const = default;
    };

    struct pipeline_batch_hash
    {
        std::size_t operator()(const pipeline_batch_key& key) const
        {
            std::size_t hash = 0;
            hash = hash::combine(hash, hash::xx_hash(key.shader_id));
            hash = hash::combine(hash, hash::xx_hash(key.render_state_id));
            hash = hash::combine(hash, hash::xx_hash(key.surface));
            hash = hash::combine(hash, hash::xx_hash(key.flags));
            return hash;
        }
    };

    struct geometry_batch_key
    {
        rhi_buffer* index_buffer{nullptr};
        render_id pipeline_batch_id;

        bool operator==(const geometry_batch_key&) const = default;
    };

    struct geometry_batch_hash
    {
        std::size_t operator()(const geometry_batch_key& key) const
        {
            std::size_t hash = 0;
            hash = hash::combine(hash, hash::xx_hash(key.index_buffer));
            hash = hash::combine(hash, hash::xx_hash(key.pipeline_batch_id));
            return hash;
        }
    };

    struct geometry_batch_domain
    {
        std::vector<geometry_batch> batches;
        std::vector<std::uint32_t> free_batches;
        std::unordered_map<geometry_batch_key, std::uint32_t, geometry_batch_hash> batch_map;

        std::vector<std::uint32_t> offsets;
        rhi_ptr<rhi_buffer> offset_buffer;

        std::uint32_t instance_count;

        void update_offsets()
        {
            instance_count = 0;
            offsets.clear();

            for (auto& batch : batches)
            {
                batch.instance_offset = instance_count;
                instance_count += batch.instance_count;

                offsets.push_back(batch.instance_offset);
            }
        }

        std::pair<render_id, std::uint32_t> acquire_geometry_batch(const geometry_batch_key& key)
        {
            auto iter = batch_map.find(key);
            if (iter != batch_map.end())
            {
                return {iter->second, ++batches[iter->second].instance_count};
            }

            render_id batch_id = INVALID_RENDER_ID;

            if (!free_batches.empty())
            {
                batch_id = free_batches.back();
                free_batches.pop_back();

                batches[batch_id] = {};
            }
            else
            {
                batch_id = static_cast<render_id>(batches.size());
                batches.emplace_back();
            }

            auto& batch = batches[batch_id];
            batch = {
                .index_buffer = key.index_buffer,
                .instance_count = 1,
                .pipeline_batch_id = key.pipeline_batch_id,
            };

            batch_map.emplace(key, batch_id);

            return {batch_id, 1};
        }

        std::size_t release_geometry_batch(render_id geometry_batch_id)
        {
            auto& batch = batches[geometry_batch_id];
            return --batch.instance_count;
        }
    };

    render_id acquire_geometry_batch(const geometry_batch_key& key, geometry_batch_domain& domain);
    void release_geometry_batch(render_id geometry_batch_id, geometry_batch_domain& domain);

    render_id acquire_pipeline_batch(const pipeline_batch_key& key);
    void release_pipeline_batch(render_id pipeline_batch_id);

    std::vector<pipeline_batch> m_pipeline_batches;
    std::vector<std::uint32_t> m_free_pipeline_batches;
    std::unordered_map<pipeline_batch_key, std::uint32_t, pipeline_batch_hash> m_pipeline_batch_map;

    geometry_batch_domain m_mesh_batches;
    geometry_batch_domain m_cluster_batches;

    struct instance_data
    {
        render_id pipeline_batch_id{INVALID_RENDER_ID};
        render_id geometry_batch_id{INVALID_RENDER_ID};

        operator bool() const noexcept
        {
            return pipeline_batch_id != INVALID_RENDER_ID && geometry_batch_id != INVALID_RENDER_ID;
        }
    };

    std::vector<instance_data> m_instances;

    std::vector<std::uint32_t> m_surfaces;

    enum dirty_flag
    {
        DIRTY_FLAG_NONE = 0,
        DIRTY_FLAG_MESH_BATCH = 1 << 0,
        DIRTY_FLAG_CLUSTER_BATCH = 1 << 1,
    };
    using dirty_flags = std::uint32_t;

    dirty_flags m_dirty{DIRTY_FLAG_NONE};
};
} // namespace violet