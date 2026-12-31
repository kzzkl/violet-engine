#include "null/null_rhi.hpp"
#include <algorithm>
#include <cstring>
#include <utility>

namespace violet::null
{
namespace
{
class null_shader final : public rhi_shader
{
};

class null_raster_pipeline final : public rhi_raster_pipeline
{
};

class null_compute_pipeline final : public rhi_compute_pipeline
{
};

class null_ray_tracing_pipeline final : public rhi_ray_tracing_pipeline
{
public:
    explicit null_ray_tracing_pipeline(std::uint32_t group_count) noexcept
        : m_group_count(group_count)
    {
    }

    std::uint32_t get_group_count() const override
    {
        return m_group_count;
    }

    void get_group_handles(void* data, std::size_t size) const override
    {
        if (data != nullptr && size > 0)
        {
            std::memset(data, 0, size);
        }
    }

private:
    std::uint32_t m_group_count{0};
};

class null_parameter final : public rhi_parameter
{
public:
    void set_uniform(std::uint32_t index, const void* data, std::size_t size, std::size_t offset)
        override
    {
    }

    void set_srv(std::uint32_t index, rhi_texture_srv* srv, std::uint32_t offset) override {}
    void set_srv(std::uint32_t index, rhi_buffer_srv* srv, std::uint32_t offset) override {}
    void set_uav(std::uint32_t index, rhi_texture_uav* uav, std::uint32_t offset) override {}
    void set_uav(std::uint32_t index, rhi_buffer_uav* uav, std::uint32_t offset) override {}
    void set_sampler(std::uint32_t index, rhi_sampler* sampler, std::uint32_t offset) override {}
    void set_acceleration_structure(
        std::uint32_t index,
        rhi_acceleration_structure* acceleration_structure,
        std::uint32_t offset) override
    {
    }
};

class null_sampler final : public rhi_sampler
{
public:
    null_sampler(null_rhi* rhi, std::uint32_t bindless) noexcept
        : m_rhi(rhi),
          m_bindless(bindless)
    {
    }

    ~null_sampler() override
    {
        if (m_bindless != RHI_INVALID_BINDLESS_HANDLE)
        {
            m_rhi->free_sampler_bindless(m_bindless);
        }
    }

    std::uint32_t get_bindless() const noexcept override
    {
        return m_bindless;
    }

private:
    null_rhi* m_rhi;
    std::uint32_t m_bindless{RHI_INVALID_BINDLESS_HANDLE};
};

class null_fence final : public rhi_fence
{
public:
    void wait(std::uint64_t value) override {}
};

class null_query_pool final : public rhi_query_pool
{
public:
    explicit null_query_pool(std::uint32_t size) noexcept
        : m_size(size)
    {
    }

    void reset() override {}

    void get_results(std::uint64_t* data, std::uint32_t count) override
    {
        if (data != nullptr && count > 0)
        {
            std::memset(data, 0, sizeof(std::uint64_t) * count);
        }
    }

    std::uint32_t get_size() const override
    {
        return m_size;
    }

private:
    std::uint32_t m_size{0};
};

class null_acceleration_structure final : public rhi_acceleration_structure
{
public:
    void build(rhi_command* command, rhi_buffer* instances) override {}

    std::uint64_t get_device_address() const override
    {
        return reinterpret_cast<std::uintptr_t>(this);
    }
};

template <typename BaseDescriptor>
class null_resource_descriptor final : public BaseDescriptor
{
public:
    null_resource_descriptor(null_rhi* rhi, std::uint32_t bindless) noexcept
        : m_rhi(rhi),
          m_bindless(bindless)
    {
    }

    ~null_resource_descriptor() override
    {
        if (m_bindless != RHI_INVALID_BINDLESS_HANDLE)
        {
            m_rhi->free_resource_bindless(m_bindless);
        }
    }

    std::uint32_t get_bindless() const noexcept override
    {
        return m_bindless;
    }

private:
    null_rhi* m_rhi;
    std::uint32_t m_bindless{RHI_INVALID_BINDLESS_HANDLE};
};

class null_buffer_impl final : public null_buffer
{
public:
    null_buffer_impl(null_rhi* rhi, const rhi_buffer_desc& desc)
        : m_rhi(rhi),
          m_desc(desc)
    {
        m_desc.data = nullptr;

        if ((desc.flags & RHI_BUFFER_HOST_VISIBLE) != 0 && desc.size > 0)
        {
            m_data.resize(desc.size, 0);
            if (desc.data != nullptr)
            {
                std::memcpy(m_data.data(), desc.data, desc.size);
            }
        }
    }

