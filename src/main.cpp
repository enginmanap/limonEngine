//
// Created by Engin Manap on 10.02.2016.
//

#include "main.h"
#include "limonAPI/Graphics/GraphicsInterface.h"
#include "SDL3Helper.h"
#include "World.h"
#include "WorldLoader.h"
#include "GameObjects/GUIImage.h"
#include "Python/ScriptManager.h"
#include "Profiler/ProfilerSystem.h"
#include <pthread.h>
#include "Profiler/ProfilerMacros.h"
#include "Utils/FrameTimeTracker.h"
#include "Material.h"
#include "Assets/ModelToWorldConverter.h"
#include "LimonFileSystem.h"
#include "Package/FileAccessPolicy.h"
#include "Package/EngineDataFiles.h"
#include "Package/PackageBuilder.h"
#include <algorithm>
#include <cstdlib>
#include <filesystem>

const std::string PROGRAM_NAME = "LimonEngine";
const std::string ENGINE_OPTIONS_FILE = "./Engine/Options.xml";

bool GameEngine::loadAndChangeWorld(const std::string &worldFile) {
    graphicsWrapper->clearDepthBuffer();
    std::unique_ptr<std::string> loadingImagePath = worldLoader->getLoadingImage(worldFile);
    if(loadingImagePath != nullptr) {
        this->loadingImage = new GUIImage(0, options, assetManager, "loadingImage", *loadingImagePath);
        renderLoadingImage();
    }
    LimonAPI* apiInstance = getNewLimonAPI();
    if(currentWorld != nullptr) {
        currentWorld->setupForPauseOrStop();//We have to make sure occlusion threads stopped before interpreter change
    }
    if(loadedWorlds.find(worldFile) != loadedWorlds.end()) {
        unloadWorldForReload(worldFile);//must go before createWorldInterpreter, which would destroy the old interpreter under the same name
    }
#ifdef PYTHON_DEBUGGING
    std::cout << "[ScriptManager] calling create world Interpreter for " << worldFile << std::endl;
#endif
    scriptManager->createWorldInterpreter(worldFile);
    scriptManager->setActiveSubInterpreter(worldFile);

    World* newWorld = worldLoader->loadWorld(worldFile, apiInstance);
    
    if(newWorld == nullptr) {
        //the current world is already paused and its interpreter deactivated, carrying on would hide a broken world
        std::cerr << "World load for file " << worldFile << " failed. Exiting." << std::endl;
        exit(-1);
    }

    currentWorld = newWorld;
    scriptManager->setActiveSubInterpreter(worldFile);
    currentWorld->setupForPlay(*inputHandler);
    loadedWorlds[worldFile].first = currentWorld;
    loadedWorlds[worldFile].second = apiInstance;

    returnWorldStack.push_back(currentWorld);
    simulationStartWallTime = SDL3Helper::getTicks();
    ticksRun = 0;
    return true;
}

void GameEngine::unloadWorldForReload(const std::string &worldFile) {
    World* oldWorld = loadedWorlds[worldFile].first;
    LimonAPI* oldAPI = loadedWorlds[worldFile].second;
    scriptManager->setActiveSubInterpreter(worldFile);//its Python objects must be released inside their own interpreter
    delete oldAPI;
    delete oldWorld;
    scriptManager->removeWorldInterpreter(worldFile);
    loadedWorlds.erase(worldFile);
    returnWorldStack.erase(std::remove(returnWorldStack.begin(), returnWorldStack.end(), oldWorld), returnWorldStack.end());
    if(currentWorld == oldWorld) {
        currentWorld = nullptr;
    }
}

