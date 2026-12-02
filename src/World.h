//
// Created by Engin Manap on 13.02.2016.
//

#ifndef LIMONENGINE_WORLD_H
#define LIMONENGINE_WORLD_H
#include "Utils/AABBConverter.hpp"
#include "Assets/AssetTreeManager.h"

static const int SKIP_LOD_LEVEL = 9999;

#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <set>
#include <functional>
#include <queue>
#include <Graphics/Particles/Emitter.h>
#include <Graphics/Particles/GPUParticleEmitter.h>

#include "InputHandler.h"
#include "FontManager.h"
#include "GameObjects/SkyBox.h"
#include "GameObjects/Light.h"
#include "GameObjects/Sound.h"
#include "limonAPI/LimonAPI.h"
#include "limonAPI/ActorInterface.h"
#include "limonAPI/Graphics/UniformBlockData.h"
#include "Graphics/FrameData.h"
#include "Package/PackagingCallbacks.h"
#include "ALHelper.h"
#include "GameObjects/Players/Player.h"
#include "SDL3Helper.h"
#include "Graphics/GraphicsPipeline.h"
#include "Attachable.h"
#include "PhysicalRenderable.h"
#include "VisibilityRequest.h"
#include "GameObjects/Model.h"
#include "Profiler/ProfilerSystem.h"

class Editor;
class PreviewRenderer;
class btGhostPairCallback;
struct btOverlapFilterCallback;
class Camera;
class PerspectiveCamera;
class CameraAttachment;
class CameraExtensionInterface;
class CameraRig;
class BulletDebugDrawer;

class AIMovementGrid;
class TriggerInterface;

class GUIText;
class GUIRenderable;
class GUILayer;
class GUITextBase;
class GUITextDynamic;
class GUICursor;
class GUIButton;

class GameObject;
class Player;
class PhysicalPlayer;
class FreeMovingPlayer;
class FreeCursorPlayer;
class MenuPlayer;
class ImGuiHelper;
class AssetManager;
class TriggerObject;
class Sound;
class AnimationCustom;
class AnimationNode;
class AnimationSequenceInterface;
class LimonAPI;
class ModelGroup;

class QuadRender;

class GraphicsInterface;
class GraphicsPipelineStage;
class TextureAsset;
class ALHelper;

class PipelineExtension;
class IterationExtension;
class NodeGraph;
class VisibilityManager;
class FrameTimeTracker;

/*
 * This is a workaround to access the timedEvent priority queue container.
 * https://stackoverflow.com/a/1385520
 */
template <class T, class S, class C>
S& Container(std::priority_queue<T, S, C>& q) {
struct HackedQueue : private std::priority_queue<T, S, C> {
        static S& Container(std::priority_queue<T, S, C>& q) {
            return q.*&HackedQueue::c;
        }
    };
    return HackedQueue::Container(q);
}

class WorldAPIAccessor;

class World {
    friend class Editor;
    friend class PreviewRenderer; //Editor's asset-browser/bone-exposure preview rendering, tightly coupled the same way Editor is
    friend class VisibilityManager;
public:
    struct PlayerInfo {
        enum class Types {
            //ATTENTION if another type is added, typeNames must be updated
            PHYSICAL_PLAYER, DEBUG_PLAYER, EDITOR_PLAYER, MENU_PLAYER
        };

        static const std::map<Types, std::string> typeNames;

        Types type = Types::PHYSICAL_PLAYER;
        glm::vec3 position = glm::vec3(0,0,0);
        glm::vec3 orientation = glm::vec3(0,0,-1);
        std::string extensionName;
        std::vector<LimonTypes::GenericParameter> parameters;

        PlayerInfo() {
            position = glm::vec3(-15, 7,25);
            orientation = glm::vec3(1, 0, 0);

        }

        PlayerInfo(const std::string& name) {
            position = glm::vec3(-15, 7,25);
            orientation = glm::vec3(1, 0, 0);
            setType(name);
        }

