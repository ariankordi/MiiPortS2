/**
 * @file bmp_writer.hpp
 * @brief 32-bit RGBA BMP header writer.
 *
 * Derived from WriteBmpHeader in rl-mii-renderer (Arian Kordi),
 * src/utilities/RlImageCodec.cpp at commit 216aed2,
 * git@gitea.com:ariankordi/rl-mii-renderer.git
 * Changes from upstream: std::span<unsigned char> destination became
 * (unsigned char* destination, size_t destinationSize), because this project
 * builds as C++17. The function was renamed to writeBmpHeader and made inline.
 * The header template and field offsets are unchanged.
 *
 * As upstream intends, callers allocate cBmpHeaderSize + pixel bytes, write the
 * header at the front, and fill the tail with top-down RGBA8 pixels directly,
 * so no second copy is needed.
 */
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <cstring>

/// 14-byte BITMAPFILEHEADER + 56-byte BITMAPV3INFOHEADER. V3 rather than V1 because it
/// carries explicit RGBA channel masks, which is what makes the alpha channel survive.
constexpr size_t cBmpHeaderSize = 70;

/// Every pixel is 4 bytes, RGBA8.
constexpr int cBmpBytesPerPixel = 4;

/**
 * @brief Writes a BMP header for top-down RGBA8 pixels of this size into destination.
 * @return Bytes written (cBmpHeaderSize), or zero if destination is too small.
 */
inline size_t writeBmpHeader(int width, int height, unsigned char* destination, size_t destinationSize) {
    if (destination == nullptr || destinationSize < cBmpHeaderSize) {
        return 0;
    }

    /* BMP file header + BITMAPV3INFOHEADER template.
     * - RGBA masks size = 16 (pushes bfOffBits = 70).
     * - biBitCount = 32, biPlanes = 1, biCompression = 3 (BI_BITFIELDS).
     * - bi(X/Y)PelsPerMeter = 2835 (~72 DPI).
     * - Masks select RGBA (not BGRA) with transparency. */
    constexpr std::array<unsigned char, cBmpHeaderSize> cHeaderTemplate = {
        66, 77, 0, 0, 0, 0, 0, 0, 0, 0, 70, 0, 0, 0, 56, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 1, 0, 32, 0, 3, 0, 0, 0, 0, 0, 0, 0, 19, 11, 0, 0, 19, 11, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 255, 0, 0, 0, 0, 255, 0, 0, 0, 0, 255, 0, 0, 0, 0, 255};

    std::copy_n(cHeaderTemplate.begin(), cBmpHeaderSize, destination);

    const auto pixelSize = static_cast<unsigned int>(width) * static_cast<unsigned int>(height) * cBmpBytesPerPixel;
    const auto fileSize = static_cast<unsigned int>(cBmpHeaderSize) + pixelSize;
    // Negative biHeight means top-down rows.
    const int biHeight = -height;

    // Unaligned multi-byte fields: memcpy into the byte buffer rather than a pointer cast.
    memcpy(&destination[2], &fileSize, sizeof(fileSize));    // bfSize
    memcpy(&destination[18], &width, sizeof(width));         // biWidth
    memcpy(&destination[22], &biHeight, sizeof(biHeight));   // biHeight
    memcpy(&destination[34], &pixelSize, sizeof(pixelSize)); // biSizeImage

    return cBmpHeaderSize;
}

/**
 * @brief Writes an already assembled file (header + pixels) to path.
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
