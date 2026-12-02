//
// Created by Engin Manap on 13.02.2016.
//


#include "World.h"
#include "Assets/AssetTreeManager.h"
#include "WorldAPIAccessor.h"
#include <Graphics/GraphicsPipeline.h>
#include "NodeEditorExtensions/PipelineStageExtension.h"
#include "Material.h"

#include "Camera/PerspectiveCamera.h"
#include "Camera/OrthographicCamera.h"
#include "limonAPI/CameraExtensionInterface.h"
#include "GameObjects/CameraRig.h"
#include "BulletDebugDrawer.h"
#include "AI/AIMovementGrid.h"

#include "GameObjects/Players/FreeCursorPlayer.h"
#include "GameObjects/Players/FreeMovingPlayer.h"
#include "GameObjects/Players/PhysicalPlayer.h"
#include "GameObjects/Players/MenuPlayer.h"
#include "GameObjects/Players/EditorPlayer.h"
#include "GameObjects/Light.h"
#include "GUI/GUILayer.h"
#include "GUI/GUITextBase.h"
#include "GUI/GUITextDynamic.h"
#include "ImGuiHelper.h"
#include "GameObjects/TriggerObject.h"
#include "Assets/Animations/AnimationCustom.h"
#include "AnimationSequencer.h"
#include "GUI/GUICursor.h"
#include "GameObjects/GUIText.h"
#include "GameObjects/GUIButton.h"
#include "GameObjects/ModelGroup.h"
#include "Graphics/PostProcess/QuadRender.h"
#include "Editor/Editor.h"
#include "Editor/ProfilerUI.h"
#include "Occlusion/RenderList.h"
#include "Occlusion/VisibilityManager.h"
#include "Profiler/ProfilerMacros.h"
#include "Profiler/RenderProfileScope.h"
#include "Utils/FrameTimeTracker.h"
#include "Utils/HardCodedTags.h"
#include "XMLHelper.h"
#include "GamePlay/APISerializer.h"
#include "Package/FileAccessPolicy.h"
#include "Package/EngineDataFiles.h"

const std::map<World::PlayerInfo::Types, std::string> World::PlayerInfo::typeNames =
    {
            { Types::PHYSICAL_PLAYER, "Physical"},
            { Types::DEBUG_PLAYER, "Debug"},
            { Types::EDITOR_PLAYER, "Editor"},
            { Types::MENU_PLAYER, "Menu" }
    };

void World::PlayerInfo::serialize(tinyxml2::XMLDocument &document, tinyxml2::XMLNode *worldNode) const {
    tinyxml2::XMLElement *playerNode = document.NewElement("Player");
    tinyxml2::XMLElement *playerType = document.NewElement("Type");
    playerType->SetText(typeToString().c_str());
    playerNode->InsertEndChild(playerType);

    tinyxml2::XMLElement *playerPosition = document.NewElement("Position");
    XMLHelper::writeVec3(document, playerPosition, position);
    playerNode->InsertEndChild(playerPosition);

    tinyxml2::XMLElement *playerOrientation = document.NewElement("Orientation");
    XMLHelper::writeVec3(document, playerOrientation, orientation);
    playerNode->InsertEndChild(playerOrientation);

    tinyxml2::XMLElement *playerExtension = document.NewElement("ExtensionName");
    playerExtension->SetText(extensionName.c_str());
    playerNode->InsertEndChild(playerExtension);

    tinyxml2::XMLElement *playerExtensionParameters = document.NewElement("ExtensionParameters");
    for (size_t i = 0; i < parameters.size(); ++i) {
        APISerializer::serializeParameterRequest(parameters[i], document, playerExtensionParameters, i);
    }
    playerNode->InsertEndChild(playerExtensionParameters);
    worldNode->InsertEndChild(playerNode);
}

void World::setupRenderForPipeline() const {
}

/**
 * We don't want attachments to an object, to try to collide with the parent. We use this method to prevent it.
 * We are setting the userIndex for marking the objects, then we filter those in the broad phase
 */
struct HierarchyFilterCallback : public btOverlapFilterCallback {
    bool needBroadphaseCollision(btBroadphaseProxy* proxy0, btBroadphaseProxy* proxy1) const override {
        bool collides = (proxy0->m_collisionFilterGroup & proxy1->m_collisionFilterMask) != 0;
        collides = collides && (proxy1->m_collisionFilterGroup & proxy0->m_collisionFilterMask);
        if (!collides) {
            return false;
        }
        //group/mask first, so the common reject never touches the collision objects
        int rootIndex0 = static_cast<const btCollisionObject*>(proxy0->m_clientObject)->getUserIndex();
        int rootIndex1 = static_cast<const btCollisionObject*>(proxy1->m_clientObject)->getUserIndex();
        return rootIndex0 <= 0 || rootIndex0 != rootIndex1;
    }
};

World::World(const std::string &name, PlayerInfo startingPlayerType, InputHandler *inputHandler,
                std::shared_ptr<AssetManager> assetManager, OptionsUtil::Options *options, ProfilerSystem* profilerSystem, FrameTimeTracker* frameTimeTracker,
                const FrameResourceHandles* frameResourceHandles, const PackagingCallbacks *packagingCallbacks,
                LimonAPI *limonAPI)
        : assetManager(assetManager), options(options), profilerSystem(profilerSystem), frameTimeTracker(frameTimeTracker),
        frameResourceHandles(frameResourceHandles), packagingCallbacks(packagingCallbacks),
        graphicsWrapper(assetManager->getGraphicsWrapper()), renderContext(graphicsWrapper), alHelper(assetManager->getAlHelper()), name(name),
        fontManager(graphicsWrapper), startingPlayer(startingPlayerType) {
    // apiAccessor is an indirection, in case someone wants to use it while construction, we need it first
    apiAccessor = new WorldAPIAccessor(this, limonAPI);
    editor = std::make_unique<Editor>(this);

    // physics init
    broadphase = new btDbvtBroadphase();
    ghostPairCallback = new btGhostPairCallback();
    broadphase->getOverlappingPairCache()->setInternalGhostPairCallback(
            ghostPairCallback);    // Needed once to enable ghost objects inside Bullet

    collisionConfiguration = new btDefaultCollisionConfiguration();
    dispatcher = new btCollisionDispatcher(collisionConfiguration);

    solver = new btSequentialImpulseConstraintSolver;

    dynamicsWorld = new btDiscreteDynamicsWorld(dispatcher, broadphase, solver, collisionConfiguration);
    //bullet skips sleeping bodies now, which every static one is. A moved one is refreshed by WorldAPIAccessor::refreshBroadphaseAabbs
    dynamicsWorld->setForceUpdateAllAabbs(false);
    hierarchyFilterCallback = new HierarchyFilterCallback();
    dynamicsWorld->getPairCache()->setOverlapFilterCallback(hierarchyFilterCallback);
    dynamicsWorld->setGravity(btVector3(0, -10, 0));
    debugDrawer = new BulletDebugDrawer(assetManager, options);
    dynamicsWorld->setDebugDrawer(debugDrawer);
    dynamicsWorld->getDebugDrawer()->setDebugMode(dynamicsWorld->getDebugDrawer()->DBG_NoDebug);
    //dynamicsWorld->getDebugDrawer()->setDebugMode(dynamicsWorld->getDebugDrawer()->DBG_MAX_DEBUG_DRAW_MODE);

    apiGUILayer = new GUILayer(graphicsWrapper, debugDrawer, 1);
    apiGUILayer->setDebug(false);

    renderCounts = new GUIText(graphicsWrapper, getNextObjectID(), "Render Counts",
                               fontManager.getFont(EngineDataFiles::DEBUG_FONT, 16), "0", glm::vec3(204, 204, 0));
    renderCounts->set2dWorldTransform(glm::vec2(options->getScreenWidth() - 170, options->getScreenHeight() - 36), 0);

    cursor = new GUICursor(graphicsWrapper, assetManager, EngineDataFiles::CROSSHAIR);

    cursor->set2dWorldTransform(glm::vec2(options->getScreenWidth()/2.0f, options->getScreenHeight()/2.0f), 0);

    debugOutputGUI = new GUITextDynamic(graphicsWrapper, fontManager.getFont(EngineDataFiles::DEFAULT_FONT, 16),
                                        glm::vec3(0, 0, 0), 640, 380, options);
    debugOutputGUI->set2dWorldTransform(glm::vec2(320, options->getScreenHeight()-200), 0.0f);

    //the starting player is the one that owns the ID and carries the attachments, the modes switched into don't
    switch(startingPlayer.type) {
        case PlayerInfo::Types::PHYSICAL_PLAYER:
            physicalPlayer = new PhysicalPlayer(options, cursor, startingPlayer.position, startingPlayer.orientation, LimonAPI::PLAYER_OBJECT_ID);
            currentPlayer = physicalPlayer;
            break;
        case PlayerInfo::Types::DEBUG_PLAYER:
            debugPlayer = new FreeMovingPlayer(options, cursor, startingPlayer.position, startingPlayer.orientation, LimonAPI::PLAYER_OBJECT_ID);
            currentPlayer = debugPlayer;
            break;
        case PlayerInfo::Types::EDITOR_PLAYER:
            editorPlayer = new EditorPlayer(options, cursor, startingPlayer.position, startingPlayer.orientation, inputHandler, LimonAPI::PLAYER_OBJECT_ID);
            currentPlayer = editorPlayer;
            break;
        case PlayerInfo::Types::MENU_PLAYER:
            menuPlayer = new MenuPlayer(options, cursor, startingPlayer.position, startingPlayer.orientation, LimonAPI::PLAYER_OBJECT_ID);
            currentPlayer = menuPlayer;
            break;
    }
    currentPlayer->updateTransformation();

    quadRender = std::make_shared<QuadRender>(graphicsWrapper);
    visibilityManager = std::make_unique<VisibilityManager>(this);
    //FIXME adding camera after dynamic world because static only world is needed for ai movement grid generation
    activateCameraAttachment(currentPlayer->getCameraAttachment());//creates playerCamera + registers it
    currentPlayer->registerToPhysicalWorld(dynamicsWorld, COLLIDE_PLAYER,
                                           COLLIDE_MODELS | COLLIDE_TRIGGER_VOLUME | COLLIDE_EVERYTHING,
                                           COLLIDE_MODELS | COLLIDE_EVERYTHING, worldAABBMin,
                                           worldAABBMax);
    switchPlayer(currentPlayer, *inputHandler); //switching to itself, to set the states properly. It uses camera so done after camera creation

    OptionsUtil::Options::Option<std::string> renderPipelineOption = options->getOption<std::string>(HASH("render_pipeline"));
    std::vector<std::string> pipelineLoadErrors;
    renderPipeline = GraphicsPipeline::deserialize(renderPipelineOption.getOrDefault(""), graphicsWrapper, assetManager, options, buildRenderMethods(), pipelineLoadErrors);

    if(renderPipeline == nullptr) {
        //use default if no custom is found
        std::cerr << "Render pipeline can't be used, loading default." << std::endl;
        renderPipeline = GraphicsPipeline::deserialize("./Engine/renderPipeline.xml", graphicsWrapper, assetManager, options, buildRenderMethods(), pipelineLoadErrors);
    }
    if(renderPipeline == nullptr) {
        //only draws ImGui, so the editor is still there to fix the pipeline
        std::cerr << "Default render pipeline can't be used either, loading the editor only pipeline." << std::endl;
        renderPipeline = GraphicsPipeline::deserialize("./Engine/imguiOnlyRenderPipeline.xml", graphicsWrapper, assetManager, options, buildRenderMethods(), pipelineLoadErrors);
        if (renderPipeline == nullptr) {
            std::cerr << "Editor only render pipeline can't be loaded, please check if your installation is correct. Exiting" << std::endl;
            std::exit(-1);
        }
        setupRenderForPipeline();
        createEditorPlayerIfMissing(*inputHandler);
        switchPlayer(editorPlayer, *inputHandler);
        editor->showPipelineFallback(renderPipeline, pipelineLoadErrors);
    } else {
        setupRenderForPipeline();
    }
    editor->extractPipelineStages(*renderPipeline);

    onLoadActions.push_back(new ActionForOnload());//this is here for editor, as if no action is added, editor would fail to allow setting the first one.

    modelIndicesBuffer.reserve(NR_MAX_MODELS);
    cullingEntries.reserve(NR_MAX_MODELS);//models hold pointers into it, it can never reallocate
    tempRenderedObjectsSet.reserve(NR_MAX_MODELS);

    renderInformationsOption = options->getOption<bool>(HASH("debug_renderInformations"));
    maxLightsOption = options->getOption<long>(HASH("performance_maximumLights"));
    aiGridDrawRadiusOption = options->getOption<long>(HASH("debug_aiGridDrawRadius"));
    aiGridFloatingHeightOption = options->getOption<double>(HASH("ai_gridFloatingHeight"));
    activeLights.reserve(maxLightsOption.getOrDefault(4));

    soundVolumeOptions[(size_t)LimonTypes::AudioChannel::MASTER]  = options->getOption<double>(HASH("audio_volumeMaster"));
    soundVolumeOptions[(size_t)LimonTypes::AudioChannel::MUSIC]   = options->getOption<double>(HASH("audio_volumeMusic"));
    soundVolumeOptions[(size_t)LimonTypes::AudioChannel::SFX]     = options->getOption<double>(HASH("audio_volumeSFX"));
    soundVolumeOptions[(size_t)LimonTypes::AudioChannel::SPEECH]  = options->getOption<double>(HASH("audio_volumeSpeech"));
    soundVolumeOptions[(size_t)LimonTypes::AudioChannel::AMBIENT] = options->getOption<double>(HASH("audio_volumeAmbient"));
}

