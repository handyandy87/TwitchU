// A decoded picture as a cairo surface of its own.

#pragma once

#include "EmotePng.h"

#include <cairo.h>
#include <cstring>

namespace TwitchTV {

// The caller destroys it. Null when cairo can't make one.
inline cairo_surface_t* tileSurface(const EmoteTile& tile)
{
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, tile.width, tile.height);
    if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surface);
        return nullptr;
    }
    cairo_surface_flush(surface);
    unsigned char* row = cairo_image_surface_get_data(surface);
    int stride = cairo_image_surface_get_stride(surface);
    for (int y = 0; y < tile.height; ++y, row += stride)
        memcpy(row, tile.pixels.data() + static_cast<size_t>(y) * tile.width, static_cast<size_t>(tile.width) * sizeof(uint32_t));
    cairo_surface_mark_dirty(surface);
    return surface;
}

} // namespace TwitchTV
