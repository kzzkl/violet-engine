#include "surface_cache/surface_cache_renderer.hpp"
#include "graphics/geometry_manager.hpp"
#include "graphics/material_manager.hpp"
#include "math/box.hpp"

namespace violet
{
namespace
{
struct surface_cache_face
{
    vec3f direction;
    vec3f up;
};

constexpr surface_cache_face SURFACE_CACHE_FACES[SURFACE_CACHE_FACE_COUNT] = {
    {.direction = {1.0f, 0.0f, 0.0f}, .up = {0.0f, 1.0f, 0.0f}},
    {.direction = {-1.0f, 0.0f, 0.0f}, .up = {0.0f, 1.0f, 0.0f}},
    {.direction = {0.0f, 1.0f, 0.0f}, .up = {0.0f, 0.0f, -1.0f}},
    {.direction = {0.0f, -1.0f, 0.0f}, .up = {0.0f, 0.0f, 1.0f}},
    {.direction = {0.0f, 0.0f, 1.0f}, .up = {0.0f, 1.0f, 0.0f}},
    {.direction = {0.0f, 0.0f, -1.0f}, .up = {0.0f, 1.0f, 0.0f}},
};

enum surface_cache_shader_variant_flag : shader_variant_flags
{
    SHADER_VARIANT_CLUSTER = 1 << SHADER_VARIANT_BUILTIN_FLAG_BITS,
};

struct material_pipeline_surface_cache : public material_pipeline_raster
{
    struct constant_data
    {
        mat4f matrix_vp;

        std::uint32_t section_id;
        std::uint32_t section_buffer;

        std::uint32_t vertex_buffer;

        std::uint32_t cluster_stream;
        std::uint32_t cluster_buffer;

        std::uint32_t material_buffer;
        std::uint32_t material_address;
    };

    struct surface_cache_vs : public shader_vs
    {
        static constexpr std::string_view path = "assets/shaders/surface_cache/surface_cache.hlsl";

        using constant_data = constant_data;

        static constexpr parameter_layout parameters = {
            {.space = 0, .desc = bindless},
        };
    };

    struct surface_cache_fs : public shader_fs
    {
        static constexpr std::string_view path = "assets/shaders/surface_cache/surface_cache.hlsl";

        using constant_data = constant_data;

        static constexpr parameter_layout parameters = {
            {.space = 0, .desc = bindless},
        };
    };