void GameEngine::renderLoadingImage() const {
    if(loadingImage != nullptr) {
        loadingImage->setFullScreen(true);
        //FIXME: this definition here seems wrong. I can't think of another way, we should explore
        std::shared_ptr<GraphicsProgram> imageRenderProgram = std::make_shared<GraphicsProgram>(assetManager.get(),"./Engine/Shaders/GUIImage/vertex.glsl",
                                                                                                     "./Engine/Shaders/GUIImage/fragment.glsl");
        Material::configureProgram(imageRenderProgram);
        sdlHelper->swap();
        loadingImage->renderWithProgram(imageRenderProgram, 0);
        sdlHelper->swap();
    }
}

bool GameEngine::returnOrLoadMap(const std::string &worldFile) {
    if(loadedWorlds.find(worldFile) != loadedWorlds.end()) {
        if(currentWorld != loadedWorlds[worldFile].first) {
            if (currentWorld != nullptr) {
                currentWorld->setupForPauseOrStop();
            }
            currentWorld = loadedWorlds[worldFile].first;
            currentWorld->setupForUnpause();
            // Activate the corresponding interpreter when switching to this world
            scriptManager->setActiveSubInterpreter(worldFile);
        }

    } else { //world is not in the map case
        renderLoadingImage();
        LimonAPI* apiInstance = getNewLimonAPI();
        if (currentWorld != nullptr) {
            currentWorld->setupForPauseOrStop();//We have to make sure occlusion threads stopped before interpreter change
        }
        scriptManager->createWorldInterpreter(worldFile);
        scriptManager->setActiveSubInterpreter(worldFile);
        World* newWorld = worldLoader->loadWorld(worldFile, apiInstance);
        if(newWorld == nullptr) {
            //the current world is already paused and its interpreter deactivated, carrying on would hide a broken world
            std::cerr << "World load for file " << worldFile << " failed. Exiting." << std::endl;
            exit(-1);
        }

        currentWorld = newWorld;
        loadedWorlds[worldFile].first = currentWorld;
        loadedWorlds[worldFile].second = apiInstance;

    }
    currentWorld->setupForPlay(*inputHandler);
    returnWorldStack.push_back(currentWorld);
    simulationStartWallTime = SDL3Helper::getTicks();
    ticksRun = 0;
    return true;
}

bool GameEngine::LoadNewAndRemoveCurrent(const std::string &worldFile) {
    if(currentWorld->getName() == worldFile) {
        return false;
    }
    renderLoadingImage();
    World* temp = currentWorld;
    LimonAPI* tempAPI = loadedWorlds[temp->getName()].second;
    std::string oldWorldName = temp->getName();
    loadedWorlds.erase(oldWorldName);
    returnOrLoadMap(worldFile);//exits on failure
    returnWorldStack.clear();
    returnWorldStack.push_back(currentWorld);
    // Defer deletion: if this was called from inside World::play() (e.g. via a
    // trigger), deleting temp here would free the object whose play() is still
    // on the stack.  Queue it for deletion after play() returns instead.
    pendingWorldDeletes.push_back({oldWorldName, temp, tempAPI});
    simulationStartWallTime = SDL3Helper::getTicks();
    ticksRun = 0;
    return true;
}

void GameEngine::returnPreviousMap() {
    if(returnWorldStack.size() >1) {
        returnWorldStack.pop_back();
        if (currentWorld != nullptr) {
            currentWorld->setupForPauseOrStop();
        }
        currentWorld = returnWorldStack[returnWorldStack.size()-1];
        scriptManager->setActiveSubInterpreter(currentWorld->getName());
        currentWorld->setupForUnpause();
        currentWorld->setupForPlay(*inputHandler);
    }
    simulationStartWallTime = SDL3Helper::getTicks();
    ticksRun = 0;
}

