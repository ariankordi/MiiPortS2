#include <cstdio>
#include <string>
#include <cstring>
#include <filesystem>
#include <set>
#include <vector>
namespace fs = std::filesystem;

#include <switch.h>

#include "mii_ext.h"
#include "convert_mii.h"
#include "mii_qr.hpp"
#include "errors.h"
#include "mii_image.h"
#include "png_writer.hpp"
#include "TegraBlockLinear/TegraBlockLinear.hpp"

void errorCodeNotify(Result res) {
    std::stringstream ss;
    ss << "Error: 0x" << std::hex << res;
    brls::Application::notify(ss.str());
}

void errorNotify(Result res, std::string success_message = "Imported!") {
    switch(res) {
        case 0: {
            brls::Application::notify(success_message);
            break;
        }
        case 0xa7e: {
            brls::Application::notify("Mii database is full");
            break;
        }
        // bad storedata format
        case 0xda7e:
        // bad nfif format
        case 0xe07e: {
            brls::Application::notify("Improper file format");
            break;
        }
        // debug only
        case 0x1987e: {
            brls::Application::notify("Must enable DB testing mode");
            break;
        }
        case SHOWING_POPUP: {
            break;
        }
        case UNSUPPORTED_EXT: {
            brls::Application::notify("File extension not recognized");
            break;
        }
        case NO_QR: {
            brls::Application::notify("No QR code found");
            break;
        }
        case QR_DECODE_FAIL: {
            brls::Application::notify("QR decoding failed");
            break;
        }
        case UNSUPPORTED_FIRMWARE: {
            brls::Application::notify("Mii QR codes need\nfirmware 23.0.0 or later");
            break;
        }
        case JPEG_DECODE_FAIL: {
            brls::Application::notify("Jpeg decoding failed");
            break;
        }
        case FILE_WRITE_FAIL: {
            brls::Application::notify("Could not write file");
            break;
        }
        // What libnx's miiLa* functions return when the user backs out of the applet.
        case MAKERESULT(Module_Libnx, LibnxError_LibAppletBadExit): {
            brls::Application::notify("Cancelled");
            break;
        }
        case APPLET_UNAVAILABLE: {
            brls::Application::notify("Mii applet needs title takeover\n(launch via a game, hold R)");
            break;
        }
        default: {
            errorCodeNotify(res);
            break;
        }
    }
}

template <typename T>
bool readFromFile(const char *path, T *out) {
    size_t size_read;
    FILE* file = fopen(path, "r");
    if(file == nullptr) {
        printf("File open error: %d\n", errno);
        return false;
    } 

    size_read = fread(out, 1, sizeof(T), file);
    if (size_read != sizeof(T)) return false;

    fclose(file);
    return true;
}
template <typename T>
bool writeToFile(const char *path, T *out) {
    size_t size_written;
    FILE* file = fopen(path, "w");
    if(file == nullptr) {
        printf("File open error: %d\n", errno);
        return false;
    }

    size_written = fwrite(out, 1, sizeof(T), file);
    if (size_written != sizeof(T)) return false;

    fclose(file);
    return true;
}

template <typename T>
std::string getHexStr(T *data) {
    std::stringstream ss;
    ss << std::uppercase << std::hex;
    for(u64 i = 0; i<sizeof(T); i++) {
        ss << std::setw(2) << std::setfill('0') << (u32)((u8*)data)[i];
    }
    return ss.str();
}

void stringToLower(std::string *str) {
    std::transform(str->begin(), str->end(), str->begin(),
        [](unsigned char c){ return std::tolower(c); });
}

int strToCreateId(const std::string& hex, MiiCreateId *id) {
    for (unsigned int i = 0; i < sizeof(MiiCreateId); i++) {
        const char* byteStr = hex.substr(i*2, 2).c_str();
        char* end = nullptr;
        u8 byte = (u8) strtol(byteStr, &end, 16);
        if (byteStr == end) return false;
        id->uuid.uuid[i] = byte;
    }
    return true;
}

Result addOrReplaceStoreData(const storeData *input) {
    MiiDatabase DbService;
    Result res;
    res = miiOpenDatabase(&DbService, MiiSpecialKeyCode_Special);
    if(R_FAILED(res)) return res;
    res = miiDatabaseAddOrReplace(&DbService, input);
    miiDatabaseClose(&DbService);
    return res;
}