void World::applyAudioVolumeOptionsIfChanged() {
    // Options are the source of truth; push any changes down to the audio mixer. Cheap no-op when unchanged.
    for (size_t channel = 0; channel < (size_t)LimonTypes::AudioChannel::COUNT; ++channel) {
        float volume = (float)soundVolumeOptions[channel].getOrDefault(1.0);
        if (volume != appliedChannelVolumes[channel]) {
            alHelper->setChannelGain((LimonTypes::AudioChannel)channel, volume);
            appliedChannelVolumes[channel] = volume;
        }
    }
}

   RenderMethods World::buildRenderMethods() {
       RenderMethods renderMethods;

       renderMethods.renderParticleEmitters             = std::bind(&World::renderParticleEmitters,                     this,               std::placeholders::_1, std::placeholders::_2);
       renderMethods.renderGPUParticleEmitters          = std::bind(&World::renderGPUParticleEmitters,                  this,               std::placeholders::_1, std::placeholders::_2);
       renderMethods.renderGUITexts                     = std::bind(&World::renderGUITexts,                             this,               std::placeholders::_1, std::placeholders::_2);
       renderMethods.renderGUIImages                    = std::bind(&World::renderGUIImages,                            this,               std::placeholders::_1, std::placeholders::_2);
       renderMethods.renderEditor                       = std::bind(&World::ImGuiFrameSetup,                            this,               std::placeholders::_1, std::placeholders::_2);
       renderMethods.renderSky                          = std::bind(&World::renderSky,                                  this,               std::placeholders::_1, std::placeholders::_2);
       renderMethods.renderDebug                        = std::bind(&World::renderDebug,                                this,               std::placeholders::_1, std::placeholders::_2);
       renderMethods.renderCameraByTag                  = std::bind(&World::renderCameraByTag,                          this,               std::placeholders::_1, std::placeholders::_2);
       renderMethods.fillRenderContext                  = std::bind(&World::fillRenderContext,                          this,               std::placeholders::_1, std::placeholders::_2, std::placeholders::_3);
       renderMethods.limonAPI                           = apiInstance;
       renderMethods.renderQuad                         = std::bind(&QuadRender::render,                                this->quadRender,   std::placeholders::_1, std::placeholders::_2);

       renderMethods.renderLight = std::bind(&World::renderLight, this, std::placeholders::_1, std::placeholders::_2);
       return renderMethods;
   }

   bool World::checkPlayerVisibility(const glm::vec3 &from, const std::string &fromName) {
     //FIXME this debug draw creates a flicker, because we redraw frames that surpass 60. we need duration for debug draw to prevent it
     //debugDrawer->drawLine(GLMConverter::GLMToBlt(from), camera.getRigidBody()->getCenterOfMassPosition(), btVector3(1,0,0));
     btCollisionWorld::AllHitsRayResultCallback RayCallback(GLMConverter::GLMToBlt(from), GLMConverter::GLMToBlt(currentPlayer->getPosition()));

     dynamicsWorld->rayTest(
             GLMConverter::GLMToBlt(from),
             GLMConverter::GLMToBlt(currentPlayer->getPosition()),
             RayCallback
     );


     if (RayCallback.hasHit()) {
         btVector3 closestDistance = btVector3(std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max());
         bool hasSeen = false;
         for (int i = 0; i < RayCallback.m_collisionObjects.size(); ++i) {//it turns out, the hits are not ordered, so keep what we see
             btVector3 distance = RayCallback.m_hitPointWorld[i] - RayCallback.m_rayFromWorld;
             if(distance.length2() < closestDistance.length2()) {//length2 doesn't invoke sqtr, so it should be faster
                 GameObject *gameObject = static_cast<GameObject *>(RayCallback.m_collisionObjects[i]->getUserPointer());
                 if(gameObject->getName() == fromName) {
                     continue; //self should not change closest hit
                 }
                 closestDistance = distance;
                 if (gameObject->getTypeID() != GameObject::ObjectTypes::PLAYER && gameObject->getTypeID() != GameObject::ObjectTypes::TRIGGER ) { //trigger is ghost, so it should not block
                     if(hasSeen) {
                         //means we saw the player, and this is closer than player
                         return false;
                     }
                 }
                 if (gameObject->getTypeID() == GameObject::ObjectTypes::PLAYER) {
                     hasSeen = true;
                 }
             }
         }

         return hasSeen;
     }
     return false;//if ray did not hit anything, return false. This should never happen
 }

 /**
  * Simulates given time (it should be constantant), reads input, animates models etc.
  * Returns true if quit requested.
  * @param simulationTimeFrame
  * @param inputHandler
  * @return
  */
 void World::play(InputHandler &inputHandler, uint32_t wallTimeMs) {
    // we need to apply the defferred aseet changes, like convertion to limonmodel, or LOD overrides.
    // If we put it after the editor update, quit request would have skipped the limonModel conversion, so in the beginning.
    editor->applyPendingCommands();
    editor->applyDeferredAssetChanges();
    PROFILE_SIMULATION("World::play");
     {
         PROFILE_SIMULATION("World::play::PlayerInput");
         editor->update(inputHandler);
     }

     this->wallTime = wallTimeMs;
     //Seperating physics step and visibility, because physics is used by camera, and camera is used by visibility
     if(currentPlayersSettings->worldSimulation) {
         ++simulatedTicks;
         //we used 1000 but that causes calculation to overflow around 20 hours. using ULL so calculation itself will be 64 bits, then 60*20 hours is like 2 months, so we don't care
         gameTime = (uint32_t)(simulatedTicks * 1000ULL / TICK_PER_SECOND);
         {
             PROFILE_SIMULATION("World::play::PhysicsSimulation");
             dynamicsWorld->stepSimulation(1.0f / TICK_PER_SECOND, 0);
         }
         {
             PROFILE_SIMULATION("World::play::PlayerPhysicsSync");
             currentPlayer->processPhysicsWorld(dynamicsWorld);
         }
     }
     {
         PROFILE_SIMULATION("World::play::TimedEvents");
         checkAndRunTimedEvents();//no londer requires to be in world simulation, because it checks both game time and wall time now
     }
     applyAudioVolumeOptionsIfChanged();
     currentPlayer->updateTransformation();
     // Feed the active rig its attachment-target transform, or sync the player's default camera if no rig is active.
     feedActiveCameraRig();
     if(currentPlayersSettings->worldSimulation) {
         {
             PROFILE_SIMULATION("World::play::Emitters");
             for(const auto& emitter:emitters) {
                 emitter.second->setupForTime(gameTime);
             }

             for(const auto& gpuEmitter:gpuParticleEmitters) {
                 gpuEmitter.second->setupForTime(gameTime);
             }
         }
         {
             PROFILE_SIMULATION("World::play::Triggers");
             for(auto trigger = triggers.begin(); trigger != triggers.end(); trigger++) {
                 trigger->second->checkAndTrigger();
             }
         }
         animateCustomAnimations();
         {
             PROFILE_SIMULATION("World::play::Actors");//self time here is the actor code, fillActorInformation has its own zone
             for(auto actorIt = actors.begin(); actorIt != actors.end(); ++actorIt) {
                 ActorInterface::ActorInformation information = fillActorInformation(actorIt->second);
                 actorIt->second->play(gameTime, information);
             }
         }
         {
             PROFILE_SIMULATION("World::play::TransformFromPhysics");
             //bullet's own list of bodies that can move, walking every object costs a cache miss each
             btAlignedObjectArray<btRigidBody*>& movableBodies = dynamicsWorld->getNonStaticRigidBodies();
             for (int bodyIndex = 0; bodyIndex < movableBodies.size(); ++bodyIndex) {
                 btRigidBody* body = movableBodies[bodyIndex];
                 if (body->isKinematicObject() || !body->isActive()) {
                     continue;
                 }
                 Model* model = dynamic_cast<Model*>(static_cast<GameObject*>(body->getUserPointer()));//the player capsule is in the list too
                 if (model != nullptr) {
                     model->updateTransformFromPhysics();
                 }
             }
         }

         {
             PROFILE_SIMULATION("World::play::AnimationClocks");
             //the dense array holds every model in the world, connected or not, so no animated model loses its clock
             for (const CullingEntry& cullingEntry : cullingEntries) {
                 if (cullingEntry.animated) {
                     cullingEntry.model->advanceAnimationClock(gameTime);
                 }
             }
         }
         {
             PROFILE_SIMULATION("World::play::PhysicsActivation");
             collectPhysicsActivatedModels();
         }
         {
             PROFILE_SIMULATION("World::play::EvaluatePoses");
             tempRenderedObjectsSet.clear();//models whose pose is already evaluated this tick
             for (const auto &visibility: visibilityManager->getCullingResults()) {
                 for (auto &visibleTags: *visibility.second){
                     tempModelsNeedingPose.clear();
                     visibleTags.second.collectModelsNeedingPose(tempModelsNeedingPose);
                     for (uint32_t modelID : tempModelsNeedingPose) {
                         evaluatePoseOnce(modelID);
                     }
                 }
             }
             for (uint32_t modelID : physicsSimulationActiveModels) {
                 evaluatePoseOnce(modelID);
             }
             for (uint32_t modelID : physicsActivatedModels) {
                 evaluatePoseOnce(modelID);
             }
         }
         {
             PROFILE_SIMULATION("World::play::AnimatedSleepStates");
             updateAnimatedSleepStates();
         }
     }

    {
        PROFILE_SIMULATION("World::play::GUI");//menu interaction raycasts every tick
        for (unsigned int i = 0; i < guiLayers.size(); ++i) {
            guiLayers[i]->setupForTime(gameTime);
        }
        debugOutputGUI->setupForTime(wallTime);//logger is global, so no game time for it

        if(currentPlayersSettings->menuInteraction) {
            GUIButton* button = nullptr;

            GameObject* pointed = this->getPointedObject(COLLIDE_EVERYTHING, ~(COLLIDE_NOTHING));
            if(pointed != nullptr && pointed->getTypeID() == GameObject::ObjectTypes::GUI_BUTTON) {
                button = dynamic_cast<GUIButton*>(pointed);
            }

            if(button != nullptr) {
                if(this->hoveringButton != button) {
                    if(this->hoveringButton != nullptr) {
                        this->hoveringButton->setOnHover(false);
                        this->hoveringButton->setOnClick(false);
                    }
                }
                this->hoveringButton = button;
                button->setOnHover(true);
                if(inputHandler.getInputStates().getInputStatus(InputActions::MOUSE_BUTTON_LEFT)) {
                    if(inputHandler.getInputStates().getInputEvents(InputActions::MOUSE_BUTTON_LEFT)) {
                        button->setOnClick(true);
                    }
                } else {
                    button->setOnClick(false);
                }
            } else {
                if(this->hoveringButton != nullptr) {
                    this->hoveringButton->setOnHover(false);
                    this->hoveringButton->setOnClick(false);
                }
            }
        }
    }
}

void World::prepareFrame() {
    PROFILE_VISIBILITY("World::prepareFrame");
    {
        PROFILE_VISIBILITY("World::prepareFrame::playerCamera");
        CameraAttachment* playerCameraAttachment = currentPlayer->getCameraAttachment();
        if (playerCameraAttachment->isDirty() && playerCameraAttachment->getProjection() != activeProjectionParameters) {
            activateCameraAttachment(playerCameraAttachment);//otherwise fov/zoom/type changes are only seen when a rig is activated
        }
        const bool cameraDirty = playerCamera->isDirty();
        //only the non const getter recalculates, and it is only needed when dirty
        const glm::mat4& cameraMatrix = cameraDirty ? playerCamera->getCameraMatrix() : playerCamera->getCameraMatrixConst();
        if(cameraDirty) {
            alHelper->setListenerPositionAndOrientation(playerCamera->getPosition(), playerCamera->getCenter(), playerCamera->getUp());
        }
        //the whole block, a write of only the time would wait for the frames still reading it
        fillPlayerBlock(frameData.playerBlock, playerCamera->getPosition(), cameraMatrix, playerCamera->getProjectionMatrix());
    }

    bool lightsRemoved = applyPendingLightRemovals();
    updateActiveLights(lightsRemoved);//adds and removes light cameras, so it has to run before the culling pass
    {
        PROFILE_VISIBILITY("World::prepareFrame::stepLights");
        for (size_t j = 0; j < activeLights.size(); ++j) {
            activeLights[j]->step(gameTime, playerCamera);
        }
    }
    fillLightBlock();
    {
        PROFILE_VISIBILITY("World::prepareFrame::modelGroupAabbs");
        //the culling threads read group boxes, every move this frame has marked its group by now
        for (std::map<uint32_t, ModelGroup*>::iterator groupIt = modelGroups.begin(); groupIt != modelGroups.end(); ++groupIt) {
            if (groupIt->second->isAabbStale()) {
                groupIt->second->recomputeAabb();
            }
        }
    }
    visibilityManager->update();

    playerCamera->clearDirty();
    if(sky != nullptr) { // menu worlds don't have sky set, and WIP levels can miss it too.
        PROFILE_VISIBILITY("World::prepareFrame::stepSky");
        sky->step(playerCamera);
    }

    applyChangedTransforms();
}

void World::applyChangedTransforms() {
    PROFILE_VISIBILITY("World::applyChangedTransforms");
    {
        PROFILE_VISIBILITY("World::applyChangedTransforms::models");
        for (Model* model : pendingTransformUploads) {
            frameData.setModelTransform(model->getWorldObjectID(), model->getTransformation()->getWorldTransform());
        }
        pendingTransformUploads.clear();
    }
    {
        PROFILE_VISIBILITY("World::applyChangedTransforms::bones");
        //the culling pass filled changedBoneTransforms, only rigs that passed culling are in it
        for (auto& boneTransformPair: changedBoneTransforms) {
            frameData.setBoneTransforms(boneTransformPair.first, *(boneTransformPair.second));
        }
        changedBoneTransforms.clear();
    }
}

void World::uploadFrameData() {
    PROFILE_VISIBILITY("World::uploadFrameData");
    assetManager->uploadOneQueuedAsset();//one per frame, a model's upload is a visible hitch
    frameData.upload(graphicsWrapper, *frameResourceHandles);
    for(const auto& emitter:emitters) {
        emitter.second->uploadFrameData();
    }
    for(const auto& gpuEmitter:gpuParticleEmitters) {
        gpuEmitter.second->uploadFrameData();
    }
}

void World::animateCustomAnimations() {
    PROFILE_SIMULATION("World::animateCustomAnimations");
    // ATTENTION iterator is not increased in for, it is done manually.
    for(auto animIt = activeAnimations.begin(); animIt != activeAnimations.end();) {
        AnimationStatus* animationStatus = animIt->second;
        if(animationStatus->originChange) {
            //this means the origin has changed in editor mode, so we should update our origin of transformation.

            // First change the original transform to current, since user updated it
            //composed in local space, the original may sit on a real parent and world values would apply it twice
            glm::vec3 originTranslate, originScale;
            glm::quat originOrientation;
            composeAnimationLocal(animationStatus->originalTransformation, *animationStatus->object->getTransformation(),
                                  originTranslate, originScale, originOrientation);
            animationStatus->originalTransformation.setTransformations(originTranslate, originScale, originOrientation);

            //then remove the change from object transform.
            animationStatus->object->getTransformation()->setTransformations(glm::vec3(0.0f,0.0f,0.0f)
            , glm::vec3(1.0f,1.0f,1.0f)
            , glm::quat(1.0f,0.0f,0.0f, 0.0f));
            animationStatus->originChange = false;
        }
        const AnimationCustom* animationCustom = &loadedAnimations[animationStatus->animationIndex];
        if((animationStatus->loop ) || animationCustom->getDuration() / animationCustom->getTicksPerSecond() * 1000  + animationStatus->startTime >
                                             gameTime) {
            float ticksPerSecond;
            if (animationCustom->getTicksPerSecond() != 0) {
                ticksPerSecond = animationCustom->getTicksPerSecond();
            } else {
                ticksPerSecond = TICK_PER_SECOND;
            }
            float animationTime = fmod(((gameTime - animationStatus->startTime) / 1000.0f) * ticksPerSecond, animationCustom->getDuration());
            animationCustom->calculateTransform("", animationTime, *animationStatus->object->getTransformation());

            if(animationStatus->sound) {
                animationStatus->sound->setWorldPosition(
                animationStatus->object->getTransformation()->getTranslate());
            }
            animIt++;
        } else {
            //animation finish case, set final transform and remove
            float animationTime = animationCustom->getDuration();
            animationCustom->calculateTransform("", animationTime, *animationStatus->object->getTransformation());

            if(animationStatus->sound) {
                animationStatus->sound->stop();
            }

            finishCustomAnimation(animationStatus);

            options->getLogger()->log(Logger::log_Subsystem_ANIMATION, Logger::log_level_DEBUG, "Animation " + animationCustom->getName() + " finished, removing. ");
            delete animIt->second;
            animIt = activeAnimations.erase(animIt);

        }
    }
}