    void* get_buffer_pointer() const noexcept override
    {
        return m_data.empty() ? nullptr : const_cast<std::uint8_t*>(m_data.data());
    }

    std::uint64_t get_device_address() const noexcept override
    {
        if ((m_desc.flags & RHI_BUFFER_DEVICE_ADDRESS) == 0)
        {
            return 0;
        }

        return reinterpret_cast<std::uintptr_t>(this);
    }

    std::size_t get_size() const noexcept override
    {
        return m_desc.size;
    }

    rhi_buffer_flags get_flags() const noexcept override
    {
        return m_desc.flags;
    }

    rhi_buffer_srv* get_srv(std::size_t offset, std::size_t size, rhi_format format) override
    {
        std::size_t resolved_size = size == 0 ? m_desc.size - offset : size;
        view_key key{offset, resolved_size, format};

        for (const auto& entry : m_srvs)
        {
            if (entry.key == key)
            {
                return entry.view.get();
            }
        }

        auto view = std::make_unique<null_resource_descriptor<rhi_buffer_srv>>(
            m_rhi,
            m_rhi->allocate_resource_bindless());
        auto* raw = view.get();
        m_srvs.push_back({key, std::move(view)});
        return raw;
    }

    rhi_buffer_uav* get_uav(std::size_t offset, std::size_t size, rhi_format format) override
    {
        std::size_t resolved_size = size == 0 ? m_desc.size - offset : size;
        view_key key{offset, resolved_size, format};

        for (const auto& entry : m_uavs)
        {
            if (entry.key == key)
            {
                return entry.view.get();
            }
        }

        auto view = std::make_unique<null_resource_descriptor<rhi_buffer_uav>>(
            m_rhi,
            m_rhi->allocate_resource_bindless());
        auto* raw = view.get();
        m_uavs.push_back({key, std::move(view)});
        return raw;
    }

    const rhi_buffer_desc& get_desc() const noexcept override
    {
        return m_desc;
    }

    const std::string& get_name() const noexcept override
    {
        return m_name;
    }

    const std::vector<std::uint8_t>& get_data() const noexcept override
    {
        return m_data;
    }

    void set_name(const char* name)
    {
        m_name = name != nullptr ? name : "";
    }

private:
    struct view_key
    {
        std::size_t offset;
        std::size_t size;
        rhi_format format;

        bool operator==(const view_key&) const noexcept = default;
    };

    template <typename View>
    struct view_entry
    {
        view_key key;
        std::unique_ptr<View> view;
    };

    null_rhi* m_rhi;
    rhi_buffer_desc m_desc;
    std::string m_name;
    std::vector<std::uint8_t> m_data;

    std::vector<view_entry<rhi_buffer_srv>> m_srvs;
    std::vector<view_entry<rhi_buffer_uav>> m_uavs;
};

class null_texture_impl final : public null_texture
{
public:
    null_texture_impl(null_rhi* rhi, const rhi_texture_desc& desc)
        : m_rhi(rhi),
          m_desc(desc)
    {
        if (m_desc.level_count == 0)
        {
            m_desc.level_count = 1;
        }

        if (m_desc.layer_count == 0)
        {
            m_desc.layer_count = 1;
        }
    }

    rhi_format get_format() const noexcept override
    {
        return m_desc.format;
    }

    rhi_sample_count get_samples() const noexcept override
    {
        return m_desc.samples;
    }

    rhi_extent get_extent() const noexcept override
    {
        return m_desc.extent;
    }

    std::uint32_t get_level_count() const noexcept override
    {
        return m_desc.level_count;
    }

    std::uint32_t get_layer_count() const noexcept override
    {
        return m_desc.layer_count;
    }

    rhi_texture_flags get_flags() const noexcept override
    {
        return m_desc.flags;
    }

