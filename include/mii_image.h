/**
 * @file mii_image.h
 * @brief Minimal client for the "miiimg" service (nn::mii::detail::IImageDatabaseService).
 *
 * The Mii image database holds up to 9 pre-rendered Mii pictures, which the MiiEdit
 * applet writes in AppendMiiImage mode. libnx has no wrapper for this service.
 *
 * Command IDs and the ImageAttribute wire layout come from switchbrew
 * (https://switchbrew.org/wiki/Shared_Database_services#miiimg). They were
 * cross-checked against the nn::mii::ImageDatabase client from 22.2.10
 * (the IImageDatabaseService proxy vtable, and ImageDatabase::GetAttribute's copy-out).
 * Image dimensions: 256x256 on Switch 1 (ImageDatabase::ImageWidth/ImageSize in 19.3.16), and
 * 512x512 on Switch 2 (the same constants in 22.2.10).
 *
 * Pixel layout: the service hands back the GPU texture as stored, which is block-linear
 * RGBA8, not linear. On Switch 2 that was confirmed from real exports, which decode cleanly
 * with the Ounce GOB layout and the standard block height (16). Switch 1 is assumed to be the
 * same with the Tegra X1 GOB layout, but that has not been checked against a real image.
 *
 * Why not libnx's own switch/services/miiimg.h: its miiimgInitialize sends
 * Initialize with enableFormat = 1 (verified by disassembling libounce's miiimg.o),
 * so a broken image database would be silently formatted. This read-only tool must
 * never do that, so it keeps its own session and sends enableFormat = 0.
 */
#pragma once
#include <switch.h>

#if defined(__SWITCH2__)
constexpr int cMiiImageWidth = 512;       ///< ImageDatabase::ImageWidth on Switch 2.
constexpr bool cMiiImageOunceGob = true;  ///< Switch 2 (Ounce) GOB-internal layout.
#else
constexpr int cMiiImageWidth = 256;       ///< ImageDatabase::ImageWidth on Switch 1.
constexpr bool cMiiImageOunceGob = false; ///< Tegra X1 GOB-internal layout.
#endif
constexpr int cMiiImageHeight = cMiiImageWidth; ///< ImageDatabase::ImageHeight.
constexpr int cMiiImageBytesPerPixel = 4;       ///< RGBA8.
/// Bytes per image, both as stored (block-linear) and once deswizzled (linear, top-down).
/// The two are equal because the width is a multiple of a GOB and the height a multiple of a block.
constexpr size_t cMiiImageSize = cMiiImageWidth * cMiiImageHeight * cMiiImageBytesPerPixel;
constexpr int cMiiImageMaxCount = 9; ///< ImageDatabase::MaxCount.

/// Wire layout of nn::mii::ImageAttribute as returned by GetAttribute (cmd 14).
typedef struct {
    Uuid id;                ///< Identifies the image; the key for LoadImage.
    MiiCreateId create_id;  ///< Create ID of the Mii the image was made from.
    u8 expression;          ///< nn::mii::Expression.
    u8 pose;                ///< nn::mii::ImagePoseType.
    u8 font_region;         ///< nn::mii::FontRegion of the nickname.
    u8 pad;                 ///< Padding before the char16_t nickname.
    char16_t nickname[11];  ///< Null terminated.
} MiiImageAttribute;
static_assert(sizeof(MiiImageAttribute) == 0x3A, "ImageAttribute wire size mismatch");

/// Command IDs of IImageDatabaseService that this client uses.
enum MiiImageCmd : u32 {
    MiiImageCmd_Initialize = 0,
    MiiImageCmd_Reload = 10,
    MiiImageCmd_GetCount = 11,
    MiiImageCmd_GetAttribute = 14,
    MiiImageCmd_LoadImage = 15,
};

/// Opens a private session to "miiimg" (separate from libnx's global one).
static inline Result miiImageDbOpen(Service* srv) {
    return smGetService(srv, "miiimg");
}

/// Closes a session opened with miiImageDbOpen.
static inline void miiImageDbClose(Service* srv) {
    serviceClose(srv);
}

/**
 * @brief Loads the database header.
 * enableFormat is always false: a broken database must be reported, never wiped
 * by this tool. The server then returns nn::mii::ResultBroken instead.
 * @param[out] out_db_result nn::mii::DatabaseResult.
 */
static inline Result miiImageDbInitialize(Service* srv, u8* out_db_result) {
    const u8 enable_format = 0;
    return serviceDispatchInOut(srv, MiiImageCmd_Initialize, enable_format, *out_db_result);
}

/// Re-reads the header so that images added by another process (the applet) are seen.
static inline Result miiImageDbReload(Service* srv) {
    return serviceDispatch(srv, MiiImageCmd_Reload);
}

/// Gets the number of valid images.
static inline Result miiImageDbGetCount(Service* srv, s32* out_count) {
    return serviceDispatchOut(srv, MiiImageCmd_GetCount, *out_count);
}

/// Gets the attribute of the image at index (0 <= index < count).
static inline Result miiImageDbGetAttribute(Service* srv, s32 index, MiiImageAttribute* out) {
    return serviceDispatchInOut(srv, MiiImageCmd_GetAttribute, index, *out);
}

/**
 * @brief Copies the image's pixels out.
 * @param[out] out_rgba Buffer of exactly cMiiImageSize bytes. Receives RGBA8 pixels, top-down rows.
 */
static inline Result miiImageDbLoadImage(Service* srv, const Uuid* id, void* out_rgba) {
    return serviceDispatchIn(srv, MiiImageCmd_LoadImage, *id,
        .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out },
        .buffers = { { out_rgba, cMiiImageSize } },
    );
}