void showDupeCreateIDPopup(storeData *input){
    brls::Dialog* dialog = new brls::Dialog("A Mii with the same Mii ID already exists on your switch.");

    brls::GenericEvent::Callback repalceCallback = [dialog, input{*input}](brls::View* view) {
        Result res = addOrReplaceStoreData(&input);

        errorNotify(res);
        dialog->close();
    };
    brls::GenericEvent::Callback randomCallback = [dialog, input{*input}](brls::View* view) mutable {
        makeRandCreateId(&input.create_id);
        // changed data, so re-generate storedata hashes
        setStoreDataCrc16(&input);
        Result res = addOrReplaceStoreData(&input);

        errorNotify(res);
        dialog->close();
    };

    dialog->addButton("Replace", repalceCallback);
    dialog->addButton("Use Random Mii ID", randomCallback);

    dialog->setCancelable(true);

    dialog->open();
}

/// Adds the Mii. On a Mii ID clash, asks the user what to do, or just replaces if replace_duplicates is set (bulk imports).
Result addOrReplaceStoreDataWithPrompt(storeData *input, bool replace_duplicates = false) {
    MiiDatabase DbService;
    Result res;
    int idx;
    res = miiOpenDatabase(&DbService, MiiSpecialKeyCode_Special);
    if(R_FAILED(res)) return res;
    res = miiDatabaseFindIndex(&DbService, &input->create_id, true, &idx);
    if(R_FAILED(res)) return res;
    // duplicate create ID found
    if(idx != -1 && !replace_duplicates) {
        showDupeCreateIDPopup(input);
        res = SHOWING_POPUP;
    }
    else {
        res = miiDatabaseAddOrReplace(&DbService, input);
    }
    miiDatabaseClose(&DbService);
    return res;
}

Result exportNFIF(NFIF *out) {
    MiiDatabase DbService;
    Result res;
    res = miiOpenDatabase(&DbService, MiiSpecialKeyCode_Special);
    if(R_FAILED(res)) return res;
    res = miiDatabaseExport(&DbService, out);
    miiDatabaseClose(&DbService);
    return res;
}

Result importNFIF(NFIF *input) {
    MiiDatabase DbService;
    Result res;
    res = miiOpenDatabase(&DbService, MiiSpecialKeyCode_Special);
    if(R_FAILED(res)) return res;
    res = miiDatabaseImport(&DbService, input);
    miiDatabaseClose(&DbService);
    return res;
}

Result getCharInfos(charInfo *out_array, int size, int *out_size) {
    MiiDatabase DbService;
    Result res;
    res = miiOpenDatabase(&DbService, MiiSpecialKeyCode_Special);
    if(R_FAILED(res)) return res;
    res = miiDatabaseGet1(&DbService, MiiSourceFlag_Database, (MiiCharInfo*)out_array, size, out_size);
    miiDatabaseClose(&DbService);
    return res;
}

Result miiDbExportToFile(const char* file_path) {
    NFIF Db;
    Result res = exportNFIF(&Db);
    if(R_FAILED(res)) return res;
    writeToFile(file_path, &Db);    
    return 0;
}

Result miiDbImportFromFile(const char* file_path) {
    NFIF Db;
    readFromFile(file_path, &Db);
    return importNFIF(&Db);
}

Result miiDbAddOrReplaceStoreDataFromFile(const char* file_path, bool replace_duplicates = false) {
    storeData in_data;
    readFromFile(file_path, &in_data);
    // run this to regenerate checksums
    setStoreDataCrc16(&in_data);
    return addOrReplaceStoreDataWithPrompt(&in_data, replace_duplicates);
}

Result miiDbAddOrReplaceCoreDataFromFile(const char* file_path, bool replace_duplicates = false) {
    coreData in_data;
    storeData new_data;
    MiiCreateId id;

    readFromFile(file_path, &in_data);
    
    // get createID from file name, or use a random one
    std::string filename = fs::path(file_path).filename().string();
    if(!strToCreateId(filename, &id)) {
        printf("using random ID\n");
        makeRandCreateId(&id);
    }

    printf("Create ID: ");
    for(u64 i = 0; i<sizeof(MiiCreateId); i++) {
        printf("%02X", id.uuid.uuid[i]);
    }
    printf("\n");
    
    coreDataToStoreData(&in_data, &id, &new_data);
    return addOrReplaceStoreDataWithPrompt(&new_data, replace_duplicates);
}