static bool loadOptionsFile(OptionsUtil::Options *options, const std::string &fileName) {
    //the package's copy first, so a loose one only changes the options it lists
    std::vector<std::string> layerContents = LimonFileSystem::readFileFromAllLayers(fileName);
    if (layerContents.empty()) {
        return false;
    }
    for (const std::string &contents : layerContents) {
        tinyxml2::XMLDocument xmlDoc;
        tinyxml2::XMLError eResult = xmlDoc.Parse(contents.data(), contents.size());
        if (eResult != tinyxml2::XML_SUCCESS) {
            std::cerr << "Error loading XML " << fileName << ": " << tinyxml2::XMLDocument::ErrorIDToName(eResult) << std::endl;
            return false;
        }
        if (!options->loadOptionsNew(xmlDoc, fileName)) {
            return false;
        }
    }
    return true;
}

GameEngine::GameEngine(bool headless) : headless(headless) {
    scriptManager = new ScriptManager("./Engine/Scripts", "./Data/Scripts");

    options = new OptionsUtil::Options([](){return static_cast<uint32_t>(SDL3Helper::getTicks());});

    if (!loadOptionsFile(options, ENGINE_OPTIONS_FILE)) {
        std::cerr << "Failed to load engine options from " << ENGINE_OPTIONS_FILE << std::endl;
        exit(-1);
    }
    if (!loadOptionsFile(options, EngineDataFiles::USER_OPTIONS)) {
        std::cout << "No user options found, using engine defaults" << std::endl;
    }
    std::cout << "Options loaded successfully" << std::endl;
    profilerSystem = new ProfilerSystem(options);
    frameTimeTracker = new FrameTimeTracker(options);

    sdlHelper = new SDL3Helper(options);

    std::string backendName = headless ? "libHeadlessGraphicsBackend" : options->getOption<std::string>(options->getHash("render_backend")).getOrDefault("libOpenGLGraphicsBackend");
    std::cout << "Selected Graphics Backend: " << backendName << std::endl;

    std::string graphicsBackendFileName = "./";

#ifdef _WIN32
    graphicsBackendFileName += backendName + ".dll";
#elif __APPLE__
    graphicsBackendFileName += backendName + ".dylib";
#else
    graphicsBackendFileName += backendName + ".so";
#endif
    graphicsWrapper = sdlHelper->loadGraphicsBackend(graphicsBackendFileName, options);
    if(graphicsWrapper == nullptr) {
        std::cerr << "failed to load graphics backend. Please check " << graphicsBackendFileName << std::endl;
        exit(1);
    }
    if (!headless) {
        sdlHelper->initWindow(PROGRAM_NAME.c_str(), graphicsWrapper->getContextInformation());
        if(!sdlHelper->createContext()) {
            std::cout << "Context creation failed, trying fallback..." << std::endl;
            sdlHelper->destroyWindow();
            GraphicsInterface::ContextInformation fallbackContext;
            if(graphicsWrapper->getFallbackContextInformation(fallbackContext)) {
                sdlHelper->initWindow(PROGRAM_NAME.c_str(), fallbackContext);
                if(!sdlHelper->createContext()) {
                    std::cerr << "Failed to create fallback context. Exiting." << std::endl;
                    exit(1);
                }
            } else {
                std::cerr << "Failed to create context and no fallback is available. Exiting." << std::endl;
                exit(1);
            }
        }
    
        if(!graphicsWrapper->verifyContext()) {
            std::cerr << "Context verification failed." << std::endl;
            exit(1);
        }

        if(!graphicsWrapper->createGraphicsBackend()) {
            std::cerr << "failed to create graphics backend. Please check " << graphicsBackendFileName << std::endl;
            exit(1);
        }
        graphicsWrapper->initGpuContext();
        graphicsWrapper->reshape();
        frameResourceHandles.modelTransformTexture = graphicsWrapper->createFrameBufferedTexture(MODEL_TRANSFORM_TEXTURE_HEIGHT, MODEL_TRANSFORM_TEXTURE_WIDTH, GraphicsInterface::InternalFormatTypes::RGBA32F,
                                                                                                 GraphicsInterface::FormatTypes::RGBA, GraphicsInterface::DataTypes::FLOAT);
        frameResourceHandles.boneTransformTexture = graphicsWrapper->createFrameBufferedTexture(NR_MAX_RIGS, 4 * NR_BONE, GraphicsInterface::InternalFormatTypes::RGBA32F,
                                                                                                GraphicsInterface::FormatTypes::RGBA, GraphicsInterface::DataTypes::FLOAT);
        frameResourceHandles.lightBlockBuffer = graphicsWrapper->createUniformBuffer();
        frameResourceHandles.playerBlockBuffer = graphicsWrapper->createUniformBuffer();
        graphicsWrapper->attachTexture(frameResourceHandles.modelTransformTexture, GraphicsInterface::MODEL_BONE_TRANSFORM_TEXTURE_UNIT_START);
        graphicsWrapper->attachTexture(frameResourceHandles.boneTransformTexture, GraphicsInterface::MODEL_BONE_TRANSFORM_TEXTURE_UNIT_START + 1);
        graphicsWrapper->bindUniformBuffer(frameResourceHandles.lightBlockBuffer, GraphicsInterface::LIGHT_BLOCK_BINDING);
        graphicsWrapper->bindUniformBuffer(frameResourceHandles.playerBlockBuffer, GraphicsInterface::PLAYER_BLOCK_BINDING);
    }

#ifdef _WIN32
    sdlHelper->loadCustomTriggers("libcustomTriggers.dll");
#elif __APPLE__
    sdlHelper->loadCustomTriggers("./libcustomTriggers.dylib");
#else
    sdlHelper->loadCustomTriggers("./libcustomTriggers.so");
#endif

    alHelper = new ALHelper();

    inputHandler = new InputHandler(sdlHelper->getWindow(), options);
    assetManager = std::make_shared<AssetManager>(graphicsWrapper.get(), alHelper);

    packagingCallbacks.start = std::bind(&GameEngine::startPackage, this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3);
    packagingCallbacks.finish = std::bind(&GameEngine::finishPackage, this);
    worldLoader = new WorldLoader(assetManager, inputHandler, options, profilerSystem, frameTimeTracker, &frameResourceHandles, &packagingCallbacks);
}