    rhi_texture_srv* get_srv(
        rhi_texture_dimension dimension,
        std::uint32_t level,
        std::uint32_t level_count,
        std::uint32_t layer,
        std::uint32_t layer_count) override
    {
        return get_or_create_view<rhi_texture_srv>(
            m_srvs,
            dimension,
            level,
            level_count,
            layer,
            layer_count,
            true);
    }

    rhi_texture_uav* get_uav(
        rhi_texture_dimension dimension,
        std::uint32_t level,
        std::uint32_t level_count,
        std::uint32_t layer,
        std::uint32_t layer_count) override
    {
        return get_or_create_view<rhi_texture_uav>(
            m_uavs,
            dimension,
            level,
            level_count,
            layer,
            layer_count,
            true);
    }

    rhi_texture_rtv* get_rtv(
        rhi_texture_dimension dimension,
        std::uint32_t level,
        std::uint32_t level_count,
        std::uint32_t layer,
        std::uint32_t layer_count) override
    {
        return get_or_create_view<rhi_texture_rtv>(
            m_rtvs,
            dimension,
            level,
            level_count,
            layer,
            layer_count,
            false);
    }

    rhi_texture_dsv* get_dsv(
        rhi_texture_dimension dimension,
        std::uint32_t level,
        std::uint32_t level_count,
        std::uint32_t layer,
        std::uint32_t layer_count) override
    {
        return get_or_create_view<rhi_texture_dsv>(
            m_dsvs,
            dimension,
            level,
            level_count,
            layer,
            layer_count,
            false);
    }

    const rhi_texture_desc& get_desc() const noexcept override
    {
        return m_desc;
    }

    const std::string& get_name() const noexcept override
    {
        return m_name;
    }

    void set_name(const char* name)
    {
        m_name = name != nullptr ? name : "";
    }

private:
    struct view_key
    {
        rhi_texture_dimension dimension;
        std::uint32_t level;
        std::uint32_t level_count;
        std::uint32_t layer;
        std::uint32_t layer_count;

        bool operator==(const view_key&) const noexcept = default;
    };

    template <typename View>
    struct view_entry
    {
        view_key key;
        std::unique_ptr<View> view;
    };

    template <typename View>
    View* get_or_create_view(
        std::vector<view_entry<View>>& cache,
        rhi_texture_dimension dimension,
        std::uint32_t level,
        std::uint32_t level_count,
        std::uint32_t layer,
        std::uint32_t layer_count,
        bool allocate_bindless)
    {
        std::uint32_t resolved_level_count =
            level_count == 0 ? m_desc.level_count - level : level_count;
        std::uint32_t resolved_layer_count =
            layer_count == 0 ? m_desc.layer_count - layer : layer_count;

        view_key key{dimension, level, resolved_level_count, layer, resolved_layer_count};

        for (const auto& entry : cache)
        {
            if (entry.key == key)
            {
                return entry.view.get();
            }
        }

        std::uint32_t bindless =
            allocate_bindless ? m_rhi->allocate_resource_bindless() : RHI_INVALID_BINDLESS_HANDLE;
        auto view = std::make_unique<null_resource_descriptor<View>>(m_rhi, bindless);
        auto* raw = view.get();
        cache.push_back({key, std::move(view)});
        return raw;
    }

    null_rhi* m_rhi;
    rhi_texture_desc m_desc;
    std::string m_name;

    std::vector<view_entry<rhi_texture_srv>> m_srvs;
    std::vector<view_entry<rhi_texture_uav>> m_uavs;
    std::vector<view_entry<rhi_texture_rtv>> m_rtvs;
    std::vector<view_entry<rhi_texture_dsv>> m_dsvs;
};

class null_swapchain final : public rhi_swapchain
{
public:
    null_swapchain(null_rhi* rhi, const rhi_swapchain_desc& desc, std::uint32_t image_count)
    {
        rhi_texture_desc texture_desc = {
            .extent = {.width = 1280, .height = 720, .depth = 1},
            .format = RHI_FORMAT_B8G8R8A8_UNORM,
            .flags = desc.flags,
            .level_count = 1,
            .layer_count = 1,
            .samples = RHI_SAMPLE_COUNT_1,
            .layout = RHI_TEXTURE_LAYOUT_UNDEFINED,
        };

        m_textures.reserve(image_count);
        for (std::uint32_t i = 0; i < image_count; ++i)
        {
            m_textures.push_back(std::make_unique<null_texture_impl>(rhi, texture_desc));
        }
    }