        std::string typeToString() const {
            assert(typeNames.find(type) != typeNames.end());
            return typeNames.at(type);
        }

        bool setType(const std::string& name) {
            bool isSet = false;
            for (auto iterator = typeNames.begin(); iterator != typeNames.end(); ++iterator) {
                if(iterator->second == name) {
                    type = iterator->first;
                    isSet = true;
                }
            }
            if(!isSet) {
                std::cerr << "World starting player not match options, will default to Physical player." << std::endl;
            }
            return isSet;
        }

        void serialize(tinyxml2::XMLDocument &document, tinyxml2::XMLNode *worldNode) const;
    };
private:

    struct TimedEvent {
        uint64_t callTime;
        long handleId;
        bool active = true;
        std::function<void(const std::vector<LimonTypes::GenericParameter>&)> methodToCall;
        std::vector<LimonTypes::GenericParameter> parameters;

        TimedEvent(long handleId, uint64_t callTime, std::function<void(const std::vector<LimonTypes::GenericParameter>&)> methodToCall,
                   std::vector<LimonTypes::GenericParameter> parameters) :
                callTime(callTime), handleId(handleId), methodToCall(std::move(methodToCall)), parameters(std::move(parameters)) {}

        bool operator>(const TimedEvent &timedEventRight) const {
            return callTime > timedEventRight.callTime;
        }
        void run() const {
            if(active && this->methodToCall != nullptr) {
                this->methodToCall(parameters);
            } else {
                std::cerr << "Timed method call failed, because method is null" << std::endl;
            }
        }
    };

    struct AnimationStatus {
        Renderable* object = nullptr;
        uint32_t animationIndex;
        bool loop;
        bool originChange = false;
        uint32_t startTime;
        Transformation originalTransformation;
        std::unique_ptr<Sound> sound;
    };

    struct ActionForOnload {
        TriggerInterface* action = nullptr;
        bool enabled = false;
    };

    enum CollisionTypes {
        COLLIDE_NOTHING          = 0, //Collide with nothing
        COLLIDE_EVERYTHING       = 1 << 0, //Pick object etc needs to collide everything
        COLLIDE_MODELS           = 1 << 1, //Collide with All Models
        COLLIDE_PLAYER           = 1 << 2, //Collide with Player
        COLLIDE_AI               = 1 << 3, //Collide with Only AI driven Models
        COLLIDE_TRIGGER_VOLUME   = 1 << 4, //Collide with Triggers
        COLLIDE_STATIC_MODELS    = 1 << 5, //Collide with All Models
        COLLIDE_KINEMATIC_MODELS = 1 << 6, //Collide with All Models
        COLLIDE_DYNAMIC_MODELS   = 1 << 7, //Collide with All Models
        COLLIDE_END_ELEMENT      = -1
    };

    enum class ModelTypes { NON_ANIMATED_OPAQUE, ANIMATED, TRANSPARENT };

    friend class WorldLoader;
    friend class LegacyWorldLoaderV1;
    friend class WorldSaver; //Those classes require direct access to some of the internal data
    friend class WorldAPIAccessor;

    mutable std::vector<uint32_t > modelIndicesBuffer;
    std::shared_ptr<AssetManager> assetManager;
    std::unique_ptr<Editor> editor;

    /*
     * Materials this world uses instead of the asset's own, keyed by the base material's content hash, the save
     * file's OriginalHash. Per world by construction, so nothing has to tag them with an owner or clean them up on a
     * switch. Applied when a model joins the world, which is the point where the world is known.
     * One no loaded model uses is kept, a model added later may need it.
     */
    std::unordered_map<uint64_t, std::shared_ptr<Material>> materialOverrides;

    //false while loading, afterLoadFinished loads those models' materials in one batch
    bool materialsReady = false;

    //saved <Tags> by object id, WorldLoader fills it, afterLoadFinished converts them once the texels are known and empties it
    std::unordered_map<uint32_t, std::vector<std::string>> savedTagsToConvert;