void World::collectPhysicsActivatedModels() {
    physicsActivatedModels.clear();
    //pairs exist on AABB overlap whatever the activation state, so this can't feed back through our own wake ups
    btBroadphasePairArray& pairs = dynamicsWorld->getPairCache()->getOverlappingPairArray();
    for (int pairIndex = 0; pairIndex < pairs.size(); ++pairIndex) {
        const btCollisionObject* object0 = static_cast<const btCollisionObject*>(pairs[pairIndex].m_pProxy0->m_clientObject);
        const btCollisionObject* object1 = static_cast<const btCollisionObject*>(pairs[pairIndex].m_pProxy1->m_clientObject);
        markActivatedByPair(object0, object1);
        markActivatedByPair(object1, object0);
    }
}

void World::markActivatedByPair(const btCollisionObject *candidate, const btCollisionObject *other) {
    const btRigidBody* otherBody = btRigidBody::upcast(other);
    if (otherBody == nullptr || otherBody->isStaticOrKinematicObject() || !otherBody->isActive() || !otherBody->hasContactResponse()) {
        return;
    }
    if (candidate->getUserPointer() == nullptr) {
        return;
    }
    Model* model = dynamic_cast<Model*>(static_cast<GameObject*>(candidate->getUserPointer()));
    if (model != nullptr && model->isAnimated()) {
        physicsActivatedModels.push_back(model->getWorldObjectID());
    }
}

void World::evaluatePoseOnce(uint32_t modelID) {
    if (tempRenderedObjectsSet.find(modelID) != tempRenderedObjectsSet.end()) {
        return;
    }
    objects.at(modelID)->evaluatePose();
    tempRenderedObjectsSet.insert(modelID);
}

void World::updateAnimatedSleepStates() {
    //an animated body in the physics world is always kinematic, so bullet's movable list holds every one of them
    btAlignedObjectArray<btRigidBody*>& movableBodies = dynamicsWorld->getNonStaticRigidBodies();
    for (int bodyIndex = 0; bodyIndex < movableBodies.size(); ++bodyIndex) {
        btRigidBody* body = movableBodies[bodyIndex];
        Model* model = dynamic_cast<Model*>(static_cast<GameObject*>(body->getUserPointer()));
        //parented or custom animated bodies move without their pose being evaluated, asleep they would pass through sleeping bodies
        if (model == nullptr || !model->isAnimated() || model->getParentObject() != nullptr || model->getCustomAnimation()) {
            continue;
        }
        //a kinematic body that isn't sleeping wakes everything it shares a manifold with, even a frozen one
        const bool poseEvaluated = tempRenderedObjectsSet.find(model->getWorldObjectID()) != tempRenderedObjectsSet.end();
        if (poseEvaluated && body->getActivationState() == ISLAND_SLEEPING) {
            body->forceActivationState(DISABLE_DEACTIVATION);
        } else if (!poseEvaluated && body->getActivationState() != ISLAND_SLEEPING) {
            body->forceActivationState(ISLAND_SLEEPING);
        }
    }
}

void World::composeAnimationLocal(const Transformation &originalTransformation, const Transformation &animatedTransformation,
                                  glm::vec3 &translate, glm::vec3 &scale, glm::quat &orientation) {
    glm::mat4 originalLocal = glm::translate(glm::mat4(1.0f), originalTransformation.getTranslateSingle()) *
                              glm::mat4_cast(originalTransformation.getOrientationSingle()) *
                              glm::scale(glm::mat4(1.0f), originalTransformation.getScaleSingle());
    glm::mat4 animatedLocal = glm::translate(glm::mat4(1.0f), animatedTransformation.getTranslateSingle()) *
                              glm::mat4_cast(animatedTransformation.getOrientationSingle()) *
                              glm::scale(glm::mat4(1.0f), animatedTransformation.getScaleSingle());
    glm::vec3 skew;
    glm::vec4 perspective;
    glm::decompose(originalLocal * animatedLocal, scale, orientation, translate, skew, perspective);
    orientation = glm::normalize(orientation);
}

void World::finishCustomAnimation(AnimationStatus *animationStatus) {
    Transformation* objectTransformation = animationStatus->object->getTransformation();
    glm::vec3 translate, scale;
    glm::quat orientation;
    composeAnimationLocal(animationStatus->originalTransformation, *objectTransformation, translate, scale, orientation);
    //the original is a copy of the object's transform, so it holds the link to the real parent
    Transformation* realParent = animationStatus->originalTransformation.getParentTransform();
    objectTransformation->removeParentTransform();
    if (realParent != nullptr) {
        objectTransformation->setParentTransform(realParent);
    }
    objectTransformation->setTransformations(translate, scale, orientation);
    animationStatus->object->setCustomAnimation(false);
    PhysicalRenderable* physicalRenderable = dynamic_cast<PhysicalRenderable*>(animationStatus->object);
    if (physicalRenderable != nullptr) {
        //the animation ending is in World class, because it is happening without API or Editor requesting it. but the body type it forced is the accessor's to undo
        apiAccessor->applyBodyType(physicalRenderable);
    }
}

ActorInterface::ActorInformation World::fillActorInformation(ActorInterface *actor) {
    PROFILE_SIMULATION("World::fillActorInformation");
    ActorInterface::ActorInformation information;
    Model* actorModel = objects[actor->getModelID()];
    if(actorModel != nullptr) {
        information.canSeePlayerDirectly = checkPlayerVisibility(
                actor->getPosition() + glm::vec3(0, getAIGridFloatingHeight() + 0.3937f, 0),
                actorModel->getName());
        if (currentPlayer->isDead()) {
            information.playerDead = true;
        }
        glm::vec3 front = actor->getFrontVector();
        glm::vec3 rayDir = currentPlayer->getPosition() - actor->getPosition();
        float cosBetween = glm::dot(normalize(front), normalize(rayDir));
        information.playerDistance = glm::length(rayDir);
        information.playerDirection = normalize(rayDir);
        information.cosineBetweenPlayer = cosBetween;
        if (cosBetween > 0) {
            information.isPlayerFront = true;
            information.isPlayerBack = false;
        } else {
            information.isPlayerFront = false;
            information.isPlayerBack = true;
        }

        //now we know if it is front or back. we can check up, down, left, right
        //remove the y component, and test for left, right
        glm::vec3 rayDirWithoutY = rayDir;
        rayDirWithoutY.y = 0;
        glm::vec3 frontWithoutY = front;
        frontWithoutY.y = 0;
        glm::vec3 crossBetween = cross(normalize(frontWithoutY), normalize(rayDirWithoutY));
        float cosineForSide = glm::dot(normalize(frontWithoutY), normalize(rayDirWithoutY));
        information.cosineBetweenPlayerForSide = cosineForSide;
        if (crossBetween.y > 0) {
            information.isPlayerRight = false;
            information.isPlayerLeft = true;
        } else {
            information.isPlayerRight = true;
            information.isPlayerLeft = false;
        }
        //now we need up and down. For that, normally we can remove z or x, but since camera is z alone at start, I will use x
        rayDir.x = 0;
        front.x = 0;
        crossBetween = glm::cross(normalize(front), normalize(rayDir));
        if (crossBetween.x > 0) {
            information.isPlayerUp = false;
            information.isPlayerDown = true;
        } else {
            information.isPlayerUp = true;
            information.isPlayerDown = false;
        }
        ActorInterface::InformationRequest requests = actor->getRequests();
        if ((requests.routeToPlayer || requests.routeToCustomPosition) && routeThreads.find(actor->getWorldID()) == routeThreads.end()) {
            glm::vec3 destination = requests.routeToPlayer
                ? currentPlayer->getPosition()
                : requests.customPosition;

            std::vector<LimonTypes::GenericParameter> parameters;
            parameters.push_back(LimonTypes::GenericParameter());
            parameters[0].value.vectorValue = GLMConverter::GLMToLimon(
                    actor->getPosition() + glm::vec3(0, getAIGridFloatingHeight(), 0));
            parameters.push_back(LimonTypes::GenericParameter());
            parameters[1].value.longValues[0] = 2;
            parameters[1].value.longValues[1] = actor->getWorldID();
            parameters[1].value.longValues[2] = requests.maximumRouteNodeCount;
            parameters.push_back(LimonTypes::GenericParameter());
            parameters[2].value.vectorValue = GLMConverter::GLMToLimon(destination);

            std::function<std::vector<LimonTypes::GenericParameter>(
                    std::vector<LimonTypes::GenericParameter>)> functionToRun =
                    std::bind(&World::fillRouteInformation, this, std::placeholders::_1);
            routeThreads[actor->getWorldID()] = new SDL2MultiThreading::Thread("FillRouteForActor", functionToRun, parameters);
            routeThreads[actor->getWorldID()]->run();
        }

        if (routeThreads.find(actor->getWorldID()) != routeThreads.end() && routeThreads[actor->getWorldID()]->isThreadDone()) {
            const std::vector<LimonTypes::GenericParameter>* route = routeThreads[actor->getWorldID()]->getResult();
            for (size_t i = 0; i < route->size(); ++i) {
                information.routeToRequest.push_back(glm::vec3(GLMConverter::LimonToGLM(route->at(i).value.vectorValue)));
            }
            delete routeThreads[actor->getWorldID()];
            routeThreads.erase(actor->getWorldID());

            if (information.routeToRequest.empty()) {
                information.routeFound = false;
            } else {
                information.routeFound = true;
            }
            information.routeReady = true;
        }
    }
    return information;
}


   //std::function<std::vector<LimonTypes::ParameterRequest>(std::vector<LimonTypes::ParameterRequest>)> functionToRun

std::vector<LimonTypes::GenericParameter>
World::fillRouteInformation(std::vector<LimonTypes::GenericParameter> parameters) const {
    PROFILE_SIMULATION("World::fillRouteInformation");
    glm::vec3 fromPosition = glm::vec3(GLMConverter::LimonToGLM(parameters[0].value.vectorValue));
    uint32_t actorID = (uint32_t)parameters[1].value.longValues[1];
    uint32_t maximumDistance = (uint32_t)parameters[1].value.longValues[2];
    std::vector<glm::vec3> route;
    glm::vec3 destinationWithGrid = glm::vec3(GLMConverter::LimonToGLM(parameters[2].value.vectorValue));
    bool isDestinationReachable = grid->setProperHeight(&destinationWithGrid, 0.0f, dynamicsWorld);
    if (isDestinationReachable && grid->coursePath(fromPosition, destinationWithGrid, actorID, maximumDistance, &route)) {
        if (!route.empty()) {             
            //Normally, this information should be used for straightening the path, but not yet.             
            reverse(std::begin(route), std::end(route));
            }
       }
    std::vector<LimonTypes::GenericParameter> routeList;
    for (size_t i = 0; i < route.size(); ++i) {
        LimonTypes::GenericParameter pr;
        pr.value.vectorValue = GLMConverter::GLMToLimon(route[i]);
        routeList.push_back(pr);
    }
    return routeList;
}

   bool World::handlePlayerInput(InputHandler &inputHandler) {
    if(inputHandler.getInputStates().getInputEvents(InputActions::MOUSE_BUTTON_LEFT)) {
        if(inputHandler.getInputStates().getInputStatus(InputActions::MOUSE_BUTTON_LEFT)) {
            GameObject *gameObject = getPointedObject(COLLIDE_EVERYTHING, ~(COLLIDE_NOTHING));
            editor->pendingPickedObject = gameObject; // nullptr if nothing was hit
            editor->hasPendingPick = true;
        }
    }

    if(inputHandler.getInputStates().getInputEvents(InputActions::F4)) {
        OptionsUtil::Options::Option<bool> debugDrawLinesOption = options->getOption<bool>(HASH("debug_drawLines"));
        bool debugDrawLines = debugDrawLinesOption.getOrDefault(false);
        if(inputHandler.getInputStates().getInputStatus(InputActions::F4)) {
            debugDrawLines = !debugDrawLines;
        }
        debugDrawLinesOption.set(debugDrawLines);
        /*
        long cascadeCount;
        OptionsUtil::Options::Option<long> cascadeCountOption = options->getOption<long>(HASH("shadow_cascadeCount"));
        cascadeCount = cascadeCountOption.getOrDefault(4);
        if(inputHandler.getInputStates().getInputStatus(InputActions::F4)) {
            cascadeCount--;
            if(cascadeCount < 0) {
                cascadeCount = cascadeCountOption.getOrDefault(4);
            }
        }
        */
    }

    if (inputHandler.getInputStates().getInputEvents(InputActions::F5) &&
        inputHandler.getInputStates().getInputStatus(InputActions::F5)) {
        if (profilerSystem) {
            profilerSystem->togglePause();
        }
    }

    //an export loads assets on its worker, leaving the editor could start loads it can't take part in
    if (!editor->isPacking() && inputHandler.getInputStates().getInputEvents(InputActions::EDITOR) && inputHandler.getInputStates().getInputStatus(InputActions::EDITOR)) {
        createEditorPlayerIfMissing(inputHandler);
        if(!currentPlayersSettings->editorShown) {
            switchPlayer(editorPlayer, inputHandler);
        } else {
            switchPlayer(beforePlayer, inputHandler);
        }
    }
    //if not in editor mode and press debug
    if (!currentPlayersSettings->editorShown && inputHandler.getInputStates().getInputEvents(InputActions::DEBUG_MODE) && inputHandler.getInputStates().getInputStatus(InputActions::DEBUG_MODE)) {
        if(currentPlayersSettings->debugMode != Player::DEBUG_ENABLED) {
            if(debugPlayer == nullptr) {
                debugPlayer = new FreeMovingPlayer(options, cursor, startingPlayer.position, startingPlayer.orientation, 0);
                debugPlayer->registerToPhysicalWorld(dynamicsWorld, COLLIDE_PLAYER,
                                                     COLLIDE_MODELS | COLLIDE_TRIGGER_VOLUME | COLLIDE_EVERYTHING,
                                                     COLLIDE_MODELS | COLLIDE_EVERYTHING,
                                                     worldAABBMin, worldAABBMax);

            }
            switchPlayer(debugPlayer, inputHandler);
        } else {
            if(physicalPlayer == nullptr) {
                physicalPlayer = new PhysicalPlayer(options, cursor, startingPlayer.position, startingPlayer.orientation, 0);
                physicalPlayer->registerToPhysicalWorld(dynamicsWorld, COLLIDE_PLAYER,
                                                        COLLIDE_MODELS | COLLIDE_TRIGGER_VOLUME | COLLIDE_EVERYTHING,
                                                        COLLIDE_MODELS | COLLIDE_EVERYTHING,
                                                        worldAABBMin, worldAABBMax);

            }
            switchPlayer(physicalPlayer, inputHandler);
        }
    }

       currentPlayer->processInput(inputHandler.getInputStates(), gameTime);

    if(!editor->isPacking() && inputHandler.getInputStates().getInputEvents(InputActions::QUIT) &&  inputHandler.getInputStates().getInputStatus(InputActions::QUIT)) {
        return true;
    } else {
        return false;
    }
}

