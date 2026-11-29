// EmotePng.h's JPEG half over libjpeg's reader, from memory.

#include "EmotePng.h"

#include <cstdio>
#include <jpeglib.h>

#include <csetjmp>

namespace TwitchTV {

namespace {

struct Errors {
    jpeg_error_mgr manager;
    jmp_buf jump;
    // libjpeg's message, copied before the longjmp.
    char text[JMSG_LENGTH_MAX];
};

void onError(j_common_ptr info)
{
    auto* errors = reinterpret_cast<Errors*>(info->err);
    errors->manager.format_message(info, errors->text);
    longjmp(errors->jump, 1);
}

void onMessage(j_common_ptr, int) { }

} // namespace

bool decodeEmoteJpeg(const uint8_t* bytes, size_t size, EmoteTile& tile, std::string& why)
{
    tile = { };
    if (!bytes || size < 3 || bytes[0] != 0xff || bytes[1] != 0xd8 || bytes[2] != 0xff) {
        why = "not a JPEG";
        return false;
    }
    if (size > kEmotePngMostBytes) {
        why = "over 64 KB";
        return false;
    }
    jpeg_decompress_struct info { };
    Errors errors { };
    info.err = jpeg_std_error(&errors.manager);
    errors.manager.error_exit = onError;
    errors.manager.emit_message = onMessage;
    // Everything setjmp's frame needs after a longjmp lives outside it.
    std::vector<uint8_t> row;
    if (setjmp(errors.jump)) {
        why = errors.text[0] ? errors.text : "doesn't decode";
        jpeg_destroy_decompress(&info);
        tile = { };
        return false;
    }
    jpeg_create_decompress(&info);
    jpeg_mem_src(&info, const_cast<unsigned char*>(bytes), static_cast<unsigned long>(size));
    jpeg_read_header(&info, TRUE);
    if (info.image_width > static_cast<JDIMENSION>(kEmotePngMostSide) || info.image_height > static_cast<JDIMENSION>(kEmotePngMostSide)) {
        why = "over " + std::to_string(kEmotePngMostSide) + " px a side";
        jpeg_destroy_decompress(&info);
        return false;
    }
    if (info.jpeg_color_space == JCS_CMYK || info.jpeg_color_space == JCS_YCCK) {
        why = "a CMYK JPEG";
        jpeg_destroy_decompress(&info);
        return false;
    }
    info.out_color_space = JCS_RGB;
    jpeg_start_decompress(&info);
    if (info.output_components != 3) {
        why = "unexpected components";
        jpeg_destroy_decompress(&info);
        return false;
    }
    int width = static_cast<int>(info.output_width);
    int height = static_cast<int>(info.output_height);
    tile.pixels.resize(static_cast<size_t>(width) * height);
    row.resize(static_cast<size_t>(width) * 3);
    while (info.output_scanline < info.output_height) {
        size_t y = info.output_scanline;
        JSAMPROW rows[1] = { row.data() };
        jpeg_read_scanlines(&info, rows, 1);
        for (int x = 0; x < width; ++x) {
            const uint8_t* p = row.data() + x * 3;
            tile.pixels[y * width + x] = 0xffu << 24 | uint32_t(p[0]) << 16 | uint32_t(p[1]) << 8 | p[2];
        }
    }
    jpeg_finish_decompress(&info);
    jpeg_destroy_decompress(&info);
    tile.width = width;
    tile.height = height;
    return true;
}

} // namespace TwitchTV