    rhi_fence* acquire_texture() override
    {
        m_current_index = (m_current_index + 1) % static_cast<std::uint32_t>(m_textures.size());
        return &m_acquire_fence;
    }

    rhi_fence* get_present_fence() const override
    {
        return const_cast<null_fence*>(&m_present_fence);
    }

    void present() override {}
    void resize() override {}

    rhi_texture* get_texture() override
    {
        return m_textures[m_current_index].get();
    }

    rhi_texture* get_texture(std::uint32_t index) override
    {
        return m_textures[index].get();
    }

    std::uint32_t get_texture_count() const noexcept override
    {
        return static_cast<std::uint32_t>(m_textures.size());
    }

private:
    std::vector<std::unique_ptr<null_texture_impl>> m_textures;
    std::uint32_t m_current_index{0};
    null_fence m_acquire_fence;
    null_fence m_present_fence;
};

class null_command_impl final : public null_command
{
public:
    void begin_rendering(
        const rhi_attachment* color_attachments,
        std::uint32_t color_attachment_count,
        const rhi_attachment* depth_attachment,
        const rhi_rect& render_area) override
    {
        null_begin_rendering_record record = {
            .render_area = render_area,
        };

        if (color_attachments != nullptr && color_attachment_count > 0)
        {
            record.color_attachments.assign(
                color_attachments,
                color_attachments + color_attachment_count);
        }

        if (depth_attachment != nullptr)
        {
            record.depth_attachment = *depth_attachment;
        }

        m_records.push_back({
            .type = null_command_type::BEGIN_RENDERING,
            .data = std::move(record),
        });
    }

    void end_rendering() override
    {
        m_records.push_back({
            .type = null_command_type::END_RENDERING,
            .data = std::monostate{},
        });
    }

    void set_pipeline(rhi_raster_pipeline* raster_pipeline) override {}
    void set_pipeline(rhi_compute_pipeline* compute_pipeline) override {}
    void set_pipeline(rhi_ray_tracing_pipeline* ray_tracing_pipeline) override {}

    void set_parameter(std::uint32_t index, rhi_parameter* parameter) override {}
    void set_constant(const void* data, std::size_t size, std::size_t offset) override {}

    void set_viewport(const rhi_viewport& viewport) override {}
    void set_scissor(const rhi_rect* rects, std::uint32_t rect_count) override {}

    void set_vertex_buffers(rhi_buffer* const* vertex_buffers, std::uint32_t vertex_buffer_count)
        override
    {
    }

    void set_index_buffer(rhi_buffer* index_buffer, std::size_t index_size) override {}

    void draw(
        std::uint32_t vertex_offset,
        std::uint32_t vertex_count,
        std::uint32_t instance_offset,
        std::uint32_t instance_count) override
    {
        m_records.push_back({
            .type = null_command_type::DRAW,
            .data =
                null_draw_record{
                    .vertex_offset = vertex_offset,
                    .vertex_count = vertex_count,
                    .instance_offset = instance_offset,
                    .instance_count = instance_count,
                },
        });
    }

    void draw_indirect(
        rhi_buffer* command_buffer,
        std::size_t command_buffer_offset,
        rhi_buffer* count_buffer,
        std::size_t count_buffer_offset,
        std::uint32_t max_draw_count) override
    {
        m_records.push_back({
            .type = null_command_type::DRAW_INDIRECT,
            .data =
                null_draw_indirect_record{
                    .command_buffer = command_buffer,
                    .command_buffer_offset = command_buffer_offset,
                    .count_buffer = count_buffer,
                    .count_buffer_offset = count_buffer_offset,
                    .max_draw_count = max_draw_count,
                },
        });
    }

    void draw_indexed(
        std::uint32_t index_offset,
        std::uint32_t index_count,
        std::uint32_t vertex_offset,
        std::uint32_t instance_offset,
        std::uint32_t instance_count) override
    {
        m_records.push_back({
            .type = null_command_type::DRAW_INDEXED,
            .data =
                null_draw_indexed_record{
                    .index_offset = index_offset,
                    .index_count = index_count,
                    .vertex_offset = vertex_offset,
                    .instance_offset = instance_offset,
                    .instance_count = instance_count,
                },
        });
    }

