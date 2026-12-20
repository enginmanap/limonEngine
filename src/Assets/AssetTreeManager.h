//
// Created by engin on 18.10.2026.
//

#ifndef LIMONENGINE_ASSETTREEMANAGER_H
#define LIMONENGINE_ASSETTREEMANAGER_H

#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <regex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

class AssetTreeElementHandle;
class AssetTreeVisitor;

//COLOR images are converted from sRGB when the shaders light in linear, DATA (normal maps, masks) is read as stored
enum class TextureColorSpace {COLOR, DATA};

struct GraphicsProgramFiles {
    std::string vertex;
    std::string geometry;//empty when the folder has none
    std::string fragment;
};

//the asset files under Data/ and Engine/ as a tree, for the editor's pickers and lookups by name. Only AssetManager creates
//one, everyone else reaches it through AssetManager::getTree()
class AssetTreeManager {
public:
    enum AssetTypes { Asset_type_DIRECTORY, Asset_type_MODEL, Asset_type_TEXTURE, Asset_type_SKYMAP, Asset_type_SOUND, Asset_type_GRAPHICSPROGRAM, Asset_type_UNKNOWN };

private:
    friend class AssetManager;
    friend class AssetTreeElementHandle;

    //never leaves the tree: a refresh frees every node, so a pointer kept outside would dangle
    struct AvailableAssetsNode {
        std::string name;
        std::string nameLower;
        std::string fullPath;
        AssetTypes assetType = Asset_type_UNKNOWN;
        AvailableAssetsNode* parent = nullptr;
        std::vector<AvailableAssetsNode*> children;

        ~AvailableAssetsNode() {
            for (size_t i = 0; i < children.size(); ++i) {
                delete children[i];
            }
        }

        const AvailableAssetsNode* findNode(const std::string& requestedPath) const {
            if(this->fullPath == requestedPath) {
                return this;
            }
            for (auto child = children.begin(); child != children.end(); ++child) {
                const AvailableAssetsNode* result = (*child)->findNode(requestedPath);
                if(result != nullptr) {
                    return result;
                }
            }
            return nullptr;
        }
    };

    std::vector<AssetTreeElementHandle*> handles;//owned, main thread only like the refresh that repoints them

    const std::string ASSET_EXTENSIONS_FILE = "./Engine/assetExtensions.xml";

    std::mutex availableAssetsMutex; //guards `availableAssetsRootNode` and `filteredResults`: findFirstAssetPathByName walks them from
                                      // background texture-loading threads, while applyPendingAssetListReload() swaps/deletes them on the main thread.
    //std::map<std::string, AssetTypes> availableAssetsList;//this map should be ordered, or editor list order would be unpredictable
    AvailableAssetsNode* availableAssetsRootNode = nullptr;
    std::map<std::pair<AssetTypes, std::string>, AvailableAssetsNode*> filteredResults;
    //findFirstAssetPathByName answers, a repaired texture asks on every pack and refresh. Dropped with the tree, so a new file is found after a reload
    std::map<std::pair<AssetTypes, std::string>, std::string> nameLookups;
    std::atomic<bool> assetListReloadInProgress{false};
    AvailableAssetsNode* pendingAssetsRootNode = nullptr;
    std::vector<std::pair<std::regex, TextureColorSpace>> textureColorSpaceRules;//filled once in the constructor
    std::thread assetReloadThread;
    uint32_t assetListVersion = 0;

    AssetTreeManager();

    void addAssetsRecursively(const std::string &directoryPath, const std::string &fileName,
                                  const std::vector<std::pair<std::string, AssetTypes>> &fileExtensions,
                                  AvailableAssetsNode* nodeToProcess);

    //rules only at construction, a reload changing them would leave loaded textures on the old decision
    std::vector<std::pair<std::string, AssetTypes>> loadAssetExtensionList(std::vector<std::pair<std::regex, TextureColorSpace>> *colorSpaceRules = nullptr);

    bool loadAssetList();

    bool isExtensionInList(const std::string &name, const std::vector<std::pair<std::string, AssetTypes>> &vector,
                               AssetTypes &elementAssetType);