    //the saved <Materials> entries by key, and the ones objects already asked for. Only WorldLoader fills these, while
    //objects load, and it empties them once <Materials> is done. Objects load on one thread, so no lock
    std::unordered_map<std::string, tinyxml2::XMLElement *> savedMaterialNodes;
    std::unordered_map<std::string, std::shared_ptr<Material>> savedMaterials;
    OptionsUtil::Options* options;
    ProfilerSystem* profilerSystem;
    FrameTimeTracker* frameTimeTracker;//owned by GameEngine, ticked at the frame boundary next to clearFrame
    const FrameResourceHandles* frameResourceHandles;//owned by GameEngine and shared by all worlds
    const PackagingCallbacks *packagingCallbacks;//owned by GameEngine, the editor exports through it
    FrameData frameData;
    uint32_t nextWorldID = 2;
    uint32_t nextRigID = 1;
    std::queue<uint32_t> unusedIDs;
    std::unordered_map<uint32_t, Model *> objects;
    std::unordered_map<uint32_t, const std::vector<glm::mat4>*> changedBoneTransforms;//These are used for uploading to GPU. Don't put in if not passing culling.
    std::unordered_set<Model*> pendingTransformUploads;//filled by the models during ticks, uploaded in prepareFrame
    RenderTagBits renderTagBits;//numbered from renderPipeline by refreshRenderTagBits, every model and culling read it
    std::vector<CullingEntry> cullingEntries;//reserved once, models point into it. Removal moves the last entry into the hole
    CullingEntry playerPlaceHolderCullingEntry;//the placeholder is drawn but isn't a world model, culling must not see it
    std::unordered_set<uint32_t> tempRenderedObjectsSet;
    std::vector<uint32_t> tempModelsNeedingPose;//pose pass scratch, kept so it doesn't allocate every tick
    std::vector<uint32_t> physicsActivatedModels;//refilled every tick, kept to reuse the allocation
    std::unordered_set<uint32_t> physicsSimulationActiveModels;//requested through LimonAPI, usually by AI
    std::set<uint32_t> disconnectedModels;
    std::map<uint32_t, ModelGroup*> modelGroups;

    std::unique_ptr<Sound> music = nullptr;          //currently playing level music
    std::unique_ptr<Sound> musicOutgoing = nullptr;  //previous track kept alive while it crossfades out

    OptionsUtil::Options::Option<bool> renderInformationsOption;
    OptionsUtil::Options::Option<long> maxLightsOption;
    OptionsUtil::Options::Option<long> aiGridDrawRadiusOption;
    OptionsUtil::Options::Option<double> aiGridFloatingHeightOption;

    // Audio channel volumes are driven by global options (the source of truth, persisted).
    // World reads the options and pushes changes to ALHelper; nothing sets channel gain directly.
    OptionsUtil::Options::Option<double> soundVolumeOptions[(size_t)LimonTypes::AudioChannel::COUNT];
    float appliedChannelVolumes[(size_t)LimonTypes::AudioChannel::COUNT] = {-1.0f, -1.0f, -1.0f, -1.0f};
    void applyAudioVolumeOptionsIfChanged();
    // Since walltime is way bigger than game time if game pauses/world changes, we can't use single queue.
    std::priority_queue<TimedEvent, std::vector<TimedEvent>, std::greater<>> gameTimeEvents;
    std::priority_queue<TimedEvent, std::vector<TimedEvent>, std::greater<>> wallTimeEvents;
    long timedEventHandleIndex = 1;//we don't need to keep them, just have them unique