void World::render() {
    PROFILE_RENDERING("World::render");
    const std::shared_ptr<GraphicsPipeline> renderingPipeline = renderPipeline;//the editor's Revert replaces it from inside this render
    renderingPipeline->render();
}

void World::renderGUIImages(const std::shared_ptr<GraphicsProgram>& renderProgram, const PipelineRenderContext &context [[gnu::unused]]) const {
    PROFILE_RENDERING("World::renderGUIImages");
    // We are assuming depth 0 - 0,019 would be close enough for GUI layers occupy the reserved depth zone [0, 0.019]; level 0 is furthest back.
    // 0 is the furthest back
    // This would work for perspective camera anyways, but for ortho,
    // you need to limit it to -20 (which means ortho can use roughly 98% of the depth
    for (auto it = guiLayers.begin(); it != guiLayers.end(); ++it) {
        float layerDepth = 0.019f * (1.0f - static_cast<float>((*it)->getLevel()) / 512.0f);
        renderProgram->setUniform("layerDepth", layerDepth);
        (*it)->renderImageWithProgram(renderProgram);
    }
    renderProgram->setUniform("layerDepth", 0.019f / 256.0f);
    apiGUILayer->renderImageWithProgram(renderProgram);
    renderProgram->setUniform("layerDepth", 0.019f / 512.0f);
    cursor->renderWithProgram(renderProgram, 0);
}

void World::renderGUITexts(const std::shared_ptr<GraphicsProgram>& renderProgram, const PipelineRenderContext &context [[gnu::unused]]) const {
    PROFILE_RENDERING("World::renderGUITexts");
    for (auto it = guiLayers.begin(); it != guiLayers.end(); ++it) {
        float layerDepth = 0.019f * (1.0f - static_cast<float>((*it)->getLevel()) / 512.0f);
        renderProgram->setUniform("layerDepth", layerDepth);
        (*it)->renderTextWithProgram(renderProgram);
    }
    renderProgram->setUniform("layerDepth", 0.019f / 256.0f);
    apiGUILayer->renderTextWithProgram(renderProgram);

    bool renderInformations =renderInformationsOption.getOrDefault(false);
    renderProgram->setUniform("layerDepth", 0.019f / 512.0f);
    if (renderInformations) {
        char renderCountsText[32];
        snprintf(renderCountsText, sizeof(renderCountsText), "%4d fps, %8u tris",
                 (int)frameTimeTracker->getFramesPerSecond(), graphicsWrapper->getFrameStats().triangleCount);
        renderCounts->updateText(renderCountsText);
        renderCounts->renderWithProgram(renderProgram, 0);
        debugOutputGUI->renderWithProgram(renderProgram, 0);
    }
}

void World::renderParticleEmitters(const std::shared_ptr<GraphicsProgram>& renderProgram, const PipelineRenderContext &context [[gnu::unused]]) const {
     PROFILE_RENDERING("World::renderParticleEmitters");
     for(const auto& emitter:emitters) {
         emitter.second->renderWithProgram(renderProgram, 0);
     }
}

void World::renderGPUParticleEmitters(const std::shared_ptr<GraphicsProgram>& renderProgram, const PipelineRenderContext &context [[gnu::unused]]) const {
   PROFILE_RENDERING("World::renderGPUParticleEmitters");
   for(const auto& gpuParticleEmitter:gpuParticleEmitters) {
       gpuParticleEmitter.second->renderWithProgram(renderProgram, 0);
   }
}

void World::renderDebug(const std::shared_ptr<GraphicsProgram>& renderProgram [[gnu::unused]], const PipelineRenderContext &context [[gnu::unused]]) const {
   PROFILE_RENDERING("World::renderDebug");
   dynamicsWorld->debugDrawWorld();
    for (const auto &drawLinePair: options->getLogger()->getDrawLines()) {
        if(!drawLinePair.second.empty()) {
            for (const auto &line: drawLinePair.second) {
                debugDrawer->drawLine(GLMConverter::GLMToBlt(line.from), GLMConverter::GLMToBlt(line.to), GLMConverter::GLMToBlt(line.fromColor), GLMConverter::GLMToBlt(line.toColor));
            }
        }
    }
   if (dynamicsWorld->getDebugDrawer()->getDebugMode() != btIDebugDraw::DBG_NoDebug) {
       debugDrawer->drawLine(btVector3(0, 0, 0), btVector3(0, 250, 0), btVector3(1, 1, 1));
       //draw the ai-grid
       if (grid != nullptr) {
           grid->debugDraw(debugDrawer, currentPlayer->getPosition(), static_cast<int>(aiGridDrawRadiusOption.getOrDefault(50)));
       }
   }
   debugDrawer->flushDraws();
}

void World::renderCameraByTag(const std::shared_ptr<GraphicsProgram> &renderProgram, const PipelineRenderContext &context) const {
    PROFILE_RENDERING("World::renderCameraByTag");
    for (uint32_t entryIndex = 0; entryIndex < context.getCameraCount(); ++entryIndex) {
        const RenderList* renderList = context.getCameraEntry(entryIndex).renderList;
        if (renderList != nullptr) {
            renderList->render(graphicsWrapper, renderProgram, false, context.getRenderOrder());
        }
    }
}

const RenderList* World::findRenderListForTags(const std::unordered_map<std::vector<uint64_t>, RenderList, VisibilityRequest::uint64_vector_hasher> &renderLists,
                                              const std::vector<HashUtil::HashedString> &tags) {
    for (const std::pair<const std::vector<uint64_t>, RenderList>& renderListEntry: renderLists) {
        if (VisibilityRequest::vectorComparator(renderListEntry.first, tags)) {
            return &renderListEntry.second;
        }
    }
    return nullptr;
}

PipelineRenderContext& World::fillRenderContext(const std::string &cameraName, const std::vector<HashUtil::HashedString> &tags, RenderOrder renderOrder) {
    renderContext.clear();
    renderContext.setMethodSettings(cameraName, tags, renderOrder);
    if (tags.empty()) {
        return renderContext;//no object tags, no list to find
    }
    uint64_t hashedCameraTag = HashUtil::hashString(cameraName);
    std::unordered_map<Camera*, std::unordered_map<std::vector<uint64_t>, RenderList, VisibilityRequest::uint64_vector_hasher>*>& cullingResults = visibilityManager->getCullingResults();
    if (cameraName == HardCodedTags::CAMERA_LIGHT_DIRECTIONAL || cameraName == HardCodedTags::CAMERA_LIGHT_POINT) {
        //walk the active lights, not the cameras: an inactive light's cameras are culled too, and the index is what the shaders know a light by
        for (uint32_t lightIndex = 0; lightIndex < activeLights.size(); ++lightIndex) {
            const std::vector<Camera*>& lightCameras = activeLights[lightIndex]->getCameras();
            for (uint32_t lightLayer = 0; lightLayer < lightCameras.size(); ++lightLayer) {
                if (!lightCameras[lightLayer]->hasTag(hashedCameraTag)) {
                    continue;
                }
                std::unordered_map<Camera*, std::unordered_map<std::vector<uint64_t>, RenderList, VisibilityRequest::uint64_vector_hasher>*>::const_iterator cullingResult = cullingResults.find(lightCameras[lightLayer]);
                const RenderList* renderList = cullingResult == cullingResults.end() ? nullptr : findRenderListForTags(*cullingResult->second, tags);
                renderContext.addCamera(lightCameras[lightLayer], renderList, activeLights[lightIndex], (int32_t)lightIndex, lightLayer);
            }
        }
        return renderContext;
    }
    for (const std::pair<Camera *const, std::unordered_map<std::vector<uint64_t>, RenderList, VisibilityRequest::uint64_vector_hasher>*> &visibilityEntry: cullingResults) {
        if (visibilityEntry.first->hasTag(hashedCameraTag)) { //This is a request for this camera
            renderContext.addCamera(visibilityEntry.first, findRenderListForTags(*visibilityEntry.second, tags), nullptr, -1, 0);
        }
    }
    return renderContext;
}

void World::renderSky(const std::shared_ptr<GraphicsProgram>& renderProgram, const PipelineRenderContext &context [[gnu::unused]]) const {
   PROFILE_RENDERING("World::renderSky");
   if (sky != nullptr) {
       sky->renderWithProgram(renderProgram, 0);
   }
}

void World::renderLight(const PipelineRenderContext::CameraEntry &cameraEntry, const std::shared_ptr<GraphicsProgram> &renderProgram) const {
    PROFILE_RENDERING("World::renderLight");
    Camera* lightCamera = cameraEntry.camera;
    if (lightCamera->isDirty()) {
        RenderProfileScope lightScope(graphicsWrapper, *cameraEntry.light, cameraEntry.lightLayer);
        //TODO: following check fixes the point lights, but it is a hack, meaning we need to handle this properly.
         if (lightCamera->getType() == Camera::CameraTypes::ORTHOGRAPHIC) {
        graphicsWrapper->clearDepthBuffer();
        }
        renderProgram->setUniform("renderLightIndex", cameraEntry.lightIndex);
        renderProgram->setUniform("renderLightLayer", (int) cameraEntry.lightLayer);
        if (cameraEntry.renderList != nullptr) {
            cameraEntry.renderList->render(graphicsWrapper, renderProgram);
        }
        lightCamera->clearDirty();
    }
}

/**
 * This method checks if we are in editor mode, and if we are, enables ImGui windows
 * It also fills the windows with relevant parameters.
 */
void World::ImGuiFrameSetup(std::shared_ptr<GraphicsProgram> graphicsProgram, const PipelineRenderContext &context [[gnu::unused]]) {//TODO not const because it removes the object. Should be separated
   PROFILE_RENDERING("World::ImGuiFrameSetup");

   editor->renderOcclusionDebugOverlay(graphicsProgram);//before the early returns, it has to work with the editor closed

   if (showProfilerOverlay && !currentPlayersSettings->editorShown) {
       editor->imgGuiHelper->NewFrame(graphicsProgram);
       ProfilerUI::DrawProfilerWindow(profilerSystem, frameTimeTracker, graphicsWrapper, nullptr);
       editor->imgGuiHelper->RenderDrawLists(graphicsProgram);
       return;
   }

   if(!currentPlayersSettings->editorShown) {
       return;
   }
   delete editor->request;
   Editor* editorPointer = editor.get();
   GenerateEditorElementsCallback generateEditorElementsForParameters = [editorPointer](std::vector<LimonTypes::GenericParameter> &parameters, uint32_t index) {
       return editorPointer->generateEditorElementsForParameters(parameters, index);
   };
   RenderModelPreviewCallback renderModelPreview = [editorPointer, graphicsProgram](Model* model, int32_t forcedLodLevel, uint32_t width, uint32_t height, ModelPreviewPlayback &playback) {
       return editorPointer->renderModelPreview(model, forcedLodLevel, width, height, playback, graphicsProgram);
   };
   RenderLodComparisonCallback renderLodComparison = [editorPointer, graphicsProgram](Model* model, int32_t forcedLodLevel, uint32_t designSizePixels) {
       return editorPointer->renderLodComparison(model, forcedLodLevel, designSizePixels, graphicsProgram);
   };
   editor->request = new ImGuiRequest(playerCamera->getCameraMatrix(), playerCamera->getProjectionMatrix(),
                              graphicsWrapper->getGUIOrthogonalProjectionMatrix(), options->getScreenHeight(), options->getScreenWidth(), playerCamera, generateEditorElementsForParameters, renderModelPreview, renderLodComparison, editor->imgGuiHelper);

   //Render Trigger volumes
   for (auto it = triggers.begin(); it != triggers.end(); ++it) {
       it->second->render(debugDrawer);
   }
   //We need to save the position for not only physical player, but menu player, editor player etc.
   Player* startingPlayerOfTheMap = getStartingPlayer();
   if (startingPlayerOfTheMap == nullptr || startingPlayerOfTheMap == currentPlayer) {
       startingPlayerOfTheMap = physicalPlayer;
   }
   if (startingPlayerOfTheMap != nullptr) {
       startingPlayer.orientation = startingPlayerOfTheMap->getLookDirection();//the startingPlayer here is not the player, it is the metadata we save with the player.
       startingPlayer.position = startingPlayerOfTheMap->getPosition();
   }
   //Render player place holder
   if (physicalPlayer != nullptr) {
       if (playerPlaceHolder == nullptr) {
           std::string assetFile;
           glm::vec3 scale;
           physicalPlayer->getRenderProperties(assetFile, scale);
           playerPlaceHolder = new Model(getNextObjectID(), assetManager, 0, assetFile, true, &playerPlaceHolderCullingEntry);
           playerPlaceHolder->getTransformation()->setScale(scale);
           loadModelMaterials(playerPlaceHolder);//never joins the world, but it is drawn
           editor->markMaterialListDirty();
       }

       playerPlaceHolder->getTransformation()->setTransformations(physicalPlayer->getPosition()
       ,physicalPlayer->getLookDirectionQuaternion());
       //not in the world, so we write its slot ourselves. It goes up with the next frame's uploadFrameData
       frameData.setModelTransform(playerPlaceHolder->getWorldObjectID(), playerPlaceHolder->getTransformation()->getWorldTransform());
       graphicsProgram->setUniform("renderModelIMGUI", 1);
       playerPlaceHolder->convertSingleModelToRenderList(0,0).render(graphicsWrapper, graphicsProgram);
       graphicsProgram->setUniform("renderModelIMGUI", 0);
   }
   editor->renderEditor(graphicsProgram);
   editor->applyPendingPick();
}