    static bool isEnding(std::string const &fullString, std::string const &ending) {
        if (fullString.length() >= ending.length()) {
            return (0 == fullString.compare (fullString.length() - ending.length(), ending.length(), ending));
        } else {
            return false;
        }
    }

    AvailableAssetsNode * getAvailableAssetsTreeFilteredRecursive(const AvailableAssetsNode * const assetsNode ,
                                                                  AssetTypes type,
                                                                  const std::string &filterText);

    static std::string findFirstAssetPathByNameRecursive(const AvailableAssetsNode *assetsNode, AssetTypes type, const std::string &nameLower);

    const AvailableAssetsNode* getAvailableAssetsTree() {
        std::lock_guard<std::mutex> lock(availableAssetsMutex);
        return availableAssetsRootNode;
    };

    const AvailableAssetsNode* getAvailableAssetsTreeFiltered(AssetTypes type, const std::string &filterText);

    static void walkRecursive(const AvailableAssetsNode* node, AssetTreeVisitor &visitor);

    static void findGraphicsProgramFilesRecursive(const AvailableAssetsNode* node, std::vector<GraphicsProgramFiles> &programs);

public:
    ~AssetTreeManager();

    //the first rule in assetExtensions.xml that matches the file name, false when none does
    bool findTextureColorSpaceRule(const std::string &fileName, TextureColorSpace &colorSpace) const;

    AssetTreeManager(const AssetTreeManager &) = delete;
    AssetTreeManager &operator=(const AssetTreeManager &) = delete;

    std::vector<std::pair<std::string, AssetTypes>> getAssetExtensions() {
        return loadAssetExtensionList();
    }

    //the type assets whose name contains filter, and the folders holding them, depth first. Only the folder at rootPath
    //and what is inside it when rootPath is given. Main thread only: the visitor may load assets, so no lock is held
    void walkFiltered(AssetTypes type, const std::string &filter, AssetTreeVisitor &visitor, const std::string &rootPath = "");

    //the first asset of type whose name contains name, as a path. Safe on any thread, the walk happens under the lock
    std::string findFirstAssetPathByName(AssetTypes type, const std::string &name);

    // Since we are locking the asset tree, we should return from getting the nodes as fast as possible
    // To do that, we can't just parse all mixamo assets inline.
    // This helper allows getting the list so we don't need to hold the lock while looking for the files themselves
    std::vector<std::string> getMixamoAnimationFilePaths(const std::string &modelAssetPath);

    //every folder holding a vertex.glsl and a fragment.glsl, inner folders first. Any thread, the walk happens under the lock
    //FIXME Engin doesn't like this: one method for one asset type, like the mixamo one above. Assets made of several files
    // need a general way, the tree shouldn't grow a method per type
    std::vector<GraphicsProgramFiles> getGraphicsProgramFiles();

    void beginReloadAssetList();

    // Call once per frame from the main thread. Returns true when the new tree is swapped in.
    bool applyPendingAssetListReload();

    //the handles are the tree's, give one back with releaseHandle. Main thread only
    AssetTreeElementHandle* createHandle();
    void releaseHandle(AssetTreeElementHandle* handle);
    //a path that is not in the tree clears it
    void setHandle(AssetTreeElementHandle* handle, const std::string &path);
    void clearHandle(AssetTreeElementHandle* handle);

    bool isReloadingAssetList() const {
        return assetListReloadInProgress.load();
    }

    uint32_t getAssetListVersion() const {
        return assetListVersion;
    }
};

//what walkFiltered hands each element to. The names and paths are the tree's, valid only during the call
class AssetTreeVisitor {
public:
    virtual ~AssetTreeVisitor() = default;
    //false skips what is inside, and its leaveFolder
    virtual bool enterFolder(const std::string &name, const std::string &path) = 0;
    virtual void leaveFolder() = 0;
    virtual void visitAsset(const std::string &name, const std::string &path, AssetTreeManager::AssetTypes type) = 0;
};

#endif //LIMONENGINE_ASSETTREEMANAGER_H
