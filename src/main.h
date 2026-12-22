//
// Created by engin on 3.08.2018.
//

#ifndef LIMONENGINE_MAIN_H
#define LIMONENGINE_MAIN_H


#include <string>
#include <vector>
#include <unordered_map>
#include <memory>
#include <thread>
#include "limonAPI/Options.h"
#include "Graphics/FrameResourceHandles.h"
#include "Package/PackagingCallbacks.h"

class World;
class WorldLoader;
class ALHelper;
class GraphicsInterface;
class InputHandler;
class AssetManager;
class SDL3Helper;
class LimonAPI;
class GUIImage;
class ScriptManager;
class ProfilerSystem;
class FrameTimeTracker;
class PackageBuilder;

class GameEngine {
    WorldLoader* worldLoader = nullptr;
    World* currentWorld = nullptr;
    bool worldQuit = false;

    OptionsUtil::Options* options = nullptr;
    ALHelper* alHelper = nullptr;
    std::shared_ptr<GraphicsInterface> graphicsWrapper = nullptr;
    InputHandler* inputHandler = nullptr;
    std::shared_ptr<AssetManager> assetManager = nullptr;
    SDL3Helper* sdlHelper = nullptr;
    ProfilerSystem* profilerSystem = nullptr;
    FrameTimeTracker* frameTimeTracker = nullptr;
    //shared by every world, the current one uploads its whole used range every frame
    FrameResourceHandles frameResourceHandles;

    std::unordered_map<std::string, std::pair<World*, LimonAPI*>> loadedWorlds;

    std::vector<World*> returnWorldStack;//stack doesn't have clear, so I am using vector

    // Worlds queued for deletion after the current play() frame completes.
    // LoadNewAndRemoveCurrent defers deletion here instead of deleting mid-play()
    // to prevent use-after-free when a trigger causes a world switch while
    // World::play() is still on the stack.
    struct PendingDelete { std::string name; World* world; LimonAPI* api; };
    std::vector<PendingDelete> pendingWorldDeletes;
    GUIImage* loadingImage = nullptr;
    // we use 64 bit in the engine side to prevent overflow while calculating. After calculation 32bits is enough
    uint64_t simulationStartWallTime = 0;
    uint64_t ticksRun = 0;
    uint64_t tickCount = 0;//never reset, ticksRun restarts with every world switch

    ScriptManager* scriptManager = nullptr;
    bool headless = false;

    //only while a pack runs
    std::unique_ptr<PackageBuilder> activePackage;
    std::thread packerThread;
    PackagingCallbacks packagingCallbacks;

    PackageBuilder *startPackage(const std::string &outputFile, const std::string &startingWorld, std::string &refusalReason);

    bool finishPackage();

    // World switch requested by an API call during play(). Applied after the tick
    // completes so play() always runs to the end of the tick.
    enum class PendingSwitchType { NONE, LOAD_AND_CHANGE, RETURN_OR_LOAD, LOAD_NEW_REMOVE_CURRENT, RETURN_PREVIOUS };
    struct PendingSwitch {
        PendingSwitchType type = PendingSwitchType::NONE;
        std::string worldFile;
    } pendingSwitch;

    void applyPendingSwitch();

    void unloadWorldForReload(const std::string &worldFile);

public:
    //headless has no window and no context, for --pack and --convert, which only load assets
    explicit GameEngine(bool headless = false);
    ~GameEngine();

    void setWorldQuit() {
        GameEngine::worldQuit = true;
    }

    bool loadAndChangeWorld(const std::string &worldFile);

    //empty outputDirectory picks a folder named after the source, next to it
    bool convertModelToWorld(const std::string &sourceFile, const std::string &outputDirectory, float scale);

    bool buildPackage(const std::string &outputFile);

    void returnPreviousMap();

    bool returnOrLoadMap(const std::string &worldFile);

    bool LoadNewAndRemoveCurrent(const std::string &worldFile);

    void run();

    void renderLoadingImage() const;

    LimonAPI *getNewLimonAPI();
};


#endif //LIMONENGINE_MAIN_H
