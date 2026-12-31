#ifndef DEBUG_DRAWER_HLSLI
#define DEBUG_DRAWER_HLSLI

#include "material.hlsli"

struct debug_drawer
{
    struct varying
    {
        float4 position_cs : SV_POSITION;
        float3 position_ws : POSITION;
        float3 normal_ws : NORMAL;
        float3 color : COLOR;
    };

    varying evaluate_varying(material_context context, mesh mesh)
    {
        varying varying;

        float4x4 matrix_m = mesh.get_model_matrix();

        float3 position = mesh.fetch_attribute<float3>(GEOMETRY_ATTRIBUTE_POSITION);
        varying.position_ws = mul(matrix_m, float4(position, 1.0)).xyz;
        varying.position_cs = mul(context.camera.matrix_vp, float4(varying.position_ws, 1.0));
        varying.normal_ws = float3(0.0, 0.0, 1.0);

        uint color = mesh.fetch_attribute<uint>(GEOMETRY_ATTRIBUTE_CUSTOM0);
        varying.color = float3((color >> 16) & 0xFF, (color >> 8) & 0xFF, color & 0xFF) / 255.0;
 
        return varying;
    }

    surface evaluate_surface(material_context context, varying varying)
    {
        surface surface;

        surface.albedo = varying.color;
        surface.opacity = 1.0;
        surface.roughness = 1.0;
        surface.metallic = 0.0;
        surface.emissive = 0.0;
        surface.normal_ws = normalize(varying.normal_ws);

        return surface;
    }
};

#endif