    std::map<uint32_t, GUIRenderable*> guiElements;
    std::map<uint32_t, TriggerObject*> triggers;
    std::vector<ActionForOnload* > onLoadActions;
    std::vector<AnimationCustom> loadedAnimations;
    std::set<Renderable*> onLoadAnimations;//Those renderables animations should be loaded and started on load
    std::unordered_map<Renderable*, AnimationStatus*> activeAnimations;
    std::unordered_map<uint32_t, std::unique_ptr<Sound>> sounds;
    AnimationSequenceInterface* animationInProgress = nullptr;
    std::vector<Light *> lights;
    int32_t directionalLightIndex = -1;
    glm::vec3 lastLightUpdatePlayerPosition = glm::vec3(0,0,0);
    std::vector<Light *> activeLights; //this contains redundant pointers at most MAX_LIGHT elements, from lights array.
    std::vector<Light *> pendingLightRemovals; //If user tries to remove a light, we wanna do it at frame start. This is the list to remove.
    std::vector<GUILayer *> guiLayers;
    std::unordered_map<uint32_t, ActorInterface*> actors;
    AIMovementGrid *grid = nullptr;
    SkyBox *sky = nullptr;
    GraphicsInterface* graphicsWrapper;
    ALHelper *alHelper;
    std::string name;
    std::string loadingImage;
    std::string quitWorldName;
    ALHelper::DistanceModel soundDistanceModel = ALHelper::DistanceModel::LINEAR_CLAMPED;

    uint32_t simulatedTicks = 0; //Only increases when simulation is on.
    uint32_t gameTime = 0;
    uint32_t wallTime = 0;
    //only grows as models are added, deleting or moving them never shrinks it
    glm::vec3 worldAABBMin= glm::vec3(std::numeric_limits<float>::max());
    glm::vec3 worldAABBMax = glm::vec3(std::numeric_limits<float>::lowest());

    FontManager fontManager;

    PlayerInfo startingPlayer;
    PhysicalPlayer* physicalPlayer = nullptr;
    Model* playerPlaceHolder = nullptr;
    FreeCursorPlayer* editorPlayer = nullptr;
    FreeMovingPlayer* debugPlayer = nullptr;
    MenuPlayer* menuPlayer = nullptr;
    Player* currentPlayer = nullptr;
    Player* beforePlayer = nullptr;
    const Player::WorldSettings* currentPlayersSettings = nullptr;

    Camera* playerCamera = nullptr;// Concrete type (perspective/orthographic) follows the active attachment's projection.

    // Creates or swaps playerCamera
    // re-registering it with the visibility manager
    void activateCameraAttachment(CameraAttachment* attachment);

    // Feed the active camera rig its attachment-target transform before the camera reads pose.
    void feedActiveCameraRig();

    // Many camera rigs may exist in a world; at most one is active (drives the player camera) at a time.
    std::vector<std::unique_ptr<CameraRig>> cameraRigs;
    CameraRig* activeCameraRig = nullptr;
    CameraAttachment::ProjectionParameters activeProjectionParameters;//what the player camera was built with, prepareFrame compares against it

    //the one player that owns ID 1 and carries the attachments, whichever player is current
    Player* getStartingPlayer() const;
    void addCameraRig(std::unique_ptr<CameraRig> rig);
    CameraRig* findCameraRigByID(uint32_t id) const;
    // Make rig the active camera (nullptr deactivates, reverting to the player's own camera).
    void activateCameraRig(CameraRig* rig);
    void removeCameraRig(uint32_t rigID);
    //std::vector<Camera*> allCameras;//the info about all cameras is inferred by culling results, might need fixing.
    BulletDebugDrawer *debugDrawer;

    GUILayer *apiGUILayer;
    GUIText* renderCounts;
    GUICursor* cursor;
    GUIButton *hoveringButton = nullptr;
    GUITextDynamic* debugOutputGUI;

    btGhostPairCallback *ghostPairCallback;
    btOverlapFilterCallback *hierarchyFilterCallback;
    btDiscreteDynamicsWorld *dynamicsWorld;
    std::vector<btRigidBody *> rigidBodies;

    LimonAPI* apiInstance = nullptr;
    WorldAPIAccessor* apiAccessor = nullptr;

    btBroadphaseInterface *broadphase;
    btDefaultCollisionConfiguration *collisionConfiguration;
    btCollisionDispatcher *dispatcher;
    btSequentialImpulseConstraintSolver *solver;

