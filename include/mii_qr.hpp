#include "quirc.h"
#include "turbojpeg.h"
#include <switch/types.h>
#include "errors.h"
#include "mii_ext.h"
#include "QR-Code-generator/QrCode.cpp"
#include "scope_guard/scope_guard.hpp"

#include <cstdio>
#include <cstring>
#include <iostream>
#include <fstream>
#include <cctype>
#include <iomanip>
#include <sys/stat.h>

/// QR payload lengths that can be unwrapped. 3DS and Wii U codes carry the 112-byte classic block only.
const size_t CLASSIC_QR_PAYLOAD_SIZE = 0x70;

/// Unwraps a scanned QR payload into a StoreData using the Mii service.
/// Classic 112-byte payloads are zero-padded because the service requires exactly 0x90 bytes
/// and only reads the extension when its format byte is set.
Result unwrapMiiQrPayload(const u8* payload, size_t payload_size, storeData* out) {
    if(payload_size != CLASSIC_QR_PAYLOAD_SIZE && payload_size != WRAPPED_STORE_DATA_SIZE) {
        return QR_DECODE_FAIL;
    }
    if(!miiQrCommandsSupported()) {
        return UNSUPPORTED_FIRMWARE;
    }
    u8 wrapped[WRAPPED_STORE_DATA_SIZE] = {0};
    memcpy(wrapped, payload, payload_size);

    MiiDatabase db;
    Result res = miiOpenDatabase(&db, MiiSpecialKeyCode_Special);
    if(R_FAILED(res)) return res;
    res = miiDatabaseUnwrapStoreData(&db, &wrapped, out);
    miiDatabaseClose(&db);
    return res;
}

Result parseMiiQr(const char* path, storeData* out_mii) {
    struct quirc *qr;
    int w, h, subsamp, colorspace, err = 0;

    struct stat st;
    stat(path, &st);
    size_t jpg_size = st.st_size;
    std::unique_ptr<u8[]> jpg_data(new u8[jpg_size]);

    FILE* jpg_file = fopen(path, "r");
    fread(jpg_data.get(), 1, jpg_size, jpg_file);
    fclose(jpg_file);

    tjhandle handle = tjInitDecompress();
    if(handle == nullptr) {
        printf("tjInitDecompress failed\n");
        return JPEG_DECODE_FAIL;
    }
    const auto tj_init_guard = sg::make_scope_guard([handle]() { tjDestroy(handle); });

    err = tjDecompressHeader3(handle, jpg_data.get(), jpg_size, &w, &h, &subsamp, &colorspace);
    if(err != 0) {
        printf("tjDecompressHeader3 error\n");
        return JPEG_DECODE_FAIL;
    }

    qr = quirc_new();
    const auto quirc_new_guard = sg::make_scope_guard([qr]() { quirc_destroy(qr); });
    if (!qr) {
        printf("Failed to allocate memory for QR\n");
        return QR_DECODE_FAIL;
    }
    if (quirc_resize(qr, w, h) < 0) {
        printf("Failed to allocate memory for QR resize\n");
        return QR_DECODE_FAIL;
    }

    {
        int w, h;
        u8 *image = quirc_begin(qr, &w, &h);
        err = tjDecompress2(handle, jpg_data.get(), jpg_size, image, w, w, h, TJPF_GRAY, TJFLAG_ACCURATEDCT);
        quirc_end(qr);
        if(err != 0) {
            printf("tjDecompress2 error\n");
            return JPEG_DECODE_FAIL;
        }
    }

    if (quirc_count(qr) == 0) {
        return NO_QR;
    }
    else {
        struct quirc_code code;
        struct quirc_data data;
        quirc_decode_error_t err;

        quirc_extract(qr, 0, &code);

        err = quirc_decode(&code, &data);
        if (err != 0) {
            printf("QR decode failed: %s\n", quirc_strerror(err));
            return QR_DECODE_FAIL;
        }
        else {        
            Result res = unwrapMiiQrPayload(data.payload, data.payload_len, out_mii);
            if(R_FAILED(res)) {
                return res;
            }
        }
    }

    return 0;
}

