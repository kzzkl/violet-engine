#ifndef PATH_TRACING_COMMON_HLSLI
#define PATH_TRACING_COMMON_HLSLI 

struct hit_payload
{
    float3 color;  // Accumulated color along the ray path (start with black)
    float weight;  // Weight/importance of this ray (for importance sampling)
    int depth;     // Current recursion depth (for limiting bounces) (start at depth 0)
};

#endif