bool GameEngine::buildPackage(const std::string &outputFile) {
    scriptManager->createWorldInterpreter("--pack");//the packer reads Python types from the active interpreter, as a world load would leave it
    std::string refusalReason;
    if (startPackage(outputFile, "", refusalReason) == nullptr) {
        std::cerr << refusalReason << std::endl;
        return false;
    }
    return finishPackage();//the same worker the editor gets, so the command line exercises the same threading
}

PackageBuilder *GameEngine::startPackage(const std::string &outputFile, const std::string &startingWorld, std::string &refusalReason) {
    if (activePackage != nullptr) {
        refusalReason = "A package is being built already.";
        return nullptr;
    }
    std::unique_ptr<PackageBuilder> packageBuilder = std::make_unique<PackageBuilder>(assetManager, scriptManager, options);
    if (!packageBuilder->prepare(startingWorld, refusalReason)) {
        return nullptr;
    }
    std::filesystem::path outputDirectory = std::filesystem::path(outputFile).parent_path();
    if (!outputDirectory.empty()) {
        std::error_code directoryError;
        std::filesystem::create_directories(outputDirectory, directoryError);
        if (directoryError) {
            refusalReason = "Can't create " + outputDirectory.string() + ": " + directoryError.message();
            return nullptr;
        }
    }
    activePackage = std::move(packageBuilder);
    packerThread = std::thread(&PackageBuilder::run, activePackage.get(), outputFile);
    return activePackage.get();
}

bool GameEngine::finishPackage() {
    if (packerThread.joinable()) {
        packerThread.join();
    }
    bool succeeded = activePackage != nullptr && activePackage->getProgress().succeeded;
    activePackage.reset();
    return succeeded;
}