Result miiDbAddOrReplaceCharInfoFromFile(const char* file_path, bool replace_duplicates = false) {
    charInfo in_data;
    coreData intermediate;
    storeData new_data;
    MiiCreateId id;

    readFromFile(file_path, &in_data);

    charInfoToCoreData(&in_data, &intermediate, &id);
    coreDataToStoreData(&intermediate, &id, &new_data);

    return addOrReplaceStoreDataWithPrompt(&new_data, replace_duplicates);
}

std::string nicknameToUtf8(const char16_t* nickname);

/// Where Mii files are imported from and exported to.
const fs::path cMiiFilesPath = "/MiiPort/miis";

/// Added to the file name of QR images saved by this app, so they are recognizable among imported files.
constexpr const char* cQrFileSuffix = "_MiiPort_QR.jpg";

/// Saves the QR code as a JPEG in cMiiFilesPath, named "<file_stem>_MiiPort_QR.jpg", and reports the result.
void saveQrJpegWithNotify(const u32* rgba, int width, const std::string& file_stem) {
    std::error_code ec;
    fs::create_directories(cMiiFilesPath, ec);
    const fs::path path = cMiiFilesPath / (file_stem + cQrFileSuffix);
    const std::vector<u8> jpeg = encodeQrJpeg(rgba, width);
    const bool saved = !jpeg.empty() && writeBufferToFile(path.c_str(), jpeg.data(), jpeg.size());
    errorNotify(saved ? 0 : FILE_WRITE_FAIL, "Saved " + path.filename().string());
}

/**
 * @brief An image that can take focus, so actions registered on it show in the hint bar.
 * borealis only lists hints for the focused view and its parents, and a plain Image
 * is never focused. Like FocusHeader in main.cpp, it skips the highlight animation.
 */
class FocusImage : public brls::Image {
    public:
        brls::View* getDefaultFocus() override {
            return this;
        }

        // Same as View::onFocusGained minus the highlight animation.
        void onFocusGained() override {
            this->focused = true;
            this->focusEvent.fire(this);
            if (this->hasParent())
                this->getParent()->onChildFocusGained(this);
        }
};

/// Shows the Mii's QR code, with A to save it as JPEG. file_stem names the saved file.
Result showQrPopup(const storeData* data, std::string name, std::string file_stem) {
    int qr_width = 0;
    std::unique_ptr<u32[]> qr_unique;
    Result res = generateMiiQr(data, 8, &qr_width, qr_unique);
    if(R_FAILED(res)) {
        return res;
    }
    // Shared so the save action can keep the pixels after this function returns.
    const std::shared_ptr<u32[]> qr_RGBA = std::move(qr_unique);
    FocusImage* qr_image = new FocusImage;
    qr_image->setScaleType(brls::ImageScaleType::NO_RESIZE);
    qr_image->setImageRGBA((u8*)qr_RGBA.get(), qr_width, qr_width);
    qr_image->registerAction("Save as JPEG", brls::Key::A, [qr_RGBA, qr_width, file_stem{std::move(file_stem)}] {
        saveQrJpegWithNotify(qr_RGBA.get(), qr_width, file_stem);
        return true;
    });
    brls::AppletFrame* frame = new brls::AppletFrame(0,0);
    frame->setContentView(qr_image);
    brls::PopupFrame::open("QR Code", frame, "", name);
    return 0;
}

Result importMiiQr(const char* path) {
    storeData mii;
    Result res;
    res = parseMiiQr(path, &mii);
    if(R_FAILED(res)) {
        return res;
    }
    return addOrReplaceStoreData(&mii);
}

/// Imports one file by extension. replace_duplicates skips the Mii ID clash prompt (see addOrReplaceStoreDataWithPrompt).
Result importMiiFile(fs::path file_path, bool replace_duplicates = false) {
    std::string ext = file_path.extension().string();
    stringToLower(&ext);
    Result res = 0;
    
    if(ext == ".charinfo" || ext == ".bin") {
        res = miiDbAddOrReplaceCharInfoFromFile(file_path.c_str(), replace_duplicates);
    }
    else if(ext == ".nfif" || ext == ".dat") {
        res = miiDbImportFromFile(file_path.c_str());
    }
    else if(ext == ".coredata") {
        res = miiDbAddOrReplaceCoreDataFromFile(file_path.c_str(), replace_duplicates);
    }
    else if(ext == ".storedata") {
        res = miiDbAddOrReplaceStoreDataFromFile(file_path.c_str(), replace_duplicates);
    }
    else if(ext == ".jpg" || ext == ".jpeg") {
        res = importMiiQr(file_path.c_str());
    }
    else {
        return UNSUPPORTED_EXT;
    }
    return res;
}

