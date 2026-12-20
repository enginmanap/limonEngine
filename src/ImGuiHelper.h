// ImGui SDL2 binding with OpenGL3
// In this binding, ImTextureID is used to store an OpenGL 'GLuint' texture identifier. Read the FAQ about ImTextureID in imgui.cpp.
// (SDL is a cross-platform general purpose library for handling windows, inputs, OpenGL/Vulkan graphics context creation, etc.)
// (GL3W is a helper library to access OpenGL functions since there is no standard header to access modern OpenGL functions easily. Alternatives are GLEW, Glad, etc.)

// You can copy and use unmodified imgui_impl_* files in your project. See main.cpp for an example of using this.
// If you use this binding you'll need to call 4 functions: ImGui_ImplXXXX_Init(), ImGui_ImplXXXX_NewFrame(), ImGui::Render() and ImGui_ImplXXXX_Shutdown().
// If you are new to ImGui, see examples/README.txt and documentation at the top of imgui.cpp.
// https://github.com/ocornut/imgui

#include <cstdint>
#include <list>
#include <string>
#include <unordered_map>
#include "../libs/ImGui/imgui.h"
#include "Assets/AssetManager.h"
#include "Assets/AssetTreeManager.h"
#include "Assets/AssetTreeElementHandle.h"
#include "Assets/TextureAsset.h"
#include "limonAPI/Graphics/GraphicsInterface.h"

struct SDL_Window;

class GraphicsProgram;
class InputHandler;
class Options;
typedef union SDL_Event SDL_Event;

struct ImGuiImageWrapper {
    std::shared_ptr<Texture> texture;
    int32_t layer = 0;
    // render debugging only, everything else keeps the neutral defaults
    bool remapRange = false;
    float rangeMin = 0.0f;
    float rangeMax = 1.0f;
    int32_t channel = 0;//0 all, 1 red, 2 green, 3 blue, 4 alpha
};

class ImGuiHelper {
public:
    enum class PreviewMode { NoPreview, Preview };
    enum class SelectOn { ClickOrFocus, Click };//Click for pickers that act on selection: focus comes back to the last item when the scrollbar or empty space is clicked
    enum class Icon { ERROR_SIGN, WARNING_SIGN, COUNT };

private:
    ImGuiImageWrapper fontTexture;
    // ImGUI Data
    uint64_t     g_Time = 0.0f;
    bool         g_MousePressed[3] = { false, false, false };
    float        g_MouseWheel = 0.0f;
    uint32_t     g_FontTexture = 0;
    int          g_AttribLocationPosition = 0, g_AttribLocationUV = 0, g_AttribLocationColor = 0;
    int          g_AttribLocationModelPosition =0, g_AttribLocationModelUV = 0, g_AttribLocationModelNormal = 0;
    uint32_t     g_VboHandle = 0, g_colorHandle, g_UVHandle, g_VaoHandle = 0, g_ElementsHandle = 0;
    // ImGUI Data end"

    struct TexturePreviewCache {
        static constexpr size_t MAX_SIZE = 10;

        struct Entry {
            std::string name;
            ImGuiImageWrapper wrapper;
        };

        std::list<Entry> entries;
        std::unordered_map<std::string, std::list<Entry>::iterator> index;
        AssetManager* assetManager;

        explicit TexturePreviewCache(AssetManager* am) : assetManager(am) {}

        ~TexturePreviewCache() {
            for (auto& e : entries) {
                assetManager->freeAsset({e.name});
            }
        }

        ImGuiImageWrapper* get(const std::string& name) {
            auto mapIt = index.find(name);
            if (mapIt != index.end()) {
                entries.splice(entries.begin(), entries, mapIt->second);
                return &entries.front().wrapper;
            }
            auto asset = assetManager->loadAsset<TextureAsset>({name});
            if (!asset || !asset->getTexture()) return nullptr;

            if (entries.size() >= MAX_SIZE) {
                assetManager->freeAsset({entries.back().name});
                index.erase(entries.back().name);
                entries.pop_back();
            }

            entries.push_front({name, {asset->getTexture(), 0}});
            index[name] = entries.begin();
            return &entries.front().wrapper;
        }
    };