    std::shared_ptr<QuadRender> quadRender;
    std::map<uint32_t, SDL2MultiThreading::Thread*> routeThreads;

    bool guiPickMode = false;
    bool showProfilerOverlay = false;
    enum class QuitResponse
    {
        QUIT_GAME,
        RETURN_PREVIOUS,
        LOAD_WORLD
    };
    QuitResponse currentQuitResponse = QuitResponse::QUIT_GAME;
    std::shared_ptr<GraphicsPipeline> renderPipeline = nullptr;
    std::shared_ptr<GraphicsPipeline> renderPipelineBackup = nullptr;

    std::map<uint32_t, std::shared_ptr<Emitter>> emitters;
    std::map<uint32_t, std::shared_ptr<GPUParticleEmitter>> gpuParticleEmitters;
    std::unique_ptr<VisibilityManager> visibilityManager;

    /**
         * This method checks, if IDs assigned without any empty space, and any collision
         * and sets the totalObjectCount accordingly.
         * @return true if everything ok, false if not
         */
    bool verifyIDs();
    bool isIDUsed(uint32_t id) const;

    bool handlePlayerInput(InputHandler &inputHandler);

    bool checkPlayerVisibility(const glm::vec3 &from, const std::string &fromName);

    ActorInterface::ActorInformation fillActorInformation(ActorInterface *actor);

    void updateWorldAABB(glm::vec3 aabbMin, glm::vec3 aabbMax);

    void addModelToWorld(Model *xmlModel);
    //every model built for this world takes its entry from here. deleteModel is the only way such a model goes,
    //its entry lives as long as it does
    CullingEntry* allocateCullingEntry();
    void deleteModel(Model *model);
    void applyChangedTransforms();

    void untrackRigidBody(const btRigidBody *body);

    //the body joins with the collision group its current static/kinematic/dynamic state demands
    bool connectModelToPhysics(Model *model);

    //animated models near an awake dynamic body, their pose matters for physics this tick
    void collectPhysicsActivatedModels();
    void markActivatedByPair(const btCollisionObject *candidate, const btCollisionObject *other);
    void evaluatePoseOnce(uint32_t modelID);
    void updateAnimatedSleepStates();

    //ends a custom animation but keeps the object on its real parent
    void finishCustomAnimation(AnimationStatus *animationStatus);
    static void composeAnimationLocal(const Transformation &originalTransformation, const Transformation &animatedTransformation,
                                      glm::vec3 &translate, glm::vec3 &scale, glm::quat &orientation);

    //swaps in whatever this world overrides, for every mesh of the model
    void applyMaterialOverrides(Model *model);

    //the registry holds a reference for each of these, released in ~World
    void addMaterialOverride(uint64_t baseMaterialHash, const std::shared_ptr<Material> &material);

    //true when this world replaces the given material, so the editor can show it as the base it is
    bool isOverriddenBase(const Material &material) const;


    void loadModelMaterials(Model *model);

    //set once per mesh, resetting to the base first would load the textures of a base an override replaces
    void resetModelMaterials(Model *model);

    //every mesh material change goes through these, calling the Model directly leaves the editor's material list stale
    std::shared_ptr<const Material> setModelMeshMaterial(Model *model, size_t meshIndex, const std::shared_ptr<const Material> &material);
    void loadOverriddenMeshMaterial(Model *model, const std::vector<Model::MeshMaterialOverride> &customisedMeshMaterialList);
    void reloadModelWithFlip(Model *model, const std::string &flipAxes);

    bool isMaterialOverride(const std::shared_ptr<const Material> &material) const;

    //texture to what uses it. The map saves each one's color space, the editor lists them
    std::map<std::vector<std::string>, std::set<std::string>> getUsedTextures() const;

    const std::unordered_map<uint64_t, std::shared_ptr<Material>>& getMaterialOverrides() const {
        return materialOverrides;
    }

    bool addGUIElementToWorld(GUIRenderable *guiRenderable, GUILayer *guiLayer);

