#include "common.hlsli"
#include "utils.hlsli"
#include "ray_tracing/path_tracing_common.hlsli"
#include "materials/pbr_material.hlsli"
#include "shading_models/pbr_shading_model.hlsli"
#include "atmosphere/atmosphere.hlsli"

struct constant_data
{
    uint render_target;
    uint sample_count;
    uint frame_index;
};
PushConstant(constant_data, constant);

ConstantBuffer<scene_data> scene : register(b0, space1);
ConstantBuffer<camera_data> camera : register(b0, space2);

StructuredBuffer<rt_instance> instances : register(t0, space3);
RaytracingAccelerationStructure scene_tlas : register(t1, space3);

struct environment_data
{
    float3 sun_direction;
    float sun_angular_radius;
    float3 sun_irradiance;
    float planet_radius;
    float atmosphere_radius;
    uint skybox_texture;
    uint sky_view_lut;
    uint transmittance_lut;
    float2 transmittance_lut_uv;
    uint sky_view_lut_sampler;
};
ConstantBuffer<environment_data> environment : register(b0, space4);

bool is_shadowed(RaytracingAccelerationStructure tlas, float3 position, float3 normal, float3 L)
{
    RayDesc ray;
    ray.Origin = position + normal * 1e-4;
    ray.Direction = L;
    ray.TMin = 0.001;
    ray.TMax = INFINITE;

    RayQuery<RAY_FLAG_NONE> query;

    query.TraceRayInline(
        tlas,
        RAY_FLAG_NONE,
        0xFF,
        ray);

    StructuredBuffer<mesh_data> meshes = ResourceDescriptorHeap[scene.mesh_buffer];    
    StructuredBuffer<section_data> sections = ResourceDescriptorHeap[scene.section_buffer];
    SamplerState linear_repeat_sampler = get_linear_repeat_sampler();

    while (query.Proceed())
    {
        if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE)
        {
            uint instance_id = query.CandidateInstanceID() + query.CandidateGeometryIndex();
            rt_instance instance = instances[instance_id];

            float2 barycentrics = query.CandidateTriangleBarycentrics();
            
            mesh mesh = load_mesh(instance, barycentrics, query.CandidatePrimitiveIndex(), meshes, sections);
            material_common material = load_material<material_common>(scene.material_buffer, instance.material_address);

            if (material.get_opacity_mask() != 0)
            {
                Texture2D<float4> opacity_mask = ResourceDescriptorHeap[material.get_opacity_mask()];

                float mask = opacity_mask.SampleLevel(linear_repeat_sampler, mesh.get_uv(), 0).a;
                if (mask * 255.0 >= material.get_opacity_cutoff())
                {
                    query.CommitNonOpaqueTriangleHit();
                }
            }
        }
    }

    return query.CommittedStatus() != COMMITTED_NOTHING;
}

float3 sample_cosine_hemisphere(float3 N, float2 u)
{
    float phi = TWO_PI * u.x;
    float r = sqrt(u.y);

    float x = r * cos(phi);
    float y = r * sin(phi);
    float z = sqrt(max(0.0, 1.0 - u.y));

    float3 T;
    float3 B;
    build_onb(N, T, B);

    return normalize(T * x + N * z + B * y);
}

float3 sample_ggx_vndf_local(float3 V_local, float alpha, float2 u)
{
    float3 Vh = normalize(float3(alpha * V_local.x, alpha * V_local.y, V_local.z));

    float lensq = Vh.x * Vh.x + Vh.y * Vh.y;
    float3 T1 = lensq > 0.0 ? float3(-Vh.y, Vh.x, 0.0) * rsqrt(lensq) : float3(1.0, 0.0, 0.0);
    float3 T2 = cross(Vh, T1);

    float r = sqrt(u.x);
    float phi = TWO_PI * u.y;
    float t1 = r * cos(phi);
    float t2 = r * sin(phi);
    float s = 0.5 * (1.0 + Vh.z);
    t2 = (1.0 - s) * sqrt(max(0.0, 1.0 - t1 * t1)) + s * t2;

    float3 Nh = t1 * T1 + t2 * T2 + sqrt(max(0.0, 1.0 - t1 * t1 - t2 * t2)) * Vh;

    return normalize(float3(alpha * Nh.x, alpha * Nh.y, max(0.0, Nh.z)));
}