    std::shared_ptr<AssetManager> assetManager;
    TexturePreviewCache previewCache;
    ImGuiImageWrapper iconWrappers[static_cast<size_t>(Icon::COUNT)];
    bool iconLoadTried[static_cast<size_t>(Icon::COUNT)] = {false, false};
    std::string pickedTexturePath;//only one texture picker popup is open at a time
    GraphicsInterface* graphicsWrapper = nullptr;
    OptionsUtil::Options* options;
    OptionsUtil::Options::Option<long> displayHeight;
    OptionsUtil::Options::Option<long> displayWidth;
    ImGuiContext* context = nullptr;
    void CreateFontsTexture();
    static const char* GetClipboardText(void*);
    static void SetClipboardText(void*, const char* text);
    void showTexturePreviewTooltip(const std::string &texturePath);

    class AssetTreeDrawer;//walkFiltered's visitor that draws the elements, in ImGuiHelper.cpp

    //treeType assets matching filter, under rootPath when given, inside a scroll box. A click writes selectedPath
    void drawAssetTree(AssetTreeManager::AssetTypes treeType, const std::string &filter, const std::string &rootPath,
                       AssetTreeManager::AssetTypes typeToShow, const std::string &customPrefix, std::string &selectedPath,
                       PreviewMode showPreview, SelectOn selectOn);

    void drawAssetTree(AssetTreeManager::AssetTypes treeType, const std::string &filter, const std::string &rootPath,
                       AssetTreeManager::AssetTypes typeToShow, const std::string &customPrefix, AssetTreeElementHandle &selection,
                       PreviewMode showPreview);

    static ImGuiKey SDL2KeyEventToImGuiKey(uint32_t keycodeInt);

public:
    //16 px, drawn at the text line height. Loaded on first use, null when its file is missing. Flipped uv like every other texture here, see the Image calls in Editor
    ImGuiImageWrapper *getIcon(Icon icon);

    ImGuiHelper(std::shared_ptr<AssetManager> assetManager, OptionsUtil::Options* options);
    ~ImGuiHelper();
    void        NewFrame(std::shared_ptr<GraphicsProgram> graphicsProgram);
    bool        ProcessEvent(InputHandler& inputHandler);
    void RenderDrawLists(std::shared_ptr<GraphicsProgram> graphicsProgram);

    //a filter box, then the treeType assets matching it as a tree of typeToShow. filter is the caller's, kept across frames.
    //customPrefix keeps the ImGui ids of different trees apart
    void buildFilteredTreeFromAssets(const std::string &filterLabel, char *filter, size_t filterSize, AssetTreeManager::AssetTypes treeType,
                                     AssetTreeManager::AssetTypes typeToShow, const std::string &customPrefix, AssetTreeElementHandle &selection,
                                     PreviewMode showPreview = PreviewMode::NoPreview);

    //the same tree without a filter box, only the folder at folderPath and what is inside it
    void buildFolderTreeFromAssets(const std::string &filter, AssetTreeManager::AssetTypes treeType, const std::string &folderPath,
                                   AssetTreeManager::AssetTypes typeToShow, const std::string &customPrefix, AssetTreeElementHandle &selection,
                                   PreviewMode showPreview = PreviewMode::NoPreview);

    //a Change button that opens a texture tree popup. Returns the picked texture's full path in the frame it is
    //picked, empty otherwise. idSuffix keeps pickers of different objects apart
    std::string pickTexture(const std::string &idSuffix);

    //Color or Data for this map and a button to flip it. Every user of the file gets the change
    static TextureColorSpace showTextureColorSpace(AssetManager *assetManager, const std::vector<std::string> &textureName, const std::string &idSuffix);

    static void ShowHelpMarker(const std::string &helpDescription)
    {
        ImGui::TextDisabled("(?)");
        if (ImGui::IsItemHovered())
        {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 35.0f);
            ImGui::TextUnformatted(helpDescription.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }

// Use if you want to reset your rendering device without losing ImGui state.
    void        InvalidateDeviceObjects();
    bool        CreateDeviceObjects(std::shared_ptr<GraphicsProgram> graphicsProgram);

};