bool GameEngine::convertModelToWorld(const std::string &sourceFile, const std::string &outputDirectory, float scale) {
    if (LimonFileSystem::isPackageMounted()) {
        //it could read a packed model and write it out loose, handing another game's assets to anyone who has the pack
        std::cerr << "Converting refuses while " << LimonFileSystem::getPackagePath() << " is mounted, move it away to convert." << std::endl;
        return false;
    }
    ModelToWorldConverter converter(assetManager, sourceFile, outputDirectory, scale);
    return converter.convert();
}

void GameEngine::applyPendingSwitch() {
    PendingSwitch ps = pendingSwitch;
    pendingSwitch = {};
    switch (ps.type) {
        case PendingSwitchType::LOAD_AND_CHANGE:         loadAndChangeWorld(ps.worldFile);       break;
        case PendingSwitchType::RETURN_OR_LOAD:          returnOrLoadMap(ps.worldFile);           break;
        case PendingSwitchType::LOAD_NEW_REMOVE_CURRENT: LoadNewAndRemoveCurrent(ps.worldFile);   break;
        case PendingSwitchType::RETURN_PREVIOUS:         returnPreviousMap();                     break;
        default: break;
    }
}

//plugins and scripts read through these, the engine's own reads go to LimonFileSystem directly
static bool readFileForAPI(const std::string &path, std::vector<uint8_t> &contents) {
    return FileAccessPolicy::isAllowed(path) && LimonFileSystem::readFile(path, contents);
}

static bool readTextFileForAPI(const std::string &path, std::string &contents) {
    return FileAccessPolicy::isAllowed(path) && LimonFileSystem::readFile(path, contents);
}

static bool fileExistsForAPI(const std::string &path) {
    return FileAccessPolicy::isAllowed(path) && LimonFileSystem::fileExists(path);
}

static bool isDirectoryForAPI(const std::string &path) {
    return FileAccessPolicy::isAllowed(path) && LimonFileSystem::isDirectory(path);
}

static bool listDirectoryForAPI(const std::string &path, std::vector<LimonTypes::DirectoryEntry> &entries) {
    return FileAccessPolicy::isAllowed(path) && LimonFileSystem::listDirectory(path, entries);
}

LimonAPI *GameEngine::getNewLimonAPI() {
    std::function<bool(const std::string &)> limonLoadWorld = [this](const std::string& worldFile) {
        if (!FileAccessPolicy::isAllowed(worldFile)) {
            return false;
        }
        pendingSwitch = {PendingSwitchType::LOAD_AND_CHANGE, worldFile};
        return true;
    };
    std::function<bool(const std::string &)> limonReturnOrLoadWorld = [this](const std::string& worldFile) {
        if (!FileAccessPolicy::isAllowed(worldFile)) {
            return false;
        }
        pendingSwitch = {PendingSwitchType::RETURN_OR_LOAD, worldFile};
        return true;
    };
    std::function<bool(const std::string &)> limonLoadNewAndRemoveCurrentWorld = [this](const std::string& worldFile) {
        if (!FileAccessPolicy::isAllowed(worldFile)) {
            return false;
        }
        pendingSwitch = {PendingSwitchType::LOAD_NEW_REMOVE_CURRENT, worldFile};
        return true;
    };
    std::function<void()> limonExitGame = [this] { setWorldQuit(); };
    std::function<void()> limonReturnPrevious = [this] {
        pendingSwitch = {PendingSwitchType::RETURN_PREVIOUS, ""};
    };
    std::function<const OptionsUtil::Options*()> limonGetOptions = [this] { return options; };
    std::function<bool()> limonSaveOptions = [this] { return options->saveOptions(EngineDataFiles::USER_OPTIONS); };
    std::function<bool(const std::string &, std::vector<uint8_t> &)> limonReadFile = &readFileForAPI;
    std::function<bool(const std::string &, std::string &)> limonReadTextFile = &readTextFileForAPI;
    std::function<bool(const std::string &)> limonFileExists = &fileExistsForAPI;
    std::function<bool(const std::string &)> limonIsDirectory = &isDirectoryForAPI;
    std::function<bool(const std::string &, std::vector<LimonTypes::DirectoryEntry> &)> limonListDirectory = &listDirectoryForAPI;

    return new LimonAPI(limonLoadWorld, limonReturnOrLoadWorld, limonLoadNewAndRemoveCurrentWorld, limonExitGame,
                            limonReturnPrevious, limonGetOptions, limonSaveOptions,
                            limonReadFile, limonReadTextFile, limonFileExists, limonIsDirectory, limonListDirectory);
}