void World::removeActiveCustomAnimation(const AnimationCustom &animationToRemove,
        World::AnimationStatus *animationStatusToRemove,
        float animationTime) {
   if(animationStatusToRemove->sound) {
       animationStatusToRemove->sound->stop();
   }

   animationToRemove.calculateTransform("", animationTime, *animationStatusToRemove->object->getTransformation());

   finishCustomAnimation(animationStatusToRemove);

   //now remove active animations
   Renderable* objectOfAnimation = animationStatusToRemove->object;
    delete activeAnimations[objectOfAnimation];
   activeAnimations.erase(objectOfAnimation);

   if(onLoadAnimations.find(objectOfAnimation) != onLoadAnimations.end()) {
       onLoadAnimations.erase(objectOfAnimation);
   }
}

World::~World() {
    FileAccessPolicy::removeWorld(name);
    // Stop visibility threads, otherwise race condition.
    visibilityManager->stop();

    if(!routeThreads.empty()) {
        std::cout << "Waiting for AI route threads to finish. " << std::endl;
        for (auto threadIt = routeThreads.begin(); threadIt != routeThreads.end(); ++threadIt) {
            threadIt->second->waitUntilDone();
        }
        std::cout << "AI route threads to finished." << std::endl;
    }

    delete dynamicsWorld;
    delete animationInProgress;

    //music and musicOutgoing are unique_ptr, cleaned up automatically

    /*
     * Destroy the editor here rather than letting it go with the other members: as a member it would be
     * destroyed after this body, and its own cleanup has to reseat meshes on objects this body deletes below.
     */
    editor.reset();

    //dropping a pipeline runs the plugins' cleanupRender, which may still call the API
    renderPipelineBackup = nullptr;
    renderPipeline = nullptr;

    //FIXME clear GUIlayer elements
    for (auto it = objects.begin(); it != objects.end(); ++it) {
        delete (*it).second;
    }

    //the overrides belong to this world, so they go with it. No owner filtering needed, the map is ours
    for (std::unordered_map<uint64_t, std::shared_ptr<Material>>::iterator overrideIt = materialOverrides.begin(); overrideIt != materialOverrides.end(); ++overrideIt) {
        assetManager->getMaterialRegistry().unregisterMaterial(overrideIt->second);
    }
    materialOverrides.clear();

    for (auto it = triggers.begin(); it != triggers.end(); ++it) {
        delete (*it).second;
    }

    delete sky;

    for (std::vector<Light *>::iterator it = lights.begin(); it != lights.end(); ++it) {
        for (Camera* camera : (*it)->getCameras()) {
            visibilityManager->removeCamera(camera);
        }
        delete (*it);
    }

    //If a light is removed this frame, the applyPendingLightRemovals won't run. We clear it.
    for (std::vector<Light *>::iterator it = pendingLightRemovals.begin(); it != pendingLightRemovals.end(); ++it) {
        for (Camera* camera : (*it)->getCameras()) {
            visibilityManager->removeCamera(camera);
        }
        delete (*it);
    }
    pendingLightRemovals.clear();

    for (auto it = onLoadActions.begin(); it != onLoadActions.end(); ++it) {
        delete (*it)->action;
        delete (*it);
    }

    delete debugDrawer;
    delete solver;
    delete collisionConfiguration;
    delete dispatcher;
    delete broadphase;
    delete ghostPairCallback;
    delete hierarchyFilterCallback;

    delete grid;
    delete playerCamera;
    // cameraRigs are owned via unique_ptr and free themselves (each deletes its held attachment).
    delete physicalPlayer;
    delete debugPlayer;
    delete editorPlayer;
    delete menuPlayer;

    delete apiGUILayer;
    delete renderCounts;
    delete cursor;
    delete debugOutputGUI;
    delete apiAccessor;

}

std::map<std::vector<std::string>, std::set<std::string>> World::getUsedTextures() const {
    std::map<std::vector<std::string>, std::set<std::string>> usedTextures;
    auto addMaterial = [&usedTextures](const std::shared_ptr<Material> &material) {
        if (material == nullptr) {
            return;
        }
        for (const std::vector<std::string> &textureFile : material->getTextureFiles()) {
            usedTextures[textureFile].insert("material " + material->getName());
        }
    };
    for (const std::pair<const uint32_t, Model *> &object : objects) {
        for (const std::shared_ptr<Material> &material : object.second->getMaterials()) {
            addMaterial(material);
        }
    }
    for (const std::pair<const uint64_t, std::shared_ptr<Material>> &materialOverride : materialOverrides) {
        addMaterial(materialOverride.second);
    }
    //emitter textures are never embedded, so the texture's name is its file
    for (const std::pair<const uint32_t, std::shared_ptr<Emitter>> &emitter : emitters) {
        usedTextures[{emitter.second->getTexture()->getName()}].insert("emitter " + emitter.second->getName());
    }
    for (const std::pair<const uint32_t, std::shared_ptr<GPUParticleEmitter>> &emitter : gpuParticleEmitters) {
        usedTextures[{emitter.second->getTexture()->getName()}].insert("emitter " + emitter.second->getName());
    }
    //cube maps don't follow the setting yet, it is listed and saved so the map has it once they do
    if (sky != nullptr) {
        usedTextures[{sky->getPath(), sky->getRight(), sky->getLeft(), sky->getTop(), sky->getDown(), sky->getBack(), sky->getFront()}].insert("sky");
    }
    for (const std::pair<const uint32_t, GUIRenderable *> &guiElement : guiElements) {
        GUIImageBase *guiImage = dynamic_cast<GUIImageBase *>(guiElement.second);
        GameObject *guiObject = dynamic_cast<GameObject *>(guiElement.second);
        if (guiImage == nullptr) {
            continue;
        }
        for (const std::string &imageFile : guiImage->getImageFiles()) {
            if (!imageFile.empty()) {
                usedTextures[{imageFile}].insert("GUI " + (guiObject != nullptr ? guiObject->getName() : std::string("element")));
            }
        }
    }
    return usedTextures;
}

bool World::isMaterialOverride(const std::shared_ptr<const Material> &material) const {
    for (std::unordered_map<uint64_t, std::shared_ptr<Material>>::const_iterator overrideIt = materialOverrides.begin(); overrideIt != materialOverrides.end(); ++overrideIt) {
        if (overrideIt->second == material) {
            return true;
        }
    }
    return false;
}

bool World::isOverriddenBase(const Material &material) const {
    return !materialOverrides.empty() && materialOverrides.count(material.getHash()) > 0;
}

void World::applyMaterialOverrides(Model *model) {
    if (materialOverrides.empty()) {
        return;
    }
    const std::vector<Model::MeshMeta *> &meshMetas = model->getMeshMetaData();
    for (size_t meshIndex = 0; meshIndex < meshMetas.size(); ++meshIndex) {
        if (meshMetas[meshIndex]->material == nullptr) {
            continue;
        }
        std::unordered_map<uint64_t, std::shared_ptr<Material>>::const_iterator overrideIt =
                materialOverrides.find(meshMetas[meshIndex]->material->getHash());
        if (overrideIt != materialOverrides.end()) {
            setModelMeshMaterial(model, meshIndex, overrideIt->second);
        }
    }
}

std::shared_ptr<const Material> World::setModelMeshMaterial(Model *model, size_t meshIndex, const std::shared_ptr<const Material> &material) {
    editor->markMaterialListDirty();
    return model->setMeshMaterial(meshIndex, material);
}

void World::loadOverriddenMeshMaterial(Model *model, const std::vector<Model::MeshMaterialOverride> &customisedMeshMaterialList) {
    editor->markMaterialListDirty();
    model->loadOverriddenMeshMaterial(customisedMeshMaterialList);
}

void World::reloadModelWithFlip(Model *model, const std::string &flipAxes) {
    editor->markMaterialListDirty();//the flip variant's meshes start on the asset's materials
    model->reloadWithFlip(flipAxes);
}

void World::addMaterialOverride(uint64_t baseMaterialHash, const std::shared_ptr<Material> &material) {
    std::unordered_map<uint64_t, std::shared_ptr<Material>>::iterator existingIt = materialOverrides.find(baseMaterialHash);
    if (existingIt != materialOverrides.end()) {
        if (existingIt->second == material) {
            return;//already the override for this base, do not take a second reference
        }
        assetManager->getMaterialRegistry().unregisterMaterial(existingIt->second);
    }
    materialOverrides[baseMaterialHash] = material;
    editor->markMaterialListDirty();//the base is listed as base_ now
}

void World::loadModelMaterials(Model *model) {
    std::vector<std::shared_ptr<const Material>> meshMaterials = model->loadMaterials();
    assetManager->getMaterialRegistry().loadMaterial(meshMaterials);
    model->finishLoadingMaterials();
}

void World::resetModelMaterials(Model *model) {
    for (size_t meshIndex = 0; meshIndex < model->getMeshMetaData().size(); ++meshIndex) {
        std::shared_ptr<const Material> meshMaterial = model->getAssetMeshMaterial(meshIndex);
        if (meshMaterial == nullptr) {
            std::cerr << "Mesh " << model->getMeshMetaData()[meshIndex]->mesh->getName() << " of " << model->getName() << " is not part of its asset. This should not happen." << std::endl;
            continue;
        }
        std::unordered_map<uint64_t, std::shared_ptr<Material>>::const_iterator overrideIt = materialOverrides.find(meshMaterial->getHash());
        if (overrideIt != materialOverrides.end()) {
            meshMaterial = overrideIt->second;
        }
        setModelMeshMaterial(model, meshIndex, meshMaterial);
    }
    model->setDirtyForFrustum();
}

void World::untrackRigidBody(const btRigidBody *body) {
    for (auto iterator = rigidBodies.begin(); iterator != rigidBodies.end(); ++iterator) {
        if ((*iterator) == body) {
            rigidBodies.erase(iterator);
            break;
        }
    }
}

CullingEntry* World::allocateCullingEntry() {
    if (cullingEntries.size() == cullingEntries.capacity()) {
        std::cerr << "More than NR_MAX_MODELS (" << NR_MAX_MODELS << ") models, can't create another" << std::endl;
        std::exit(-1);
    }
    cullingEntries.emplace_back();
    return &cullingEntries.back();
}

void World::deleteModel(Model *model) {
    CullingEntry* entry = model->getCullingEntry();
    if (cullingEntries.empty() || entry < cullingEntries.data() || entry > &cullingEntries.back() || entry->model != model) {
        std::cerr << "Culling entry of model " << model->getWorldObjectID() << " is not in this world's list, this should never happen" << std::endl;
        std::exit(-1);
    }
    if (entry->nearestModelGroup != nullptr) {
        entry->nearestModelGroup->markAabbStale();//the model is leaving the world, its box must leave the group's
    }
    savedTagsToConvert.erase(model->getWorldObjectID());//a model added later can get the same id
    delete model;//before the entry goes, the destructor still reads it
    const size_t entryIndex = (size_t)(entry - cullingEntries.data());
    visibilityManager->moveCullingEntrySlots(cullingEntries.size() - 1, entryIndex);
    if (entry != &cullingEntries.back()) {
        *entry = std::move(cullingEntries.back());
        entry->model->setCullingEntry(entry);
    }
    cullingEntries.pop_back();
}

void World::addModelToWorld(Model *xmlModel) {
    if(objects.find(xmlModel->getWorldObjectID()) != objects.end()) {
        //ids come from getNextObjectID everywhere except map files, so only a map can get here
        std::cerr << "Map " << name << " has two objects with ID " << xmlModel->getWorldObjectID() << ", the second is "
                  << xmlModel->getName() << ". IDs must be unique, fix the map." << std::endl;
        std::exit(-1);
    }
    objects[xmlModel->getWorldObjectID()] = xmlModel;
    editor->markMaterialListDirty();
    xmlModel->setPendingTransformUploads(&pendingTransformUploads);
    pendingTransformUploads.insert(xmlModel);//anything set before joining the world was never uploaded
    xmlModel->setRenderTagBits(&renderTagBits);
    if (xmlModel->isAnimated() && xmlModel->getRigId() == 0) {
        xmlModel->setRigId(getNextRigId());
    }
    //before it joins, so it never renders a frame with the asset's material when this world overrides it.
    //while loading the map is still empty, afterLoadFinished does the objects
    applyMaterialOverrides(xmlModel);
    if (materialsReady) {
        loadModelMaterials(xmlModel);
    }
    xmlModel->getTransformation()->getWorldTransform();
    rigidBodies.push_back(xmlModel->getRigidBody());
    xmlModel->updateAABB();
    //A new model reports connected without being in the world. Bullet guards double adds with btAssert only,
    //which compiles out in release, so take it out first. isDisconnected() is sampled beforehand, disconnect flips it.
    const bool keepDisconnected = xmlModel->isDisconnected();
    xmlModel->disconnectFromPhysicsWorld(dynamicsWorld);
    if(keepDisconnected) {
        disconnectedModels.insert(xmlModel->getWorldObjectID());
    } else {
        connectModelToPhysics(xmlModel);
    }
    btVector3 aabbMin, aabbMax;
    xmlModel->getRigidBody()->getAabb(aabbMin, aabbMax);

    updateWorldAABB(GLMConverter::BltToGLM(aabbMin), GLMConverter::BltToGLM(aabbMax));
}

bool World::connectModelToPhysics(Model *model) {
    if(model == nullptr) {
        return false;
    }
    //the group has to match the body's current static/kinematic/dynamic state
    if(model->isAnimated()) {
        return model->connectToPhysicsWorld(dynamicsWorld, COLLIDE_MODELS | COLLIDE_KINEMATIC_MODELS,
                                            COLLIDE_MODELS | COLLIDE_PLAYER | COLLIDE_EVERYTHING);
    }
    if(model->getRigidBody()->isStaticObject()) {
        return model->connectToPhysicsWorld(dynamicsWorld, COLLIDE_MODELS | COLLIDE_STATIC_MODELS,
                                            COLLIDE_DYNAMIC_MODELS | COLLIDE_PLAYER | COLLIDE_EVERYTHING);
    }
    if(model->getRigidBody()->isKinematicObject()) {
        return model->connectToPhysicsWorld(dynamicsWorld, COLLIDE_MODELS | COLLIDE_KINEMATIC_MODELS,
                                            COLLIDE_DYNAMIC_MODELS | COLLIDE_PLAYER | COLLIDE_EVERYTHING);
    }
    return model->connectToPhysicsWorld(dynamicsWorld, COLLIDE_MODELS | COLLIDE_DYNAMIC_MODELS,
                                        COLLIDE_MODELS | COLLIDE_PLAYER | COLLIDE_EVERYTHING);
}

bool World::addGUIElementToWorld(GUIRenderable *guiRenderable, GUILayer *guiLayer) {
    GameObject* object = dynamic_cast<GameObject*>(guiRenderable);
    if(object == nullptr) {
        return false;
    }

    if (guiElements.find(object->getWorldObjectID()) != guiElements.end()) {
        //the object is already registered. fail
        return false;
    }
    guiElements[object->getWorldObjectID()] = guiRenderable;
    guiLayer->addGuiElement(guiRenderable);
    return true;
}