    void draw_indexed_indirect(
        rhi_buffer* command_buffer,
        std::size_t command_buffer_offset,
        rhi_buffer* count_buffer,
        std::size_t count_buffer_offset,
        std::uint32_t max_draw_count) override
    {
        m_records.push_back({
            .type = null_command_type::DRAW_INDEXED_INDIRECT,
            .data =
                null_draw_indirect_record{
                    .command_buffer = command_buffer,
                    .command_buffer_offset = command_buffer_offset,
                    .count_buffer = count_buffer,
                    .count_buffer_offset = count_buffer_offset,
                    .max_draw_count = max_draw_count,
                },
        });
    }

    void dispatch(std::uint32_t x, std::uint32_t y, std::uint32_t z) override
    {
        m_records.push_back({
            .type = null_command_type::DISPATCH,
            .data = null_dispatch_record{.x = x, .y = y, .z = z},
        });
    }

    void dispatch_indirect(rhi_buffer* command_buffer, std::size_t command_buffer_offset) override
    {
        m_records.push_back({
            .type = null_command_type::DISPATCH_INDIRECT,
            .data =
                null_dispatch_indirect_record{
                    .command_buffer = command_buffer,
                    .command_buffer_offset = command_buffer_offset,
                },
        });
    }

    void trace_rays(
        const rhi_device_address_region* raygen_region,
        const rhi_device_address_region* miss_region,
        const rhi_device_address_region* hit_region,
        const rhi_device_address_region* callable_region,
        const rhi_extent& extent) override
    {
        m_records.push_back({
            .type = null_command_type::TRACE_RAYS,
            .data = null_trace_rays_record{.extent = extent},
        });
    }

    void set_pipeline_barrier(
        const rhi_buffer_barrier* buffer_barriers,
        std::uint32_t buffer_barrier_count,
        const rhi_texture_barrier* texture_barriers,
        std::uint32_t texture_barrier_count) override
    {
        null_pipeline_barrier_record record;

        if (buffer_barriers != nullptr && buffer_barrier_count > 0)
        {
            record.buffer_barriers.assign(buffer_barriers, buffer_barriers + buffer_barrier_count);
        }

        if (texture_barriers != nullptr && texture_barrier_count > 0)
        {
            record.texture_barriers.assign(
                texture_barriers,
                texture_barriers + texture_barrier_count);
        }

        m_records.push_back({
            .type = null_command_type::PIPELINE_BARRIER,
            .data = std::move(record),
        });
    }

    void clear_texture(
        rhi_texture* texture,
        rhi_clear_value clear_value,
        const rhi_texture_region* regions,
        std::uint32_t region_count) override
    {
        null_clear_texture_record record = {
            .texture = texture,
            .clear_value = clear_value,
        };

        if (regions != nullptr && region_count > 0)
        {
            record.regions.assign(regions, regions + region_count);
        }

        m_records.push_back({
            .type = null_command_type::CLEAR_TEXTURE,
            .data = std::move(record),
        });
    }

    void copy_texture(
        rhi_texture* src,
        const rhi_texture_region& src_region,
        rhi_texture* dst,
        const rhi_texture_region& dst_region) override
    {
        m_records.push_back({
            .type = null_command_type::COPY_TEXTURE,
            .data =
                null_copy_texture_record{
                    .src = src,
                    .src_region = src_region,
                    .dst = dst,
                    .dst_region = dst_region,
                },
        });
    }

    void blit_texture(
        rhi_texture* src,
        const rhi_texture_region& src_region,
        rhi_texture* dst,
        const rhi_texture_region& dst_region,
        rhi_filter filter) override
    {
        m_records.push_back({
            .type = null_command_type::BLIT_TEXTURE,
            .data =
                null_blit_texture_record{
                    .src = src,
                    .src_region = src_region,
                    .dst = dst,
                    .dst_region = dst_region,
                    .filter = filter,
                },
        });
    }

