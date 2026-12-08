#include "virtual_shadow_map/vsm_common.hlsli"
#include "gbuffer.hlsli"

struct constant_data
{
    uint depth_buffer;
    uint normal_buffer;
    uint vsm_buffer;
    uint vsm_virtual_page_table;
    uint vsm_physical_shadow_map;
    uint shadow_light_index;
    uint shadow_light_buffer;
    float normal_bias;
    float constant_bias;
    uint sample_count;
    float sample_radius;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);
ConstantBuffer<camera_data> camera : register(b0, space2);

struct vs_output
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD;
};

static const uint PCF_SAMPLE_COUNT = 8;

float random(float2 uv)
{
    float a = 12.9898;
    float b = 78.233;
    float c = 43758.5453;
    float dt = dot(uv.xy, float2(a, b));
    float sn = fmod(dt, PI);
    return frac(sin(sn) * c);
}

float sample_shadow_pcf(
    uint vsm_id,
    float3 position_ls,
    float sample_radius,
    Texture2D<uint> physical_shadow_map,
    StructuredBuffer<uint> virtual_page_table)
{
    float angle = random(position_ls.xy) * TWO_PI;
    float angle_step = TWO_PI * float(10) / float(PCF_SAMPLE_COUNT);

    float2 direction;
    sincos(angle, direction.y, direction.x);

    float2 rotation;
    sincos(angle_step, rotation.y, rotation.x);

    float radius = 1.0 / PCF_SAMPLE_COUNT;
    float radius_step = radius;

    float visibility = 0.0;
    uint sample_count = 0.0;

    for(int i = 0; i < PCF_SAMPLE_COUNT; i++)
    {
        float r = radius * rsqrt(sqrt(radius));
        float2 offset = direction * r * sample_radius;

        vsm_sample_result result = vsm_sample_depth(
            vsm_id,
            position_ls.xy + offset,
            physical_shadow_map,
            virtual_page_table);

        if (result.valid)
        {
            visibility += result.depth > position_ls.z ? 0.0 : 1.0;
            ++sample_count;
        }

        direction = float2(
            direction.x * rotation.x - direction.y * rotation.y,
            direction.x * rotation.y + direction.y * rotation.x);

        radius += radius_step;
    }

    return sample_count == 0 ? 1.0 : visibility / sample_count;
}

float fs_main(vs_output input) : SV_TARGET
{
    Texture2D<float> depth_buffer = ResourceDescriptorHeap[constant.depth_buffer];
    float depth = depth_buffer.SampleLevel(get_point_clamp_sampler(), input.uv, 0.0);
    if (depth == 0.0)
    {
        return 0.0;
    }

    StructuredBuffer<light_data> lights = ResourceDescriptorHeap[scene.light_buffer];
    StructuredBuffer<uint2> shadow_lights = ResourceDescriptorHeap[constant.shadow_light_buffer];

    uint light_id = shadow_lights[constant.shadow_light_index].x;
    uint vsm_id = shadow_lights[constant.shadow_light_index].y;

    light_data light = lights[light_id];

    float3 position_ws = reconstruct_position(depth, input.uv, camera.matrix_vp_inv).xyz;

    Texture2D<uint> buffer = ResourceDescriptorHeap[constant.normal_buffer];
    uint width;
    uint height;
    buffer.GetDimensions(width, height);
    float3 normal_ws = unpack_gbuffer_normal(constant.normal_buffer, input.uv * float2(width, height));

    StructuredBuffer<uint> virtual_page_table = ResourceDescriptorHeap[constant.vsm_virtual_page_table];
    Texture2D<uint> physical_shadow_map = ResourceDescriptorHeap[constant.vsm_physical_shadow_map];

    uint cascade = get_directional_cascade(length(position_ws - camera.position));

    StructuredBuffer<vsm_data> vsms = ResourceDescriptorHeap[constant.vsm_buffer];
    vsm_data vsm = vsms[vsm_id + cascade];

    float sample_radius = constant.sample_radius * vsm.texel_size_inv;
    float normal_bias = constant.normal_bias * (1.0 + ceil(sample_radius)) * vsm.texel_size * 0.5;
    position_ws += normal_bias * normal_ws;

    float depth_bias = constant.constant_bias * VIRTUAL_TEXEL_SIZE;

#ifdef SHADOW_SAMPLE_MODE_PCF
    float4 position_ls = mul(vsm.matrix_vp, float4(position_ws, 1.0));
    position_ls /= position_ls.w;
    position_ls.xy = position_ls.xy * 0.5 + 0.5;
    position_ls.z += depth_bias;

    return sample_shadow_pcf(
        vsm_id + cascade,
        position_ls.xyz,
        sample_radius * VIRTUAL_TEXEL_SIZE,
        physical_shadow_map,
        virtual_page_table);
#else
    vsm_sample_result result = vsm_sample_shadow(
        vsm_id,
        cascade,
        position_ws,
        float2(0.0, 0.0),
        depth_bias,
        vsms,
        physical_shadow_map,
        virtual_page_table);

    return result.shadow;
#endif
}