/**
 * @brief Imports every file in paths that has a supported extension, replacing Miis with a clashing Mii ID.
 * Replacing (instead of prompting) is what makes this usable in bulk, and makes export-then-import a round trip.
 * Stops early if the Mii database is full, since the rest would fail the same way.
 */
constexpr Result cDbFullResult = 0xa7e; ///< Same code errorNotify reports as "Mii database is full".
void importAllMiiFiles(const std::vector<fs::path>& paths) {
    int imported = 0;
    int failed = 0;
    int skipped = 0;
    Result last_error = 0;
    for(const fs::path& path : paths) {
        const Result res = importMiiFile(path, true);
        if(res == UNSUPPORTED_EXT) {
            skipped++;
        }
        else if(R_FAILED(res)) {
            failed++;
            last_error = res;
            if(res == cDbFullResult) break;
        }
        else {
            imported++;
        }
    }
    if(failed == 0) {
        std::stringstream ss;
        ss << "Imported " << imported << " file(s)";
        if(skipped > 0) ss << ", skipped " << skipped;
        brls::Application::notify(ss.str());
    }
    else {
        std::stringstream ss;
        ss << "Imported " << imported << ", failed " << failed;
        brls::Application::notify(ss.str());
        // The last failure's reason, so "failed" is not a dead end.
        errorNotify(last_error);
    }
}

/// Where a Mii's charinfo is exported: "<name>.charinfo", or "<Mii ID>.charinfo" if the name has non-ASCII characters (poorly supported in paths).
fs::path getCharInfoExportPath(const charInfo& mii) {
    const std::u16string utf16_name = mii.nickname;
    const std::string utf8_name = nicknameToUtf8(mii.nickname);
    // Compare lengths to check for special characters.
    if(utf8_name.empty() || utf16_name.length() != utf8_name.length()) {
        return cMiiFilesPath / (getHexStr(&mii.create_id) + ".charinfo");
    }
    // The nickname can come from an imported file, so it must not be able to leave
    // cMiiFilesPath (e.g. "../x" or "a/b"). Same allowed set as getMiiImageFileName;
    // since '.' and '/' are replaced, no component can be "." or "..".
    std::string safe_name = utf8_name;
    for(char& c : safe_name) {
        if(!std::isalnum(static_cast<unsigned char>(c)) && c != ' ' && c != '-' && c != '_') {
            c = '_';
        }
    }
    return cMiiFilesPath / (safe_name + ".charinfo");
}

/**
 * @brief Writes every Mii as a charinfo file into cMiiFilesPath.
 * Miis whose names collide (or are unusable as file names) get their Mii ID as the file name,
 * so that no Mii silently overwrites another within the batch.
 * @return How many files were written. Failures are counted in out_failed.
 */
int exportAllCharInfos(const charInfo* miis, int count, int* out_failed) {
    std::error_code ec;
    fs::create_directories(cMiiFilesPath, ec);
    std::set<fs::path> used_paths;
    int written = 0;
    *out_failed = 0;
    for(int i = 0; i < count; i++) {
        fs::path path = getCharInfoExportPath(miis[i]);
        if(!used_paths.insert(path).second) {
            path = cMiiFilesPath / (getHexStr(&miis[i].create_id) + ".charinfo");
            used_paths.insert(path);
        }
        charInfo mii = miis[i];
        if(writeToFile(path.c_str(), &mii)) written++;
        else (*out_failed)++;
    }
    return written;
}

// ---------------------------------------------------------------------------
// Mii image mode: the MiiEdit applet renders images into the Mii image DB
// ("miiimg"), and these helpers read them back and save them as PNG.
// ---------------------------------------------------------------------------