    btVector3 extendRayToWorldAABB(glm::vec3 from, glm::vec3 direction) const;
    GameObject* rayCastClosest(glm::vec3 from, glm::vec3 direction,int collisionType, int filterMask,
                                     glm::vec3 *collisionPosition = nullptr, glm::vec3 *collisionNormal = nullptr) const;
    GameObject* rayCastClosestOther(glm::vec3 from, glm::vec3 direction, int collisionType, int filterMask, const GameObject* ignoreObject,
                                     glm::vec3 *collisionPosition, glm::vec3 *collisionNormal) const;
    GameObject *getPointedObject(int collisionType, int filterMask,
                                 glm::vec3 *collisionPosition = nullptr, glm::vec3 *collisionNormal = nullptr) const;

    void addActor(ActorInterface *actor);

    //start point order: an AI actor's position if one set it, the player position, the ground under the top center of the world aabb
    void createGridFrom(const glm::vec3 &aiGridStartPoint, bool isAIGridStartPointSet);
    float getAIGridFloatingHeight() const;//a loaded grid brings its own, the option is for worlds without one

    void setSky(SkyBox *skyBox);

    bool addLight(Light *light);//if try to add a second directional light, it will return false, caller needs to delete.
    void addSound(Sound* sound);

    void setupRenderForPipeline() const;

    World(const std::string &name, PlayerInfo startingPlayerType, InputHandler *inputHandler,
          std::shared_ptr<AssetManager> assetManager, OptionsUtil::Options *options, ProfilerSystem* profilerSystem, FrameTimeTracker* frameTimeTracker,
          const FrameResourceHandles* frameResourceHandles, const PackagingCallbacks *packagingCallbacks,
          LimonAPI *limonAPI);

    void afterLoadFinished();
    void refreshRenderTagBits();

    void switchPlayer(Player* targetPlayer, InputHandler &inputHandler);
    void createEditorPlayerIfMissing(InputHandler &inputHandler);
    //every swap after construction goes through here, culling keeps per stage tag lists of the old pipeline otherwise
    void activateRenderPipeline(const std::shared_ptr<GraphicsPipeline> &pipeline);

    void setVisibilityAndPutToSets(PhysicalRenderable *PhysicalRenderable, bool removePossible);

    void setLightVisibilityAndPutToSets(size_t currentLightIndex, PhysicalRenderable *PhysicalRenderable, bool removePossible);

    bool handleQuitRequest();

    //API methods
    Model* findModelByID(uint32_t modelID) const;
    Attachable* findAttachableByID(uint32_t objectID) const;

    std::vector<LimonTypes::GenericParameter>
    fillRouteInformation(std::vector<LimonTypes::GenericParameter> parameters) const;
    /**
     * Clean up before a model is removed
     */
    void clearWorldRefsBeforeAttachment(PhysicalRenderable *attachment, bool removeChildren, bool forRemoval);

    std::vector<size_t> getLightIndexes(Light::LightTypes lightType) const {
        std::vector<size_t> lights;
        for (unsigned int i = 0; i < activeLights.size(); ++i) {
            if(activeLights[i]->getLightType() != lightType) {
                continue;
            }
            lights.emplace_back(i);
        }
        return lights;
    }

    void ImGuiFrameSetup(std::shared_ptr<GraphicsProgram> graphicsProgram, const std::string& cameraName[[gnu::unused]], const std::vector<HashUtil::HashedString> &tags [[gnu::unused]], RenderOrder renderOrder [[gnu::unused]]);