    void fill_buffer(rhi_buffer* buffer, const rhi_buffer_region& region, std::uint32_t value)
        override
    {
        m_records.push_back({
            .type = null_command_type::FILL_BUFFER,
            .data =
                null_fill_buffer_record{
                    .buffer = buffer,
                    .region = region,
                    .value = value,
                },
        });
    }

    void copy_buffer(
        rhi_buffer* src,
        const rhi_buffer_region* src_regions,
        rhi_buffer* dst,
        const rhi_buffer_region* dst_regions,
        std::size_t region_count) override
    {
        null_copy_buffer_record record = {
            .src = src,
            .dst = dst,
        };

        if (src_regions != nullptr && region_count > 0)
        {
            record.src_regions.assign(src_regions, src_regions + region_count);
        }

        if (dst_regions != nullptr && region_count > 0)
        {
            record.dst_regions.assign(dst_regions, dst_regions + region_count);
        }

        m_records.push_back({
            .type = null_command_type::COPY_BUFFER,
            .data = std::move(record),
        });
    }

    void copy_buffer_to_texture(
        rhi_buffer* buffer,
        const rhi_buffer_region* src_regions,
        rhi_texture* texture,
        const rhi_texture_region* dst_regions,
        std::size_t region_count) override
    {
        null_copy_buffer_to_texture_record record = {
            .buffer = buffer,
            .texture = texture,
        };

        if (src_regions != nullptr && region_count > 0)
        {
            record.src_regions.assign(src_regions, src_regions + region_count);
        }

        if (dst_regions != nullptr && region_count > 0)
        {
            record.dst_regions.assign(dst_regions, dst_regions + region_count);
        }

        m_records.push_back({
            .type = null_command_type::COPY_BUFFER_TO_TEXTURE,
            .data = std::move(record),
        });
    }

    void write_timestamp(
        rhi_query_pool* query_pool,
        std::uint32_t index,
        rhi_pipeline_stage_flag stage) override
    {
        m_records.push_back({
            .type = null_command_type::WRITE_TIMESTAMP,
            .data =
                null_write_timestamp_record{
                    .query_pool = query_pool,
                    .index = index,
                    .stage = stage,
                },
        });
    }

    void begin_label(const char* label) override
    {
        m_records.push_back({
            .type = null_command_type::BEGIN_LABEL,
            .data = null_label_record{.label = label != nullptr ? label : ""},
        });
    }

    void end_label() override
    {
        m_records.push_back({
            .type = null_command_type::END_LABEL,
            .data = std::monostate{},
        });
    }

    const std::vector<null_command_record>& get_records() const noexcept override
    {
        return m_records;
    }

    void clear_records() noexcept override
    {
        m_records.clear();
    }