float pdf_ggx_vndf(float NdotV, float NdotH, float roughness)
{
    float a = roughness * roughness;
    float a2 = a * a;
    float d = d_ggx(NdotH, roughness);
    return (0.5 * d) / (NdotV + sqrt(a2 + (1.0 - a2) * NdotV * NdotV));
}

bool sample_pbr_brdf(
    float3 N,
    float3 V,
    float3 albedo,
    float metallic,
    float roughness,
    inout rng_state rng,
    out float3 L,
    out float3 weight)
{
    roughness = max(roughness, 0.04);

    float NdotV = dot(N, V);
    if (NdotV <= 1e-4)
    {
        return false;
    }

    float3 F0 = lerp(0.04, albedo, metallic);
    float3 F_view = f_schlick(NdotV, F0);
    float spec_energy = get_luminance(F_view);
    float diff_energy = get_luminance(albedo * (1.0 - metallic) * (1.0 - F_view));

    float p_spec = (diff_energy <= 1e-6)
        ? 1.0
        : clamp(spec_energy / (spec_energy + diff_energy), 0.1, 0.9);

    float2 u = float2(rng.next(), rng.next());

    if (rng.next() < p_spec)
    {
        float3 T, B;
        build_onb(N, T, B);

        float3 V_local = float3(dot(V, T), dot(V, B), NdotV);
        float3 H_local = sample_ggx_vndf_local(V_local, roughness * roughness, u);
        float3 H = normalize(T * H_local.x + B * H_local.y + N * H_local.z);
        L = reflect(-V, H);
    }
    else
    {
        L = sample_cosine_hemisphere(N, u);
    }

    float NdotL = dot(N, L);
    if (NdotL <= 1e-4)
    {
        return false;
    }

    float3 H_sum = V + L;
    if (dot(H_sum, H_sum) < 1e-8)
    {
        return false;
    }

    float3 H = normalize(H_sum);
    float NdotH = saturate(dot(N, H));

    float pdf_spec = pdf_ggx_vndf(NdotV, NdotH, roughness);
    float pdf_diff = NdotL / PI;
    float pdf = p_spec * pdf_spec + (1.0 - p_spec) * pdf_diff;

    if (pdf <= 1e-6)
    {
        return false;
    }

    float3 brdf = evaluate_pbr_brdf(N, V, L, albedo, metallic, roughness);
    weight = brdf * NdotL / pdf;

    return true;
}