void World::updateWorldAABB(glm::vec3 aabbMin, glm::vec3 aabbMax) {
    worldAABBMin = glm::vec3(std::min(aabbMin.x, worldAABBMin.x), std::min(aabbMin.y, worldAABBMin.y), std::min(aabbMin.z, worldAABBMin.z));
    worldAABBMax = glm::vec3(std::max(aabbMax.x, worldAABBMax.x), std::max(aabbMax.y, worldAABBMax.y), std::max(aabbMax.z, worldAABBMax.z));
}

void World::addActor(ActorInterface *actor) {
    this->actors[actor->getWorldID()] = actor;
}

float World::getAIGridFloatingHeight() const {
    if (grid != nullptr) {
        return grid->getFloatingHeight();
    }
    return static_cast<float>(aiGridFloatingHeightOption.getOrDefault(2.0));
}

void World::createGridFrom(const glm::vec3 &aiGridStartPoint, bool isAIGridStartPointSet) {
    if(grid != nullptr) {
        delete grid;
        grid = nullptr;
    }
#ifdef CEREAL_SUPPORT
    std::string AIWalkBinaryName = this->name.substr(0, this->name.find_last_of(".")) + ".aiwalkb";
    grid = AIMovementGrid::deserializeBinary(AIWalkBinaryName);
#endif
    if(grid == nullptr) {
        std::string AIWalkName = this->name.substr(0, this->name.find_last_of(".")) + ".aiwalk";
        grid = AIMovementGrid::deserialize(AIWalkName);
        if (grid == nullptr) {
            //no walk models are out of physics while the grid generates, only the ones we took out go back, an author disconnected one stays disconnected
            const uint64_t noAIWalkTag = HashUtil::hashString(HardCodedTags::OBJECT_MODEL_NO_AI_WALK);
            std::vector<Model *> hiddenModels;
            for (std::unordered_map<uint32_t, Model *>::iterator objectIt = objects.begin(); objectIt != objects.end(); ++objectIt) {
                if (objectIt->second->hasTag(noAIWalkTag) && objectIt->second->disconnectFromPhysicsWorld(dynamicsWorld)) {
                    hiddenModels.push_back(objectIt->second);
                }
            }
            std::cout << hiddenModels.size() << " no walk models are hidden from the AI grid generation" << std::endl;

            std::vector<AIMovementGrid::StartCandidate> startCandidates;
            if (isAIGridStartPointSet) {
                //lifted to node height, the cast down to the ground starts there
                startCandidates.push_back({aiGridStartPoint + glm::vec3(0.0f, getAIGridFloatingHeight(), 0.0f), "the position of an AI actor"});
            }
            if (currentPlayer != nullptr) {
                startCandidates.push_back({currentPlayer->getPosition(), "the player position"});
            }
            startCandidates.push_back({glm::vec3((worldAABBMin.x + worldAABBMax.x) / 2.0f, worldAABBMax.y, (worldAABBMin.z + worldAABBMax.z) / 2.0f),
                                       "the ground under the top center of the world AABB"});
            grid = new AIMovementGrid(startCandidates, dynamicsWorld, worldAABBMin, worldAABBMax, COLLIDE_PLAYER,
                                      COLLIDE_STATIC_MODELS | COLLIDE_EVERYTHING, options);

            for (Model *hiddenModel : hiddenModels) {
                connectModelToPhysics(hiddenModel);
            }
        }
    }
}

void World::setSky(SkyBox *skyBox) {
    if(sky!= nullptr) {
        delete sky;
    }
    sky = skyBox;
}

bool World::addLight(Light *light) {
    if(light->getLightType() == Light::LightTypes::DIRECTIONAL && directionalLightIndex != -1) {
        std::cerr << "World already has a directional light, refusing " << light->getName() << "." << std::endl;
        return false;
    }
    this->lights.push_back(light);
    if(light->getLightType() == Light::LightTypes::DIRECTIONAL) {
        directionalLightIndex = (uint32_t)lights.size()-1;
    }
    light->setFrustumChanged(true);//ensure updateActiveLights picks it up even if player hasn't moved
    //we don't add it to visibility manager threads, because we don't know if it will activate or not.
    updateActiveLights(false);
    return true;
}

void World::afterLoadFinished() {
    //the loader fills the overrides after the objects
    for (std::unordered_map<uint32_t, Model *>::iterator objectIt = objects.begin(); objectIt != objects.end(); ++objectIt) {
        applyMaterialOverrides(objectIt->second);
    }
    alHelper->setDistanceModel(soundDistanceModel);
    refreshRenderTagBits();
    visibilityManager->onPipelineChange();
    for (size_t i = 0; i < onLoadActions.size(); ++i) {
        if(onLoadActions[i]->action == nullptr) {
            std::cerr << "There was an onload action defined but action is not loaded, skipping." << std::endl;
            continue;
        }
        if(onLoadActions[i]->enabled) {
            std::cout << "running trigger " << onLoadActions[i]->action->getName() << std::endl;
            onLoadActions[i]->action->run(onLoadActions[i]->action->getParameters());
        }
    }

    if(music != nullptr) {
        music->setChannel(LimonTypes::AudioChannel::MUSIC);
        music->play();
    }

    if(!startingPlayer.extensionName.empty()) {
        PlayerExtensionInterface *playerExtension = PlayerExtensionInterface::createExtension(startingPlayer.extensionName, apiInstance);
        if(playerExtension == nullptr) {
            std::cerr << "Player extension '" << startingPlayer.extensionName << "' not found. Is the correct trigger library loaded?" << std::endl;
        } else {
            playerExtension->setParameters(startingPlayer.parameters);
            this->currentPlayer->setPlayerExtension(playerExtension);
        }
    }

    // The world's active camera rig (set at load) is activated last. It drives the player's camera override
    // so it survives player switches.
    if(activeCameraRig != nullptr) {
        std::cout << "Activating camera rig '" << activeCameraRig->getName() << "' (type "
                  << activeCameraRig->getRigTypeName() << ")"
                  << (activeCameraRig->getParentObject() != nullptr ? ", attached" : ", unattached") << std::endl;
        CameraRig* rigToActivate = activeCameraRig;
        activeCameraRig = nullptr; // activateCameraRig sets it; clear first so it re-runs the full activation
        activateCameraRig(rigToActivate);
    }

    for(auto& kv : sounds) {
        if(kv.second->isAutoPlay()) {
            kv.second->play();
        }
    }

    for(auto& kv : objects) {
        if(kv.second->isAnimated()) {
            kv.second->setupForTime(gameTime);
        }
    }

    //one parallel load for the whole world, after on load actions and the player extension added their models.
    //before the first culling pass, it puts these materials in the render lists
    {
        std::vector<std::shared_ptr<const Material>> meshMaterials;
        std::vector<Model *> loadedModels;
        for (std::unordered_map<uint32_t, Model *>::iterator objectIt = objects.begin(); objectIt != objects.end(); ++objectIt) {
            std::vector<std::shared_ptr<const Material>> modelMaterials = objectIt->second->loadMaterials();
            meshMaterials.insert(meshMaterials.end(), modelMaterials.begin(), modelMaterials.end());
            loadedModels.push_back(objectIt->second);
        }
        assetManager->getMaterialRegistry().loadMaterial(meshMaterials);
        for (Model *loadedModel : loadedModels) {
            loadedModel->finishLoadingMaterials();
        }
        for (std::unordered_map<uint32_t, std::vector<std::string>>::iterator savedIt = savedTagsToConvert.begin(); savedIt != savedTagsToConvert.end(); ++savedIt) {
            std::unordered_map<uint32_t, Model *>::iterator objectIt = objects.find(savedIt->first);
            if (objectIt != objects.end()) {
                objectIt->second->convertSavedTags(savedIt->second);
            }
        }
        savedTagsToConvert.clear();
        materialsReady = true;
    }

    this->visibilityManager->start();
    prepareFrame();//We need to prepare a frame or it won't render anything
}

void World::feedActiveCameraRig() {
    if (activeCameraRig == nullptr || currentPlayer->getCameraAttachment() != activeCameraRig->getHeldAttachment()) {
        currentPlayer->syncDefaultCameraAttachment();
        return;
    }
    activeCameraRig->feedHeldAttachmentTransform();
}

void World::activateCameraAttachment(CameraAttachment* attachment) {
    activeProjectionParameters = attachment->getProjection();
    const bool wantOrthographic = (activeProjectionParameters.type == CameraAttachment::ProjectionType::ORTHOGRAPHIC);
    const bool haveOrthographic = (playerCamera != nullptr && playerCamera->getType() == Camera::CameraTypes::ORTHOGRAPHIC);

    if (playerCamera != nullptr && wantOrthographic == haveOrthographic) {
        // Same projection type: keep the camera object, just rebind the attachment (and refresh its params).
        playerCamera->setCameraAttachment(attachment);
        feedActiveCameraRig();
        playerCamera->getCameraMatrix();
        return;
    }

    // Projection type changed (or first creation): swap to the matching concrete camera type.
    if (playerCamera != nullptr) {
        visibilityManager->removeCamera(playerCamera);
        delete playerCamera;
        playerCamera = nullptr;
    }
    if (wantOrthographic) {
        playerCamera = new OrthographicCamera("Player camera", options, attachment);
    } else {
        playerCamera = new PerspectiveCamera("Player camera", options, attachment);
    }
    playerCamera->addTag(HardCodedTags::CAMERA_PLAYER);
    // Feed the active rig its attachment-target transform, or sync the player's default camera if no rig is active,
    // so the primed pose is correct from the first frame.
    feedActiveCameraRig();
    // Prime the freshly-created camera so its view, frustum planes and cascade corners are valid before it
    // is registered for culling and before the first light/shadow pass. Otherwise the initial visibility
    // cull and point-light culling run against an uninitialised (zero) frustum and cull everything (black
    // scene), and the light-update early-out keeps that state stuck until the player next moves.
    playerCamera->getCameraMatrix();
    visibilityManager->addCamera(playerCamera);
}

Player* World::getStartingPlayer() const {
    switch (startingPlayer.type) {
        case PlayerInfo::Types::DEBUG_PLAYER:    return debugPlayer;
        case PlayerInfo::Types::EDITOR_PLAYER:   return editorPlayer;
        case PlayerInfo::Types::PHYSICAL_PLAYER: return physicalPlayer;
        case PlayerInfo::Types::MENU_PLAYER:     return menuPlayer;
    }
    return nullptr;
}

void World::addCameraRig(std::unique_ptr<CameraRig> rig) {
    cameraRigs.push_back(std::move(rig));
}

CameraRig* World::findCameraRigByID(uint32_t id) const {
    for (const std::unique_ptr<CameraRig>& rig : cameraRigs) {
        if (rig->getWorldObjectID() == id) {
            return rig.get();
        }
    }
    return nullptr;
}

void World::activateCameraRig(CameraRig* rig) {
    if (activeCameraRig == rig) {
        return; // already the active rig (or both null)
    }
    activeCameraRig = rig;
    Player* startingPlayerObject = getStartingPlayer();
    if (startingPlayerObject != nullptr) {
        // nullptr held attachment reverts the player to its own camera (the backup).
        startingPlayerObject->setCameraOverride(rig != nullptr ? rig->getHeldAttachment() : nullptr);
        // If we're already playing as that player (not in editor), refresh the live camera now.
        if (currentPlayer == startingPlayerObject) {
            activateCameraAttachment(currentPlayer->getCameraAttachment());
        }
    }
}

void World::removeCameraRig(uint32_t rigID) {
    if (activeCameraRig != nullptr && activeCameraRig->getWorldObjectID() == rigID) {
        activateCameraRig(nullptr);
    }
    cameraRigs.erase(
        std::remove_if(cameraRigs.begin(), cameraRigs.end(),
            [rigID](const std::unique_ptr<CameraRig>& rig) { return rig->getWorldObjectID() == rigID; }),
        cameraRigs.end());
    unusedIDs.push(rigID);
}

void World::refreshRenderTagBits() {
    uint32_t tagCount = 0;
    if (!renderTagBits.rebuild(renderPipeline->getCameraTagToRenderTagSetMap(), tagCount)) {
        std::cerr << "Render pipeline with " << tagCount << " object tags was activated, loading and building refuse more than " << RenderTagBits::MAX_TAG_COUNT << "." << std::endl;
        std::exit(-1);
    }
    for (std::unordered_map<uint32_t, Model *>::iterator objectIt = objects.begin(); objectIt != objects.end(); ++objectIt) {
        objectIt->second->setRenderTagBits(&renderTagBits);
    }
}

void World::activateRenderPipeline(const std::shared_ptr<GraphicsPipeline> &pipeline) {
    renderPipeline = pipeline;
    setupRenderForPipeline();
    refreshRenderTagBits();
    visibilityManager->onPipelineChange();
    editor->extractPipelineStages(*pipeline);
}

void World::createEditorPlayerIfMissing(InputHandler &inputHandler) {
    if(editorPlayer != nullptr) {
        return;
    }
    editorPlayer = new EditorPlayer(options, cursor, startingPlayer.position, startingPlayer.orientation, &inputHandler, 0);
    editorPlayer->registerToPhysicalWorld(dynamicsWorld, COLLIDE_PLAYER,
                                          COLLIDE_MODELS | COLLIDE_TRIGGER_VOLUME | COLLIDE_EVERYTHING,
                                          COLLIDE_MODELS | COLLIDE_EVERYTHING,
                                          worldAABBMin, worldAABBMax);
}

void World::switchPlayer(Player *targetPlayer, InputHandler &inputHandler) {
    //we should reconnect disconnected object if switching to editor mode, because we use physics for pickup
    if(targetPlayer->getWorldSettings().editorShown && (currentPlayersSettings == nullptr ||!currentPlayersSettings->editorShown)) {
        //switching to editor shown. reconnect all disconnected objects, if no currentPlayer, starting with editor, reconnect
        for (auto objectIt = disconnectedModels.begin(); objectIt != disconnectedModels.end(); ++objectIt) {
            apiAccessor->reconnectObjectToPhysics(*objectIt);
        }
    } else if(!targetPlayer->getWorldSettings().editorShown && (currentPlayersSettings  == nullptr || currentPlayersSettings->editorShown)) {
        //if exiting editor mode, or starting not editor mode
        for (auto objectIt = disconnectedModels.begin(); objectIt != disconnectedModels.end(); ++objectIt) {
            apiAccessor->disconnectObjectFromPhysics(*objectIt);
        }
        editor->onEditorDisabled();
    }

    currentPlayersSettings = &(targetPlayer->getWorldSettings());

    setupForPlay(inputHandler);

    //now all settings done, switch player
    beforePlayer = currentPlayer;
    currentPlayer = targetPlayer;
    targetPlayer->ownControl(beforePlayer->getPosition(), beforePlayer->getLookDirection());

    dynamicsWorld->updateAabbs();
    activateCameraAttachment(currentPlayer->getCameraAttachment());

}

