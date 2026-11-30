#include <cstdio>
#include <string>
#include <cstring>

#include <switch.h>
// needed to access scrollview private members in TopScrollList
// todo: don't do this. Investigate alternatives. Fork borealis? Maybe possible on newer version?
#define private protected
#include <borealis.hpp>
#undef private

#include "miiport.hpp"


const AppletType APPLET_TYPE = appletGetAppletType();

Result init() {
    Result res;
    res = setsysInitialize();
    if(R_FAILED(res)) return res;
    res = miiInitialize(MiiServiceType_System);
    if(R_FAILED(res)) return res;
    return 0;
}

void deinit() {
    miiExit();
    setsysExit();
}

// modify so that the list can be made unfocusable, useful if the list has no focusable children.
class FocusList : public brls::List {
    private:
        bool allowFocus = false;
    public:
        FocusList(bool focus) {
            allowFocus = focus;
        }
        void setAllowFocus(bool focus) {
            allowFocus = focus;
        }
        brls::View* getDefaultFocus() override {
            if(allowFocus) {
                return this->getContentView();
            }
            else {
                return nullptr;
            }
        }
};

// modify so that the view is scrolled so that focused item is at the top instead of the middle of the screen.
class TopScrollList : public brls::List {
    bool updateScrolling(bool animated) {
        // Don't scroll if layout hasn't been called yet
        if (!this->ready || !this->contentView)
            return false;

        float contentHeight = (float)this->contentView->getHeight();

        // Ensure content is laid out too
        if (contentHeight == 0)
            return false;

        brls::View* focusedView = brls::Application::getCurrentFocus();
        // Edited here so that the focused element is at the top of the view
        float newScroll = -(this->scrollY * contentHeight) - ((float)(focusedView->getY() - 15) - (float)this->getY());

        // Bottom boundary
        if ((float)this->y + newScroll + contentHeight < (float)this->bottomY)
            newScroll = (float)this->height - contentHeight;

        // Top boundary
        if (newScroll > 0.0f)
            newScroll = 0.0f;

        // Apply 0.0f -> 1.0f scale
        newScroll = abs(newScroll) / contentHeight;

        //Start animation
        this->startScrolling(animated, newScroll);

        return true;
    }

    // override so that my updateScrolling gets used
    void onChildFocusGained(brls::View* child) override {
        if (!this->ready)
            return;

        if (child != this->contentView)
            return;

        // Start scrolling
        updateScrolling(true);

        brls::View::onChildFocusGained(child);
    }
};

// modify brls::Header so that they can be focused, but don't highlight
class FocusHeader : public brls::Header {
    // make focusable
    brls::View* getDefaultFocus() override {
        return this;
    }
    public:
        FocusHeader(std::string label, bool separator = true, std::string sublabel = "") 
            : Header(label, separator, sublabel)
        {}

        // no highlight
        void onFocusGained() override {
            this->focused = true;

            this->focusEvent.fire(this);

            if (this->hasParent())
                this->getParent()->onChildFocusGained(this);
        }
};

/**
 * @brief (Re)builds the Mii image rows: removes every view from first_row onward, then
 * re-reads the image DB and adds one row per image, newest first.
 * borealis lists can only append, so a new image is shown by rebuilding these rows.
 * "Newest first" is reverse DB index order: the attribute has no timestamp, and the
 * applet appends new images at the end (an image replaced in place keeps its index).
 */