[shader("raygeneration")]
void rgen_main()
{
    uint2 launch_id = DispatchRaysIndex().xy;
    uint2 launch_size = DispatchRaysDimensions().xy;

    const uint ray_flags = 0;

    rng_state rng = rng_state::create(launch_id, constant.frame_index);

    float2 uv = (float2(launch_id) + float2(rng.next(), rng.next())) / float2(launch_size);
    float3 view = normalize(reconstruct_position(1.0, uv, camera.matrix_vp_inv).xyz - camera.position);

    RayDesc ray;
    ray.Origin = camera.position;
    ray.Direction = view;
    ray.TMin = 0.001;
    ray.TMax = INFINITE;

    uint max_bounces = 12;

    float3 accumulated = 0.0;
    float3 throughput = 1.0;

    StructuredBuffer<light_data> lights = ResourceDescriptorHeap[scene.light_buffer];
    light_data light = lights[0];

    Texture2D<float3> transmittance_lut = ResourceDescriptorHeap[environment.transmittance_lut];
    light.color *= transmittance_lut.SampleLevel(get_linear_clamp_sampler(), environment.transmittance_lut_uv, 0.0);

    for (uint i = 0; i < max_bounces; ++i)
    {
        hit_payload payload = (hit_payload)0;

        TraceRay(scene_tlas, ray_flags, 0xFF, 0, 1, 0, ray, payload);

        float3 radiance = 0.0;

        if (!payload.hit)
        {
            if (i == 0)
            {
                float3 eye = camera.position;
                eye.y = max(camera.position.y + environment.planet_radius, environment.planet_radius + 1.0);

                if (ray_sphere_intersection(eye, view, 0.0, environment.planet_radius) < 0.0)
                {
                    float cos_theta = dot(view, -light.direction);
                    float cos_radius = cos(environment.sun_angular_radius);
                    float3 sun = smoothstep(cos_radius, cos_radius * 1.00001, cos_theta);

                    radiance += throughput * sun * light.color;
                }
            }

            radiance += throughput * payload.emissive;
            accumulated += i > 0 ? clamp(radiance, 0.0, 10.0) : radiance;

            break;
        }

        if (dot(ray.Direction, payload.normal_ws) > 0)
        {
            payload.normal_ws = -payload.normal_ws;
        }

        float3 L;
        {
            float u1 = rng.next();
            float u2 = rng.next();

            float cos_theta = lerp(cos(environment.sun_angular_radius), 1.0, u1);
            float sin_theta = sqrt(1.0 - cos_theta * cos_theta);
            float phi = 2.0 * PI * u2;

            float3 T;
            float3 B;
            build_onb(light.direction, T, B);

            L = -(light.direction * cos_theta + T * (sin_theta * cos(phi)) + B * (sin_theta * sin(phi)));
        }

        float3 brdf = 0.0;
        float3 position_ws = ray.Origin + ray.Direction * payload.hit_t;

        float NdotL = saturate(dot(payload.normal_ws, L));

        if (NdotL > 0.0 && !is_shadowed(scene_tlas, position_ws, payload.normal_ws, L))
        {
            brdf = evaluate_pbr_brdf(payload.normal_ws, -ray.Direction, L, payload.albedo, payload.metallic, payload.roughness);
        }

        radiance += throughput * (payload.emissive + brdf * light.color * NdotL);
        accumulated += i > 0 ? clamp(radiance, 0.0, 10.0) : radiance;

        float3 next_direction;
        float3 brdf_weight;
        if (!sample_pbr_brdf(payload.normal_ws, -ray.Direction, payload.albedo, payload.metallic, payload.roughness, rng, next_direction, brdf_weight))
        {
            break;
        }

        throughput *= brdf_weight;

        if (i >= 2)
        {
            float p = min(max3(throughput), 0.95);
            if (p <= 0.0 || rng.next() > p)
            {
                break;
            }
            throughput /= p;
        }

        ray.Origin = position_ws + payload.normal_ws * 1e-4;
        ray.Direction = next_direction;
    }

    if (any(isnan(accumulated)) || any(isinf(accumulated)))
    {
        accumulated = 0.0;
    }

    RWTexture2D<float4> render_target = ResourceDescriptorHeap[constant.render_target];

    if (constant.sample_count != 0)
    {
        accumulated = lerp(render_target[launch_id].xyz, accumulated, 1.0 / float(constant.sample_count + 1));
    }

    render_target[launch_id] = float4(accumulated, 1.0);
}

[shader("miss")]
void rmiss_main(inout hit_payload payload)
{
    Texture2D<float3> sky_view_lut = ResourceDescriptorHeap[environment.sky_view_lut];
    SamplerState sky_view_lut_sampler = SamplerDescriptorHeap[environment.sky_view_lut_sampler];

    float3 view = WorldRayDirection();

    float2 uv = get_sky_view_lut_uv(view);
    float3 sky = sky_view_lut.SampleLevel(sky_view_lut_sampler, uv, 0.0);

    payload.emissive = sky;
    payload.hit = false;
}