void World::setupForPlay(InputHandler &inputHandler) {

    if(currentPlayersSettings->debugMode == Player::DEBUG_ENABLED) {
        dynamicsWorld->getDebugDrawer()->setDebugMode(
                dynamicsWorld->getDebugDrawer()->DBG_MAX_DEBUG_DRAW_MODE | dynamicsWorld->getDebugDrawer()->DBG_DrawAabb | dynamicsWorld->getDebugDrawer()->DBG_DrawConstraints | dynamicsWorld->getDebugDrawer()->DBG_DrawConstraintLimits);
        for (size_t i = 0; i < guiLayers.size(); ++i) {
            guiLayers[i]->setDebug(true);
        }
        options->getLogger()->log(Logger::log_Subsystem_INPUT, Logger::log_level_INFO, "Debug enabled");
    } else if(currentPlayersSettings->debugMode == Player::DEBUG_DISABLED) {
        dynamicsWorld->getDebugDrawer()->setDebugMode(dynamicsWorld->getDebugDrawer()->DBG_NoDebug);
        for (size_t i = 0; i < guiLayers.size(); ++i) {
            guiLayers[i]->setDebug(false);
        }
    }
    if(currentPlayersSettings->audioPlaying) {
        alHelper->resumePlay();
        if(this->music != nullptr) {
            //on world change, the music is stopped. If we are returning, we should start it again
            if (this->music->getState() == Sound::State::PAUSED) {
                this->music->resume();
            }
        }
        if(this->musicOutgoing != nullptr && this->musicOutgoing->getState() == Sound::State::PAUSED) {
            this->musicOutgoing->resume();
        }
    } else {
        alHelper->pausePlay();
    }

    if(currentPlayersSettings->cursorFree) {
        inputHandler.setMouseModeFree();
        cursor->hide();
    } else {
        inputHandler.setMouseModeRelative();
        cursor->unhide();
    }

    if(currentPlayersSettings->resetAnimations) {
        //when switching to editor mode, return all objects that are custom animated without triggers
        //to original position
        for(auto it = onLoadAnimations.begin(); it != onLoadAnimations.end(); it++) {
            if(activeAnimations.find(*it) != activeAnimations.end()) {
                (*it)->getTransformation()->setTransformations(glm::vec3(0.0f, 0.0f, 0.0f),
                glm::vec3(1.0f, 1.0f, 1.0f),
                glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
            }
        }
    }

    if(currentPlayersSettings->menuInteraction) {
        guiPickMode = true;
    } else {
        guiPickMode = false;
    }
}

void World::setupForPauseOrStop() {
    visibilityManager->stop(); // Stop visibility threads when the world is paused or stopped
    if(this->music != nullptr) {
        this->music->pause();
    }
    if(this->musicOutgoing != nullptr) {
        this->musicOutgoing->pause();
    }
}

void World::setupForUnpause() {
    this->visibilityManager->start();
    prepareFrame();//When we resume, the tick count is 0, we need to prepare
    if(this->music != nullptr) {
        this->music->resume();
    }
    if(this->musicOutgoing != nullptr) {
        this->musicOutgoing->resume();
    }
}

bool World::handleQuitRequest() {
    switch(currentQuitResponse) {
        case QuitResponse::LOAD_WORLD:
            apiInstance->returnToWorld(quitWorldName);
            break;
        case QuitResponse::RETURN_PREVIOUS:
            apiInstance->returnPreviousWorld();
            break;
        case QuitResponse::QUIT_GAME:
            apiInstance->quitGame();

    }
    return true;
}

std::string World::getName() {
    return this->name;
}

   btVector3 World::extendRayToWorldAABB(glm::vec3 from, glm::vec3 direction) const {
       //we want to extend to vector to world AABB limit
       float maxFactor = 1; //don't allow making ray smaller than unit by setting 1.

       if (direction.x > 0) {
           //so we are looking at positive x. determine how many times the ray x we need
           maxFactor = std::max(maxFactor,(worldAABBMax.x - from.x) / direction.x);
       } else {
           maxFactor = std::max(maxFactor,(worldAABBMin.x - from.x) /
                                          direction.x); //Mathematically this should be (from - world.min) / -1 * lookdir, but it cancels out
       }

       if (direction.y > 0) {
           maxFactor =std::max(maxFactor, (worldAABBMax.y - from.y) / direction.y);
       } else {
           maxFactor = std::max(maxFactor, (worldAABBMin.y - from.y) /
                                           direction.y);//Mathematically this should be (from - world.min) / -1 * lookdir, but it cancels out
       }

       if (direction.z > 0) {
           maxFactor = std::max(maxFactor, (worldAABBMax.z - from.z) / direction.z);
       } else {
           maxFactor = std::max(maxFactor, (worldAABBMin.z - from.z) /
                                           direction.z);//Mathematically this should be (from - world.min) / -1 * lookdir, but it cancels out
       }
       direction = direction * maxFactor;
       return GLMConverter::GLMToBlt(direction + from);
   }

GameObject* World::rayCastClosest(glm::vec3 from, glm::vec3 direction, int collisionType, int filterMask,
                                     glm::vec3 *collisionPosition, glm::vec3 *collisionNormal) const {
    btVector3 to = extendRayToWorldAABB(from, direction);
    btCollisionWorld::ClosestRayResultCallback RayCallback(GLMConverter::GLMToBlt(from), to);
    RayCallback.m_collisionFilterGroup = collisionType;
    RayCallback.m_collisionFilterMask = filterMask;

    dynamicsWorld->rayTest(
            GLMConverter::GLMToBlt(from), to,
            RayCallback
    );

    //debugDrawer->flushDraws();
    if (RayCallback.hasHit()) {
        if(collisionPosition != nullptr) {
            *collisionPosition = GLMConverter::BltToGLM(RayCallback.m_hitPointWorld);
        }
        if(collisionNormal != nullptr) {
            *collisionNormal = GLMConverter::BltToGLM(RayCallback.m_hitNormalWorld);
        }
        return static_cast<GameObject *>(RayCallback.m_collisionObject->getUserPointer());
    } else {
        return nullptr;
    }
}

GameObject* World::rayCastClosestOther(const glm::vec3 from, const glm::vec3 direction, const int collisionType, const int filterMask,
                                        const GameObject* ignoreObject,
                                     glm::vec3 *collisionPosition, glm::vec3 *collisionNormal) const {
    btVector3 to = extendRayToWorldAABB(from, direction);
    btCollisionWorld::AllHitsRayResultCallback RayCallback(GLMConverter::GLMToBlt(from), to);
    RayCallback.m_collisionFilterGroup = collisionType;
    RayCallback.m_collisionFilterMask = filterMask;

    dynamicsWorld->rayTest(
            GLMConverter::GLMToBlt(from), to,
            RayCallback
    );

    float closestDistance = std::numeric_limits<float>::max();
    size_t closestIndex = std::numeric_limits<size_t>::max();
    if (RayCallback.hasHit()) {
        for (int i = 0; i < RayCallback.m_collisionObjects.size(); ++i) {
            if (RayCallback.m_collisionObjects[i]->getUserPointer() != nullptr) {
                GameObject* hitObject = static_cast<GameObject *>(RayCallback.m_collisionObjects[i]->getUserPointer());
                if(hitObject->getWorldObjectID() != ignoreObject->getWorldObjectID()) {
                    float distance = glm::distance2(from, GLMConverter::BltToGLM(RayCallback.m_hitPointWorld[i]));
                    if(distance < closestDistance) {
                        closestDistance = distance;
                        closestIndex = i;
                    }
                }
            }
        }
        if(closestIndex == std::numeric_limits<size_t>::max()) {
            return nullptr;
        }
        *collisionPosition = GLMConverter::BltToGLM(RayCallback.m_hitPointWorld[closestIndex]);
        *collisionNormal = GLMConverter::BltToGLM(RayCallback.m_hitNormalWorld[closestIndex]);
        return static_cast<GameObject *>(RayCallback.m_collisionObjects[closestIndex]->getUserPointer());
    }
    return nullptr;
}

GameObject * World::getPointedObject(int collisionType, int filterMask,
                                     glm::vec3 *collisionPosition, glm::vec3 *collisionNormal) const {
    glm::vec3 from, lookDirection;
    currentPlayer->getWhereCameraLooks(from, lookDirection);

    if(guiPickMode) {
        GameObject* pickedGuiElement = nullptr;
        uint32_t pickedLevel = 0;
        //then we don't need to rayTest. We can get the picked object directly by coordinate.
        for (size_t i = 0; i < guiLayers.size(); ++i) {
            GameObject* pickedGuiTemp = dynamic_cast<GameObject*>(guiLayers[i]->getRenderableFromCoordinate(cursor->getTranslate()));
            if(pickedGuiTemp != nullptr && guiLayers[i]->getLevel() >= pickedLevel) {
                pickedGuiElement = pickedGuiTemp;//because we are iterating all the levels
            }
        }
        return pickedGuiElement;
    } else {
        return rayCastClosest(from, lookDirection, collisionType, filterMask, collisionPosition, collisionNormal);
    }
}

void World::checkAndRunTimedEvents() {
    //We have 2 queues, realtime and wall time, we need to check both.
    while(!gameTimeEvents.empty() && gameTimeEvents.top().callTime <= gameTime) {
        gameTimeEvents.top().run();
        gameTimeEvents.pop();
    }
    while(!wallTimeEvents.empty() && wallTimeEvents.top().callTime <= wallTime) {
        wallTimeEvents.top().run();
        wallTimeEvents.pop();
    }
}

   Model *World::findModelByID(uint32_t modelID) const {
    std::unordered_map<uint32_t, Model *>::const_iterator objectIt = objects.find(modelID);
    if(objectIt != objects.end()) {
        return objectIt->second;
    }
    return nullptr;
}

Attachable* World::findAttachableByID(uint32_t objectID) const {
    Player* startingPlayerObject = getStartingPlayer();
    if(startingPlayerObject != nullptr && startingPlayerObject->getWorldObjectID() == objectID) {
        return startingPlayerObject;
    }

    auto objectIt = objects.find(objectID);
    if(objectIt != objects.end()) {
        return objectIt->second;
    }
    auto groupIt = modelGroups.find(objectID);
    if(groupIt != modelGroups.end()) {
        return groupIt->second;
    }
    auto triggerIt = triggers.find(objectID);
    if(triggerIt != triggers.end()) {
        return triggerIt->second;
    }
    auto emitterIt = emitters.find(objectID);
    if(emitterIt != emitters.end()) {
        return emitterIt->second.get();
    }
    auto gpuEmitterIt = gpuParticleEmitters.find(objectID);
    if(gpuEmitterIt != gpuParticleEmitters.end()) {
        return gpuEmitterIt->second.get();
    }
    for(Light* light : lights) {
        if(light->getWorldObjectID() == objectID) {
            return light;
        }
    }
    auto soundIt = sounds.find(objectID);
    if(soundIt != sounds.end()) {
        return soundIt->second.get();
    }
    for(const std::unique_ptr<CameraRig>& cameraRig : cameraRigs) {
        if(cameraRig->getWorldObjectID() == objectID) {
            return cameraRig.get();
        }
    }
    return nullptr;
}

void World::addSound(Sound* sound) {
    sounds[sound->getWorldObjectID()] = std::unique_ptr<Sound>(sound);
}

struct LightCloserToPlayer {
    glm::vec3 playerPosition;
    LightCloserToPlayer(glm::vec3 playerPosition) : playerPosition(playerPosition) {}
   bool operator()(Light const *a, Light const *b) const {
       return glm::length2(a->getPosition() - playerPosition) <
              glm::length2(b->getPosition() - playerPosition);
   }
};
/*
 * Removing a light might happen as world unload, API call or Editor. Since Editor code runs in render stage,
 * And render stage is intentionally separate from Simulation/culling, we don't directly remove but add to
 * pending. This method runs in simulation step to finish the job,
 */
bool World::applyPendingLightRemovals() {
    PROFILE_VISIBILITY("World::applyPendingLightRemovals");
    if (pendingLightRemovals.empty()) {
        return false;
    }
    for (std::vector<Light *>::iterator lightIt = pendingLightRemovals.begin(); lightIt != pendingLightRemovals.end(); ++lightIt) {
        Light* lightToRemove = *lightIt;
        visibilityManager->removeCameras(lightToRemove->getCameras());
        activeLights.erase(std::remove(activeLights.begin(), activeLights.end(), lightToRemove), activeLights.end());
        unusedIDs.push(lightToRemove->getWorldObjectID());
        delete lightToRemove;
    }
    pendingLightRemovals.clear();
    return true;
}

void World::updateActiveLights(bool forceUpdate) {
    PROFILE_VISIBILITY("World::updateActiveLights");
    if(forceUpdate) {
        //force update means a light was removed, so if directional light exists, it is in wrong index now. find and update
        for (size_t lightIndex = 0; lightIndex < lights.size(); ++lightIndex) {
            if (lights[lightIndex]->getLightType() == Light::LightTypes::DIRECTIONAL) {
                directionalLightIndex = lightIndex;
                break;
            }
        }
    } else {
        // if player is not moved around and lights didn't move around, don't update
        float distance = glm::distance(currentPlayer->getPosition(), lastLightUpdatePlayerPosition);
        if (distance < 1.0f) {
            for (size_t lightIndex = 0; lightIndex < lights.size(); ++lightIndex) {
                if (lights[lightIndex]->isFrustumChanged()) {
                    forceUpdate = true;
                    break;
                }
            }
        } else {
            forceUpdate = true;
        }
        if (!forceUpdate) {
            return;
        }
    }

    lastLightUpdatePlayerPosition = currentPlayer->getPosition();
    std::vector<Light *> previousActiveLights = activeLights;
    activeLights.clear();
    std::vector<Light *> culledPointLights;
    for (size_t lightIndex = 0; lightIndex < lights.size(); ++lightIndex) {
        Light *currentLight = lights[lightIndex];
        if (currentLight->getLightType() == Light::LightTypes::POINT) {
            if (playerCamera->isVisible(currentLight->getPosition(), currentLight->getActiveDistance())) {
                culledPointLights.emplace_back(currentLight);
            }
        }
    }

    if (culledPointLights.size() <= static_cast<size_t>(maxLightsOption.getOrDefault(4) - 1)) {
        activeLights.insert(activeLights.end(), culledPointLights.begin(), culledPointLights.end());
        if (directionalLightIndex != -1) {
            activeLights.emplace_back(lights[directionalLightIndex]);
        }
    } else {
        uint32_t pointLightCount = maxLightsOption.getOrDefault(4);
        if (directionalLightIndex != -1) {
            pointLightCount--;
        }
        //this is the case we can't actually activate all the point light, sort and only activate the closest ones
        std::sort(culledPointLights.begin(), culledPointLights.end(), LightCloserToPlayer(currentPlayer->getPosition()));
        for (uint32_t i = 0; i < pointLightCount; ++i) {
            activeLights.emplace_back(culledPointLights[i]);
        }
        if (directionalLightIndex != -1) {
            activeLights.emplace_back(lights[directionalLightIndex]);
        }
    }

    // Now update visibility manager with new lights we just set
    //Removal part
    for (Light* light : previousActiveLights) {
        bool stillActive = false;
        for (Light* newLight : activeLights) {
            if (newLight == light) { stillActive = true; break; }
        }
        if (!stillActive) {
            for (Camera* camera : light->getCameras()) {
                visibilityManager->removeCamera(camera);
            }
        }
    }
    //Adding part
    for (Light* light : activeLights) {
        bool wasActive = false;
        for (Light* oldLight : previousActiveLights) {
            if (oldLight == light) { wasActive = true; break; }
        }
        if (!wasActive) {
            for (Camera* camera : light->getCameras()) {
                visibilityManager->addCamera(camera);
            }
            light->setFrustumChanged(true);
        }
    }
}
void World::fillLightBlock() {
    PROFILE_VISIBILITY("World::fillLightBlock");
    const size_t lightSlotCount = static_cast<size_t>(maxLightsOption.getOrDefault(4));//the shader sizes the block from the same option
    if (activeLights.size() > lightSlotCount) {
        std::cerr << "Can't upload " << activeLights.size() << " lights, the light block holds " << lightSlotCount << ". Extra lights are dropped." << std::endl;
    }
    //member order is LightSource in Lights.glsl. Slots past the active lights stay zero, type 0 like a removed light
    UniformBlockData &lightBlock = frameData.lightBlock;
    lightBlock.clear();
    for (size_t lightIndex = 0; lightIndex < lightSlotCount; ++lightIndex) {
        const Light* light = lightIndex < activeLights.size() ? activeLights[lightIndex] : nullptr;
        lightBlock.beginStruct();
        for (size_t matrixIndex = 0; matrixIndex < 6; ++matrixIndex) {
            bool matrixPresent = light != nullptr && matrixIndex < light->getShadowMatrices().size();
            lightBlock.addMat4(matrixPresent ? light->getShadowMatrices()[matrixIndex] : glm::mat4(0.0f));
        }
        if (light != nullptr) {
            glm::vec3 pointAttenuationOrShadowTexels = light->getAttenuation();
            float pointIntensityOrShadowTexel = light->getIntensity();
            float pointRadiusOrShadowTexel = light->getActiveDistance();
            float pointFalloffOrShadowTexel = light->getFalloffExponent();
            if (light->getLightType() == Light::LightTypes::DIRECTIONAL) {
                //directional lights carry cascade texel world sizes in the point fields, _ShadowTexelWorldSize reads them in this order
                float texelWorldSizes[Light::MAX_DIRECTIONAL_CASCADES] = {};
                const std::vector<Camera*>& cascadeCameras = light->getCameras();
                for (size_t cascadeIndex = 0; cascadeIndex < cascadeCameras.size() && cascadeIndex < Light::MAX_DIRECTIONAL_CASCADES; ++cascadeIndex) {
                    texelWorldSizes[cascadeIndex] = cascadeCameras[cascadeIndex]->getPixelSize();
                }
                pointAttenuationOrShadowTexels = glm::vec3(texelWorldSizes[0], texelWorldSizes[1], texelWorldSizes[2]);
                pointIntensityOrShadowTexel = texelWorldSizes[3];
                pointRadiusOrShadowTexel = texelWorldSizes[4];
                pointFalloffOrShadowTexel = texelWorldSizes[5];
            }
            lightBlock.addVec3(light->getPosition());
            lightBlock.addFloat(pointRadiusOrShadowTexel);
            lightBlock.addVec3(light->getColor());
            lightBlock.addInt(static_cast<int32_t>(light->getLightType()));
            lightBlock.addVec3(pointAttenuationOrShadowTexels);
            lightBlock.addFloat(pointIntensityOrShadowTexel);
            lightBlock.addVec3(light->getAmbientColor());
            lightBlock.addFloat(pointFalloffOrShadowTexel);
        } else {
            lightBlock.addVec3(glm::vec3(0.0f));
            lightBlock.addFloat(0.0f);
            lightBlock.addVec3(glm::vec3(0.0f));
            lightBlock.addInt(0);
            lightBlock.addVec3(glm::vec3(0.0f));
            lightBlock.addFloat(0.0f);
            lightBlock.addVec3(glm::vec3(0.0f));
            lightBlock.addFloat(0.0f);
        }
        lightBlock.endStruct();
    }
}

void World::fillPlayerBlock(UniformBlockData &playerBlock, const glm::vec3 &cameraPosition, const glm::mat4 &cameraMatrix, const glm::mat4 &projectionMatrix) const {
    //member order is PlayerTransformBlock in PlayerInformation.glsl
    const glm::mat4 inverseCamera = glm::inverse(cameraMatrix);
    playerBlock.clear();
    playerBlock.addMat4(cameraMatrix);
    playerBlock.addMat4(projectionMatrix);
    playerBlock.addMat4(projectionMatrix * cameraMatrix);
    playerBlock.addMat4(glm::inverse(projectionMatrix));
    playerBlock.addMat4(inverseCamera);
    playerBlock.addMat3(glm::mat3(glm::transpose(inverseCamera)));
    playerBlock.addVec3(cameraPosition);
    playerBlock.addVec3(glm::vec3(cameraMatrix * glm::vec4(cameraPosition, 1.0f)));
    playerBlock.addVec2(glm::vec2(options->getScreenWidth() / 4, options->getScreenHeight() / 4));
    playerBlock.addInt(static_cast<int32_t>(gameTime));
}

   void World::clearWorldRefsBeforeAttachment(PhysicalRenderable *attachment, const bool removeChildren, const bool forRemoval) {
       Model *modelToClear = dynamic_cast<Model *>(attachment);
       if (modelToClear != nullptr) {
           if (forRemoval) {
               // model will be deleted, and we wanna clear the physics first because model doesn't know the world
               modelToClear->disconnectFromPhysicsWorld(dynamicsWorld);
           }
           untrackRigidBody(attachment->getRigidBody());

           //disconnect AI
           if (modelToClear->getAIID() != 0) {
               unusedIDs.push(modelToClear->getAIID());
               actors.erase(modelToClear->getAIID());
           }
           //remove any active animations
           if (activeAnimations.find(modelToClear) != activeAnimations.end()) {
               delete activeAnimations[modelToClear];
               activeAnimations.erase(modelToClear);
           }
           onLoadAnimations.erase(modelToClear);

           //the lists may still hold it until the next tick rebuilds them
           visibilityManager->clearAllRenderLists();
           //remove its children
           if (removeChildren) {
               std::vector<Attachable*> children(modelToClear->getChildren());
               for (auto child = children.begin(); child != children.end(); ++child) {
                   Model *model = dynamic_cast<Model *>(*child);
                   if (model != nullptr) {
                       clearWorldRefsBeforeAttachment(model, removeChildren, forRemoval);
                   }
               }
           }
           //clear object itself
           objects.erase(modelToClear->getWorldObjectID());
           editor->markMaterialListDirty();
           pendingTransformUploads.erase(modelToClear);
           modelToClear->setPendingTransformUploads(nullptr);
           physicsSimulationActiveModels.erase(modelToClear->getWorldObjectID());//the ID is reused, the request must not carry over
           if (forRemoval) {
               unusedIDs.push(modelToClear->getWorldObjectID());
           }
       }
   }

bool World::isIDUsed(uint32_t id) const {
    if (id == 0 || id == LimonAPI::PLAYER_OBJECT_ID) return true; // 0 is invalid
    if (sky != nullptr && sky->getWorldObjectID() == id) return true;
    if (objects.count(id)) return true;
    if (triggers.count(id)) return true;
    if (actors.count(id)) return true;
    if (guiElements.count(id)) return true;
    if (modelGroups.count(id)) return true;
    for (const Light* l : lights) {
        if (l->getWorldObjectID() == id) return true;
    }
    if (sounds.count(id)) return true;
    return false;
}


bool World::verifyIDs() {
    // Rebuild the free pool from the actual world state on every call. verifyIDs() runs once before
    // sounds/lights are loaded (so their IDs would otherwise be seeded as free gaps) and again after
    // the world is complete; without this reset the stale gaps from the first pass survive into the
    // live pool and get handed out by getNextObjectID(), producing duplicate IDs that then get saved.
    std::queue<uint32_t>().swap(unusedIDs);
    std::set<uint32_t > usedIDs;
    uint32_t maxID = 0;
    usedIDs.insert(LimonAPI::PLAYER_OBJECT_ID);
    /** Places that have IDs:
     * 1) sky
     * 2) objects
     * 3) triggers
     * 4) actors
     * 5) GUI elements
     * 6) model groups
     * 7) lights
     */
    //put sky first, since it is guaranteed to be single
    if(this->sky != nullptr) {
        usedIDs.insert(this->sky->getWorldObjectID());
        maxID = this->sky->getWorldObjectID();
    }

    for(auto object = objects.begin(); object != objects.end(); object++) {
        auto result = usedIDs.insert(object->first);
        if(result.second == false) {
            std::cerr << "world ID repetition on object detected! with id " << object->first << std::endl;
            return false;
        }
        maxID = std::max(maxID,object->first);
    }

    for(auto trigger = triggers.begin(); trigger != triggers.end(); trigger++) {
        auto result = usedIDs.insert(trigger->first);
        if(result.second == false) {
            std::cerr << "world ID repetition on trigger detected! with id " << trigger->first << std::endl;
            return false;
        }
        maxID = std::max(maxID,trigger->first);
    }

    for(auto actor = actors.begin(); actor != actors.end(); actor++) {
        auto result = usedIDs.insert(actor->first);
        if(result.second == false) {
            std::cerr << "world ID repetition detected! ActorInterface with id " << actor->first << std::endl;
            return false;
        }
        maxID = std::max(maxID,actor->first);
    }

    for (auto guiElement = guiElements.begin(); guiElement != guiElements.end(); ++guiElement) {
        auto result = usedIDs.insert(guiElement->first);
        if(result.second == false) {
            std::cerr << "world ID repetition detected! gui element with id " << guiElement->first << std::endl;
            return false;
        }
        maxID = std::max(maxID, guiElement->first);
    }

    for (auto modelGroup = modelGroups.begin(); modelGroup != modelGroups.end(); ++modelGroup) {
        auto result = usedIDs.insert(modelGroup->first);
        if(result.second == false) {
            std::cerr << "world ID repetition on trigger detected! gui element with id " << modelGroup->first << std::endl;
            return false;
        }
        maxID = std::max(maxID, modelGroup->first);
    }

    for (Light* light : lights) {
        uint32_t lightID = light->getWorldObjectID();
        auto result = usedIDs.insert(lightID);
        if (!result.second) {
            std::cerr << "world ID repetition on light detected! with id " << lightID << std::endl;
            return false;
        }
        maxID = std::max(maxID, lightID);
    }

    for (auto& kv : sounds) {
        auto result = usedIDs.insert(kv.first);
        if (!result.second) {
            std::cerr << "world ID repetition on sound detected! with id " << kv.first << std::endl;
            return false;
        }
        maxID = std::max(maxID, kv.first);
    }

    for (const std::unique_ptr<CameraRig>& cameraRig : cameraRigs) {
        uint32_t cameraRigID = cameraRig->getWorldObjectID();
        auto result = usedIDs.insert(cameraRigID);
        if (!result.second) {
            std::cerr << "world ID repetition on camera rig detected! with id " << cameraRigID << std::endl;
            return false;
        }
        maxID = std::max(maxID, cameraRigID);
    }

    uint32_t unusedIDCount = 0;
    for(uint32_t index = 1; index <= maxID; index++) {
        if(usedIDs.count(index) != 1) {
            unusedIDs.push(index);
            unusedIDCount++;
        }
    }
    std::cout << "World load found " << maxID - unusedIDCount << " objects and " << unusedIDCount << " unused IDs." << std::endl;
    OptionsUtil::Options::Option<std::string> dataDirectoryOption = options->getOption<std::string>(HASH("dataDirectory"));
    std::cout << "Data directory is " << dataDirectoryOption.get() << std::endl;
    nextWorldID = maxID+1;
    return true;
}

   std::vector<std::shared_ptr<GraphicsProgram>> World::getAllAvailablePrograms() {
       const AssetTreeManager::AvailableAssetsNode* availableAssetsTree = assetManager->getTree()->getAvailableAssetsTree();
       std::vector<std::shared_ptr<GraphicsProgram>> programs;
       getAllAvailableProgramsRecursive(availableAssetsTree, programs);
       return programs;
   }

   void World::getAllAvailableProgramsRecursive(const AssetTreeManager::AvailableAssetsNode *currentNode, std::vector<std::shared_ptr<GraphicsProgram>> &programs) {
       if (currentNode->assetType == AssetTreeManager::Asset_type_DIRECTORY) {
           const AssetTreeManager::AvailableAssetsNode *vertexShaderNode = nullptr;
           const AssetTreeManager::AvailableAssetsNode *geometryShaderNode = nullptr;
           const AssetTreeManager::AvailableAssetsNode *fragmentShaderNode = nullptr;
           for (auto childNode:currentNode->children) {
               if (childNode->assetType == AssetTreeManager::Asset_type_DIRECTORY) {
                   getAllAvailableProgramsRecursive(childNode, programs);
               } else if (childNode->assetType == AssetTreeManager::Asset_type_GRAPHICSPROGRAM) {
                   if ("vertex.glsl" == childNode->name) { vertexShaderNode = childNode; }
                   else if ("geometry.glsl" == childNode->name) { geometryShaderNode = childNode; }
                   else if ("fragment.glsl" == childNode->name) { fragmentShaderNode = childNode; }
               } else {
                   continue;
               }
           }
           if (vertexShaderNode != nullptr && fragmentShaderNode != nullptr) {
               //if we have both vertex and fragment, then this is a valid program. Geometry is optional.
               std::shared_ptr<GraphicsProgram> foundProgram;
               if (geometryShaderNode != nullptr) {
                   foundProgram = std::make_shared<GraphicsProgram>(assetManager.get(),
                                                                    vertexShaderNode->fullPath,
                                                                    geometryShaderNode->fullPath,
                                                                    fragmentShaderNode->fullPath);
               } else {
                   foundProgram = std::make_shared<GraphicsProgram>(assetManager.get(),
                                                                    vertexShaderNode->fullPath,
                                                                    fragmentShaderNode->fullPath);
               }
               Material::configureProgram(foundProgram);
               programs.emplace_back(foundProgram);
           }
       }

   }