/// One image from the Mii image database, held as linear RGBA8 pixels in memory.
struct MiiImage {
    MiiImageAttribute attr{};          ///< Which Mii, expression and pose this is.
    std::shared_ptr<u8[]> pixel_data;  ///< cMiiImageSize bytes of top-down RGBA8; shared so UI lambdas can capture it cheaply.

    /// The raw top-down RGBA8 pixels, for display and PNG encoding.
    const u8* pixels() const { return pixel_data.get(); }
};

/// Where saved images go.
const fs::path cMiiImageExportPath = "/MiiPort/images";

/// Opens a private miiimg session and loads the DB header. Close it with miiImageDbClose.
Result openMiiImageDb(Service* srv) {
    Result res = miiImageDbOpen(srv);
    if(R_FAILED(res)) return res;
    u8 db_result = 0;
    res = miiImageDbInitialize(srv, &db_result);
    // Reload so images the applet added in its own process are visible here.
    if(R_SUCCEEDED(res)) res = miiImageDbReload(srv);
    if(R_FAILED(res)) miiImageDbClose(srv);
    return res;
}

/// Reads the image at index. out is only written on success.
Result loadMiiImageAt(Service* srv, s32 index, MiiImage* out) {
    MiiImage image;
    Result res = miiImageDbGetAttribute(srv, index, &image.attr);
    if(R_FAILED(res)) return res;

    // The service returns the block-linear texture as stored, so it lands in a
    // temporary buffer and is deswizzled into the final buffer.
    std::unique_ptr<u8[]> swizzled(new u8[cMiiImageSize]);
    res = miiImageDbLoadImage(srv, &image.attr.id, swizzled.get());
    if(R_FAILED(res)) return res;

    image.pixel_data.reset(new u8[cMiiImageSize]);
    // One RGBA8 pixel per "block", since the format is uncompressed.
    const int block_height = TegraBlockLinear::blockHeightFromSurfaceHeight(cMiiImageHeight);
    TegraBlockLinear::deswizzle(swizzled.get(), 0, cMiiImageWidth, cMiiImageHeight,
        cMiiImageBytesPerPixel, block_height, cMiiImageOunceGob,
        image.pixel_data.get(), 0);

    *out = std::move(image);
    return 0;
}

/// Reads every image in the DB. out_images is only replaced on success.
Result loadAllMiiImages(std::vector<MiiImage>* out_images) {
    Service srv;
    Result res = openMiiImageDb(&srv);
    if(R_FAILED(res)) return res;

    s32 count = 0;
    res = miiImageDbGetCount(&srv, &count);
    std::vector<MiiImage> images;
    for(s32 i = 0; R_SUCCEEDED(res) && i < std::min(count, cMiiImageMaxCount); i++) {
        MiiImage image;
        res = loadMiiImageAt(&srv, i, &image);
        if(R_SUCCEEDED(res)) images.push_back(std::move(image));
    }
    miiImageDbClose(&srv);

    if(R_SUCCEEDED(res)) *out_images = std::move(images);
    return res;
}

/**
 * @brief Collects IDs of the images already in the DB, to pass as the applet's ValidUuidArray.
 * When the DB is full, the applet may evict any image not in that array, and the array holds
 * at most cMiiLaMaxValidUuids entries. So with 9 images, the 9th is still unprotected.
 */
constexpr s32 cMiiLaMaxValidUuids = 8; ///< Limit documented by miiLaAppendMiiImage.
Result getExistingMiiImageIds(Uuid* out_ids, s32* out_count) {
    Service srv;
    Result res = openMiiImageDb(&srv);
    if(R_FAILED(res)) return res;

    s32 count = 0;
    res = miiImageDbGetCount(&srv, &count);
    s32 written = 0;
    for(s32 i = 0; R_SUCCEEDED(res) && i < std::min(count, cMiiLaMaxValidUuids); i++) {
        MiiImageAttribute attr{};
        res = miiImageDbGetAttribute(&srv, i, &attr);
        if(R_SUCCEEDED(res)) out_ids[written++] = attr.id;
    }
    miiImageDbClose(&srv);

    *out_count = written;
    return res;
}

