// EmotePng.h over libpng's reader, from memory.

#include "EmotePng.h"

#include <png.h>

#include <csetjmp>
#include <cstdio>
#include <cstring>

namespace TwitchTV {

namespace {

struct Reader {
    const uint8_t* bytes;
    size_t size;
    size_t at;
    // libpng's message lives in its own frame, gone after the longjmp, so it's copied here.
    char error[80];
};

void readBytes(png_structp png, png_bytep out, png_size_t length)
{
    auto* reader = static_cast<Reader*>(png_get_io_ptr(png));
    if (length > reader->size - reader->at)
        png_error(png, "the file ends early");
    memcpy(out, reader->bytes + reader->at, length);
    reader->at += length;
}

// libpng's errors end in a longjmp back to decodeEmotePng; the text goes with it.
void onError(png_structp png, png_const_charp message)
{
    auto* reader = static_cast<Reader*>(png_get_io_ptr(png));
    if (reader)
        snprintf(reader->error, sizeof(reader->error), "%s", message);
    png_longjmp(png, 1);
}

void onWarning(png_structp, png_const_charp) { }

} // namespace

bool decodeEmotePng(const uint8_t* bytes, size_t size, EmoteTile& tile, std::string& why)
{
    tile = { };
    if (!bytes || size < 8 || png_sig_cmp(bytes, 0, 8)) {
        why = "not a PNG";
        return false;
    }
    if (size > kEmotePngMostBytes) {
        why = "over 64 KB";
        return false;
    }
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, onError, onWarning);
    if (!png) {
        why = "no memory for libpng";
        return false;
    }
    png_infop info = png_create_info_struct(png);
    Reader reader { bytes, size, 0, { } };
    // Everything setjmp's frame needs after a longjmp lives outside it or is volatile.
    std::vector<uint8_t> rows;
    std::vector<png_bytep> rowPointers;
    if (!info || setjmp(png_jmpbuf(png))) {
        why = reader.error[0] ? reader.error : "doesn't decode";
        png_destroy_read_struct(&png, info ? &info : nullptr, nullptr);
        tile = { };
        return false;
    }
    png_set_read_fn(png, &reader, readBytes);
    png_set_user_limits(png, kEmotePngMostSide, kEmotePngMostSide);
    png_set_chunk_malloc_max(png, 256 * 1024);
    png_read_info(png, info);
    png_uint_32 width = png_get_image_width(png, info);
    png_uint_32 height = png_get_image_height(png, info);
    int depth = png_get_bit_depth(png, info);
    int type = png_get_color_type(png, info);
    if (depth == 16)
        png_set_strip_16(png);
    if (type == PNG_COLOR_TYPE_PALETTE)
        png_set_palette_to_rgb(png);
    if (type == PNG_COLOR_TYPE_GRAY && depth < 8)
        png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS))
        png_set_tRNS_to_alpha(png);
    if (type == PNG_COLOR_TYPE_GRAY || type == PNG_COLOR_TYPE_GRAY_ALPHA)
        png_set_gray_to_rgb(png);
    if (!(type & PNG_COLOR_MASK_ALPHA))
        png_set_filler(png, 0xff, PNG_FILLER_AFTER);
    png_set_interlace_handling(png);
    png_read_update_info(png, info);
    if (png_get_rowbytes(png, info) != width * 4)
        png_error(png, "unexpected row size");
    rows.resize(static_cast<size_t>(width) * height * 4);
    rowPointers.resize(height);
    for (png_uint_32 y = 0; y < height; ++y)
        rowPointers[y] = rows.data() + static_cast<size_t>(y) * width * 4;
    png_read_image(png, rowPointers.data());
    png_read_end(png, nullptr);
    png_destroy_read_struct(&png, &info, nullptr);

    tile.width = static_cast<int>(width);
    tile.height = static_cast<int>(height);
    tile.pixels.resize(static_cast<size_t>(width) * height);
    for (size_t i = 0; i < tile.pixels.size(); ++i) {
        const uint8_t* p = rows.data() + i * 4;
        uint32_t a = p[3];
        uint32_t r = (p[0] * a + 127) / 255;
        uint32_t g = (p[1] * a + 127) / 255;
        uint32_t b = (p[2] * a + 127) / 255;
        tile.pixels[i] = a << 24 | r << 16 | g << 8 | b;
    }
    return true;
}

} // namespace TwitchTV