void populateMiiImageRows(brls::List* list, size_t first_row) {
    // Remove from the end so indices of the rows still to remove don't shift.
    for(size_t i = list->getViewsCount(); i > first_row; i--) {
        list->removeView(i - 1);
    }

    std::vector<MiiImage> images;
    Result res = loadAllMiiImages(&images);
    if(R_FAILED(res)) {
        std::stringstream ss;
        ss << "Could not read the Mii image database: 0x" << std::hex << res;
        list->addView(new brls::Label(brls::LabelStyle::REGULAR, ss.str(), true));
        return;
    }
    if(images.empty()) {
        list->addView(new brls::Label(brls::LabelStyle::REGULAR, "No Mii images yet.", true));
        return;
    }
    for(auto it = images.rbegin(); it != images.rend(); ++it) {
        const MiiImage& image = *it;
        std::stringstream sublabel;
        sublabel << "Expression " << (int)image.attr.expression << ", pose " << (int)image.attr.pose;
        brls::ListItem* imageItem = new brls::ListItem(nicknameToUtf8(image.attr.nickname), "", sublabel.str());
        imageItem->setThumbnailRGBA(image.pixels(), cMiiImageWidth, cMiiImageHeight);
        imageItem->getClickEvent()->subscribe([image](brls::View* view) {
            saveMiiImagePngWithNotify(image);
        });
        imageItem->updateActionHint(brls::Key::A, "Save as PNG");
        imageItem->registerAction("Preview", brls::Key::Y, [image] {
            showMiiImagePopup(image);
            return true;
        });
        list->addView(imageItem);
    }
}

const std::string TITLE = "MiiPort";

#ifdef __SWITCH2__
// Switch 2 screen size, handheld and docked alike.
constexpr int SWITCH2_WIDTH  = 1920;
constexpr int SWITCH2_HEIGHT = 1080;

/// Keeps the window at 1080p on Switch 2.
/// The switch-glfw portlib assumes handheld is 720p (Switch 1) and requests a
/// 1280x720 window whenever the operation mode changes. OunceVK ignores the
/// matching crop and presents the whole 1080p buffer, so the UI would shrink
/// into a corner. Undoing the request here makes borealis rescale (its
/// framebuffer callback derives the scale from the window width).
/// Approach found in NX-torrent-player's borealis patch (shodowlo/NX-torrent-player,
/// library/borealis/library/lib/platforms/glfw/glfw_video.cpp); reimplemented
/// here as a size callback so that borealis itself stays unmodified.
static void forceFullHdWindow(GLFWwindow* window, int width, int height) {
    if (width != SWITCH2_WIDTH || height != SWITCH2_HEIGHT)
        glfwSetWindowSize(window, SWITCH2_WIDTH, SWITCH2_HEIGHT);
}
#endif

