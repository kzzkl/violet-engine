#pragma once

#include "common/allocator.hpp"
#include "rhi/null/rhi_null.hpp"
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace violet::null
{
class null_rhi final : public rhi
{
public:
    null_rhi();
    ~null_rhi() override;

    bool initialize(const rhi_desc& desc) override;

    rhi_command* allocate_command() override;
    void execute(const rhi_command_batch* batchs, std::uint32_t batch_count) override;
    void execute_sync(rhi_command* command) override;

    void begin_frame() override;
    void end_frame() override;

    std::uint32_t get_frame_count() const noexcept override
    {
        return m_frame_count;
    }

    std::uint32_t get_frame_resource_count() const noexcept override
    {
        return m_frame_resource_count;
    }

    std::uint32_t get_frame_resource_index() const noexcept override
    {
        return m_frame_resource_index;
    }

    rhi_parameter* get_bindless_parameter() const noexcept override
    {
        return m_bindless_parameter.get();
    }

    rhi_backend get_backend() const noexcept override
    {
        return RHI_BACKEND_NULL;
    }

    rhi_shader* create_shader(const rhi_shader_desc& desc) override;
    void destroy_shader(rhi_shader* shader) override;

    rhi_raster_pipeline* create_raster_pipeline(const rhi_raster_pipeline_desc& desc) override;
    void destroy_raster_pipeline(rhi_raster_pipeline* raster_pipeline) override;

    rhi_compute_pipeline* create_compute_pipeline(const rhi_compute_pipeline_desc& desc) override;
    void destroy_compute_pipeline(rhi_compute_pipeline* compute_pipeline) override;

    rhi_parameter* create_parameter(const rhi_parameter_desc& desc, bool auto_sync = true) override;
    void destroy_parameter(rhi_parameter* parameter) override;

    rhi_sampler* create_sampler(const rhi_sampler_desc& desc) override;
    void destroy_sampler(rhi_sampler* sampler) override;

    rhi_buffer* create_buffer(const rhi_buffer_desc& desc) override;
    void destroy_buffer(rhi_buffer* buffer) override;

    rhi_texture* create_texture(const rhi_texture_desc& desc) override;
    void destroy_texture(rhi_texture* texture) override;

    rhi_swapchain* create_swapchain(const rhi_swapchain_desc& desc) override;
    void destroy_swapchain(rhi_swapchain* swapchain) override;

    rhi_fence* create_fence() override;
    void destroy_fence(rhi_fence* fence) override;

    rhi_query_pool* create_query_pool(const rhi_query_pool_desc& desc) override;
    void destroy_query_pool(rhi_query_pool* query_pool) override;

    rhi_acceleration_structure* create_acceleration_structure(
        const rhi_acceleration_structure_desc& desc,
        rhi_command* command) override;
    void destroy_acceleration_structure(
        rhi_acceleration_structure* acceleration_structure) override;

    rhi_ray_tracing_pipeline* create_ray_tracing_pipeline(
        const rhi_ray_tracing_pipeline_desc& desc) override;
    void destroy_ray_tracing_pipeline(rhi_ray_tracing_pipeline* ray_tracing_pipeline) override;

    void set_name(const char* name, rhi_texture* texture) override;
    void set_name(const char* name, rhi_buffer* buffer) override;

    std::uint32_t allocate_resource_bindless();
    void free_resource_bindless(std::uint32_t index);

    std::uint32_t allocate_sampler_bindless();
    void free_sampler_bindless(std::uint32_t index);

private:
    struct frame_command_pool
    {
        std::vector<std::unique_ptr<null_command>> commands;
        std::size_t allocated_count{0};
    };

    std::uint32_t m_frame_count{0};
    std::uint32_t m_frame_resource_count{1};
    std::uint32_t m_frame_resource_index{0};

    std::vector<frame_command_pool> m_command_pools;
    std::unique_ptr<rhi_parameter> m_bindless_parameter;

    std::mutex m_bindless_mutex;
    index_allocator m_resource_bindless_allocator;
    index_allocator m_sampler_bindless_allocator;
};
} // namespace violet::null
