#ifndef SURFACE_CACHE_COMMON_HLSLI
#define SURFACE_CACHE_COMMON_HLSLI

static const uint SURFACE_CACHE_FACE_COUNT = 6;

static const uint SURFACE_CACHE_PAGE_RESOLUTION = 128;
static const uint SURFACE_CACHE_FACE_MAX_RESOLUTION = 512;
static const uint SURFACE_CACHE_MAX_PAGES_PER_FACE =
    SURFACE_CACHE_FACE_MAX_RESOLUTION / SURFACE_CACHE_PAGE_RESOLUTION * 
    SURFACE_CACHE_FACE_MAX_RESOLUTION / SURFACE_CACHE_PAGE_RESOLUTION;

static const float SURFACE_CACHE_ATLAS_RESOLUTION = 4096.0;

struct surface_cache
{
    uint extent;
    uint page_count;
    uint pages[SURFACE_CACHE_MAX_PAGES_PER_FACE];

    uint2 get_extent()
    {
        return uint2(extent & 0xFFFF, extent >> 16);
    }

    uint2 get_page_count()
    {
        return uint2(page_count & 0xFFFF, page_count >> 16);
    }

    uint2 get_page(uint index)
    {
        return uint2(pages[index] & 0xFFFF, pages[index] >> 16);
    }
};

#endif