/**
 * @brief Encodes a QR code image as a grayscale JPEG, which importMiiQr accepts again.
 * QR codes are black and white, so only one channel is kept (TJSAMP_GRAY). JPEG always
 * quantizes, so quality 100 is as close to uncompressed as it gets; the ringing around
 * module edges is far below what quirc tolerates.
 * @param rgba Square image of width*width pixels, as made by generateQrRGBA.
 * @return The JPEG file, or empty on failure.
 */
std::vector<u8> encodeQrJpeg(const u32* rgba, int width) {
    constexpr int cJpegQuality = 100;
    const size_t pixel_count = static_cast<size_t>(width) * width;
    // Black is 0xFF000000 and white 0xFFFFFFFF (little-endian RGBA), so any color byte is the gray level.
    std::vector<u8> gray(pixel_count);
    for(size_t i = 0; i < pixel_count; i++) {
        gray[i] = static_cast<u8>(rgba[i] & 0xFF);
    }

    tjhandle handle = tjInitCompress();
    if(!handle) {
        return {};
    }
    const auto handle_guard = sg::make_scope_guard([handle]() { tjDestroy(handle); });

    // TJFLAG_NOREALLOC makes turbojpeg write into our buffer, sized for the worst case.
    std::vector<u8> jpeg(tjBufSize(width, width, TJSAMP_GRAY));
    u8* jpeg_ptr = jpeg.data();
    unsigned long jpeg_size = jpeg.size();
    if(tjCompress2(handle, gray.data(), width, 0, width, TJPF_GRAY, &jpeg_ptr, &jpeg_size,
        TJSAMP_GRAY, cJpegQuality, TJFLAG_NOREALLOC | TJFLAG_ACCURATEDCT) != 0) {
        return {};
    }
    jpeg.resize(jpeg_size);
    return jpeg;
}

std::unique_ptr<u32[]> generateQrRGBA(u8 *data, size_t data_size, u32 scale, int* out_width) {
    using qrcodegen::QrCode;
    std::vector<u8> data_vec(data, data+data_size);
    const QrCode qr = QrCode::encodeBinary(data_vec, QrCode::Ecc::HIGH);
    int qr_size = qr.getSize();
    const int border = 2;
    int width = border*2 + qr_size;
    *out_width = width*scale;
    size_t arr_size = *out_width * *out_width;
    std::unique_ptr<u32[]> out_data(new u32[arr_size]);
    for (int x = 0; x < width; x++) {
        for (int y = 0; y < width; y++) {
            bool black_square = qr.getModule(x-border, y-border);
            for (u32 scale_x=0; scale_x<scale; scale_x++) {
                for (u32 scale_y=0; scale_y<scale; scale_y++) {
                    size_t pos = (y*scale+scale_y)*width*scale + (x*scale+scale_x);
                    if(pos < arr_size) {
                        if(black_square) {
                            // black
                            out_data[pos] = 0xFF000000;
                        }
                        else {
                            // white
                            out_data[pos] = 0xFFFFFFFF;
                        }
                    }
                    else {
                        printf("qr tried to write out of bounds\n");
                    }
                }
            }
        }
	}
    return out_data;
}

Result generateMiiQr(const storeData* in, u32 scale, int* out_width, std::unique_ptr<u32[]> &out) {
    if(!miiQrCommandsSupported()) {
        return UNSUPPORTED_FIRMWARE;
    }
    u8 wrapped[WRAPPED_STORE_DATA_SIZE];
    MiiDatabase db;
    Result ret = miiOpenDatabase(&db, MiiSpecialKeyCode_Special);
    if(R_FAILED(ret)) return ret;
    ret = miiDatabaseWrapStoreData(&db, in, &wrapped);
    miiDatabaseClose(&db);
    if(R_SUCCEEDED(ret)) {
        out = generateQrRGBA(wrapped, sizeof(wrapped), scale, out_width);
    }
    return ret;
}