void GameEngine::run() {
    graphicsWrapper->clearFrame();
    simulationStartWallTime = SDL3Helper::getTicks();
    ticksRun = 0;
    while (!worldQuit) {
        PROFILE_OVERALL("Frame");
        // We send ticks run, instead of time. Then the world calculates the timestamp based on it, per
        // simulation step. Passing time itself prevents lockstep
        // Calculating it in 64 bits because otherwise it overflows within a day
        uint64_t ticksDue = (SDL3Helper::getTicks() - simulationStartWallTime) * TICK_PER_SECOND / 1000;
        uint64_t ticksToRun = ticksDue - ticksRun;
        if (ticksToRun > (uint64_t)MAX_CATCHUP_TICKS) {
            //hopelessly behind, drop the surplus rather than spiral trying to catch up
            ticksRun = ticksDue - MAX_CATCHUP_TICKS;
            ticksToRun = MAX_CATCHUP_TICKS;
        }
        bool simulationRun = false;
        while (ticksToRun > 0 && !worldQuit) {
            --ticksToRun;
            //we don't need to check for input, if we won't update world state
            {
                PROFILE_OVERALL("Input");
                inputHandler->mapInput();
            }

            ++tickCount;
            currentWorld->play(*inputHandler, (uint32_t)SDL3Helper::getTicks(), tickCount);
            ++ticksRun;
            simulationRun = true;

            bool worldSwitched = false;
            if (pendingSwitch.type != PendingSwitchType::NONE && !worldQuit) {
                PROFILE_OVERALL("WorldSwitch");
                applyPendingSwitch();
                worldSwitched = true;
            }

            // Process worlds that were queued for deletion during play().
            // Must happen after play() returns so we never delete a World whose
            // play() method is still on the call stack.
            if (!pendingWorldDeletes.empty()) {
                for (auto& pd : pendingWorldDeletes) {
                    scriptManager->setActiveSubInterpreter(pd.name);
                    delete pd.api;
                    delete pd.world;
                    scriptManager->removeWorldInterpreter(pd.name);
                }
                pendingWorldDeletes.clear();
                // Restore the current world's interpreter after cleanup
                if (currentWorld != nullptr) {
                    scriptManager->setActiveSubInterpreter(currentWorld->getName());
                }
            }
            if (worldSwitched) {
                // If we switched worlds, we want ticksDue and ticksToRun to reset, so we quit inner while
                // so the world that renders is not the one we simulated
                simulationRun = false;
                break;
            }
        }
        if (simulationRun) {
            // if we run a simulation, it means we need to update what we render, here it is.
            currentWorld->prepareFrame();
        }
        currentWorld->uploadFrameData();//every frame, the last swap left the frame resources holding old data
        graphicsWrapper->clearFrame();
        frameTimeTracker->tick();//same boundary as the stats snapshot in clearFrame, so both describe the same frame
        {
            PROFILE_RENDERING("Render");
            currentWorld->render();
        }
        {
            PROFILE_RENDERING("swap");
            sdlHelper->swap();
            graphicsWrapper->swapFrameResources();
        }
        {
            PROFILE_OVERALL("ProfilerUpdate");
            graphicsWrapper->collectGpuProfilingData();
            if (profilerSystem) profilerSystem->Update();
        }
        PROFILE_FRAME();
    }
}

