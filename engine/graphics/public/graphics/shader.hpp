#pragma once

#include "math/types.hpp"
#include "rhi/rhi.hpp"
#include <cassert>
#include <initializer_list>
#include <string_view>
#include <type_traits>

namespace violet
{
struct shader_parameter
{
    consteval shader_parameter(std::initializer_list<rhi_parameter_binding> list)
    {
        assert(list.size() <= rhi_constants::max_parameter_bindings);

        for (std::size_t i = 0; i < list.size(); ++i)
        {
            bindings[i] = *(list.begin() + i);
        }
        binding_count = static_cast<std::uint32_t>(list.size());
    }

    consteval operator rhi_parameter_desc() const
    {
        return {.bindings = bindings, .binding_count = binding_count};
    }

    rhi_parameter_binding bindings[rhi_constants::max_parameter_bindings]{};
    std::uint32_t binding_count{};
};

struct shader
{
    using parameter = shader_parameter;

    struct parameter_layout
    {
        consteval parameter_layout(std::initializer_list<rhi_shader_desc::parameter_slot> list)
        {
            assert(list.size() <= rhi_constants::max_parameters);

            for (std::size_t i = 0; i < list.size(); ++i)
            {
                parameters[i] = *(list.begin() + i);
            }
            parameter_count = static_cast<std::uint32_t>(list.size());
        }

        rhi_shader_desc::parameter_slot parameters[rhi_constants::max_parameters]{};
        std::uint32_t parameter_count{};
    };

    struct draw_command
    {
        uint32_t vertex_count;
        uint32_t instance_count;
        uint32_t vertex_offset;
        uint32_t instance_offset;
    };

    struct draw_indexed_command
    {
        std::uint32_t index_count;
        std::uint32_t instance_count;
        std::uint32_t index_offset;
        std::int32_t vertex_offset;
        std::uint32_t instance_offset;
    };

    struct dispatch_command
    {
        std::uint32_t x;
        std::uint32_t y;
        std::uint32_t z;
    };

    struct mesh_draw_info
    {
        std::uint32_t instance_id;
        std::uint32_t mesh_id;
        std::uint32_t material_address;
        std::uint32_t geometry_id;
    };

    struct cluster_draw_info
    {
        std::uint32_t instance_id;
        std::uint32_t mesh_id;
        std::uint32_t material_address;
        std::uint32_t cluster_id;
        std::uint32_t stream_offset;
    };

    struct scene_data
    {
        std::uint32_t mesh_buffer;
        std::uint32_t mesh_count;
        std::uint32_t instance_buffer;
        std::uint32_t instance_count;
        std::uint32_t light_buffer;
        std::uint32_t light_count;
        std::uint32_t material_buffer;
        std::uint32_t section_buffer;
        std::uint32_t cluster_buffer;
        std::uint32_t cluster_stream;
        std::uint32_t deform_buffer;

        bool operator==(const scene_data& other) const = default;
    };

    static constexpr parameter scene = {
        {
            .type = RHI_PARAMETER_BINDING_TYPE_UNIFORM,
            .stages = RHI_SHADER_STAGE_ALL,
            .size = sizeof(scene_data),
        },
    };

    static constexpr parameter scene_tlas = {
        {
            .type = RHI_PARAMETER_BINDING_TYPE_STORAGE_BUFFER,
            .stages = RHI_SHADER_STAGE_RAY_TRACING,
            .size = 1,
        },
        {
            .type = RHI_PARAMETER_BINDING_TYPE_ACCELERATION_STRUCTURE,
            .stages = RHI_SHADER_STAGE_RAY_TRACING,
            .size = 1,
        },
    };

    struct camera_data
    {
        mat4f matrix_v;
        mat4f matrix_p;
        mat4f matrix_p_inv;
        mat4f matrix_vp;
        mat4f matrix_vp_inv;
        mat4f matrix_vp_no_jitter;

        mat4f prev_matrix_v;
        mat4f prev_matrix_p;
        mat4f prev_matrix_vp;
        mat4f prev_matrix_vp_no_jitter;

        vec3f position;
        std::uint32_t camera_id;

        vec2f jitter;

        float near_z;
        float far_z;

        float aspect;
        std::uint32_t type;
        float perspective_fov;
        float orthographic_size;

        vec4f frustum; // perspective frustum

        float texel_size;
        float texel_size_inv;
        std::uint32_t padding0;
        std::uint32_t padding1;
    };

    static constexpr parameter camera = {
        {
            .type = RHI_PARAMETER_BINDING_TYPE_UNIFORM,
            .stages = RHI_SHADER_STAGE_ALL,
            .size = sizeof(camera_data),
        },
    };