    void push_marker(std::string name) override
    {
        m_records.push_back({
            .type = null_command_type::MARKER,
            .data = null_label_record{.label = std::move(name)},
        });
    }

private:
    std::vector<null_command_record> m_records;
};
} // namespace

null_rhi::null_rhi() = default;

null_rhi::~null_rhi() = default;

bool null_rhi::initialize(const rhi_desc& desc)
{
    m_frame_count = 0;
    m_frame_resource_count = std::max(desc.frame_resource_count, 1u);
    m_frame_resource_index = 0;

    m_command_pools.clear();
    m_command_pools.resize(m_frame_resource_count);

    m_bindless_parameter = std::make_unique<null_parameter>();

    return true;
}

rhi_command* null_rhi::allocate_command()
{
    auto& pool = m_command_pools[m_frame_resource_index];
    if (pool.allocated_count == pool.commands.size())
    {
        pool.commands.push_back(std::make_unique<null_command_impl>());
    }

    null_command* command = pool.commands[pool.allocated_count++].get();
    command->clear_records();
    return command;
}

void null_rhi::execute(const rhi_command_batch* batchs, std::uint32_t batch_count) {}

void null_rhi::execute_sync(rhi_command* command) {}

void null_rhi::begin_frame()
{
    m_command_pools[m_frame_resource_index].allocated_count = 0;
}

void null_rhi::end_frame()
{
    ++m_frame_count;
    m_frame_resource_index = m_frame_count % m_frame_resource_count;
}

rhi_shader* null_rhi::create_shader(const rhi_shader_desc& desc)
{
    return new null_shader();
}

void null_rhi::destroy_shader(rhi_shader* shader)
{
    delete shader;
}

rhi_raster_pipeline* null_rhi::create_raster_pipeline(const rhi_raster_pipeline_desc& desc)
{
    return new null_raster_pipeline();
}

void null_rhi::destroy_raster_pipeline(rhi_raster_pipeline* raster_pipeline)
{
    delete raster_pipeline;
}

rhi_compute_pipeline* null_rhi::create_compute_pipeline(const rhi_compute_pipeline_desc& desc)
{
    return new null_compute_pipeline();
}

void null_rhi::destroy_compute_pipeline(rhi_compute_pipeline* compute_pipeline)
{
    delete compute_pipeline;
}

rhi_parameter* null_rhi::create_parameter(const rhi_parameter_desc& desc, bool auto_sync)
{
    return new null_parameter();
}

void null_rhi::destroy_parameter(rhi_parameter* parameter)
{
    delete parameter;
}

rhi_sampler* null_rhi::create_sampler(const rhi_sampler_desc& desc)
{
    return new null_sampler(this, allocate_sampler_bindless());
}

void null_rhi::destroy_sampler(rhi_sampler* sampler)
{
    delete sampler;
}

rhi_buffer* null_rhi::create_buffer(const rhi_buffer_desc& desc)
{
    return new null_buffer_impl(this, desc);
}

void null_rhi::destroy_buffer(rhi_buffer* buffer)
{
    delete buffer;
}

rhi_texture* null_rhi::create_texture(const rhi_texture_desc& desc)
{
    return new null_texture_impl(this, desc);
}

void null_rhi::destroy_texture(rhi_texture* texture)
{
    delete texture;
}

rhi_swapchain* null_rhi::create_swapchain(const rhi_swapchain_desc& desc)
{
    return new null_swapchain(this, desc, m_frame_resource_count);
}

void null_rhi::destroy_swapchain(rhi_swapchain* swapchain)
{
    delete swapchain;
}

rhi_fence* null_rhi::create_fence()
{
    return new null_fence();
}

void null_rhi::destroy_fence(rhi_fence* fence)
{
    delete fence;
}

rhi_query_pool* null_rhi::create_query_pool(const rhi_query_pool_desc& desc)
{
    return new null_query_pool(desc.size);
}

void null_rhi::destroy_query_pool(rhi_query_pool* query_pool)
{
    delete query_pool;
}

rhi_acceleration_structure* null_rhi::create_acceleration_structure(
    const rhi_acceleration_structure_desc& desc,
    rhi_command* command)
{
    return new null_acceleration_structure();
}

void null_rhi::destroy_acceleration_structure(rhi_acceleration_structure* acceleration_structure)
{
    delete acceleration_structure;
}

rhi_ray_tracing_pipeline* null_rhi::create_ray_tracing_pipeline(
    const rhi_ray_tracing_pipeline_desc& desc)
{
    return new null_ray_tracing_pipeline(desc.group_count);
}

void null_rhi::destroy_ray_tracing_pipeline(rhi_ray_tracing_pipeline* ray_tracing_pipeline)
{
    delete ray_tracing_pipeline;
}

void null_rhi::set_name(const char* name, rhi_texture* texture)
{
    if (texture != nullptr)
    {
        static_cast<null_texture_impl*>(texture)->set_name(name);
    }
}

void null_rhi::set_name(const char* name, rhi_buffer* buffer)
{
    if (buffer != nullptr)
    {
        static_cast<null_buffer_impl*>(buffer)->set_name(name);
    }
}

std::uint32_t null_rhi::allocate_resource_bindless()
{
    std::scoped_lock lock(m_bindless_mutex);
    return m_resource_bindless_allocator.allocate();
}

void null_rhi::free_resource_bindless(std::uint32_t index)
{
    std::scoped_lock lock(m_bindless_mutex);
    m_resource_bindless_allocator.free(index);
}

std::uint32_t null_rhi::allocate_sampler_bindless()
{
    std::scoped_lock lock(m_bindless_mutex);
    return m_sampler_bindless_allocator.allocate();
}

void null_rhi::free_sampler_bindless(std::uint32_t index)
{
    std::scoped_lock lock(m_bindless_mutex);
    m_sampler_bindless_allocator.free(index);
}
} // namespace violet::null