GameEngine::~GameEngine() {
    if (packerThread.joinable()) {
        packerThread.join();//the editor doesn't let the engine quit while packing, this is only for a forced close
    }
    for (auto iterator = loadedWorlds.begin(); iterator != loadedWorlds.end(); ++iterator) {
        scriptManager->setActiveSubInterpreter(iterator->first);
        // Run GC before deleting the world so that cyclic Python references (e.g. actor
        // objects holding a ref to themselves via a callback) are broken while the
        // sub-interpreter's pybind11 internals and C++ objects are still alive.
        // Without this, those cyclic objects survive until Py_Finalize() in the main
        // interpreter, where the pybind11 internals are gone and all_type_info() returns
        // an empty vector, triggering assert(!types->empty()) in clear_instance().
        scriptManager->runGC();
        delete iterator->second.first;//delete world
        delete iterator->second.second;//delete API
        scriptManager->removeWorldInterpreter(iterator->first);
    }

    delete scriptManager;
    this->assetManager = nullptr;
    delete worldLoader;
    delete inputHandler;
    delete alHelper;
    if (!headless) {
        graphicsWrapper->deleteFrameBufferedTexture(frameResourceHandles.modelTransformTexture);
        graphicsWrapper->deleteFrameBufferedTexture(frameResourceHandles.boneTransformTexture);
        graphicsWrapper->deleteUniformBuffer(frameResourceHandles.lightBlockBuffer);
        graphicsWrapper->deleteUniformBuffer(frameResourceHandles.playerBlockBuffer);
    }
    graphicsWrapper = nullptr;//FIXME this should be part of SdlHelper, because it is created and deleted by it. now it is order dependent because if it.
    delete sdlHelper;
    delete frameTimeTracker;
    delete profilerSystem;
    delete options;
}

bool getWorldNameFromReleaseXML(std::string &worldName) {
    tinyxml2::XMLDocument xmlDoc;
    tinyxml2::XMLError eResult = LimonFileSystem::loadXML(EngineDataFiles::RELEASE, xmlDoc);
    if (eResult != tinyxml2::XML_SUCCESS) {
        std::cerr << "Error loading release settings from "<< EngineDataFiles::RELEASE << ": " <<  tinyxml2::XMLDocument::ErrorIDToName(eResult) << std::endl;
        return false;
    }

    tinyxml2::XMLNode* releaseNode = xmlDoc.FirstChild();
    if (releaseNode == nullptr) {
        std::cerr << "Release settings is not valid." << std::endl;
        return false;
    }

    tinyxml2::XMLElement* startingWorldNode =  releaseNode->FirstChildElement("StartingWorld");
    if (startingWorldNode == nullptr || startingWorldNode->GetText() == nullptr) {
        std::cerr << "Starting world is not set." << std::endl;
        return false;
    }
    std::cout << "read starting world as " << startingWorldNode->GetText() << std::endl;
    std::string worldNameTemp = startingWorldNode->GetText();
    worldName = worldNameTemp;
    return true;
}