int main(int argc, char* argv[]) {
    brls::Logger::setLogLevel(brls::LogLevel::INFO);

    brls::Style custom_style = brls::Style::horizon();
    custom_style.Sidebar.width = 280;
    custom_style.Sidebar.marginLeft = 55;
    custom_style.Header.height = 25;
    custom_style.Header.fontSize = 25;
    custom_style.Header.rectangleWidth = 9;
    custom_style.List.Item.height = 65;
    custom_style.List.Item.heightWithSubLabel = 74;
    custom_style.List.spacing = 45;

    if (R_FAILED(init()) || !brls::Application::init(TITLE, custom_style, brls::Theme::horizon()))
    {
        brls::Logger::error("Unable to init Borealis application");
        return EXIT_FAILURE;
    }

#ifdef __SWITCH2__
    // borealis keeps its window private, but GLFW exposes the current context.
    if (GLFWwindow* window = glfwGetCurrentContext()) {
        glfwSetWindowSizeCallback(window, forceFullHdWindow);
        forceFullHdWindow(window, 0, 0);
    }
#endif

    brls::TabFrame* rootFrame = new brls::TabFrame();
    rootFrame->setTitle(TITLE);
    rootFrame->setIcon(BOREALIS_ASSET("icon/MiiPort.png"));

    TopScrollList* aboutList = new TopScrollList();

    aboutList->addView(new FocusHeader("About", false));
    aboutList->addView(new brls::Label(brls::LabelStyle::REGULAR, 
    "A tool to import and export Miis in a variety of formats.\n"
    "Supports importing the NFIF, charinfo, coredata and storedata formats.\n"
    "Exports full DBs in NFIF and individual characters in charinfo.\n"
    "Can also import jpeg images of Mii QR codes and generate new QR codes.\n"
    "The Images tab has the Mii editor render a Mii image and saves it to \"sd:/MiiPort/images/\" as a PNG with transparency (256x256, or 512x512 on Switch 2)."
    , true));

    aboutList->addView(new FocusHeader("How to use", false));
    aboutList->addView(new brls::Label(brls::LabelStyle::REGULAR, 
    "Place Mii files in \"sd:/MiiPort/miis/\".\n"
    "Give files a file extension that corresponds to their format i.e. \".charinfo\" or \".jpg\".\n"
    "Currently exports to \"sd:/MiiPort/miis/exportedDB.NFIF\" and \"sd:/MiiPort/miis/[name].charinfo\" or \"sd:/MiiPort/miis/[Mii ID].charinfo\" if the name can not be used. This will overwrite an existing file.\n"
    "Mii QR codes can be saved as JPEG with A while viewing them, to \"sd:/MiiPort/miis/[name or Mii ID]_MiiPort_QR.jpg\". These can be imported again.\n"
    "For cordata files, a Mii ID can be specified in hexadecimal in the file name, otherwise a random one will be used.\n"
    "For example \"7C118DA34ADB46CB8FFC083BD00DC111.coredata\"\n"
    , true));

    aboutList->addView(new FocusHeader("QR codes", false));
    aboutList->addView(new brls::Label(brls::LabelStyle::REGULAR, 
    "Mii QR codes are encrypted and decrypted by the system's Mii service, so no key is needed.\n"
    "This requires system firmware 23.0.0 or later.\n"
    , true));

    const fs::path import_path = cMiiFilesPath;

    FocusList* fileList = new FocusList(true);

    fs::create_directories(import_path);
    std::vector<fs::directory_entry> dirEntVec;
    // iterator does not give unicode paths at all
    std::copy(fs::directory_iterator(import_path), fs::directory_iterator(), std::back_inserter(dirEntVec));
    std::sort(dirEntVec.begin(), dirEntVec.end());
    // borealis lists can't insert at an index, so this goes in first and is removed again if there are no files.
    brls::ListItem* importAllItem = new brls::ListItem("Import all files", "Imports every file below. Miis with an existing Mii ID are replaced.");
    fileList->addView(importAllItem);
    std::vector<fs::path> importablePaths;
    for(fs::path path: dirEntVec) {
        importablePaths.push_back(path);
        brls::ListItem* fileItem = new brls::ListItem(path.filename());
        if(path.extension() == ".jpg") {
            fileItem->setThumbnail(path);
        }
        fileItem->getClickEvent()->subscribe([path{std::move(path)}](brls::View* view) {
            Result res = importMiiFile(path);
            errorNotify(res);
        });
        fileList->addView(fileItem);
    }
    importAllItem->getClickEvent()->subscribe([importablePaths](brls::View* view) {
        importAllMiiFiles(importablePaths);
    });
    if(importablePaths.empty()) {
        fileList->removeView(0);
    }
    if(fileList->getViewsCount() == 0){
        fileList->setAllowFocus(false);
        std::stringstream ss;
        ss << "No mii files.\nAdd files to " << import_path;
        fileList->addView(new brls::Label(brls::LabelStyle::REGULAR, ss.str(), true));
    }
    
    brls::List* exportList = new brls::List();
    brls::ListItem* exportItem = new brls::ListItem("Export Mii database as NFIF");
    exportItem->getClickEvent()->subscribe([import_path](brls::View* view) {
        fs::path path = import_path / "exportedDB.NFIF";
        Result res = miiDbExportToFile(path.c_str());
        if(R_FAILED(res)) {
            errorNotify(res);
        }
        else {
            brls::Application::notify("Exported!");
        }
    });
    exportItem->setTextSize(28);
    exportList->addView(exportItem);
    brls::Label *note = new brls::Label(brls::LabelStyle::REGULAR, "Export individual Miis as charinfo", false);
    exportList->addView(note);

    {
        Result res;
        int count;
        const int max_miis = 100;
        charInfo miis[max_miis];
        res = getCharInfos(miis, max_miis, &count);
        if(R_FAILED(res)) {
            errorNotify(res);
        }
        else {
            brls::ListItem* exportAllItem = new brls::ListItem("Export all Miis as charinfo", "One file per Mii.");
            exportAllItem->getClickEvent()->subscribe([allMiis{std::vector<charInfo>(miis, miis + count)}](brls::View* view) {
                int failed = 0;
                const int written = exportAllCharInfos(allMiis.data(), (int)allMiis.size(), &failed);
                std::stringstream ss;
                ss << "Exported " << written << " Mii(s)";
                if(failed > 0) ss << ", " << failed << " failed";
                brls::Application::notify(ss.str());
            });
            exportAllItem->setTextSize(28);
            exportList->addView(exportAllItem);
            for(int i = 0; i < count; i++) {
                std::string utf8_name = nicknameToUtf8(miis[i].nickname);
                fs::path export_path = getCharInfoExportPath(miis[i]);
                // Taken before export_path is moved into the click handler below.
                std::string file_stem = export_path.stem().string();
                // todo: face icon for each Mii?
                brls::ListItem* miiItem = new brls::ListItem(utf8_name, "",getHexStr(&miis[i].create_id));
                miiItem->getClickEvent()->subscribe(
                [export_path{std::move(export_path)}, mii{miis[i]}]
                (brls::View* view) {
                    // todo: ask before replacing file?
                    writeToFile(export_path.c_str(), &mii);
                    brls::Application::notify("Exported!");
                });
                miiItem->registerAction("Show Mii QR", brls::Key::Y, [mii{miis[i]}, name{utf8_name}, file_stem] {
                    // The Mii service wraps StoreData, so rebuild one from the CharInfo.
                    coreData core_data{};
                    MiiCreateId create_id;
                    storeData store_data{};
                    charInfoToCoreData(&mii, &core_data, &create_id);
                    coreDataToStoreData(&core_data, &create_id, &store_data);
                    Result res = showQrPopup(&store_data, name, file_stem);
                    if(R_FAILED(res)) {
                        errorNotify(res);
                    }
                    return true;
                });
                exportList->addView(miiItem);
            }
        }
    }

    // Images tab: the MiiEdit applet (AppendMiiImage mode) renders a Mii into the
    // system Mii image DB, and these items read it back and save it as PNG.
    brls::List* imageList = new brls::List();

    brls::ListItem* createImageItem = new brls::ListItem("Create Mii image", "Opens the Mii editor to pick a Mii, expression and pose.");
    imageList->addView(createImageItem);
    brls::ListItem* exportAllImagesItem = new brls::ListItem("Save all images as PNG", "Saves every image in the database.");
    exportAllImagesItem->getClickEvent()->subscribe([](brls::View* view) {
        std::vector<MiiImage> images;
        Result res = loadAllMiiImages(&images);
        if(R_FAILED(res)) {
            errorNotify(res);
            return;
        }
        saveAllMiiImagesWithNotify(images);
    });
    imageList->addView(exportAllImagesItem);
    imageList->addView(new brls::Label(brls::LabelStyle::REGULAR, "Images in the database, newest first", false));
    // Everything from here down is image rows, rebuilt whenever an image is created.
    const size_t firstImageRow = imageList->getViewsCount();
    populateMiiImageRows(imageList, firstImageRow);

    createImageItem->getClickEvent()->subscribe([imageList, firstImageRow](brls::View* view) {
        MiiImage image;
        Result res = createMiiImage(&image);
        if(R_FAILED(res)) {
            errorNotify(res);
            return;
        }
        populateMiiImageRows(imageList, firstImageRow);
        showMiiImagePopup(image);
    });

    rootFrame->addTab("Import", fileList);
    rootFrame->addTab("Export", exportList);
    rootFrame->addTab("Images", imageList);
    rootFrame->addSeparator();
    rootFrame->addTab("About", aboutList);

    // This was not working in applet mode. I think this is a memory issue?
    if(APPLET_TYPE == AppletType_Application || APPLET_TYPE == AppletType_SystemApplication) {
        rootFrame->registerAction("Show Mii applet", brls::Key::X, [] {
            miiLaShowMiiEdit(MiiSpecialKeyCode_Special);
            return true;
        });
    }
    
    brls::Application::pushView(rootFrame);

    while (brls::Application::mainLoop()){};

    // Exit
    deinit();
    return EXIT_SUCCESS;
}