/// Launches MiiEdit in AppendMiiImage mode, then reads back the image it created.
Result createMiiImage(MiiImage* out) {
    // Same restriction as "Show Mii applet": the applet does not launch from applet mode.
    const AppletType applet_type = appletGetAppletType();
    if(applet_type != AppletType_Application && applet_type != AppletType_SystemApplication) {
        return APPLET_UNAVAILABLE;
    }

    Uuid valid_ids[cMiiLaMaxValidUuids] = {};
    s32 valid_count = 0;
    Result res = getExistingMiiImageIds(valid_ids, &valid_count);
    if(R_FAILED(res)) return res;

    s32 index = -1;
    res = miiLaAppendMiiImage(MiiSpecialKeyCode_Special, valid_ids, valid_count, &index);
    if(R_FAILED(res)) return res;

    Service srv;
    res = openMiiImageDb(&srv);
    if(R_FAILED(res)) return res;
    res = loadMiiImageAt(&srv, index, out);
    miiImageDbClose(&srv);
    return res;
}

/// Converts a null-terminated UTF-16 nickname to UTF-8.
std::string nicknameToUtf8(const char16_t* nickname) {
    return std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t>{}.to_bytes(nickname);
}

/**
 * @brief Builds a file name like "<nickname>_<first 8 hex of uuid>.png".
 * The uuid part is there because one Mii can have several images. Non-ASCII
 * nicknames fall back to the full uuid, matching the charinfo export rule.
 * Characters that are unsafe in paths are replaced with '_'.
 */
std::string getMiiImageFileName(const MiiImage& image) {
    constexpr size_t cShortIdLength = 8;
    const std::u16string utf16_name = image.attr.nickname;
    const std::string utf8_name = nicknameToUtf8(image.attr.nickname);
    const std::string id_hex = getHexStr(&image.attr.id);

    // Equal lengths means every character was ASCII.
    if(utf8_name.empty() || utf16_name.length() != utf8_name.length()) {
        return id_hex + ".png";
    }
    std::string safe_name = utf8_name;
    for(char& c : safe_name) {
        if(!std::isalnum(static_cast<unsigned char>(c)) && c != ' ' && c != '-' && c != '_') {
            c = '_';
        }
    }
    return safe_name + "_" + id_hex.substr(0, cShortIdLength) + ".png";
}

/// Writes the image as a PNG under cMiiImageExportPath. out_path receives the file written.
Result saveMiiImagePng(const MiiImage& image, fs::path* out_path) {
    std::error_code ec;
    fs::create_directories(cMiiImageExportPath, ec);
    const fs::path path = cMiiImageExportPath / getMiiImageFileName(image);
    const std::vector<u8> png = encodePng(image.pixels(), cMiiImageWidth, cMiiImageHeight);
    if(png.empty()) {
        return FILE_WRITE_FAIL;
    }
    if(!writeBufferToFile(path.c_str(), png.data(), png.size())) {
        return FILE_WRITE_FAIL;
    }
    if(out_path) *out_path = path;
    return 0;
}

/// Saves the image and reports the result as a notification.
void saveMiiImagePngWithNotify(const MiiImage& image) {
    fs::path path;
    Result res = saveMiiImagePng(image, &path);
    errorNotify(res, "Saved " + path.filename().string());
}

/// Saves every image in the list and reports how many succeeded.
void saveAllMiiImagesWithNotify(const std::vector<MiiImage>& images) {
    int saved = 0;
    for(const MiiImage& image : images) {
        if(R_SUCCEEDED(saveMiiImagePng(image, nullptr))) saved++;
    }
    std::stringstream ss;
    ss << "Saved " << saved << " of " << images.size() << " image(s)";
    brls::Application::notify(ss.str());
}

/// Shows the image in a popup, with A to save it as PNG.
void showMiiImagePopup(const MiiImage& image) {
    FocusImage* preview = new FocusImage;
    // FIT, because the Switch 2 image (512x512) is taller than the popup's content area.
    preview->setScaleType(brls::ImageScaleType::FIT);
    // borealis uploads the pixels to a texture immediately, so the buffer need not outlive this.
    preview->setImageRGBA(image.pixels(), cMiiImageWidth, cMiiImageHeight);
    // The lambda keeps its own reference to the shared pixel buffer.
    preview->registerAction("Save as PNG", brls::Key::A, [image] {
        saveMiiImagePngWithNotify(image);
        return true;
    });
    brls::AppletFrame* frame = new brls::AppletFrame(0, 0);
    frame->setContentView(preview);
    brls::PopupFrame::open("Mii image", frame, "", nicknameToUtf8(image.attr.nickname));
}
