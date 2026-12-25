#include "graphics/render_device.hpp"
#include "common/utility.hpp"
#include "distance_field/distance_field_manager.hpp"
#include "extensions/debug_extension.hpp"
#include "graphics/geometry_manager.hpp"
#include "graphics/material_manager.hpp"
#include "graphics/resources/texture.hpp"
#include "shader_compiler.hpp"
#include "surface_cache/surface_cache_manager.hpp"
#include "transient_allocator.hpp"
#include <fstream>

namespace violet
{
rhi_deleter::rhi_deleter()
    : m_rhi(nullptr)
{
}

rhi_deleter::rhi_deleter(rhi* rhi)
    : m_rhi(rhi)
{
}

void rhi_deleter::operator()(rhi_render_pass* render_pass)
{
    m_rhi->destroy_render_pass(render_pass);
}

void rhi_deleter::operator()(rhi_shader* shader)
{
    m_rhi->destroy_shader(shader);
}

void rhi_deleter::operator()(rhi_raster_pipeline* raster_pipeline)
{
    m_rhi->destroy_raster_pipeline(raster_pipeline);
}

void rhi_deleter::operator()(rhi_compute_pipeline* compute_pipeline)
{
    m_rhi->destroy_compute_pipeline(compute_pipeline);
}

void rhi_deleter::operator()(rhi_ray_tracing_pipeline* ray_tracing_pipeline)
{
    m_rhi->destroy_ray_tracing_pipeline(ray_tracing_pipeline);
}

void rhi_deleter::operator()(rhi_parameter* parameter)
{
    m_rhi->destroy_parameter(parameter);
}

void rhi_deleter::operator()(rhi_sampler* sampler)
{
    m_rhi->destroy_sampler(sampler);
}

void rhi_deleter::operator()(rhi_buffer* buffer)
{
    m_rhi->destroy_buffer(buffer);
}

void rhi_deleter::operator()(rhi_texture* texture)
{
    m_rhi->destroy_texture(texture);
}

void rhi_deleter::operator()(rhi_swapchain* swapchain)
{
    m_rhi->destroy_swapchain(swapchain);
}

void rhi_deleter::operator()(rhi_fence* fence)
{
    m_rhi->destroy_fence(fence);
}

void rhi_deleter::operator()(rhi_query_pool* query_pool)
{
    m_rhi->destroy_query_pool(query_pool);
}

void rhi_deleter::operator()(rhi_acceleration_structure* acceleration_structure)
{
    m_rhi->destroy_acceleration_structure(acceleration_structure);
}

void render_device_extension::initialize(rhi_backend backend)
{
    m_rhi = create_rhi(backend);
}

render_device::render_device() = default;

render_device::~render_device() {}

render_device& render_device::instance()
{
    static render_device instance;
    return instance;
}

bool render_device::initialize(rhi_backend backend, std::uint32_t frame_resource_count)
{
    assert(m_rhi == nullptr);

    m_rhi = rhi::create(backend);

    std::vector<rhi_extension*> extensions;
    for (auto& extension : m_extensions)
    {
        extension->initialize(backend);

        auto* extension_rhi = extension->get_rhi();
        if (extension_rhi != nullptr)
        {
            extensions.push_back(extension_rhi);
        }
    }

    rhi_desc desc = {
        .extensions = extensions.data(),
        .extension_count = static_cast<std::uint32_t>(extensions.size()),
        .frame_resource_count = frame_resource_count,
    };

    if (!m_rhi->initialize(desc))
    {
        return false;
    }

    m_rhi_deleter = rhi_deleter(m_rhi);

    m_shader_compiler = std::make_unique<shader_compiler>();

    m_material_manager = std::make_unique<material_manager>();
    m_geometry_manager = std::make_unique<geometry_manager>();
    m_distance_field_manager = std::make_unique<distance_field_manager>();
    m_surface_cache_manager = std::make_unique<surface_cache_manager>();

    m_transient_allocator = std::make_unique<transient_allocator>();

    create_global_resources();

    return true;
}

void render_device::reset()
{
    m_transient_allocator = nullptr;

    m_shaders.clear();

    m_material_manager = nullptr;
    m_geometry_manager = nullptr;

    m_distance_field_manager = nullptr;
    m_surface_cache_manager = nullptr;

    m_global_textures.clear();
    m_global_samplers.clear();

    m_rhi_deleter = {};

    if (m_rhi != nullptr)
    {
        rhi::destroy(m_rhi);
    }
}

rhi_command* render_device::allocate_command()
{
    return m_rhi->allocate_command();
}

void render_device::execute(std::span<execute_batch> batches)
{
    std::vector<rhi_command_batch> command_batches(batches.size());
    for (std::uint32_t i = 0; i < batches.size(); ++i)
    {
        command_batches[i].commands = batches[i].commands.data();
        command_batches[i].command_count = static_cast<std::uint32_t>(batches[i].commands.size());

        command_batches[i].signal_fences = batches[i].signal_fences.data();
        command_batches[i].signal_fence_count =
            static_cast<std::uint32_t>(batches[i].signal_fences.size());

        command_batches[i].wait_fences = batches[i].wait_fences.data();
        command_batches[i].wait_fence_count =
            static_cast<std::uint32_t>(batches[i].wait_fences.size());
    }

    m_rhi->execute(command_batches.data(), static_cast<std::uint32_t>(command_batches.size()));
}

void render_device::execute_sync(rhi_command* command)
{
    m_rhi->execute_sync(command);
}

void render_device::begin_frame()
{
    m_rhi->begin_frame();
    m_transient_allocator->tick();
}

void render_device::end_frame()
{
    m_rhi->end_frame();
}

std::uint32_t render_device::get_frame_count() const noexcept
{
    return m_rhi->get_frame_count();
}

std::uint32_t render_device::get_frame_resource_count() const noexcept
{
    return m_rhi->get_frame_resource_count();
}

std::uint32_t render_device::get_frame_resource_index() const noexcept
{
    return m_rhi->get_frame_resource_index();
}

rhi_parameter* render_device::get_bindless_parameter() const noexcept
{
    return m_rhi->get_bindless_parameter();
}

rhi_ptr<rhi_render_pass> render_device::create_render_pass(const rhi_render_pass_desc& desc)
{
    return {m_rhi->create_render_pass(desc), m_rhi_deleter};
}

rhi_ptr<rhi_raster_pipeline> render_device::create_pipeline(const rhi_raster_pipeline_desc& desc)
{
    return {m_rhi->create_raster_pipeline(desc), m_rhi_deleter};
}

rhi_ptr<rhi_compute_pipeline> render_device::create_pipeline(const rhi_compute_pipeline_desc& desc)
{
    return {m_rhi->create_compute_pipeline(desc), m_rhi_deleter};
}

rhi_ptr<rhi_ray_tracing_pipeline> render_device::create_pipeline(
    const rhi_ray_tracing_pipeline_desc& desc)
{
    return {m_rhi->create_ray_tracing_pipeline(desc), m_rhi_deleter};
}

rhi_ptr<rhi_parameter> render_device::create_parameter(const rhi_parameter_desc& desc)
{
    return {m_rhi->create_parameter(desc), m_rhi_deleter};
}

rhi_ptr<rhi_sampler> render_device::create_sampler(const rhi_sampler_desc& desc)
{
    return {m_rhi->create_sampler(desc), m_rhi_deleter};
}

rhi_ptr<rhi_buffer> render_device::create_buffer(
    const std::string& name,
    const rhi_buffer_desc& desc)
{
    auto buffer = rhi_ptr<rhi_buffer>(m_rhi->create_buffer(desc), m_rhi_deleter);

    if (has_extension<debug_extension>())
    {
        m_rhi->set_name(name.c_str(), buffer.get());
    }

    return buffer;
}

rhi_ptr<rhi_texture> render_device::create_texture(
    const std::string& name,
    const rhi_texture_desc& desc)
{
    auto texture = rhi_ptr<rhi_texture>(m_rhi->create_texture(desc), m_rhi_deleter);

    if (has_extension<debug_extension>())
    {
        m_rhi->set_name(name.c_str(), texture.get());
    }

    return texture;
}

rhi_ptr<rhi_swapchain> render_device::create_swapchain(const rhi_swapchain_desc& desc)
{
    return {m_rhi->create_swapchain(desc), m_rhi_deleter};
}

rhi_ptr<rhi_fence> render_device::create_fence()
{
    return {m_rhi->create_fence(), m_rhi_deleter};
}

rhi_ptr<rhi_query_pool> render_device::create_query_pool(const rhi_query_pool_desc& desc)
{
    return {m_rhi->create_query_pool(desc), m_rhi_deleter};
}

rhi_ptr<rhi_acceleration_structure> render_device::create_acceleration_structure(
    const rhi_acceleration_structure_desc& desc,
    rhi_command* command)
{
    return {m_rhi->create_acceleration_structure(desc, command), m_rhi_deleter};
}

void render_device::begin_label(const std::string& label, rhi_command* command)
{
    if (has_extension<debug_extension>())
    {
        m_rhi->begin_label(label.c_str(), command);
    }
}

void render_device::end_label(rhi_command* command)
{
    if (has_extension<debug_extension>())
    {
        m_rhi->end_label(command);
    }
}

rhi_parameter* render_device::allocate_parameter(const rhi_parameter_desc& desc)
{
    return m_transient_allocator->allocate_parameter(desc);
}

rhi_texture* render_device::allocate_texture(const rhi_texture_desc& desc)
{
    return m_transient_allocator->allocate_texture(desc);
}

void render_device::free_texture(rhi_texture* texture)
{
    m_transient_allocator->free_texture(texture);
}

rhi_buffer* render_device::allocate_buffer(const rhi_buffer_desc& desc)
{
    return m_transient_allocator->allocate_buffer(desc);
}

void render_device::free_buffer(rhi_buffer* buffer)
{
    m_transient_allocator->free_buffer(buffer);
}

rhi_render_pass* render_device::get_render_pass(const rhi_render_pass_desc& desc)
{
    return m_transient_allocator->get_render_pass(desc);
}

rhi_raster_pipeline* render_device::get_pipeline(const rhi_raster_pipeline_desc& desc)
{
    return m_transient_allocator->get_pipeline(desc);
}

rhi_compute_pipeline* render_device::get_pipeline(const rhi_compute_pipeline_desc& desc)
{
    return m_transient_allocator->get_pipeline(desc);
}

rhi_ray_tracing_pipeline* render_device::get_pipeline(const rhi_ray_tracing_pipeline_desc& desc)
{
    return m_transient_allocator->get_pipeline(desc);
}

rhi_sampler* render_device::get_sampler(const rhi_sampler_desc& desc)
{
    return m_transient_allocator->get_sampler(desc);
}

void render_device::create_global_resources()
{
    // Create empty texture.
    texture_data empty_texture_data = {
        .format = RHI_FORMAT_R8G8B8A8_UNORM,
        .extent = {.width = 1, .height = 1, .depth = 1},
        .layer_count = 1,
        .level_count = 1,
    };
    empty_texture_data.pixels.resize(4);
    *reinterpret_cast<std::uint32_t*>(empty_texture_data.pixels.data()) = 0xFFFFFFFF;

    auto empty_texture = std::make_unique<texture_2d>("Empty Texture", empty_texture_data);
    // Ensure that the SRV bindless index of the empty_texture is 0.
    (void)empty_texture->get_srv();
    assert(empty_texture->get_srv()->get_bindless() == 0);

    m_global_textures.push_back(std::move(empty_texture));

    // Create global samplers.

    // Bindless index 0: point repeat sampler.
    m_global_samplers.push_back(create_sampler({
        .mag_filter = RHI_FILTER_POINT,
        .min_filter = RHI_FILTER_POINT,
        .address_mode_u = RHI_SAMPLER_ADDRESS_MODE_REPEAT,
        .address_mode_v = RHI_SAMPLER_ADDRESS_MODE_REPEAT,
        .address_mode_w = RHI_SAMPLER_ADDRESS_MODE_REPEAT,
        .min_level = 0.0f,
        .max_level = -1.0f,
    }));
    assert(m_global_samplers[0]->get_bindless() == 0);

    // Bindless index 1: point mirrored repeat sampler.
    m_global_samplers.push_back(create_sampler({
        .mag_filter = RHI_FILTER_POINT,
        .min_filter = RHI_FILTER_POINT,
        .address_mode_u = RHI_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT,
        .address_mode_v = RHI_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT,
        .address_mode_w = RHI_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT,
        .min_level = 0.0f,
        .max_level = -1.0f,
    }));
    assert(m_global_samplers[1]->get_bindless() == 1);

    // Bindless index 2: point clamp sampler.
    m_global_samplers.push_back(create_sampler({
        .mag_filter = RHI_FILTER_POINT,
        .min_filter = RHI_FILTER_POINT,
        .address_mode_u = RHI_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .address_mode_v = RHI_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .address_mode_w = RHI_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .min_level = 0.0f,
        .max_level = -1.0f,
    }));
    assert(m_global_samplers[2]->get_bindless() == 2);

    // Bindless index 3: linear repeat sampler.
    m_global_samplers.push_back(create_sampler({
        .mag_filter = RHI_FILTER_LINEAR,
        .min_filter = RHI_FILTER_LINEAR,
        .address_mode_u = RHI_SAMPLER_ADDRESS_MODE_REPEAT,
        .address_mode_v = RHI_SAMPLER_ADDRESS_MODE_REPEAT,
        .address_mode_w = RHI_SAMPLER_ADDRESS_MODE_REPEAT,
        .min_level = 0.0f,
        .max_level = -1.0f,
    }));
    assert(m_global_samplers[3]->get_bindless() == 3);

    // Bindless index 4: linear mirrored repeat sampler.
    m_global_samplers.push_back(create_sampler({
        .mag_filter = RHI_FILTER_LINEAR,
        .min_filter = RHI_FILTER_LINEAR,
        .address_mode_u = RHI_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT,
        .address_mode_v = RHI_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT,
        .address_mode_w = RHI_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT,
        .min_level = 0.0f,
        .max_level = -1.0f,
    }));
    assert(m_global_samplers[4]->get_bindless() == 4);

    // Bindless index 5: linear clamp sampler.
    m_global_samplers.push_back(create_sampler({
        .mag_filter = RHI_FILTER_LINEAR,
        .min_filter = RHI_FILTER_LINEAR,
        .address_mode_u = RHI_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .address_mode_v = RHI_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .address_mode_w = RHI_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .min_level = 0.0f,
        .max_level = -1.0f,
    }));
    assert(m_global_samplers[5]->get_bindless() == 5);
}

std::vector<std::uint8_t> render_device::compile_shader(
    std::string_view path,
    std::string_view entry_point,
    rhi_shader_stage_flag stage,
    std::span<const std::wstring> defines)
{
    std::ifstream fin(std::string(path), std::ios::binary);
    if (!fin.is_open())
    {
        throw std::runtime_error("Failed to open file!");
    }

    fin.seekg(0, std::ios::end);

    std::vector<char> source(fin.tellg());
    fin.seekg(0);
    fin.read(source.data(), static_cast<std::streamsize>(source.size()));
    fin.close();

    std::vector<const wchar_t*> arguments = {
        L"-I",
        L"assets/shaders",
        L"-Wno-ignored-attributes",
        L"-all-resources-bound",
#ifndef NDEBUG
        L"-Zi",
        L"-Qembed_debug",
        L"-O0",
#endif
    };

    if (m_rhi->get_backend() == RHI_BACKEND_VULKAN)
    {
        arguments.push_back(L"-spirv");
        arguments.push_back(L"-fspv-target-env=vulkan1.3");
        arguments.push_back(L"-fvk-use-dx-layout");
        arguments.push_back(L"-fspv-extension=SPV_EXT_descriptor_indexing");
        arguments.push_back(L"-fvk-bind-resource-heap");
        arguments.push_back(L"0");
        arguments.push_back(L"0");
        arguments.push_back(L"-fvk-bind-sampler-heap");
        arguments.push_back(L"1");
        arguments.push_back(L"0");

        if (has_extension<debug_extension>())
        {
            arguments.push_back(L"-fspv-extension=SPV_KHR_non_semantic_info");
            arguments.push_back(L"-fspv-debug=vulkan-with-source");
        }

        if (stage & RHI_SHADER_STAGE_RAY_TRACING)
        {
            arguments.push_back(L"-fspv-extension=SPV_KHR_ray_tracing");
            arguments.push_back(L"-fspv-extension=SPV_KHR_ray_query");
        }
    }

    std::wstring entry = string_to_wstring(entry_point);
    arguments.push_back(L"-E");
    arguments.push_back(entry.data());

    switch (stage)
    {
    case RHI_SHADER_STAGE_VERTEX: {
        arguments.push_back(L"-T");
        arguments.push_back(L"vs_6_6");
        break;
    }
    case RHI_SHADER_STAGE_GEOMETRY: {
        arguments.push_back(L"-T");
        arguments.push_back(L"gs_6_6");
        break;
    }
    case RHI_SHADER_STAGE_FRAGMENT: {
        arguments.push_back(L"-T");
        arguments.push_back(L"ps_6_6");
        break;
    }
    case RHI_SHADER_STAGE_COMPUTE: {
        arguments.push_back(L"-T");
        arguments.push_back(L"cs_6_6");
        break;
    }
    case RHI_SHADER_STAGE_RAYGEN:
    case RHI_SHADER_STAGE_ANY_HIT:
    case RHI_SHADER_STAGE_CLOSEST_HIT:
    case RHI_SHADER_STAGE_MISS: {
        arguments.push_back(L"-T");
        arguments.push_back(L"lib_6_6");
        break;
    }
    default:
        throw std::runtime_error("unsupported shader stage");
    }

    for (const auto& macro : defines)
    {
        arguments.push_back(macro.data());
    }

    return m_shader_compiler->compile(source, arguments);
}
} // namespace violet