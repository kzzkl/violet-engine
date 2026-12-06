#pragma once

#include "components/camera_component.hpp"
#include "ecs/component.hpp"
#include "graphics/graphics_commom.hpp"
#include "graphics/render_device.hpp"

namespace violet
{
class render_scene;
class camera_component_meta
{
public:
    vec3f position;

    mat4f matrix_v;
    mat4f matrix_p;
    mat4f matrix_vp;
    mat4f matrix_vp_no_jitter;

    rhi_ptr<rhi_parameter> parameter;

    rhi_extent render_target_extent;

    render_scene* scene{nullptr};
    render_id id{INVALID_RENDER_ID};
};

template <>
struct component_trait<camera_component_meta>
{
    using main_component = camera_component;
};
} // namespace violet