int main(int argc, char *argv[]) {
    //--loadpak <file> may sit anywhere, the rest keep their order
    std::string packagePath = LimonFileSystem::DEFAULT_PACKAGE_PATH;
    bool packageNamed = false;
    std::vector<std::string> arguments;
    for(int argumentIndex = 1; argumentIndex < argc; ++argumentIndex) {
        if(std::string(argv[argumentIndex]) == "--loadpak") {
            if(argumentIndex + 1 >= argc) {
                std::cerr << "--loadpak needs a package file." << std::endl;
                return -1;
            }
            packagePath = argv[++argumentIndex];
            packageNamed = true;
        } else {
            arguments.push_back(argv[argumentIndex]);
        }
    }
    if(packageNamed && !arguments.empty() && (arguments[0] == "--pack" || arguments[0] == "--convert")) {
        std::cerr << "--loadpak can't be used with " << arguments[0] << "." << std::endl;
        return -1;
    }

    if(argc >= 2 && std::string(argv[1]) == "--pack") {
        if(argc != 4) {
            std::cerr << "usage: " + PROGRAM_NAME + " --pack <source Data directory> <output package>" << std::endl;
            return -1;
        }
        //the source is mounted as Data/ and no package under it, so the output holds that tree and nothing from an older package
        if(!LimonFileSystem::initialize(argv[0], argv[2], "")) {
            std::cerr << "File system could not start, exiting." << std::endl;
            return -1;
        }
        GameEngine packerEngine(true);
        return packerEngine.buildPackage(argv[3]) ? 0 : -1;
    }
    //never shut down: GameEngine is destroyed after main's last statement, and its asset threads may still read
    if(!LimonFileSystem::initialize(argv[0], "./Data", packagePath, packageNamed)) {
        std::cerr << "File system could not start, exiting." << std::endl;
        return -1;
    }
    if(argc >= 2 && std::string(argv[1]) == "--convert") {
        const std::string usage = "usage: " + PROGRAM_NAME + " --convert <model file> [output directory] [--scale <factor>]";
        if(argc < 3) {
            std::cerr << usage << std::endl;
            return -1;
        }
        std::string outputDirectory;
        float scale = 1.0f;
        for(int argumentIndex = 3; argumentIndex < argc; ++argumentIndex) {
            std::string argument = argv[argumentIndex];
            if(argument == "--scale") {
                if(argumentIndex + 1 >= argc) {
                    std::cerr << "--scale needs a value. " << usage << std::endl;
                    return -1;
                }
                char *parseEnd = nullptr;
                scale = std::strtof(argv[argumentIndex + 1], &parseEnd);
                if(parseEnd == argv[argumentIndex + 1] || *parseEnd != '\0') {
                    std::cerr << "--scale value " << argv[argumentIndex + 1] << " is not a number. " << usage << std::endl;
                    return -1;
                }
                ++argumentIndex;
            } else if(outputDirectory.empty()) {
                outputDirectory = argument;
            } else {
                std::cerr << "unexpected argument " << argument << ". " << usage << std::endl;
                return -1;
            }
        }
        //checked before the engine starts, so a typo doesn't cost a window and a backend
        if(!(scale > 0.0f)) {
            std::cerr << "--scale must be greater than 0, a negative one would mirror the whole map." << std::endl;
            return -1;
        }
        GameEngine converterEngine(true);
        return converterEngine.convertModelToWorld(argv[2], outputDirectory, scale) ? 0 : -1;
    }

    std::string worldName;
    if(arguments.empty()) {
        std::cout << "No world file specified, world select from release settings" << std::endl;
        if(!getWorldNameFromReleaseXML(worldName)) {
            std::cout << "release settings read failed, defaulting to ./Data/Maps/World001.xml" << std::endl;
            worldName = "./Data/Maps/World001.xml";
        }
    } else if(arguments.size() == 1) {
        worldName = arguments[0];
        std::cout << "Trying to load " <<  worldName << std::endl;
    } else {
        worldName = arguments[0];
        std::cout << "Trying to load " <<  worldName << std::endl;
        std::cout << PROGRAM_NAME + " only takes one map parameter besides --loadpak. First one is processed as Map file, rest discarded." << std::endl;
    }

#ifdef __APPLE__
    pthread_setname_np("Main thread");//MacOS don't have naming other threads, so the signature is different
#else
    pthread_setname_np(pthread_self(), "Main thread");
#endif

    GameEngine game;

    if(!game.loadAndChangeWorld(worldName)) {
        std::cerr << "WorldLoader didn't hand out a valid world. exiting.." << std::endl;
        exit(-1);
    }

    game.run();

    return 0;
}