    static constexpr parameter bindless = {
        {
            .type = RHI_PARAMETER_BINDING_TYPE_MUTABLE,
            .stages = RHI_SHADER_STAGE_ALL,
            .size = 0,
        },
        {
            .type = RHI_PARAMETER_BINDING_TYPE_SAMPLER,
            .stages = RHI_SHADER_STAGE_ALL,
            .size = 0,
        },
    };

    static constexpr parameter shadow_render = {
        {
            .type = RHI_PARAMETER_BINDING_TYPE_STORAGE_BUFFER,
            .stages = RHI_SHADER_STAGE_VERTEX,
            .size = 1,
        },
        {
            .type = RHI_PARAMETER_BINDING_TYPE_STORAGE_BUFFER,
            .stages = RHI_SHADER_STAGE_FRAGMENT,
            .size = 1,
        },
        {
            .type = RHI_PARAMETER_BINDING_TYPE_STORAGE_TEXTURE,
            .stages = RHI_SHADER_STAGE_FRAGMENT,
            .size = 1,
        },
    };
};

template <typename T>
concept has_parameters =
    std::is_same_v<std::decay_t<decltype(T::parameters)>, shader::parameter_layout>;

template <typename T>
concept has_constant = requires { typename T::constant_data; };

struct shader_vs : public shader
{
    struct input_layout
    {
        consteval input_layout(std::initializer_list<rhi_vertex_attribute> list)
        {
            assert(list.size() <= rhi_constants::max_vertex_attributes);

            for (std::size_t i = 0; i < list.size(); ++i)
            {
                attributes[i] = *(list.begin() + i);
            }
            attribute_count = list.size();
        }

        rhi_vertex_attribute attributes[rhi_constants::max_vertex_attributes]{};
        std::size_t attribute_count;
    };

    static constexpr rhi_shader_stage_flag stage = RHI_SHADER_STAGE_VERTEX;
    static constexpr std::string_view entry_point = "vs_main";
};

template <typename T>
concept has_inputs = std::is_same_v<std::decay_t<decltype(T::inputs)>, shader_vs::input_layout>;

struct shader_gs : public shader
{
    static constexpr rhi_shader_stage_flag stage = RHI_SHADER_STAGE_GEOMETRY;
    static constexpr std::string_view entry_point = "gs_main";
};

struct shader_fs : public shader
{
    static constexpr rhi_shader_stage_flag stage = RHI_SHADER_STAGE_FRAGMENT;
    static constexpr std::string_view entry_point = "fs_main";
};

struct shader_cs : public shader
{
    static constexpr rhi_shader_stage_flag stage = RHI_SHADER_STAGE_COMPUTE;
    static constexpr std::string_view entry_point = "cs_main";
};

struct shader_rgen : public shader
{
    static constexpr rhi_shader_stage_flag stage = RHI_SHADER_STAGE_RAYGEN;
    static constexpr std::string_view entry_point = "rgen_main";
};

struct shader_rmiss : public shader
{
    static constexpr rhi_shader_stage_flag stage = RHI_SHADER_STAGE_MISS;
    static constexpr std::string_view entry_point = "rmiss_main";
};

struct shader_rchit : public shader
{
    static constexpr rhi_shader_stage_flag stage = RHI_SHADER_STAGE_CLOSEST_HIT;
    static constexpr std::string_view entry_point = "rchit_main";
};

struct shader_rahit : public shader
{
    static constexpr rhi_shader_stage_flag stage = RHI_SHADER_STAGE_ANY_HIT;
    static constexpr std::string_view entry_point = "rahit_main";
};

struct fullscreen_vs : public shader_vs
{
    static constexpr std::string_view path = "assets/shaders/fullscreen.hlsl";
};

struct mesh_vs : public shader_vs
{
    struct constant_data
    {
        std::uint32_t draw_infos;
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
        {.space = 1, .desc = scene},
        {.space = 2, .desc = camera},
    };
};

struct mesh_fs : public shader_fs
{
};

struct skinning_cs : public shader_cs
{
    struct constant_data
    {
        std::uint32_t position_input_address;
        std::uint32_t normal_input_address;
        std::uint32_t tangent_input_address;
        std::uint32_t position_output_address;
        std::uint32_t normal_output_address;
        std::uint32_t tangent_output_address;
        std::uint32_t vertex_buffer;
        std::uint32_t skeleton;
        std::uint32_t additional[4];
    };

    static constexpr parameter_layout parameters = {
        {.space = 0, .desc = bindless},
    };
};
} // namespace violet