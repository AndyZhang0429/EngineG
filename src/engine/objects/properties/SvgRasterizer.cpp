#include "SvgRasterizer.hpp"

#include <cairo.h>
#include <librsvg/rsvg.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace {

std::string takeError(GError*& error, const char* fallback){
    std::string message = fallback;
    if(error != nullptr){
        if(error->message != nullptr){
            message = error->message;
        }
        g_error_free(error);
        error = nullptr;
    }
    return message;
}

void setError(std::string* error, const std::string& message){
    if(error != nullptr){
        *error = message;
    }
}

} // namespace

bool validateSvgFile(const std::string& path, std::string* error){
    if(path.empty()){
        setError(error, "SVG path is empty");
        return false;
    }
    GError* gerror = nullptr;
    RsvgHandle* handle = rsvg_handle_new_from_file(path.c_str(), &gerror);
    if(handle == nullptr){
        setError(error, takeError(gerror, "failed to parse SVG"));
        return false;
    }
    gdouble width = 0.0;
    gdouble height = 0.0;
    const gboolean valid = rsvg_handle_get_intrinsic_size_in_pixels(
        handle, &width, &height
    );
    g_object_unref(handle);
    if(!valid || !(width > 0.0) || !(height > 0.0) ||
       !std::isfinite(width) || !std::isfinite(height)){
        setError(error, "SVG has no valid size or viewBox");
        return false;
    }
    return true;
}

bool rasterizeSvgFile(
    const std::string& path,
    std::vector<std::uint8_t>& rgba,
    int& width,
    int& height,
    int maxDimension,
    std::string* error
){
    rgba.clear();
    width = 0;
    height = 0;
    if(path.empty()){
        setError(error, "SVG path is empty");
        return false;
    }
    if(maxDimension <= 0){
        setError(error, "SVG raster size must be positive");
        return false;
    }

    GError* gerror = nullptr;
    RsvgHandle* handle = rsvg_handle_new_from_file(path.c_str(), &gerror);
    if(handle == nullptr){
        setError(error, takeError(gerror, "failed to parse SVG"));
        return false;
    }

    gdouble intrinsicWidth = 0.0;
    gdouble intrinsicHeight = 0.0;
    if(!rsvg_handle_get_intrinsic_size_in_pixels(
           handle, &intrinsicWidth, &intrinsicHeight
       ) ||
       !(intrinsicWidth > 0.0) || !(intrinsicHeight > 0.0) ||
       !std::isfinite(intrinsicWidth) || !std::isfinite(intrinsicHeight)){
        g_object_unref(handle);
        setError(error, "SVG has no valid size or viewBox");
        return false;
    }

    const double longest = std::max(intrinsicWidth, intrinsicHeight);
    const double scale = static_cast<double>(maxDimension) / longest;
    const int pixelWidth = std::max(
        1, static_cast<int>(std::lround(intrinsicWidth * scale))
    );
    const int pixelHeight = std::max(
        1, static_cast<int>(std::lround(intrinsicHeight * scale))
    );
    if(pixelWidth <= 0 || pixelHeight <= 0 ||
       static_cast<std::uint64_t>(pixelWidth) *
           static_cast<std::uint64_t>(pixelHeight) > 64ULL * 1024ULL * 1024ULL){
        g_object_unref(handle);
        setError(error, "SVG raster size is invalid");
        return false;
    }

    cairo_surface_t* surface = cairo_image_surface_create(
        CAIRO_FORMAT_ARGB32, pixelWidth, pixelHeight
    );
    if(cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS){
        cairo_surface_destroy(surface);
        g_object_unref(handle);
        setError(error, "failed to create SVG raster surface");
        return false;
    }
    cairo_t* context = cairo_create(surface);
    if(cairo_status(context) != CAIRO_STATUS_SUCCESS){
        cairo_destroy(context);
        cairo_surface_destroy(surface);
        g_object_unref(handle);
        setError(error, "failed to create SVG raster context");
        return false;
    }

    // The viewport is expressed in the document's own units; Cairo applies the
    // scale to the pixel-sized surface.
    cairo_scale(context, scale, scale);
    RsvgRectangle viewport{};
    viewport.x = 0.0;
    viewport.y = 0.0;
    viewport.width = intrinsicWidth;
    viewport.height = intrinsicHeight;
    const gboolean rendered = rsvg_handle_render_document(
        handle, context, &viewport, &gerror
    );
    if(!rendered){
        setError(error, takeError(gerror, "failed to render SVG"));
        cairo_destroy(context);
        cairo_surface_destroy(surface);
        g_object_unref(handle);
        return false;
    }

    cairo_surface_flush(surface);
    const int stride = cairo_image_surface_get_stride(surface);
    const unsigned char* source = cairo_image_surface_get_data(surface);
    std::vector<std::uint8_t> pixels(
        static_cast<std::size_t>(pixelWidth) *
        static_cast<std::size_t>(pixelHeight) * 4
    );
    for(int y = 0; y < pixelHeight; ++y){
        const unsigned char* row = source + static_cast<std::size_t>(y) * stride;
        std::uint8_t* destination =
            pixels.data() + static_cast<std::size_t>(y) * pixelWidth * 4;
        for(int x = 0; x < pixelWidth; ++x){
            const std::uint32_t pixel =
                reinterpret_cast<const std::uint32_t*>(row)[x];
            // Cairo ARGB32 is 0xAARRGGBB in native-endian memory.
            const std::uint32_t alpha = (pixel >> 24) & 0xffu;
            const std::uint32_t red = (pixel >> 16) & 0xffu;
            const std::uint32_t green = (pixel >> 8) & 0xffu;
            const std::uint32_t blue = pixel & 0xffu;
            std::uint32_t outRed = 0;
            std::uint32_t outGreen = 0;
            std::uint32_t outBlue = 0;
            if(alpha != 0){
                // Cairo stores premultiplied alpha; the 2D texture path uses
                // straight alpha.
                outRed = std::min<std::uint32_t>(255, (red * 255 + alpha / 2) / alpha);
                outGreen = std::min<std::uint32_t>(255, (green * 255 + alpha / 2) / alpha);
                outBlue = std::min<std::uint32_t>(255, (blue * 255 + alpha / 2) / alpha);
            }
            destination[x * 4 + 0] = static_cast<std::uint8_t>(outRed);
            destination[x * 4 + 1] = static_cast<std::uint8_t>(outGreen);
            destination[x * 4 + 2] = static_cast<std::uint8_t>(outBlue);
            destination[x * 4 + 3] = static_cast<std::uint8_t>(alpha);
        }
    }

    cairo_destroy(context);
    cairo_surface_destroy(surface);
    g_object_unref(handle);

    rgba = std::move(pixels);
    width = pixelWidth;
    height = pixelHeight;
    return true;
}
