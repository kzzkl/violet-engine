#include "graphics/graphics_system.hpp"
#include "camera_system.hpp"
#include "common/log.hpp"
#include "components/camera_component.hpp"
#include "components/camera_component_meta.hpp"
#include "components/scene_component.hpp"
#include "distance_field/distance_field_manager.hpp"
#include "environment_system.hpp"
#include "extensions/core_extension.hpp"
#include "extensions/debug_extension.hpp"
#include "graphics/extensions/ray_tracing_extension.hpp"
#include "graphics/geometry_manager.hpp"
#include "graphics/graphics_config.hpp"
#include "graphics/material_manager.hpp"
#include "graphics/renderer.hpp"
#include "light_system.hpp"
#include "mesh_system.hpp"
#include "render_scene/render_scene_manager.hpp"
#include "scene/scene_system.hpp"
#include "skinning_system.hpp"
#include "surface_cache/surface_cache_manager.hpp"
#include "virtual_shadow_map/vsm_manager.hpp"
#include <algorithm>

namespace violet
{
graphics_system::graphics_system()
    : system("graphics")
{
}

graphics_system::~graphics_system()
{
#ifndef NDEBUG
    m_debug_drawer = nullptr;
#endif
    m_scene_manager = nullptr;
    m_vsm_manager = nullptr;

    m_global_uploader = nullptr;
    m_scene_uploader = nullptr;

    m_fences.clear();
    m_frame_fence = nullptr;
    m_update_fence = nullptr;
    m_allocator = nullptr;
    render_device::instance().reset();
}

void graphics_system::install(application& app)
{
    app.install<scene_system>();
    app.install<camera_system>();
    app.install<mesh_system>();
    app.install<light_system>();
    app.install<skinning_system>();
    app.install<environment_system>();
}

bool graphics_system::initialize(const dictionary& config)
{
    graphics_config::instance().initialize(
        config["max_draw_commands"],
        config["max_draw_instances"],
        config["max_candidate_clusters"]);

    rhi_backend backend;
    if (config["rhi"] == "vulkan")
    {
        backend = RHI_BACKEND_VULKAN;
    }
    else
    {
        return false;
    }

    auto& device = render_device::instance();

    auto& core = device.add_extension<core_extension>();

    if (config["enable_debug_utils"])
    {
        device.add_extension<debug_extension>();
    }

    if (config["enable_ray_tracing"])
    {
        device.add_extension<ray_tracing_extension>();
    }

    device.initialize(backend, config["frame_resource_count"]);

    if (!core.is_enabled())
    {
        return false;
    }

    if (config["enable_ray_tracing"] && !device.get_extension<ray_tracing_extension>().is_enabled())
    {
        log::warn("Raytracing is not supported.");
    }

    auto& task_graph = get_task_graph();
    auto& pre_update_group = task_graph.get_group("PreUpdate");

    auto& frame_begin_task = task_graph.add_task()
                                 .set_name("Frame Begin")
                                 .set_group(pre_update_group)
                                 .set_execute(
                                     [this]()
                                     {
                                         begin_frame();
                                     });

    if (task_graph.has_task("Update Window"))
    {
        auto& update_window_task = task_graph.get_task("Update Window");
        frame_begin_task.add_dependency(update_window_task);
    }

    auto& post_update_group = task_graph.get_group("PostUpdate");
    auto& transform_group = task_graph.get_group("Transform");
    auto& rendering_group = task_graph.add_group();
    rendering_group.set_name("Rendering")
        .set_group(post_update_group)
        .add_dependency(transform_group);

    auto& update_scene_task = task_graph.add_task();
    update_scene_task.set_name("Update Scene")
        .set_group(rendering_group)
        .set_execute(
            [&]()
            {
#ifndef NDEBUG
                m_debug_drawer->tick();
#endif
            });

    task_graph.add_task()
        .set_name("Frame End")
        .set_group(rendering_group)
        .add_dependency(update_scene_task)
        .set_execute(
            [this]()
            {
                end_frame();
                m_system_version = get_world().get_version();
            });

    m_allocator = std::make_unique<rdg_allocator>();

    m_used_fences.resize(device.get_frame_resource_count());
    m_frame_fence_values.resize(device.get_frame_resource_count());

    m_frame_fence = device.create_fence();
    m_update_fence = device.create_fence();

    bool enable_coarse_page = true;
    if (config.contains("shadow") && config["shadow"].contains("coarse_page"))
    {
        enable_coarse_page = config["shadow"]["coarse_page"];
    }

    m_vsm_manager = std::make_unique<vsm_manager>(enable_coarse_page);
    m_scene_manager = std::make_unique<render_scene_manager>(m_vsm_manager.get());

    m_global_uploader = std::make_unique<gpu_buffer_uploader>(4ull * 1024 * 1024);
    m_scene_uploader = std::make_unique<gpu_buffer_uploader>(4ull * 1024 * 1024);

#ifndef NDEBUG
    m_debug_drawer = std::make_unique<debug_drawer>(get_world());
#endif

    std::vector<rhi_parameter_binding> bindings = {
        {
            .type = RHI_PARAMETER_BINDING_TYPE_STORAGE_BUFFER,
            .stages = RHI_SHADER_STAGE_COMPUTE,
            .size = 1,
        },
    };

    rhi_parameter_desc parameter_desc = {
        .bindings = bindings.data(),
        .binding_count = static_cast<std::uint32_t>(bindings.size()),
    };
    device.create_parameter(parameter_desc);

    return true;
}

void graphics_system::begin_frame()
{
    auto& device = render_device::instance();

    ++m_frame_fence_value;

    m_frame_fence->wait(m_frame_fence_values[device.get_frame_resource_index()]);

    device.begin_frame();

    auto& finish_fences = m_used_fences[device.get_frame_resource_index()];
    for (rhi_fence* samphore : finish_fences)
    {
        m_free_fences.push_back(samphore);
    }
    finish_fences.clear();

    m_allocator->tick();

    m_global_uploader->tick();
    m_scene_uploader->tick();
}

void graphics_system::end_frame()
{
    auto& device = render_device::instance();

    device.get_material_manager()->upload(*m_global_uploader);
    device.get_geometry_manager()->upload(*m_global_uploader);
    device.get_distance_field_manager()->upload(*m_global_uploader);

    get_system<skinning_system>().pre_update();
    device.get_geometry_manager()->upload(*m_global_uploader);

    get_system<mesh_system>().update(*m_scene_manager);
    get_system<skinning_system>().update();
    get_system<light_system>().update(*m_scene_manager);
    get_system<environment_system>().update(*m_scene_manager);
    get_system<camera_system>().update(*m_scene_manager);

    device.get_surface_cache_manager()->upload(*m_global_uploader);

    std::vector<execute_batch> batches;

    upload_global_data(batches);
    upload_scene_data(batches);
    update_global_data(batches);
    update_scene_data(batches);

    std::vector<rhi_swapchain*> swapchains;

    execute_batch render_batch;
    render(render_batch, swapchains);
    batches.push_back(render_batch);

    device.execute(batches);

    for (rhi_swapchain* swapchain : swapchains)
    {
        swapchain->present();
    }

    m_scene_manager->each_scene(
        [](render_scene& scene)
        {
            scene.reset_states();
        });

    device.end_frame();
}

void graphics_system::upload_global_data(std::vector<execute_batch>& batches)
{
    auto& device = render_device::instance();
    auto* geometry_manager = device.get_geometry_manager();

    if (m_global_uploader->empty() && !geometry_manager->build_blas(nullptr))
    {
        return;
    }

    rhi_command* command = device.allocate_command();

    m_global_uploader->record(command);
    geometry_manager->build_blas(command);

    execute_batch batch;
    batch.commands.push_back(command);
    batch.wait_fences.push_back({
        .fence = m_update_fence.get(),
        .stages = RHI_PIPELINE_STAGE_TRANSFER,
        .value = m_update_fence_value,
    });
    batch.signal_fences.push_back({
        .fence = m_update_fence.get(),
        .stages = RHI_PIPELINE_STAGE_END,
        .value = ++m_update_fence_value,
    });

    batches.push_back(batch);
}

void graphics_system::update_global_data(std::vector<execute_batch>& batches)
{
    render_graph graph("Prepare");

    get_system<skinning_system>().record(graph);
    get_system<environment_system>().record(graph);

    auto& device = render_device::instance();
    device.get_surface_cache_manager()->render(graph);

    if (graph.is_empty())
    {
        return;
    }

    rhi_command* command = device.allocate_command();
    graph.compile();
    graph.record(command);

    execute_batch batch;
    batch.commands.push_back(command);
    batch.wait_fences.push_back({
        .fence = m_update_fence.get(),
        .stages = RHI_PIPELINE_STAGE_TRANSFER,
        .value = m_update_fence_value,
    });
    batch.signal_fences.push_back({
        .fence = m_update_fence.get(),
        .stages = RHI_PIPELINE_STAGE_END,
        .value = ++m_update_fence_value,
    });

    batches.push_back(batch);
}

void graphics_system::upload_scene_data(std::vector<execute_batch>& batches)
{
    m_scene_manager->each_scene(
        [&](render_scene& scene)
        {
            scene.upload(*m_scene_uploader);
        });

    m_vsm_manager->upload(*m_scene_uploader);

    if (m_scene_uploader->empty())
    {
        return;
    }

    auto& device = render_device::instance();

    rhi_command* command = device.allocate_command();

    device.begin_label("Upload Data", command);

    m_scene_uploader->record(command);

    device.end_label(command);

    execute_batch batch;
    batch.commands.push_back(command);
    batch.signal_fences.push_back({
        .fence = m_update_fence.get(),
        .stages = RHI_PIPELINE_STAGE_END,
        .value = ++m_update_fence_value,
    });

    batches.push_back(batch);
}

void graphics_system::update_scene_data(std::vector<execute_batch>& batches)
{
    render_graph graph("Update");

    m_scene_manager->each_scene(
        [&](render_scene& scene)
        {
            scene.update(graph);
        });

    m_vsm_manager->update(graph);

    if (graph.is_empty())
    {
        return;
    }

    rhi_command* command = render_device::instance().allocate_command();
    graph.compile();
    graph.record(command);

    execute_batch batch;
    batch.commands.push_back(command);
    batch.wait_fences.push_back({
        .fence = m_update_fence.get(),
        .stages = RHI_PIPELINE_STAGE_TRANSFER | RHI_PIPELINE_STAGE_COMPUTE,
        .value = m_update_fence_value,
    });
    batch.signal_fences.push_back({
        .fence = m_update_fence.get(),
        .stages = RHI_PIPELINE_STAGE_END,
        .value = ++m_update_fence_value,
    });

    batches.push_back(batch);
}

void graphics_system::render(execute_batch& batch, std::vector<rhi_swapchain*>& swapchains)
{
    auto& world = get_world();

    std::vector<std::pair<const camera_component*, const camera_component_meta*>> render_queue;

    world.get_view()
        .read<camera_component>()
        .read<camera_component_meta>()
        .with<scene_component>()
        .each(
            [&render_queue](
                const camera_component& camera,
                const camera_component_meta& camera_meta)
            {
                assert(camera_meta.scene != nullptr && camera_meta.id != INVALID_RENDER_ID);
                render_queue.emplace_back(&camera, &camera_meta);
            });

    std::ranges::sort(
        render_queue,
        [](const auto& a, const auto& b)
        {
            return a.first->priority > b.first->priority;
        });

    auto& device = render_device::instance();

    for (auto& [camera, camera_meta] : render_queue)
    {
        render(camera, camera_meta, batch, swapchains);
    }

    batch.wait_fences.push_back({
        .fence = m_update_fence.get(),
        .stages = RHI_PIPELINE_STAGE_BEGIN,
        .value = m_update_fence_value,
    });

    batch.signal_fences.push_back({
        .fence = m_frame_fence.get(),
        .stages = RHI_PIPELINE_STAGE_END,
        .value = m_frame_fence_value,
    });

    m_frame_fence_values[device.get_frame_resource_index()] = m_frame_fence_value;
}

void graphics_system::render(
    const camera_component* camera,
    const camera_component_meta* camera_meta,
    execute_batch& batch,
    std::vector<rhi_swapchain*>& swapchains)
{
    auto& device = render_device::instance();

    bool skip = false;

    rhi_swapchain* swapchain = nullptr;

    std::visit(
        [&](auto&& arg)
        {
            using T = std::decay_t<decltype(arg)>;
            if constexpr (std::is_same_v<T, rhi_swapchain*>)
            {
                rhi_fence* fence = arg->acquire_texture();
                if (fence == nullptr)
                {
                    skip = true;
                    return;
                }

                batch.wait_fences.push_back({
                    .fence = fence,
                    .stages = RHI_PIPELINE_STAGE_BEGIN,
                });

                swapchain = arg;
            }
        },
        camera->render_target);

    if (skip)
    {
        return;
    }

    render_context context(camera, camera_meta);
    render_graph graph("Camera", &context, m_allocator.get());
    camera->renderer->render(graph, get_timer().get_frame_delta());

    rhi_command* command = device.allocate_command();
    graph.compile();
    graph.record(command);

    if (swapchain != nullptr)
    {
        batch.signal_fences.push_back({
            .fence = swapchain->get_present_fence(),
            .stages = RHI_PIPELINE_STAGE_END,
        });

        swapchains.push_back(swapchain);
    }

    batch.commands.push_back(command);
}

rhi_fence* graphics_system::allocate_fence()
{
    auto& device = render_device::instance();

    if (m_free_fences.empty())
    {
        m_fences.emplace_back(device.create_fence());
        m_free_fences.push_back(m_fences.back().get());
    }

    rhi_fence* fence = m_free_fences.back();
    m_used_fences[device.get_frame_resource_index()].push_back(fence);

    m_free_fences.pop_back();

    return fence;
}
} // namespace violet