    void renderLight(unsigned int lightIndex, unsigned int renderLayer, const std::shared_ptr<GraphicsProgram> &renderProgram, const std::vector<HashUtil::HashedString> &tags) const;
    void renderParticleEmitters(const std::shared_ptr<GraphicsProgram>& renderProgram, const std::string &cameraName [[gnu::unused]], const std::vector<HashUtil::HashedString> &tags [[gnu::unused]], RenderOrder renderOrder [[gnu::unused]]) const;
    void renderGPUParticleEmitters(const std::shared_ptr<GraphicsProgram>& renderProgram, const std::string &cameraName [[gnu::unused]], const std::vector<HashUtil::HashedString> &tags [[gnu::unused]], RenderOrder renderOrder [[gnu::unused]]) const;
    void renderGUIImages(const std::shared_ptr<GraphicsProgram>& renderProgram, const std::string &cameraName [[gnu::unused]], const std::vector<HashUtil::HashedString> &tags [[gnu::unused]], RenderOrder renderOrder [[gnu::unused]]) const;
    void renderGUITexts(const std::shared_ptr<GraphicsProgram>& renderProgram, const std::string &cameraName [[gnu::unused]], const std::vector<HashUtil::HashedString> &tags [[gnu::unused]], RenderOrder renderOrder [[gnu::unused]]) const;
    void renderSky(const std::shared_ptr<GraphicsProgram>& renderProgram, const std::string &cameraName [[gnu::unused]], const std::vector<HashUtil::HashedString> &tags [[gnu::unused]], RenderOrder renderOrder [[gnu::unused]]) const;
    void renderDebug(const std::shared_ptr<GraphicsProgram>& renderProgram, const std::string &cameraName [[gnu::unused]], const std::vector<HashUtil::HashedString> &tags [[gnu::unused]], RenderOrder renderOrder [[gnu::unused]]) const;


    std::vector<std::shared_ptr<GraphicsProgram>> getAllAvailablePrograms();
    void getAllAvailableProgramsRecursive(const AssetTreeManager::AvailableAssetsNode * currentNode, std::vector<std::shared_ptr<GraphicsProgram>> &programs);

    void renderCameraByTag(const std::shared_ptr<GraphicsProgram>& renderProgram, const std::string &cameraName, const std::vector<HashUtil::HashedString> &tags, RenderOrder renderOrder) const;

public:
    ~World();

    void play(InputHandler &, uint32_t wallTimeMs);

    // prepares rendering part, after simulation. Only happens once per render frame, unlike simulation, which can run multiple times
    // in case of low framerate to catch up
    void prepareFrame();

    //every rendered frame, tick or not, because each buffer swap leaves the frame resources on a copy with old data
    void uploadFrameData();

    void render();

    uint32_t getNextObjectID() {
        if(unusedIDs.size() > 0) {
            uint32_t id = unusedIDs.front();
            unusedIDs.pop();
            return id;
        }
        return nextWorldID++;
    }

    uint32_t getNextRigId() {
        return nextRigID++;
    }

    std::string getName();

    RenderMethods buildRenderMethods();

    /************************************ Methods LimonAPI exposes *************/
    void setupForPlay(InputHandler &inputHandler);

    void setupForPauseOrStop();

    void setupForUnpause();

    void checkAndRunTimedEvents();

    void animateCustomAnimations();

    void updateActiveLights(bool forceUpdate = false);
    // Removes the lights that were suppose to be removed, but was waiting for new frame
    bool applyPendingLightRemovals();
    void fillLightBlock();
    //PreviewRenderer fills its own blocks with this too
    void fillPlayerBlock(UniformBlockData &playerBlock, const glm::vec3 &cameraPosition, const glm::mat4 &cameraMatrix, const glm::mat4 &projectionMatrix) const;

    void
    removeActiveCustomAnimation(const AnimationCustom &animationToRemove, AnimationStatus *animationStatusToRemove,
                                float animationTime);

    static bool getNameOfTexture(void* data, int index, const char** outText) {
        auto& textures = *static_cast<std::vector<std::shared_ptr<Texture>>*>(data);
        if(index < 0 || (size_t)index >= textures.size()) {
            return false;
        }
        auto it = textures.begin();
        for (int i = 0; i < index; ++i) {
            it++;
        }

        *outText = it->get()->getName().c_str();
        return true;

    }

};

#endif //LIMONENGINE_WORLD_H