    rdg_raster_pipeline get_pipeline(
        std::span<const std::wstring> defines,
        const material_render_state& render_state) const override
    {
        auto& device = render_device::instance();

        std::vector<std::wstring> macros(defines.begin(), defines.end());

        shader_variant_flags variant_flags = get_variant_flags();

        if (variant_flags & SHADER_VARIANT_OPACITY_CUTOFF)
        {
            macros.emplace_back(L"-DSHADER_VARIANT_OPACITY_CUTOFF");
        }

        if (variant_flags & SHADER_VARIANT_CLUSTER)
        {
            macros.emplace_back(L"-DSHADER_VARIANT_CLUSTER");
        }

        return {
            .vertex_shader = device.get_shader<surface_cache_vs>(macros),
            .fragment_shader = device.get_shader<surface_cache_fs>(macros),
            .rasterizer_state =
                device.get_rasterizer_state<RHI_CULL_MODE_BACK, RHI_POLYGON_MODE_FILL>(),
            .depth_stencil_state =
                device.get_depth_stencil_state<true, true, RHI_COMPARE_OP_LESS>(),
            .primitive_topology = RHI_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        };
    }
};
} // namespace

void surface_cache_renderer::render(
    render_graph& graph,
    std::span<surface_cache_render_item> items,
    rhi_texture* albedo_buffer,
    rhi_texture* depth_buffer)
{
    m_albedo_temp = graph.add_texture(
        "Albedo Buffer Temp",
        rhi_extent{
            .width = 512,
            .height = 512,
            .depth = 1,
        },
        RHI_FORMAT_R8G8B8A8_UNORM,
        RHI_TEXTURE_RENDER_TARGET | RHI_TEXTURE_TRANSFER_SRC);

    m_depth_temp = graph.add_texture(
        "Depth Buffer Temp",
        rhi_extent{
            .width = 512,
            .height = 512,
            .depth = 1,
        },
        RHI_FORMAT_D32_FLOAT,
        RHI_TEXTURE_DEPTH_STENCIL | RHI_TEXTURE_TRANSFER_SRC);

    m_albedo_buffer = graph.add_texture(
        "Albedo Buffer",
        albedo_buffer,
        RHI_TEXTURE_LAYOUT_SHADER_RESOURCE,
        RHI_TEXTURE_LAYOUT_SHADER_RESOURCE);

    m_depth_buffer = graph.add_texture(
        "Depth Buffer",
        depth_buffer,
        RHI_TEXTURE_LAYOUT_SHADER_RESOURCE,
        RHI_TEXTURE_LAYOUT_SHADER_RESOURCE);

    for (const auto& item : items)
    {
        for (std::uint32_t i = 0; i < SURFACE_CACHE_FACE_COUNT; ++i)
        {
            bool clear = true;

            for (std::uint32_t section_index = 0; section_index < item.materials.size();
                 ++section_index)
            {
                render_surface(
                    graph,
                    item.geometry,
                    item.materials[section_index],
                    section_index,
                    i,
                    item.faces[i].width,
                    item.faces[i].height,
                    clear);
                clear = false;
            }

            copy_surface(graph, item.faces[i]);
        }
    }
}

void surface_cache_renderer::render_surface(
    render_graph& graph,
    geometry* geometry,
    material* material,
    std::uint32_t section_index,
    std::uint32_t face,
    std::uint32_t width,
    std::uint32_t height,
    bool clear)
{
    auto& device = render_device::instance();

    const box3f& volume_bounds = geometry->get_sdf()->get_volume_bounds();

    vec3f volume_center = box::get_center(volume_bounds);
    float volume_extent = vector::max(box::get_extent(volume_bounds));

    const surface_cache_face& face_data = SURFACE_CACHE_FACES[face];

    mat4f matrix_v = matrix::look_at(
        volume_center + face_data.direction * volume_extent * 0.5f,
        volume_center,
        face_data.up);
    mat4f matrix_p = matrix::orthographic(volume_extent, volume_extent, 0.0f, volume_extent);

    mat4f matrix_vp = matrix::mul(matrix_v, matrix_p);

    struct pass_data
    {
        mat4f matrix_vp;

        std::uint32_t section_id;
        const geometry_section* section;

        std::uint32_t index_offset;
        rhi_buffer* index_buffer;

        rhi_buffer_srv* vertex_buffer;
        rhi_buffer_srv* section_buffer;

        std::uint32_t cluster_id;

        rhi_buffer_srv* cluster_stream;
        rhi_buffer_srv* cluster_buffer;

        rhi_buffer_srv* material_buffer;
        std::uint32_t material_address;

        rdg_raster_pipeline pipeline;

        bool is_clustered;
    };

    graph.add_pass<pass_data>(
        "Surface Cache",
        RDG_PASS_RASTER,
        [&](pass_data& data, rdg_pass& pass)
        {
            rhi_attachment_load_op load_op =
                clear ? RHI_ATTACHMENT_LOAD_OP_CLEAR : RHI_ATTACHMENT_LOAD_OP_LOAD;

            pass.add_render_target(m_albedo_temp, load_op);
            pass.set_depth_stencil(
                m_depth_temp,
                load_op,
                RHI_ATTACHMENT_STORE_OP_STORE,
                0,
                0,
                {
                    .depth_stencil = {.depth = 1.0f, .stencil = 0},
                });

            auto* material_manager = device.get_material_manager();
            auto* geometry_manager = device.get_geometry_manager();

            data.is_clustered = geometry->is_clustered();

            data.matrix_vp = matrix_vp;

            data.material_buffer = material_manager->get_material_buffer()->get_srv();
            data.material_address =
                material_manager->get_material_constant_address(material->get_material_id());

            data.section_id = geometry->get_section_id(section_index);
            data.section = &geometry->get_section(section_index);

            shader_variant_flags flags = SHADER_VARIANT_NONE;
            if (data.is_clustered)
            {
                flags |= SHADER_VARIANT_CLUSTER;

                data.cluster_id = geometry_manager->get_section_cluster_id(
                    geometry->get_section_id(section_index));
                data.cluster_stream = geometry_manager->get_cluster_stream()->get_srv();
                data.cluster_buffer = geometry_manager->get_cluster_buffer()->get_srv();
            }
            else
            {
                data.section_buffer = geometry_manager->get_section_buffer()->get_srv();

                data.vertex_buffer =
                    geometry_manager->get_vertex_buffer(geometry->get_geometry_id())->get_srv();

                data.index_offset =
                    geometry_manager->get_index_buffer_offset(geometry->get_geometry_id()) / 4;
                data.index_buffer = geometry_manager->get_index_buffer(geometry->get_geometry_id());
            }

            data.pipeline = material_manager->get_raster_pipeline<material_pipeline_surface_cache>(
                material->get_material_id(),
                flags);
        },
        [width, height](const pass_data& data, rdg_command& command)
        {
            command.set_pipeline(data.pipeline);

            material_pipeline_surface_cache::constant_data constant = {
                .matrix_vp = data.matrix_vp,
                .section_id = data.section_id,
                .material_buffer = data.material_buffer->get_bindless(),
                .material_address = data.material_address,
            };

            if (data.is_clustered)
            {
                constant.cluster_stream = data.cluster_stream->get_bindless();
                constant.cluster_buffer = data.cluster_buffer->get_bindless();
            }
            else
            {
                constant.section_id = data.section_id;
                constant.section_buffer = data.section_buffer->get_bindless();

                constant.vertex_buffer = data.vertex_buffer->get_bindless();
            }

            command.set_constant(constant);
            command.set_parameter(0, RDG_PARAMETER_BINDLESS);

            command.set_viewport({
                .width = static_cast<float>(width),
                .height = static_cast<float>(height),
                .min_depth = 0.0f,
                .max_depth = 1.0f,
            });

            rhi_scissor_rect scissor_rect = {
                .min_x = 0,
                .min_y = 0,
                .max_x = width,
                .max_y = height,
            };
            command.set_scissor(std::span(&scissor_rect, 1));

            if (!data.section->clusters.empty())
            {
                std::uint32_t cluster_count = 0;

                for (const auto& cluster : data.section->clusters)
                {
                    if (cluster.lod != 0)
                    {
                        break;
                    }

                    ++cluster_count;
                }

                command.draw(0, CLUSTER_VERTEX_COUNT, data.cluster_id, cluster_count);
            }
            else
            {
                command.set_index_buffer(data.index_buffer, sizeof(std::uint32_t));

                command.draw_indexed(
                    data.section->index_offset + data.index_offset,
                    data.section->index_count,
                    0);
            }
        });
}

void surface_cache_renderer::copy_surface(
    render_graph& graph,
    const surface_cache_render_item::face& face)
{
    struct pass_data
    {
        rdg_texture_ref albedo_temp;
        rdg_texture_ref depth_temp;

        rdg_texture_ref albedo_buffer;
        rdg_texture_ref depth_buffer;
    };

    graph.add_pass<pass_data>(
        "Surface Cache Copy",
        RDG_PASS_TRANSFER,
        [&](pass_data& data, rdg_pass& pass)
        {
            data.albedo_temp = pass.add_texture(
                m_albedo_temp,
                RHI_PIPELINE_STAGE_TRANSFER,
                RHI_ACCESS_TRANSFER_READ,
                RHI_TEXTURE_LAYOUT_TRANSFER_SRC);
            data.depth_temp = pass.add_texture(
                m_depth_temp,
                RHI_PIPELINE_STAGE_TRANSFER,
                RHI_ACCESS_TRANSFER_READ,
                RHI_TEXTURE_LAYOUT_TRANSFER_SRC);

            data.albedo_buffer = pass.add_texture(
                m_albedo_buffer,
                RHI_PIPELINE_STAGE_TRANSFER,
                RHI_ACCESS_TRANSFER_WRITE,
                RHI_TEXTURE_LAYOUT_TRANSFER_DST);
            data.depth_buffer = pass.add_texture(
                m_depth_buffer,
                RHI_PIPELINE_STAGE_TRANSFER,
                RHI_ACCESS_TRANSFER_WRITE,
                RHI_TEXTURE_LAYOUT_TRANSFER_DST);
        },
        [face](const pass_data& data, rdg_command& command)
        {
            rhi_texture_region src_region = {
                .level = 0,
                .layer = 0,
                .layer_count = 1,
            };

            rhi_texture_region dst_region = {
                .level = 0,
                .layer = 0,
                .layer_count = 1,
            };

            for (std::size_t i = 0; i < face.page_src_coords.size(); ++i)
            {
                src_region.offset_x = static_cast<std::int32_t>(face.page_src_coords[i].x);
                src_region.offset_y = static_cast<std::int32_t>(face.page_src_coords[i].y);
                src_region.aspect = RHI_TEXTURE_ASPECT_COLOR;

                dst_region.offset_x = static_cast<std::int32_t>(face.page_dst_coords[i].x);
                dst_region.offset_y = static_cast<std::int32_t>(face.page_dst_coords[i].y);
                dst_region.aspect = RHI_TEXTURE_ASPECT_COLOR;

                src_region.extent = dst_region.extent = {
                    .width = face.page_extents[i].x,
                    .height = face.page_extents[i].y,
                };

                command.copy_texture(
                    data.albedo_temp.get_rhi(),
                    src_region,
                    data.albedo_buffer.get_rhi(),
                    dst_region);

                src_region.aspect = RHI_TEXTURE_ASPECT_DEPTH;
                dst_region.aspect = RHI_TEXTURE_ASPECT_DEPTH;

                command.copy_texture(
                    data.depth_temp.get_rhi(),
                    src_region,
                    data.depth_buffer.get_rhi(),
                    dst_region);
            }
        });
}
} // namespace violet