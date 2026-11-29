/**
 * @file png_writer.hpp
 * @brief Encodes RGBA8 pixels as a PNG, and writes buffers to files.
 *
 * The PNG encoding itself is libs/stb_image_write.h, which has no deflate of its
 * own here. zlib (already installed with the portlibs, linked with -lz) supplies
 * the compression through the STBIW_ZLIB_COMPRESS hook.
 */
#pragma once

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include <zlib.h>

/**
 * @brief Adapts zlib's compress2 to the signature stb_image_write expects.
 * @param quality stb's compression level, which is already zlib's own 0-9 scale.
 * @return A malloc'd buffer (stb frees it) with its size in out_len, or nullptr on failure.
 */
inline unsigned char* zlibCompressForStb(unsigned char* data, int data_len, int* out_len, int quality) {
    uLongf dest_len = compressBound(static_cast<uLong>(data_len));
    auto* dest = static_cast<unsigned char*>(malloc(dest_len));
    if (dest == nullptr) {
        return nullptr;
    }
    if (compress2(dest, &dest_len, data, static_cast<uLong>(data_len), quality) != Z_OK) {
        free(dest);
        return nullptr;
    }
    *out_len = static_cast<int>(dest_len);
    return dest;
}

// Use zlib's crc32 for the PNG chunk checksums instead of stb's own table.
#define STBIW_CRC32(buffer, len) crc32(0L, reinterpret_cast<const Bytef*>(buffer), static_cast<uInt>(len))
#define STBIW_ZLIB_COMPRESS zlibCompressForStb
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

/**
 * @brief Encodes top-down RGBA8 pixels as a PNG file in memory, keeping the alpha channel.
 * @param rgba width * height * 4 bytes.
 * @return The PNG file bytes, or an empty vector on failure.
 */
inline std::vector<unsigned char> encodePng(const unsigned char* rgba, int width, int height) {
    constexpr int cChannels = 4;
    std::vector<unsigned char> png;
    // stb's write callback, which appends the bytes it is handed to the vector. A lambda
    // without captures converts to the plain function pointer stb wants.
    const auto append_to_vector = [](void* context, void* data, int size) {
        auto* out = static_cast<std::vector<unsigned char>*>(context);
        const auto* bytes = static_cast<const unsigned char*>(data);
        out->insert(out->end(), bytes, bytes + size);
    };
    const int ok = stbi_write_png_to_func(append_to_vector, &png, width, height, cChannels, rgba, width * cChannels);
    if (!ok) {
        png.clear();
    }
    return png;
}

/**
 * @brief Writes an already assembled buffer to path.
 * @return true if every byte was written and the file closed cleanly.
 */
inline bool writeBufferToFile(const char* path, const unsigned char* data, size_t size) {
    FILE* file = fopen(path, "wb");
    if (file == nullptr) {
        return false;
    }
    const bool wroteAll = fwrite(data, 1, size, file) == size;
    // fclose can report a deferred write error, so its result counts too.
    const bool closed = fclose(file) == 0;
    return wroteAll && closed;
}
