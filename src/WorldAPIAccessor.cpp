#include "WorldAPIAccessor.h"
#include "World.h"
#include "limonAPI/LimonAPI.h"
#include <algorithm>
#include <cmath>
#include "GameObjects/GUIText.h"
#include "GameObjects/GUIImage.h"
#include "GameObjects/GUIButton.h"
#include "GameObjects/GUIAnimation.h"
#include "GameObjects/SkyBox.h"
#include "Graphics/Particles/GPUParticleEmitter.h"
#include "limonAPI/ActorInterface.h"
#include "GamePlay/APISerializer.h"
#include "GUI/GUITextBase.h"
#include "GUI/GUILayer.h"
#include "GameObjects/TriggerObject.h"
#include "GameObjects/Players/PhysicalPlayer.h"
#include "GameObjects/Model.h"
#include "GameObjects/ModelGroup.h"
#include "GameObjects/Sound.h"
#include "Assets/Animations/AnimationCustom.h"
#include "Utils/GLMConverter.h"
#include "Utils/GLMUtils.h"
#include "GameObjects/Light.h"
#include "Graphics/GraphicsPipeline.h"
#include "Occlusion/VisibilityManager.h"
#include "Graphics/Particles/Emitter.h"
#include "GameObjects/CameraRig.h"
#include "limonAPI/CameraExtensionInterface.h"
#include "Utils/HardCodedTags.h"
#include "Editor/Editor.h"

#ifdef TRACY_ENABLE
#include <cstring>
#include "tracy/TracyC.h"
#include "Package/FileAccessPolicy.h"
#endif

WorldAPIAccessor::WorldAPIAccessor(World* world, LimonAPI* limonAPI) : world(world) {
    limonAPI->worldAddAnimationToObject           = std::bind(&WorldAPIAccessor::addAnimationToObjectWithSound,       this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, false, std::placeholders::_4);
    limonAPI->worldAddAnimationToObjectByName     = std::bind(&WorldAPIAccessor::addAnimationToObjectByNameWithSound, this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, false, std::placeholders::_4);
    limonAPI->worldListLoadedAnimations           = std::bind(&WorldAPIAccessor::listLoadedAnimationsAPI,             this);
    limonAPI->worldAddGuiText                     = std::bind(&WorldAPIAccessor::addGuiText,                         this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4, std::placeholders::_5, std::placeholders::_6, std::placeholders::_7);
    limonAPI->worldAddGuiImage                    = std::bind(&WorldAPIAccessor::addGuiImageAPI,                     this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4, std::placeholders::_5);
    limonAPI->worldAddModel                       = std::bind(&WorldAPIAccessor::addModelApi,                        this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4, std::placeholders::_5, std::placeholders::_6, std::placeholders::_7);
    limonAPI->worldCopyObject                     = std::bind(&WorldAPIAccessor::copyObjectAPI,                      this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3);
    limonAPI->worldSetObjectAI                    = std::bind(&WorldAPIAccessor::setObjectAIAPI,                     this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldSetSkyBox                      = std::bind(&WorldAPIAccessor::setSkyBoxAPI,                       this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4, std::placeholders::_5, std::placeholders::_6, std::placeholders::_7);
    limonAPI->worldAddSound                       = std::bind(&WorldAPIAccessor::addSoundAPI,                        this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4, std::placeholders::_5, std::placeholders::_6);
    limonAPI->worldRemoveSound                    = std::bind(&WorldAPIAccessor::removeSoundAPI,                     this, std::placeholders::_1);
    limonAPI->worldSetModelTemporary              = std::bind(&WorldAPIAccessor::setModelTemporaryAPI,               this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldUpdateGuiText                  = std::bind(&WorldAPIAccessor::updateGuiText,                      this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldGetResultOfTrigger             = std::bind(&WorldAPIAccessor::getResultOfTrigger,                 this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldIsInsideTrigger                = std::bind(&WorldAPIAccessor::isInsideTrigger,                    this, std::placeholders::_1);
    limonAPI->worldGetObjectByName                = std::bind(&WorldAPIAccessor::getObjectByName,                    this, std::placeholders::_1);
    limonAPI->worldGetObjectParent                = std::bind(&WorldAPIAccessor::getObjectParent,                    this, std::placeholders::_1);
    limonAPI->worldGetObjectChildren              = std::bind(&WorldAPIAccessor::getObjectChildren,                  this, std::placeholders::_1);
    limonAPI->worldIsObjectPhysicsConnected       = std::bind(&WorldAPIAccessor::isObjectPhysicsConnected,           this, std::placeholders::_1);
    limonAPI->worldSetPhysicsSimulationActive     = std::bind(&WorldAPIAccessor::setPhysicsSimulationActive,         this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldRemoveGuiElement               = std::bind(&WorldAPIAccessor::removeGuiElement,                   this, std::placeholders::_1);
    limonAPI->worldGetGuiElementPosition          = std::bind(&WorldAPIAccessor::getGuiElementPositionAPI,           this, std::placeholders::_1);
    limonAPI->worldSetGuiElementPosition          = std::bind(&WorldAPIAccessor::setGuiElementPositionAPI,           this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldSetGuiElementVisible           = std::bind(&WorldAPIAccessor::setGuiElementVisibleAPI,            this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldRemoveObject                   = std::bind(&WorldAPIAccessor::removeObject,                       this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldAttachObjectToObject           = std::bind(&WorldAPIAccessor::attachObjectToObject,               this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3);
    limonAPI->worldAttachObjectToObjectAtWorldPosition = std::bind(&WorldAPIAccessor::attachObjectToObjectAtWorldPosition, this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3);
    limonAPI->worldDetachObjectFromParent         = std::bind(&WorldAPIAccessor::detachObjectFromParent,             this, std::placeholders::_1);
    limonAPI->worldAddObjectTag                   = std::bind(&WorldAPIAccessor::addObjectTagAPI,                    this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldRemoveObjectTag                = std::bind(&WorldAPIAccessor::removeObjectTagAPI,                 this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldGetObjectTags                  = std::bind(&WorldAPIAccessor::getObjectTagsAPI,                   this, std::placeholders::_1);
    limonAPI->worldRemoveTriggerObject            = std::bind(&WorldAPIAccessor::removeTriggerObject,                this, std::placeholders::_1);
    limonAPI->worldGetObjectLinearVelocity        = std::bind(&WorldAPIAccessor::getObjectLinearVelocity,            this, std::placeholders::_1);
    limonAPI->worldSetObjectLinearVelocity        = std::bind(&WorldAPIAccessor::setObjectLinearVelocity,            this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldGetObjectMass                  = std::bind(&WorldAPIAccessor::getObjectMass,                      this, std::placeholders::_1);
    limonAPI->worldDisconnectObjectFromPhysics    = std::bind(&WorldAPIAccessor::disconnectObjectFromPhysics,        this, std::placeholders::_1);
    limonAPI->worldReconnectObjectToPhysics       = std::bind(&WorldAPIAccessor::reconnectObjectToPhysics,           this, std::placeholders::_1);
    limonAPI->worldCreateCameraRig                = std::bind(&WorldAPIAccessor::createCameraRig,                    this, std::placeholders::_1);
    limonAPI->worldActivateCameraRig              = std::bind(&WorldAPIAccessor::activateCameraRig,                  this, std::placeholders::_1);
    limonAPI->worldDeactivateCameraRig            = std::bind(&WorldAPIAccessor::deactivateCameraRig,                this);
    limonAPI->worldRemoveCameraRig                = std::bind(&WorldAPIAccessor::removeCameraRig,                    this, std::placeholders::_1);
    limonAPI->worldApplyForce                     = std::bind(&WorldAPIAccessor::applyForceAPI,                      this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3);
    limonAPI->worldApplyForceToPlayer             = std::bind(&WorldAPIAccessor::applyForceToPlayerAPI,              this, std::placeholders::_1);
    limonAPI->worldPlaySound                      = std::bind(&WorldAPIAccessor::playSound,                          this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4, std::placeholders::_5, std::placeholders::_6, std::placeholders::_7);
    limonAPI->worldStopSound                      = std::bind(&WorldAPIAccessor::stopSound,                          this, std::placeholders::_1);
    limonAPI->worldPauseSound                     = std::bind(&WorldAPIAccessor::pauseSound,                         this, std::placeholders::_1);
    limonAPI->worldResumeSound                    = std::bind(&WorldAPIAccessor::resumeSound,                        this, std::placeholders::_1);
    limonAPI->worldSetSoundVolume                 = std::bind(&WorldAPIAccessor::setSoundVolume,                     this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldSetSoundLooped                 = std::bind(&WorldAPIAccessor::setSoundLooped,                     this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldIsSoundPlaying                 = std::bind(&WorldAPIAccessor::isSoundPlaying,                     this, std::placeholders::_1);
    limonAPI->worldSetSoundTemporary              = std::bind(&WorldAPIAccessor::setSoundTemporaryAPI,               this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldSetMusic                       = std::bind(&WorldAPIAccessor::setMusicAPI,                        this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3);
    limonAPI->worldStopMusic                      = std::bind(&WorldAPIAccessor::stopMusic,                          this, std::placeholders::_1);
    limonAPI->worldGetMusicName                   = std::bind(&WorldAPIAccessor::getMusicName,                       this);
    limonAPI->worldIsMusicPlaying                 = std::bind(&WorldAPIAccessor::isMusicPlaying,                     this);
    limonAPI->worldRayCastToCursor                = std::bind(&WorldAPIAccessor::rayCastToCursorAPI,                 this);
    limonAPI->worldRayCast                        = std::bind(&WorldAPIAccessor::rayCastAPI,                         this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldGetObjectTransformation        = std::bind(&WorldAPIAccessor::getObjectTransformationAPI,         this, std::placeholders::_1);
    limonAPI->worldGetObjectTransformationMatrix  = std::bind(&WorldAPIAccessor::getObjectTransformationMatrixAPI,   this, std::placeholders::_1);
    limonAPI->worldGetObjectAABB                  = std::bind(&WorldAPIAccessor::getObjectAABBAPI,                   this, std::placeholders::_1);
    limonAPI->worldGetAIGridFloatingHeight        = std::bind(&WorldAPIAccessor::getAIGridFloatingHeightAPI,         this);
    limonAPI->worldSetObjectTranslate             = std::bind(&WorldAPIAccessor::setObjectTranslateAPI,              this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldSetObjectMass                  = std::bind(&WorldAPIAccessor::setObjectMassAPI,                   this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldSetObjectScale                 = std::bind(&WorldAPIAccessor::setObjectScaleAPI,                  this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldSetObjectOrientation           = std::bind(&WorldAPIAccessor::setObjectOrientationAPI,            this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldAddObjectTranslate             = std::bind(&WorldAPIAccessor::addObjectTranslateAPI,              this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldAddObjectScale                 = std::bind(&WorldAPIAccessor::addObjectScaleAPI,                  this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldAddObjectOrientation           = std::bind(&WorldAPIAccessor::addObjectOrientationAPI,            this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldInteractWithAI                 = std::bind(&WorldAPIAccessor::interactWithAIAPI,                  this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldInteractWithPlayer             = std::bind(&WorldAPIAccessor::interactWithPlayerAPI,              this, std::placeholders::_1);
    limonAPI->worldSimulateInput                  = std::bind(&WorldAPIAccessor::simulateInputAPI,                   this, std::placeholders::_1);
    limonAPI->worldAddTimedEvent                  = std::bind(&WorldAPIAccessor::addTimedEventAPI,                   this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4);
    limonAPI->worldCancelTimedEvent               = std::bind(&WorldAPIAccessor::cancelTimedEventAPI,                this, std::placeholders::_1);
    limonAPI->worldKillPlayer                     = std::bind(&WorldAPIAccessor::killPlayerAPI,                      this);
    limonAPI->worldGetPlayerObjectID              = std::bind(&WorldAPIAccessor::getPlayerObjectIDAPI,               this);
    limonAPI->worldGetTicksPerSecond              = std::bind(&WorldAPIAccessor::getTicksPerSecondAPI,               this);
    limonAPI->worldGetModelAnimationName          = std::bind(&WorldAPIAccessor::getModelAnimationNameAPI,           this, std::placeholders::_1);
    limonAPI->worldGetModelAnimationFinished      = std::bind(&WorldAPIAccessor::getModelAnimationFinishedAPI,       this, std::placeholders::_1);
    limonAPI->worldGetModelAnimationProgress      = std::bind(&WorldAPIAccessor::getModelAnimationProgressAPI,       this, std::placeholders::_1);
    limonAPI->worldListModelAnimations            = std::bind(&WorldAPIAccessor::listModelAnimationsAPI,             this, std::placeholders::_1);
    limonAPI->worldSetAnimationOfModel            = std::bind(&WorldAPIAccessor::setModelAnimationAPI,               this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3);
    limonAPI->worldSetAnimationOfModelWithBlend   = std::bind(&WorldAPIAccessor::setModelAnimationWithBlendAPI,      this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4);
    limonAPI->worldSetModelAnimationSpeed         = std::bind(&WorldAPIAccessor::setModelAnimationSpeedAPI,          this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldGetPlayerPosition              = std::bind(&WorldAPIAccessor::getPlayerPositionAPI,               this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4);
    limonAPI->worldGetPlayerPositionVec4          = std::bind(&WorldAPIAccessor::getPlayerPositionVec4API,           this);
    limonAPI->worldGetPlayerLookDirection         = std::bind(&WorldAPIAccessor::getPlayerLookDirectionAPI,          this);
    limonAPI->worldGetCameraPosition              = std::bind(&WorldAPIAccessor::getCameraPositionAPI,               this);
    limonAPI->worldGetCameraLookDirection         = std::bind(&WorldAPIAccessor::getCameraLookDirectionAPI,          this);
    limonAPI->worldEnableParticleEmitter          = std::bind(&WorldAPIAccessor::enableParticleEmitter,              this, std::placeholders::_1);
    limonAPI->worldDisableParticleEmitter         = std::bind(&WorldAPIAccessor::disableParticleEmitter,             this, std::placeholders::_1);
    limonAPI->worldAddParticleEmitter             = std::bind(&WorldAPIAccessor::addParticleEmitter,                 this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4, std::placeholders::_5, std::placeholders::_6, std::placeholders::_7, std::placeholders::_8, std::placeholders::_9);
    limonAPI->worldRemoveParticleEmitter          = std::bind(&WorldAPIAccessor::removeParticleEmitter,              this, std::placeholders::_1);
    limonAPI->worldSetEmitterParticleSpeed        = std::bind(&WorldAPIAccessor::setEmitterParticleSpeed,            this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3);
    limonAPI->worldSetEmitterParticleGravity      = std::bind(&WorldAPIAccessor::setEmitterParticleGravity,          this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldChangeRenderPipeline           = std::bind(&WorldAPIAccessor::changeRenderPipeline,               this, std::placeholders::_1);
    limonAPI->worldAddLightPoint                  = std::bind(&WorldAPIAccessor::addLightPointAPI,                   this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4, std::placeholders::_5, std::placeholders::_6);
    limonAPI->worldAddLightDirectional            = std::bind(&WorldAPIAccessor::addLightDirectionalAPI,             this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldRemoveLight                    = std::bind(&WorldAPIAccessor::removeLightAPI,                     this, std::placeholders::_1);
    limonAPI->worldAddLightTranslate              = std::bind(&WorldAPIAccessor::addLightTranslateAPI,               this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldSetLightColor                  = std::bind(&WorldAPIAccessor::setLightColorAPI,                   this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldGetLightPosition               = std::bind(&WorldAPIAccessor::getLightPositionAPI,                this, std::placeholders::_1);
    limonAPI->worldGetLightColor                  = std::bind(&WorldAPIAccessor::getLightColorAPI,                   this, std::placeholders::_1);
    limonAPI->worldSetLightTranslate              = std::bind(&WorldAPIAccessor::setLightTranslateAPI,               this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldGetLightType                   = std::bind(&WorldAPIAccessor::getLightTypeAPI,                    this, std::placeholders::_1);
    limonAPI->worldSetLightPointParameters        = std::bind(&WorldAPIAccessor::setLightPointParametersAPI,         this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4, std::placeholders::_5);
    limonAPI->worldGetLightPointParameters        = std::bind(&WorldAPIAccessor::getLightPointParametersAPI,         this, std::placeholders::_1);
    limonAPI->worldSetLightPointAttenuation       = std::bind(&WorldAPIAccessor::setLightPointAttenuationAPI,        this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3);
    limonAPI->worldGetLightPointAttenuation       = std::bind(&WorldAPIAccessor::getLightPointAttenuationAPI,        this, std::placeholders::_1);
    limonAPI->worldSolveLightPointAttenuation     = std::bind(&WorldAPIAccessor::solveLightPointAttenuationAPI,      this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3, std::placeholders::_4);
    limonAPI->worldSetLightAmbient                = std::bind(&WorldAPIAccessor::setLightAmbientAPI,                 this, std::placeholders::_1, std::placeholders::_2);
    limonAPI->worldGetLightAmbient                = std::bind(&WorldAPIAccessor::getLightAmbientAPI,                 this, std::placeholders::_1);

    limonAPI->worldLog = [world](Logger::Subsystem subsystem, Logger::Level level, const std::string& text) {
        world->options->getLogger()->log(subsystem, level, text);
    };
    limonAPI->worldDrawDebugLine = [world](const LimonTypes::Vec4& from, const LimonTypes::Vec4& to,
                                           const LimonTypes::Vec4& fromColor, const LimonTypes::Vec4& toColor,
                                           bool requireCameraTransform) -> uint32_t {
        return world->options->getLogger()->drawLine(
            glm::vec3(from.x, from.y, from.z), glm::vec3(to.x, to.y, to.z),
            glm::vec3(fromColor.x, fromColor.y, fromColor.z), glm::vec3(toColor.x, toColor.y, toColor.z),
            requireCameraTransform);
    };
    limonAPI->worldAddToDebugLine = [world](uint32_t bufferIndex,
                                            const LimonTypes::Vec4& from, const LimonTypes::Vec4& to,
                                            const LimonTypes::Vec4& fromColor, const LimonTypes::Vec4& toColor,
                                            bool requireCameraTransform) -> bool {
        return world->options->getLogger()->drawLine(bufferIndex,
            glm::vec3(from.x, from.y, from.z), glm::vec3(to.x, to.y, to.z),
            glm::vec3(fromColor.x, fromColor.y, fromColor.z), glm::vec3(toColor.x, toColor.y, toColor.z),
            requireCameraTransform);
    };
    limonAPI->worldClearDebugLines = [world](uint32_t bufferIndex) -> bool {
        return world->options->getLogger()->clearLineBuffer(bufferIndex);
    };

#ifdef TRACY_ENABLE
    limonAPI->worldBeginProfileZone = [](const char* name, size_t nameLen) noexcept -> uint64_t {
        uint64_t srcloc = ___tracy_alloc_srcloc_name(0, "", 0, "", 0, name, nameLen, 0);
        ___tracy_c_zone_context ctx = ___tracy_emit_zone_begin_alloc(srcloc, 1);
        uint64_t result = 0;
        static_assert(sizeof(ctx) <= sizeof(uint64_t));
        std::memcpy(&result, &ctx, sizeof(ctx));
        return result;
    };
    limonAPI->worldEndProfileZone = [](uint64_t zoneContext) noexcept {
        ___tracy_c_zone_context ctx;
        std::memcpy(&ctx, &zoneContext, sizeof(ctx));
        ___tracy_emit_zone_end(ctx);
    };
#else
    limonAPI->worldBeginProfileZone = [](const char*, size_t) -> uint64_t { return 0; };
    limonAPI->worldEndProfileZone   = [](uint64_t) {};
#endif

    world->apiInstance = limonAPI;
}

uint32_t WorldAPIAccessor::createCameraRig(const std::string& cameraRigTypeName) {
    CameraExtensionInterface* behaviour = CameraExtensionInterface::createExtension(cameraRigTypeName, world->apiInstance);
    if(behaviour == nullptr) {
        std::cerr << "createCameraRig: camera rig type '" << cameraRigTypeName << "' not found. Is the plugin loaded?" << std::endl;
        return 0;
    }
    uint32_t cameraRigId = world->getNextObjectID();
    std::string cameraRigName = cameraRigTypeName + "_" + std::to_string(cameraRigId);
    world->addCameraRig(std::unique_ptr<CameraRig>(new CameraRig(cameraRigId, cameraRigName, behaviour)));
    return cameraRigId;
}

bool WorldAPIAccessor::activateCameraRig(uint32_t cameraRigId) {
    CameraRig* cameraRig = world->findCameraRigByID(cameraRigId);
    if(cameraRig == nullptr) {
        std::cerr << "activateCameraRig: no camera rig with id " << cameraRigId << std::endl;
        return false;
    }
    world->activateCameraRig(cameraRig);
    return true;
}

void WorldAPIAccessor::deactivateCameraRig() {
    world->activateCameraRig(nullptr);
}

bool WorldAPIAccessor::removeCameraRig(uint32_t rigID) {
    if (world->findCameraRigByID(rigID) == nullptr) {
        std::cerr << "removeCameraRig: no camera rig with id " << rigID << std::endl;
        return false;
    }
    world->removeCameraRig(rigID);
    return true;
}

uint32_t WorldAPIAccessor::addAnimationToObjectWithSound(uint32_t modelID, uint32_t animationID, bool looped, bool startOnLoad,
                                                         const std::string& soundToPlay) {
    if (!soundToPlay.empty() && !FileAccessPolicy::isAllowed(soundToPlay)) {
        return 0;
    }
    World::AnimationStatus* as = new World::AnimationStatus;
    PhysicalRenderable* physicalPointer = nullptr;
    if(world->objects.find(modelID) != world->objects.end()) {
        as->object = world->objects[modelID];
        physicalPointer = world->objects[modelID];
    } else if(world->guiElements.find(modelID) != world->guiElements.end()) {
        as->object = world->guiElements[modelID];
    } else {
        std::cerr << "add animation called for non existent object, skipping. " << std::endl;
        delete as;
        return 0;
    }
    if(world->loadedAnimations.size() <= animationID) {
        std::cerr << "add animation called for non existent animation, skipping. " << std::endl;
        delete as;
        return 0;
    }
    as->animationIndex = animationID;
    as->loop = looped;
    as->startTime = world->gameTime;
    if(world->activeAnimations.count(as->object) != 0) {
        world->options->getLogger()->log(Logger::log_Subsystem_ANIMATION, Logger::log_level_WARN, "Model had custom animation, overriding.");
        if(world->activeAnimations[as->object]->loop) {
            as->originalTransformation = world->activeAnimations[as->object]->originalTransformation;
        } else {
            const AnimationCustom* oldAnimation = &world->loadedAnimations[world->activeAnimations[as->object]->animationIndex];
            float duration = oldAnimation->getDuration();
            oldAnimation->calculateTransform(duration, *as->object->getTransformation());
            //puts the object back on its real parent, so the copy below keeps that link
            world->finishCustomAnimation(world->activeAnimations[as->object]);
            as->originalTransformation = *as->object->getTransformation();
        }
        delete world->activeAnimations[as->object];
    } else {
        as->originalTransformation = *as->object->getTransformation();
    }
    as->object->getTransformation()->setTransformations(glm::vec3(0.0f,0.0f,0.0f),
    glm::vec3(1.0f,1.0f,1.0f),
    glm::quat(1.0f,0.0f,0.0f, 0.0f));

    as->object->getTransformation()->setParentTransform(&as->originalTransformation);
    as->object->setCustomAnimation(true);
    if(physicalPointer != nullptr) {
        applyBodyType(physicalPointer);
    }
    if(startOnLoad) {
        world->onLoadAnimations.insert(as->object);
        as->startTime = 0;
    } else {
        as->startTime = world->gameTime;
    }

    if(!soundToPlay.empty()) {
        as->sound = std::make_unique<Sound>(world->getNextObjectID(), world->assetManager, soundToPlay);
        as->sound->setLoop(looped);
        as->sound->setWorldPosition(as->object->getTransformation()->getTranslate());
        as->sound->play();
    }
    world->activeAnimations[as->object] = as;
    return modelID;
}

uint32_t WorldAPIAccessor::addAnimationToObjectByNameWithSound(uint32_t modelID, const std::string& animationName, bool looped,
                                                               bool startOnLoad, const std::string& soundToPlay) {
    for(uint32_t index = 0; index < world->loadedAnimations.size(); ++index) {
        if(world->loadedAnimations[index].getName() == animationName) {
            return addAnimationToObjectWithSound(modelID, index, looped, startOnLoad, soundToPlay);
        }
    }
    world->options->getLogger()->log(Logger::log_Subsystem_ANIMATION, Logger::log_level_WARN,
                                     "add animation by name called for unknown animation \"" + animationName + "\", skipping.");
    return 0;
}

std::vector<std::string> WorldAPIAccessor::listLoadedAnimationsAPI() const {
    std::vector<std::string> result;
    result.reserve(world->loadedAnimations.size());
    for(const AnimationCustom& animation : world->loadedAnimations) {
        result.push_back(animation.getName());
    }
    return result;
}

uint32_t WorldAPIAccessor::addGuiText(const std::string &fontFilePath, uint32_t fontSize, const std::string &name,
                                      const std::string &text, const glm::vec3 &color,
                                      const glm::vec2 &position, float rotation) {
    if (!FileAccessPolicy::isAllowed(fontFilePath)) {
        return 0;
    }
    return addGuiTextInternal(fontFilePath, fontSize, name, text, color, position, rotation, world->apiGUILayer);
}

uint32_t WorldAPIAccessor::addGuiTextInternal(const std::string &fontFilePath, uint32_t fontSize, const std::string &name,
                                              const std::string &text, const glm::vec3 &color,
                                              const glm::vec2 &position, float rotation, GUILayer *layer) {
    GUIText* tr = new GUIText(world->graphicsWrapper, world->getNextObjectID(), name, world->fontManager.getFont(fontFilePath, fontSize),
                              text, color);
    tr->set2dWorldTransform(toScreenPosition(position), rotation);
    world->guiElements[tr->getWorldObjectID()] = tr;
    layer->addGuiElement(tr);
    return tr->getWorldObjectID();
}

uint32_t WorldAPIAccessor::addGuiImageAPI(const std::string &imageFilePath, const std::string &name,
                                          const LimonTypes::Vec2 &position, const LimonTypes::Vec2 &scale, float rotation) {
    if (!FileAccessPolicy::isAllowed(imageFilePath)) {
        return 0;
    }
    uint32_t guiImageID = addGuiImageInternal(imageFilePath, name, GLMConverter::LimonToGLM(position), rotation, world->apiGUILayer);
    glm::vec2 screenScale;
    screenScale.x = scale.x * world->options->getScreenWidth() / 2;
    screenScale.y = scale.y * world->options->getScreenHeight() / 2;
    static_cast<GUIImage*>(world->guiElements[guiImageID])->setScale(screenScale);
    return guiImageID;
}

uint32_t WorldAPIAccessor::addGuiImageInternal(const std::string &imageFilePath, const std::string &name,
                                               const glm::vec2 &position, float rotation, GUILayer *layer) {
    GUIImage* guiImage = new GUIImage(world->getNextObjectID(), world->options, world->assetManager, name, imageFilePath);//sized to the image
    guiImage->set2dWorldTransform(toScreenPosition(position), rotation);
    world->guiElements[guiImage->getWorldObjectID()] = guiImage;
    layer->addGuiElement(guiImage);
    return guiImage->getWorldObjectID();
}

uint32_t WorldAPIAccessor::addGuiButton(const std::string &name, const std::vector<std::string> &imageFiles,
                                        const glm::vec2 &position, GUILayer *layer) {
    GUIButton* guiButton = new GUIButton(world->getNextObjectID(), world->assetManager, world->apiInstance, name, imageFiles);
    guiButton->set2dWorldTransform(toScreenPosition(position), 0.0f);
    world->guiElements[guiButton->getWorldObjectID()] = guiButton;
    layer->addGuiElement(guiButton);
    return guiButton->getWorldObjectID();
}

uint32_t WorldAPIAccessor::addGuiAnimation(const std::string &name, const std::vector<std::string> &imageFiles,
                                           uint32_t frameSpeed, bool looped, const glm::vec2 &position, GUILayer *layer) {
    GUIAnimation* guiAnimation = new GUIAnimation(world->getNextObjectID(), world->assetManager, name, imageFiles,
                                                  world->gameTime, frameSpeed, looped);
    guiAnimation->set2dWorldTransform(toScreenPosition(position), 0.0f);
    world->guiElements[guiAnimation->getWorldObjectID()] = guiAnimation;
    layer->addGuiElement(guiAnimation);
    return guiAnimation->getWorldObjectID();
}

GUILayer* WorldAPIAccessor::addGuiLayer(uint32_t level) {
    GUILayer* layer = new GUILayer(world->graphicsWrapper, world->debugDrawer, level);
    world->guiLayers.push_back(layer);
    return layer;
}

glm::vec2 WorldAPIAccessor::toScreenPosition(const glm::vec2 &screenFraction) const {
    return glm::vec2(screenFraction.x * world->options->getScreenWidth(), screenFraction.y * world->options->getScreenHeight());
}

bool WorldAPIAccessor::updateGuiText(uint32_t guiTextID, const std::string &newText) {
    if(world->guiElements.find(guiTextID) != world->guiElements.end()) {
        dynamic_cast<GUITextBase*>(world->guiElements[guiTextID])->updateText(newText);
        return true;
    }
    return false;
}

bool WorldAPIAccessor::removeGuiElement(uint32_t guiElementID) {
    if(world->guiElements.find(guiElementID) != world->guiElements.end()) {
        GUIRenderable* temp = world->guiElements[guiElementID];
        if(world->hoveringButton != nullptr && world->hoveringButton->getWorldObjectID() == guiElementID) {
            world->hoveringButton = nullptr;
        }
        if(world->activeAnimations.find(temp) != world->activeAnimations.end()) {
            delete world->activeAnimations[temp];
            world->activeAnimations.erase(temp);
        }
        world->onLoadAnimations.erase(temp);

        world->guiElements.erase(guiElementID);
        world->unusedIDs.push(guiElementID);
        world->tagSystem.removeObject(dynamic_cast<GameObject *>(temp));
        delete temp;
        return true;
    }
    return false;
}

LimonTypes::Vec4 WorldAPIAccessor::getGuiElementPositionAPI(uint32_t guiElementID) const {
    auto it = world->guiElements.find(guiElementID);
    if(it == world->guiElements.end()) return LimonTypes::Vec4(0, 0, 0, 0);
    glm::vec2 pos = it->second->getTranslate();
    return LimonTypes::Vec4(pos.x, pos.y, 0.0f, 1.0f);
}

bool WorldAPIAccessor::setGuiElementPositionAPI(uint32_t guiElementID, const LimonTypes::Vec4& position) {
    auto it = world->guiElements.find(guiElementID);
    if(it == world->guiElements.end()) return false;
    it->second->setTranslate(glm::vec2(position.x, position.y));
    return true;
}

bool WorldAPIAccessor::setGuiElementVisibleAPI(uint32_t guiElementID, bool visible) {
    auto it = world->guiElements.find(guiElementID);
    if(it == world->guiElements.end()) return false;
    it->second->setVisible(visible);
    return true;
}

uint32_t WorldAPIAccessor::addModelApi(const std::string &modelFilePath, float modelWeight, bool physical,
                                       const glm::vec3 &position, const glm::vec3 &scale, const glm::quat &orientation,
                                       const std::string &flipAxes) {
    if (!FileAccessPolicy::isAllowed(modelFilePath)) {
        return 0;
    }
    return addModelInternal(modelFilePath, modelWeight, physical, position, scale, orientation, flipAxes);
}

uint32_t WorldAPIAccessor::addModelInternal(const std::string &modelFilePath, float modelWeight, bool physical,
                                            const glm::vec3 &position, const glm::vec3 &scale, const glm::quat &orientation,
                                            const std::string &flipAxes) {
    uint32_t objectID = world->getNextObjectID();

    Model* newModel = new Model(objectID, world->assetManager, modelWeight, modelFilePath, !physical, world->allocateCullingEntry(), flipAxes);
    newModel->getTransformation()->setTransformations(position, scale, orientation);

    world->addModelToWorld(newModel);

    return objectID;
}

uint32_t WorldAPIAccessor::addTriggerVolume(const glm::vec3 &position) {
    TriggerObject* trigger = new TriggerObject(world->getNextObjectID(), world->apiInstance);
    trigger->getTransformation()->setTranslate(position);
    registerTrigger(trigger);
    return trigger->getWorldObjectID();
}

void WorldAPIAccessor::registerTrigger(TriggerObject *trigger) {
    world->triggers[trigger->getWorldObjectID()] = trigger;
    world->dynamicsWorld->addCollisionObject(trigger->getGhostObject(),
                                             World::CollisionTypes::COLLIDE_TRIGGER_VOLUME | World::CollisionTypes::COLLIDE_EVERYTHING,
                                             World::CollisionTypes::COLLIDE_PLAYER | World::CollisionTypes::COLLIDE_EVERYTHING);
}

uint32_t WorldAPIAccessor::addModelGroup(const std::string &name) {
    ModelGroup* modelGroup = new ModelGroup(world->graphicsWrapper, world->getNextObjectID(), name);
    world->modelGroups[modelGroup->getWorldObjectID()] = modelGroup;
    return modelGroup->getWorldObjectID();
}

bool WorldAPIAccessor::setSkyBoxAPI(const std::string &directory, const std::string &right, const std::string &left,
                                    const std::string &top, const std::string &down, const std::string &back,
                                    const std::string &front) {
    for (const std::string &face : {right, left, top, down, back, front}) {
        if (!FileAccessPolicy::isAllowed(directory + "/" + face)) {
            return false;
        }
    }
    setSkyBoxInternal(directory, right, left, top, down, back, front);
    return true;
}

void WorldAPIAccessor::setSkyBoxInternal(const std::string &directory, const std::string &right, const std::string &left,
                                         const std::string &top, const std::string &down, const std::string &back,
                                         const std::string &front) {
    SkyBox* newSkyBox = new SkyBox(world->getNextObjectID(), world->assetManager, directory, right, left, top, down, back, front);
    delete world->sky;
    world->sky = newSkyBox;
}

bool WorldAPIAccessor::setObjectAIAPI(uint32_t modelID, const std::string &actorTypeName) {
    Model *model = world->findModelByID(modelID);
    if (model == nullptr) {
        return false;
    }
    uint32_t actorID = 0;
    if (model->getAIID() != 0) {
        actorID = model->getAIID();
        world->actors.erase(actorID);
        model->detachAI();
    }
    if (actorTypeName.empty()) {
        if (actorID != 0) {
            world->unusedIDs.push(actorID);
        }
        return true;
    }
    if (actorID == 0) {
        actorID = world->getNextObjectID();
    }
    //a type change keeps the ID
    ActorInterface *newActor = ActorInterface::createActor(actorTypeName, actorID, world->apiInstance);
    if (newActor == nullptr) {
        std::cerr << "setObjectAI: AI type " << actorTypeName << " didn't create an actor, " << model->getName() << " has no AI now." << std::endl;
        world->unusedIDs.push(actorID);
        return false;
    }
    newActor->setModel(model->getWorldObjectID());
    model->attachAI(newActor);
    world->addActor(newActor);
    return true;
}

uint32_t WorldAPIAccessor::copyObjectAPI(uint32_t objectID, bool recursive, const LimonTypes::Vec4 &offset) {
    Attachable* source = world->findAttachableByID(objectID);
    if (source == nullptr) {
        return 0;
    }
    std::unordered_map<uint32_t, uint32_t> idRemap;
    buildCopyIDRemap(source, recursive, idRemap);
    Attachable* copy = copyAttachableRecursive(source, nullptr, recursive, idRemap);
    if (copy == nullptr) {
        return 0;
    }
    copy->getTransformation()->addTranslate(GLMConverter::LimonToGLMV3(offset));
    refreshBroadphaseAabbs(copy);//the copy joined the world before this move
    return idRemap.at(objectID);
}

void WorldAPIAccessor::buildCopyIDRemap(Attachable* source, bool recursive, std::unordered_map<uint32_t, uint32_t>& idRemap) {
    GameObject* sourceGameObject = dynamic_cast<GameObject*>(source);
    if (sourceGameObject == nullptr) {
        std::cerr << "copyObject: an Attachable that isn't a GameObject can't be copied, skipping." << std::endl;
        return;
    }
    idRemap[sourceGameObject->getWorldObjectID()] = world->getNextObjectID();
    if (recursive) {
        for (Attachable* child : source->getChildren()) {
            buildCopyIDRemap(child, true, idRemap);
        }
    }
}

Attachable* WorldAPIAccessor::copyAttachableRecursive(Attachable* source, Attachable* newParent, bool recursive,
                                                      const std::unordered_map<uint32_t, uint32_t>& idRemap) {
    GameObject* sourceGameObject = dynamic_cast<GameObject*>(source);
    if (sourceGameObject == nullptr) {
        return nullptr; // already warned by buildCopyIDRemap
    }
    uint32_t newObjectID = idRemap.at(sourceGameObject->getWorldObjectID());
    Attachable* newObj;
    if (sourceGameObject->getTypeID() == GameObject::ObjectTypes::MODEL) {
        //a model's copy takes its culling entry from this world, clone has no way to reach it
        newObj = new Model(*static_cast<Model*>(sourceGameObject), newObjectID, world->allocateCullingEntry());
    } else {
        newObj = source->clone(newObjectID, world->apiInstance, idRemap);
    }
    if (newObj == nullptr) {
        std::cerr << "copyObject: copying is not supported for object " << sourceGameObject->getWorldObjectID()
                  << " (" << sourceGameObject->getName() << "), skipping." << std::endl;
        world->unusedIDs.push(newObjectID);
        return nullptr;
    }

    //World keeps each type in its own container
    if (Model* newModel = dynamic_cast<Model*>(newObj)) {
        Model* sourceModel = static_cast<Model*>(sourceGameObject);
        if (sourceModel->getAI() != nullptr) {
            uint32_t newAIID = world->getNextObjectID();
            ActorInterface* newActor = ActorInterface::createActor(sourceModel->getAI()->getName(), newAIID, world->apiInstance);
            if (newActor != nullptr) {
                std::vector<LimonTypes::GenericParameter> aiParameters = sourceModel->getAI()->getParameters();
                APISerializer::remapObjectReferenceParameters(aiParameters, idRemap);
                newActor->setParameters(aiParameters);
                newActor->setModel(newModel->getWorldObjectID());
                newModel->attachAI(newActor);
                world->addActor(newActor);
            } else {
                world->unusedIDs.push(newAIID);
            }
        }

        world->addModelToWorld(newModel);
        newModel->getRigidBody()->activate();

        if (world->onLoadAnimations.find(sourceModel) != world->onLoadAnimations.end() &&
                world->activeAnimations.find(sourceModel) != world->activeAnimations.end()) {
            addAnimationToObject(newModel->getWorldObjectID(), world->activeAnimations[sourceModel]->animationIndex, true, true);
        }
    } else if (Light* newLight = dynamic_cast<Light*>(newObj)) {
        if (!world->addLight(newLight)) {
            //copying the map's only directional light, World refuses a second one
            world->unusedIDs.push(newObjectID);
            delete newLight;
            return nullptr;
        }
    } else if (CameraRig* newRig = dynamic_cast<CameraRig*>(newObj)) {
        world->addCameraRig(std::unique_ptr<CameraRig>(newRig));
    } else if (Sound* newSound = dynamic_cast<Sound*>(newObj)) {
        world->addSound(newSound);
    } else if (Emitter* newEmitter = dynamic_cast<Emitter*>(newObj)) {
        world->emitters[newEmitter->getWorldObjectID()] = std::shared_ptr<Emitter>(newEmitter);
    } else if (GPUParticleEmitter* newGPUEmitter = dynamic_cast<GPUParticleEmitter*>(newObj)) {
        world->gpuParticleEmitters[newGPUEmitter->getWorldObjectID()] = std::shared_ptr<GPUParticleEmitter>(newGPUEmitter);
    } else if (TriggerObject* newTrigger = dynamic_cast<TriggerObject*>(newObj)) {
        registerTrigger(newTrigger);
    } else {
        std::cerr << "copyObject: object " << sourceGameObject->getName() << " has clone() but no registration path, it will leak." << std::endl;
    }

    if (newParent != nullptr) {
        //newObj sits at source's world position (from clone()), attach derives the local offset from that
        attach(newObj, newParent, source->getParentBoneID(), true, true);
    }

    if (recursive) {
        for (Attachable* child : source->getChildren()) {
            copyAttachableRecursive(child, newObj, true, idRemap);
        }
    }

    return newObj;
}

bool WorldAPIAccessor::setModelTemporaryAPI(uint32_t modelID, bool temporary) {
    Model* model = world->findModelByID(modelID);
    if(model == nullptr) {
        return false;
    }
    model->setTemporary(temporary);
    return true;
}

bool WorldAPIAccessor::resolveAttachmentBone(const Attachable *parent, const std::string &boneName, int32_t &boneID) const {
    boneID = -1;
    if(boneName.empty()) {
        return true;
    }
    const Model* parentModel = dynamic_cast<const Model*>(parent);
    if(parentModel == nullptr) {
        std::cerr << "Bone \"" << boneName << "\" requested, but the parent object is not a model, attachment failed." << std::endl;
        return false;
    }
    boneID = parentModel->getModelAsset()->getBoneIDByName(boneName);
    if(boneID == -1) {
        std::cerr << "Bone \"" << boneName << "\" not found on model " << parentModel->getName() << ", attachment failed." << std::endl;
        return false;
    }
    return true;
}

bool WorldAPIAccessor::attachObjectToObject(uint32_t objectID, uint32_t objectToAttachToID, const std::string &boneName) {
    if(objectID == objectToAttachToID) {
        return false;
    }

    Attachable* objectToAttach = world->findAttachableByID(objectID);
    if(objectToAttach == nullptr) {
        return false;
    }

    Attachable* objectToAttachTo = world->findAttachableByID(objectToAttachToID);
    if(objectToAttachTo == nullptr) {
        return false;
    }

    int32_t boneID = -1;
    if(!resolveAttachmentBone(objectToAttachTo, boneName, boneID)) {
        return false;
    }

    // generateWorldTransformWithParent uses parent->generateWorldTransformDefault() (no center
    // offset) when composing the chain, while the parent renders via processTransformForPyhsics
    // which applies -centerOffset.  Shift the child's local translate by -parentCenterOffset
    // so the two cancel and the child ends up at the caller's intended local position.
    PhysicalRenderable* physicalParent = dynamic_cast<PhysicalRenderable*>(objectToAttachTo);
    if(boneID == -1 && physicalParent != nullptr && physicalParent->getCenterOffset() != glm::vec3(0.0f)) {
        //a bone attachment composes against the bone transform, which never carries the model's center offset
        objectToAttach->getTransformation()->addTranslate(-1.0f * physicalParent->getCenterOffset());
    }
    attach(objectToAttach, objectToAttachTo, boneID, false, true);
    return true;
}

bool WorldAPIAccessor::attachObjectToObjectAtWorldPosition(uint32_t objectID, uint32_t objectToAttachToID, const std::string &boneName) {
    if(objectID == objectToAttachToID) {
        return false;
    }

    Attachable* objectToAttach = world->findAttachableByID(objectID);
    if(objectToAttach == nullptr) {
        return false;
    }

    Attachable* objectToAttachTo = world->findAttachableByID(objectToAttachToID);
    if(objectToAttachTo == nullptr) {
        return false;
    }

    int32_t boneID = -1;
    if(!resolveAttachmentBone(objectToAttachTo, boneName, boneID)) {
        return false;
    }

    // Child is at its world position; derive local offset from parent's world transform.
    attach(objectToAttach, objectToAttachTo, boneID, true, true);
    return true;
}

bool WorldAPIAccessor::detachObjectFromParent(uint32_t objectID) {
    Attachable* objectToDetach = world->findAttachableByID(objectID);
    if(objectToDetach == nullptr || objectToDetach->getParentObject() == nullptr) {
        return false;
    }
    detach(objectToDetach);
    return true;
}

bool WorldAPIAccessor::addObjectTagAPI(uint32_t objectID, const std::string &tag) {
    Model* model = world->findModelByID(objectID);
    if(model == nullptr) {
        return false;
    }
    world->editor->addKnownTag(tag);
    world->tagSystem.setTagEdit(model, tag, true);
    return true;
}

bool WorldAPIAccessor::removeObjectTagAPI(uint32_t objectID, const std::string &tag) {
    Model* model = world->findModelByID(objectID);
    if(model == nullptr) {
        return false;
    }
    world->editor->addKnownTag(tag);
    world->tagSystem.setTagEdit(model, tag, false);
    return true;
}

std::vector<std::string> WorldAPIAccessor::getObjectTagsAPI(uint32_t objectID) const {
    std::vector<std::string> tags;
    Model* model = world->findModelByID(objectID);
    if(model == nullptr) {
        return tags;
    }
    for(const HashUtil::HashedString& currentTag:model->getTags()) {
        tags.emplace_back(currentTag.text);
    }
    return tags;
}

void WorldAPIAccessor::attach(Attachable *child, Attachable *parent, int32_t boneID, bool keepWorldPosition, bool recenterGroup) {
    if(child->getParentObject() != nullptr) {
        //attachTo doesn't leave the old parent, its children list would keep a stale entry
        const glm::vec3 localTranslate = child->getTransformation()->getTranslateSingle();
        const glm::vec3 localScale = child->getTransformation()->getScaleSingle();
        const glm::quat localOrientation = child->getTransformation()->getOrientationSingle();
        detach(child);
        if(!keepWorldPosition) {
            child->getTransformation()->setTransformations(localTranslate, localScale, localOrientation);
        }
    }
    ModelGroup* parentGroup = dynamic_cast<ModelGroup*>(parent);
    PhysicalRenderable* childRenderable = dynamic_cast<PhysicalRenderable*>(child);
    if(parentGroup != nullptr && childRenderable != nullptr) {
        if(recenterGroup) {
            parentGroup->addChild(childRenderable);//averaging re-centers the group gizmo on its children's centroid; child world positions are preserved
        } else {
            parentGroup->addChildWithoutRecentering(childRenderable);
        }
    } else if(keepWorldPosition) {
        child->attachTo(parent, boneID);
    } else {
        child->attachToWithLocalOffset(parent, boneID);
    }

    if(childRenderable != nullptr) {
        applyBodyType(childRenderable);
    }
    Attachable* root = parent;
    while(root->getParentObject() != nullptr) {
        root = root->getParentObject();
    }
    GameObject* rootObject = dynamic_cast<GameObject*>(root);
    int rootIndex = rootObject != nullptr ? static_cast<int>(rootObject->getWorldObjectID()) : -1;
    //the rest of root's tree already carries rootIndex, walking all of it per attach made loading quadratic.
    //A root getting its first child still holds -1
    setOwnHierarchyRootIndex(root, rootIndex);
    setHierarchyRootIndex(child, rootIndex);
    world->tagSystem.hierarchyChanged(child);
    refreshBroadphaseAabbs(child);//attaching at a local offset moves the child, and a static parent doesn't re-add it
    refreshNearestModelGroup(child);
}

void WorldAPIAccessor::detach(Attachable *child) {
    ModelGroup* parentGroup = dynamic_cast<ModelGroup*>(child->getParentObject());
    if(parentGroup != nullptr) {
        parentGroup->removeChild(child);
    } else {
        child->detach();
    }
    PhysicalRenderable* childRenderable = dynamic_cast<PhysicalRenderable*>(child);
    if(childRenderable != nullptr) {
        applyBodyType(childRenderable);
    }
    GameObject* childObject = dynamic_cast<GameObject*>(child);
    setHierarchyRootIndex(child, childObject != nullptr && child->hasChildren() ? static_cast<int>(childObject->getWorldObjectID()) : -1);
    world->tagSystem.hierarchyChanged(child);
    refreshNearestModelGroup(child);
}

WorldAPIAccessor::BodyTypes WorldAPIAccessor::calculateBodyType(const Model *model) const {
    //animated shapes follow bones, a static body can't
    if(model->isAnimated() || model->getCustomAnimation()) {
        return BodyTypes::KINEMATIC;
    }
    const Attachable* parent = model->getParentObject();
    if(parent == nullptr) {
        return model->getMass() > 0 ? BodyTypes::DYNAMIC : BodyTypes::STATIC;
    }
    return calculateParentBodyType(parent) == BodyTypes::STATIC ? BodyTypes::STATIC : BodyTypes::KINEMATIC;
}

WorldAPIAccessor::BodyTypes WorldAPIAccessor::calculateParentBodyType(const Attachable *parent) const {
    const Model* parentModel = dynamic_cast<const Model*>(parent);
    if(parentModel != nullptr) {
        return calculateBodyType(parentModel);
    }
    if(dynamic_cast<const Player*>(parent) != nullptr) {
        return BodyTypes::KINEMATIC;
    }
    //groups, lights, rigs and sounds have no body, they only move if something moves them, same as a static model
    if(parent->getParentObject() == nullptr) {
        return BodyTypes::STATIC;
    }
    return calculateParentBodyType(parent->getParentObject());
}

void WorldAPIAccessor::applyBodyType(PhysicalRenderable *renderable) {
    Model* model = dynamic_cast<Model*>(renderable);
    if(model != nullptr) {
        btRigidBody* body = model->getRigidBody();
        int collisionFlags = body->getCollisionFlags() & ~(btCollisionObject::CF_STATIC_OBJECT | btCollisionObject::CF_KINEMATIC_OBJECT);
        int activationState = ACTIVE_TAG;
        switch (calculateBodyType(model)) {
            case BodyTypes::STATIC:
                collisionFlags |= btCollisionObject::CF_STATIC_OBJECT;
                break;
            case BodyTypes::KINEMATIC:
                collisionFlags |= btCollisionObject::CF_KINEMATIC_OBJECT;
                activationState = DISABLE_DEACTIVATION;
                break;
            case BodyTypes::DYNAMIC:
                break;
        }
        if(collisionFlags != body->getCollisionFlags()) {
            //the collision group depends on the body type, and Bullet only reads it when the body is added
            const bool connected = !model->isDisconnected();
            if(connected) {
                model->disconnectFromPhysicsWorld(world->dynamicsWorld);
            }
            body->setCollisionFlags(collisionFlags);
            body->forceActivationState(activationState);//setActivationState can't leave DISABLE_DEACTIVATION
            if(connected) {
                world->connectModelToPhysics(model);
            }
        }
    }
    for(Attachable* child : renderable->getChildren()) {
        PhysicalRenderable* childRenderable = dynamic_cast<PhysicalRenderable*>(child);
        if(childRenderable != nullptr) {
            applyBodyType(childRenderable);
        }
    }
}

void WorldAPIAccessor::refreshBroadphaseAabbs(Attachable *moved) {
    Model* model = dynamic_cast<Model*>(moved);
    if(model != nullptr && model->getParentBoneID() != -1 && model->isPoseCurrent()) {
        //moving it doesn't write its body. A skipped parent's attachments are masked off, its next pose writes them
        model->posePhysicsBody();
    }
    if(model != nullptr && !model->isDisconnected()) {
        world->dynamicsWorld->updateSingleAabb(model->getRigidBody());
        btGhostObject* animationGhost = model->getAnimationGhost();
        if(animationGhost != nullptr && animationGhost->getBroadphaseHandle() != nullptr) {
            world->dynamicsWorld->updateSingleAabb(animationGhost);
        }
    }
    TriggerObject* trigger = dynamic_cast<TriggerObject*>(moved);
    if(trigger != nullptr) {
        world->dynamicsWorld->updateSingleAabb(trigger->getGhostObject());
    }
    for(Attachable* child : moved->getChildren()) {
        refreshBroadphaseAabbs(child);
    }
}

void WorldAPIAccessor::setHierarchyRootIndex(Attachable *subtreeRoot, int rootIndex) {
    setOwnHierarchyRootIndex(subtreeRoot, rootIndex);
    for(Attachable* child : subtreeRoot->getChildren()) {
        setHierarchyRootIndex(child, rootIndex);
    }
}

void WorldAPIAccessor::setOwnHierarchyRootIndex(Attachable *node, int rootIndex) {
    Model* model = dynamic_cast<Model*>(node);
    if(model != nullptr && model->getRigidBody()->getUserIndex() != rootIndex) {
        model->getRigidBody()->setUserIndex(rootIndex);
        //existing pairs never pass through the filter again, re-adding the body is what re-evaluates them
        if(!model->isDisconnected()) {
            model->disconnectFromPhysicsWorld(world->dynamicsWorld);
            world->connectModelToPhysics(model);
        }
    }
}

void WorldAPIAccessor::refreshNearestModelGroup(Attachable *subtreeRoot) {
    assignNearestModelGroup(subtreeRoot, ModelGroup::findNearestFor(subtreeRoot));
}

void WorldAPIAccessor::assignNearestModelGroup(Attachable *node, ModelGroup *group) {
    ModelGroup* nodeAsGroup = dynamic_cast<ModelGroup*>(node);
    if (nodeAsGroup != nullptr) {
        group = nodeAsGroup;//below a group its members belong to it, wherever the group itself hangs
    } else {
        Model* model = dynamic_cast<Model*>(node);
        if (model != nullptr) {
            CullingEntry* cullingEntry = model->getCullingEntry();
            if (cullingEntry->nearestModelGroup != group) {
                //both boxes change, the one left behind as much as the new one
                if (cullingEntry->nearestModelGroup != nullptr) {
                    cullingEntry->nearestModelGroup->markAabbStale();
                }
                if (group != nullptr) {
                    group->markAabbStale();
                }
                cullingEntry->nearestModelGroup = group;
            }
        }
    }
    for (Attachable* child : node->getChildren()) {
        assignNearestModelGroup(child, group);
    }
}

bool WorldAPIAccessor::changeModelMass(uint32_t objectID, float newMass) {
    Model *model = world->findModelByID(objectID);
    if (model == nullptr) {
        return false;
    }
    if (model->isAnimated()) {
        //animated bodies are kinematic and always use the convex hull regardless of mass; nothing to switch.
        world->options->getLogger()->log(Logger::log_Subsystem_MODEL, Logger::log_level_WARN,
                                  "Mass change requested for animated model, ignored.");
        return false;
    }

    model->setMassValue(newMass);

    //Bullet requires the body to be out of the world while its collision shape and mass props change.
    bool connected = !model->isDisconnected();
    if (connected) {
        model->disconnectFromPhysicsWorld(world->dynamicsWorld);
    }

    model->reloadPhysicsShape();
    world->tagSystem.massChanged(model);

    if (connected) {
        world->connectModelToPhysics(model);
    }
    //reloadPhysicsShape sets the type from mass alone, a parent may override it and children follow this one
    applyBodyType(model);
    return true;
}


//the same models clearWorldRefsBeforeAttachment walks, deepest first
void WorldAPIAccessor::collectModelsChildrenFirst(Model* model, std::vector<Model*>& models) {
    for(Attachable* child : model->getChildren()) {
        Model* childModel = dynamic_cast<Model*>(child);
        if(childModel != nullptr) {
            collectModelsChildrenFirst(childModel, models);
        }
    }
    models.push_back(model);
}

bool WorldAPIAccessor::removeObject(uint32_t objectID, const bool &removeChildren) {
    Model* modelToRemove = world->findModelByID(objectID);
    if(modelToRemove == nullptr) {
        return false;
    }
    //children first, so each one still has its parent to leave
    std::vector<Model*> modelsToDelete;
    std::vector<Attachable*> survivingChildren;
    if(removeChildren) {
        collectModelsChildrenFirst(modelToRemove, modelsToDelete);
    } else {
        survivingChildren = modelToRemove->getChildren();
        modelsToDelete.push_back(modelToRemove);
    }
    world->clearWorldRefsBeforeAttachment(modelToRemove, removeChildren, true);
    for(Model* model : modelsToDelete) {
        world->deleteModel(model);
    }
    //the destructor cut them loose, a group they reached through the removed model is no longer theirs
    for(Attachable* child : survivingChildren) {
        refreshNearestModelGroup(child);
    }
    return true;
}

bool WorldAPIAccessor::removeTriggerObject(uint32_t triggerobjectID) {
    if(world->triggers.find(triggerobjectID) != world->triggers.end()) {
        TriggerObject* objectToRemove = world->triggers[triggerobjectID];
        world->dynamicsWorld->removeCollisionObject(objectToRemove->getGhostObject());
        world->tagSystem.removeObject(objectToRemove);
        delete world->triggers[triggerobjectID];
        world->triggers.erase(triggerobjectID);
        world->unusedIDs.push(triggerobjectID);
        return true;
    }
    return false;
}

std::vector<LimonTypes::GenericParameter> WorldAPIAccessor::getResultOfTrigger(uint32_t triggerObjectID, uint32_t triggerCodeID) {
    std::vector<LimonTypes::GenericParameter> result;
    if(world->triggers.find(triggerObjectID) != world->triggers.end()) {
        TriggerObject* to = world->triggers[triggerObjectID];
        result = to->getResultOfCode(triggerCodeID);
    }
    return result;
}

bool WorldAPIAccessor::isInsideTrigger(uint32_t triggerID) const {
    auto it = world->triggers.find(triggerID);
    if(it == world->triggers.end()) {
        return false;
    }
    return it->second->isInside();
}

uint32_t WorldAPIAccessor::getObjectByName(const std::string& name) const {
    for(auto& kv : world->objects) {
        if(kv.second->getName() == name) {
            return kv.second->getWorldObjectID();
        }
    }
    for(auto& kv : world->guiElements) {
        GameObject* go = dynamic_cast<GameObject*>(kv.second);
        if(go != nullptr && go->getName() == name) {
            return go->getWorldObjectID();
        }
    }
    for(auto& kv : world->triggers) {
        if(kv.second->getName() == name) {
            return kv.second->getWorldObjectID();
        }
    }
    return 0;
}

uint32_t WorldAPIAccessor::getObjectParent(uint32_t objectID) const {
    Attachable* object = world->findAttachableByID(objectID);
    if(object == nullptr) return 0;
    Attachable* parent = object->getParentObject();
    if(parent == nullptr) return 0;
    GameObject* parentGO = dynamic_cast<GameObject*>(parent);
    if(parentGO == nullptr) return 0;
    return parentGO->getWorldObjectID();
}

std::vector<uint32_t> WorldAPIAccessor::getObjectChildren(uint32_t objectID) const {
    std::vector<uint32_t> childIDs;
    Attachable* object = world->findAttachableByID(objectID);
    if(object == nullptr) return childIDs;
    for(Attachable* child : object->getChildren()) {
        GameObject* childGameObject = dynamic_cast<GameObject*>(child);
        if(childGameObject != nullptr) {
            childIDs.push_back(childGameObject->getWorldObjectID());
        }
    }
    return childIDs;
}

bool WorldAPIAccessor::isObjectPhysicsConnected(uint32_t objectID) const {
    Model* model = world->findModelByID(objectID);
    if(model == nullptr) return false;
    return !model->isDisconnected();
}

bool WorldAPIAccessor::setPhysicsSimulationActive(uint32_t objectID, bool active) {
    Model* model = world->findModelByID(objectID);
    if(model == nullptr) {
        return false;
    }
    if(active) {
        world->physicsSimulationActiveModels.insert(objectID);
    } else {
        world->physicsSimulationActiveModels.erase(objectID);
    }
    return true;
}

bool WorldAPIAccessor::disconnectObjectFromPhysics(uint32_t objectWorldID) {
    Model* model = world->findModelByID(objectWorldID);
    if(model == nullptr) {
        return false;
    }
    model->disconnectFromPhysicsWorld(world->dynamicsWorld);
    return true;
}

bool WorldAPIAccessor::reconnectObjectToPhysics(uint32_t objectWorldID) {
    Model* model = world->findModelByID(objectWorldID);
    if(model == nullptr) {
        return false;
    }

    world->connectModelToPhysics(model);
    return true;
}

bool WorldAPIAccessor::disconnectObjectFromPhysicsRequest(uint32_t objectWorldID) {
    Model* model = world->findModelByID(objectWorldID);
    if(model == nullptr) {
        return false;
    }
    world->disconnectedModels.insert(model->getWorldObjectID());
    return true;
}

bool WorldAPIAccessor::reconnectObjectToPhysicsRequest(uint32_t objectWorldID) {
    Model* model = world->findModelByID(objectWorldID);
    if(model == nullptr) {
        return false;
    }
    world->disconnectedModels.erase(model->getWorldObjectID());
    return true;
}

LimonTypes::Vec4 WorldAPIAccessor::getObjectLinearVelocity(uint32_t objectID) const {
    Model* model = world->findModelByID(objectID);
    if(model == nullptr || model->getRigidBody() == nullptr) {
        return LimonTypes::Vec4(0, 0, 0, 0);
    }
    btVector3 vel = model->getRigidBody()->getLinearVelocity();
    return LimonTypes::Vec4(vel.x(), vel.y(), vel.z(), 0.0f);
}

bool WorldAPIAccessor::setObjectLinearVelocity(uint32_t objectID, const LimonTypes::Vec4 &velocity) {
    Model* model = world->findModelByID(objectID);
    if(model == nullptr || model->getRigidBody() == nullptr) {
        return false;
    }
    model->getRigidBody()->setLinearVelocity(btVector3(velocity.x, velocity.y, velocity.z));
    model->getRigidBody()->activate(true);
    return true;
}

float WorldAPIAccessor::getObjectMass(uint32_t objectID) const {
    Model* model = world->findModelByID(objectID);
    if(model == nullptr || model->getRigidBody() == nullptr) {
        return 0.0f;
    }
    btScalar invMass = model->getRigidBody()->getInvMass();
    if(invMass == 0.0f) {
        return 0.0f; // static object
    }
    return 1.0f / invMass;
}

bool WorldAPIAccessor::applyForceAPI(uint32_t objectID, const LimonTypes::Vec4 &forcePosition, const LimonTypes::Vec4 &forceAmount) {
    Model* model = world->findModelByID(objectID);
    if(model == nullptr) {
        return false;
    }
    model->getRigidBody()->activate(true);
    btVector3 forcePositionRelative = GLMConverter::LimonToBlt(forcePosition) - model->getRigidBody()->getCenterOfMassTransform().getOrigin();
    model->getRigidBody()->applyForce(GLMConverter::LimonToBlt(forceAmount), forcePositionRelative);
    return true;
}

bool WorldAPIAccessor::applyForceToPlayerAPI(const LimonTypes::Vec4 &forceAmount) {
    if(world->physicalPlayer == nullptr) {
        return false;
    }
    world->physicalPlayer->getRigidBody()->activate(true);
    world->physicalPlayer->getRigidBody()->applyForce(GLMConverter::LimonToBlt(forceAmount), btVector3(0,0,0));
    return true;
}

std::vector<LimonTypes::GenericParameter> WorldAPIAccessor::rayCastToCursorAPI() const {
    std::vector<LimonTypes::GenericParameter> result;
    glm::vec3 position, normal;
    GameObject* gameObject = world->getPointedObject(World::COLLIDE_EVERYTHING, World::COLLIDE_MODELS | World::COLLIDE_EVERYTHING, &position, &normal);

    if(gameObject == nullptr) {
        return result;
    }
    LimonTypes::GenericParameter objectIDParam;
    objectIDParam.valueType = LimonTypes::GenericParameter::ValueTypes::LONG;
    objectIDParam.value.longValue = gameObject->getWorldObjectID();
    result.push_back(objectIDParam);

    LimonTypes::GenericParameter positionParam;
    positionParam.valueType = LimonTypes::GenericParameter::ValueTypes::VEC4;
    positionParam.value.vectorValue.x = position.x;
    positionParam.value.vectorValue.y = position.y;
    positionParam.value.vectorValue.z = position.z;
    result.push_back(positionParam);

    LimonTypes::GenericParameter normalParam;
    normalParam.valueType = LimonTypes::GenericParameter::ValueTypes::VEC4;
    normalParam.value.vectorValue.x = normal.x;
    normalParam.value.vectorValue.y = normal.y;
    normalParam.value.vectorValue.z = normal.z;
    result.push_back(normalParam);

    if(gameObject->getTypeID() == GameObject::ObjectTypes::MODEL) {
        Model* foundModel = dynamic_cast<Model*>(gameObject);
        if(foundModel != nullptr && foundModel->getAIID() != 0) {
            LimonTypes::GenericParameter aiIDParam;
            aiIDParam.valueType = LimonTypes::GenericParameter::ValueTypes::LONG;
            aiIDParam.value.longValue = foundModel->getAIID();
            result.push_back(aiIDParam);
        }
    }

    return result;
}

std::vector<LimonTypes::GenericParameter> WorldAPIAccessor::rayCastAPI(const LimonTypes::Vec4 &start, const LimonTypes::Vec4 &direction) const {
    std::vector<LimonTypes::GenericParameter> result;
    glm::vec3 position, normal;
    glm::vec3 startGLM = GLMConverter::LimonToGLMV3(start);
    glm::vec3 directionGLM = GLMConverter::LimonToGLMV3(direction);
    GameObject* gameObject = world->rayCastClosest(startGLM, directionGLM, World::COLLIDE_EVERYTHING, World::COLLIDE_MODELS | World::COLLIDE_EVERYTHING, &position, &normal);

    glm::vec3 color = glm::vec3(1.0f, 1.0f, 1.0f);
    glm::vec3 color2 = glm::vec3(0.0f, 0.0f, 0.0f);
    static uint32_t drawLineBufferId = 0;

    OptionsUtil::Options::Option<bool> debugDrawLinesOption = world->options->getOption<bool>(HASH("debug_drawLines"));
    bool debugDrawLines = debugDrawLinesOption.getOrDefault(false);

    if(debugDrawLines) {
        if(drawLineBufferId != 0) {
            world->options->getLogger()->clearLineBuffer(drawLineBufferId);
        }
        drawLineBufferId = world->options->getLogger()->drawLine(startGLM, startGLM + directionGLM, color, color2, true);
    }

    if(gameObject == nullptr) {
        return result;
    }
    LimonTypes::GenericParameter objectIDParam;
    objectIDParam.valueType = LimonTypes::GenericParameter::ValueTypes::LONG;
    objectIDParam.value.longValue = gameObject->getWorldObjectID();
    objectIDParam.description = "objectID for what we hit";
    objectIDParam.isSet = true;
    result.push_back(objectIDParam);

    LimonTypes::GenericParameter positionParam;
    positionParam.valueType = LimonTypes::GenericParameter::ValueTypes::VEC4;
    positionParam.value.vectorValue.x = position.x;
    positionParam.value.vectorValue.y = position.y;
    positionParam.value.vectorValue.z = position.z;
    positionParam.description = "hit coordinates";
    positionParam.isSet = true;
    result.push_back(positionParam);

    LimonTypes::GenericParameter normalParam;
    normalParam.valueType = LimonTypes::GenericParameter::ValueTypes::VEC4;
    normalParam.value.vectorValue.x = normal.x;
    normalParam.value.vectorValue.y = normal.y;
    normalParam.value.vectorValue.z = normal.z;
    normalParam.description = "hit normal";
    normalParam.isSet = true;
    result.push_back(normalParam);

    if(gameObject->getTypeID() == GameObject::ObjectTypes::MODEL) {
        Model* foundModel = dynamic_cast<Model*>(gameObject);
        if(foundModel != nullptr && foundModel->getAIID() != 0) {
            LimonTypes::GenericParameter aiIDParam;
            aiIDParam.valueType = LimonTypes::GenericParameter::ValueTypes::LONG;
            aiIDParam.value.longValue = foundModel->getAIID();
            aiIDParam.description = "AI ID for what we hit";
            aiIDParam.isSet = true;
            result.push_back(aiIDParam);
        }
    }

    return result;
}

std::vector<LimonTypes::GenericParameter> WorldAPIAccessor::getObjectTransformationAPI(uint32_t objectID) const {
    std::vector<LimonTypes::GenericParameter> result;
    Model* model = world->findModelByID(objectID);
    if(model == nullptr) {
        return result;
    }
    const Transformation* transformation = model->getTransformation();

    LimonTypes::GenericParameter translate;
    translate.valueType = LimonTypes::GenericParameter::ValueTypes::VEC4;
    translate.value.vectorValue = GLMConverter::GLMToLimon(transformation->getTranslate());
    result.push_back(translate);

    LimonTypes::GenericParameter scale;
    scale.valueType = LimonTypes::GenericParameter::ValueTypes::VEC4;
    scale.value.vectorValue = GLMConverter::GLMToLimon(transformation->getScale());
    result.push_back(scale);

    LimonTypes::GenericParameter orientation;
    orientation.valueType = LimonTypes::GenericParameter::ValueTypes::VEC4;
    orientation.value.vectorValue.x = transformation->getOrientation().x;
    orientation.value.vectorValue.y = transformation->getOrientation().y;
    orientation.value.vectorValue.z = transformation->getOrientation().z;
    orientation.value.vectorValue.w = transformation->getOrientation().w;
    result.push_back(orientation);

    return result;
}

std::vector<LimonTypes::GenericParameter> WorldAPIAccessor::getObjectTransformationMatrixAPI(uint32_t objectID) const {
    std::vector<LimonTypes::GenericParameter> result;
    Model* model = world->findModelByID(objectID);
    if(model == nullptr) {
        return result;
    }

    LimonTypes::GenericParameter transform;
    transform.valueType = LimonTypes::GenericParameter::ValueTypes::MAT4;
    transform.value.matrixValue = GLMConverter::GLMToLimon(model->getTransformation()->getWorldTransform());

    result.push_back(transform);
    return result;
}

std::vector<LimonTypes::GenericParameter> WorldAPIAccessor::getObjectAABBAPI(uint32_t objectID) const {
    std::vector<LimonTypes::GenericParameter> result;
    Model* model = world->findModelByID(objectID);
    if(model == nullptr) {
        return result;
    }

    model->posePhysicsBody();//AI takes feet and chest height from this, the clip's box or a stale pose would misplace them
    glm::vec3 bodyMin, bodyMax;
    model->getBodyAabb(bodyMin, bodyMax);

    LimonTypes::GenericParameter aabbMin;
    aabbMin.valueType = LimonTypes::GenericParameter::ValueTypes::VEC4;
    aabbMin.value.vectorValue = GLMConverter::GLMToLimon(bodyMin);
    result.push_back(aabbMin);

    LimonTypes::GenericParameter aabbMax;
    aabbMax.valueType = LimonTypes::GenericParameter::ValueTypes::VEC4;
    aabbMax.value.vectorValue = GLMConverter::GLMToLimon(bodyMax);
    result.push_back(aabbMax);

    return result;
}

float WorldAPIAccessor::getAIGridFloatingHeightAPI() const {
    return world->getAIGridFloatingHeight();
}

bool WorldAPIAccessor::setObjectTranslateAPI(uint32_t objectID, const LimonTypes::Vec4 &position) {
    Model* model = world->findModelByID(objectID);
    if(model == nullptr) {
        return false;
    }
    model->getTransformation()->setTranslate(glm::vec3(GLMConverter::LimonToGLM(position)));
    refreshBroadphaseAabbs(model);
    return true;
}

bool WorldAPIAccessor::setObjectMassAPI(uint32_t objectID, float mass) {
    return changeModelMass(objectID, mass);
}

bool WorldAPIAccessor::setObjectScaleAPI(uint32_t objectID, const LimonTypes::Vec4 &scale) {
    Model* model = world->findModelByID(objectID);
    if(model == nullptr) {
        return false;
    }
    model->getTransformation()->setScale(glm::vec3(GLMConverter::LimonToGLM(scale)));
    refreshBroadphaseAabbs(model);
    return true;
}

bool WorldAPIAccessor::setObjectOrientationAPI(uint32_t objectID, const LimonTypes::Vec4 &orientation) {
    Model* model = world->findModelByID(objectID);
    if(model == nullptr) {
        return false;
    }
    glm::quat orientationQuat(orientation.w, orientation.x, orientation.y, orientation.z);
    model->getTransformation()->setOrientation(orientationQuat);
    refreshBroadphaseAabbs(model);
    return true;
}

bool WorldAPIAccessor::addObjectTranslateAPI(uint32_t objectID, const LimonTypes::Vec4 &position) {
    Model* model = world->findModelByID(objectID);
    if(model == nullptr) {
        return false;
    }
    model->getTransformation()->addTranslate(glm::vec3(GLMConverter::LimonToGLM(position)));
    refreshBroadphaseAabbs(model);
    return true;
}

bool WorldAPIAccessor::addObjectScaleAPI(uint32_t objectID, const LimonTypes::Vec4 &scale) {
    Model* model = world->findModelByID(objectID);
    if(model == nullptr) {
        return false;
    }
    model->getTransformation()->addScale(glm::vec3(GLMConverter::LimonToGLM(scale)));
    refreshBroadphaseAabbs(model);
    return true;
}

bool WorldAPIAccessor::addObjectOrientationAPI(uint32_t objectID, const LimonTypes::Vec4 &orientation) {
    Model* model = world->findModelByID(objectID);
    if(model == nullptr) {
        return false;
    }
    glm::quat orientationQuat(orientation.w, orientation.x, orientation.y, orientation.z);
    model->getTransformation()->addOrientation(orientationQuat);
    refreshBroadphaseAabbs(model);
    return true;
}

bool WorldAPIAccessor::interactWithAIAPI(uint32_t AIID, std::vector<LimonTypes::GenericParameter> &interactionInformation) const {
    if(world->actors.find(AIID) == world->actors.end()) {
        return false;
    }
    return world->actors.at(AIID)->interaction(interactionInformation);
}

void WorldAPIAccessor::interactWithPlayerAPI(std::vector<LimonTypes::GenericParameter> &interactionInformation) const {
    if(world->physicalPlayer != nullptr) {
        world->physicalPlayer->interact(world->apiInstance, interactionInformation);
    }
}

void WorldAPIAccessor::simulateInputAPI(InputStates input) {
    if(world->physicalPlayer != nullptr) {
        input.setSimulated(true);
        world->physicalPlayer->processInput(input, world->gameTime);
    }
}

long WorldAPIAccessor::addTimedEventAPI(uint64_t waitTime, bool useWallTime,
                                        std::function<void(const std::vector<LimonTypes::GenericParameter> &)> methodToCall,
                                        std::vector<LimonTypes::GenericParameter> parameters) {
    long handleId = world->timedEventHandleIndex++;
    if(useWallTime) {
        world->wallTimeEvents.emplace(handleId, world->wallTime + waitTime, std::move(methodToCall), std::move(parameters));
    } else {
        world->gameTimeEvents.emplace(handleId, world->gameTime + waitTime, std::move(methodToCall), std::move(parameters));
    }
    return handleId;
}

bool WorldAPIAccessor::cancelTimedEventAPI(long handleId) {
    std::vector<World::TimedEvent>& gameTimeContainer = Container(world->gameTimeEvents);
    for(size_t i = 0; i < gameTimeContainer.size(); ++i) {
        if(gameTimeContainer[i].handleId == handleId) {
            gameTimeContainer[i].active = false;
            return true;
        }
    }
    std::vector<World::TimedEvent>& wallTimeContainer = Container(world->wallTimeEvents);
    for(size_t i = 0; i < wallTimeContainer.size(); ++i) {
        if(wallTimeContainer[i].handleId == handleId) {
            wallTimeContainer[i].active = false;
            return true;
        }
    }
    return false;
}

void WorldAPIAccessor::getPlayerPositionAPI(glm::vec3 &position, glm::vec3 &center, glm::vec3 &up, glm::vec3 &right) {
    world->currentPlayer->fillCameraPose(position, center, up, right);
}

LimonTypes::Vec4 WorldAPIAccessor::getPlayerPositionVec4API() {
    glm::vec3 pos = world->currentPlayer->getPosition();
    return LimonTypes::Vec4(pos.x, pos.y, pos.z, 1.0f);
}

LimonTypes::Vec4 WorldAPIAccessor::getPlayerLookDirectionAPI() {
    glm::vec3 dir = world->currentPlayer->getLookDirection();
    return LimonTypes::Vec4(dir.x, dir.y, dir.z, 0.0f);
}

LimonTypes::Vec4 WorldAPIAccessor::getCameraPositionAPI() {
    glm::vec3 position, center, up, right;
    if(world->currentPlayer->cameraAttachment != nullptr) {
        world->currentPlayer->cameraAttachment->getCameraVariables(position, center, up, right);
    } else {
        world->currentPlayer->fillCameraPose(position, center, up, right);
    }
    return LimonTypes::Vec4(position.x, position.y, position.z, 1.0f);
}

LimonTypes::Vec4 WorldAPIAccessor::getCameraLookDirectionAPI() {
    glm::vec3 position, center, up, right;
    if(world->currentPlayer->cameraAttachment != nullptr) {
        world->currentPlayer->cameraAttachment->getCameraVariables(position, center, up, right);
    } else {
        world->currentPlayer->fillCameraPose(position, center, up, right);
    }
    // center is a direction vector (camera uses lookAt(position, position+center, up))
    return LimonTypes::Vec4(center.x, center.y, center.z, 0.0f);
}

uint32_t WorldAPIAccessor::getPlayerObjectIDAPI() const {
    return world->getStartingPlayer()->getWorldObjectID();
}

uint32_t WorldAPIAccessor::getTicksPerSecondAPI() const {
    return TICK_PER_SECOND;
}

void WorldAPIAccessor::killPlayerAPI() {
    world->currentPlayer->setDead();
}

std::string WorldAPIAccessor::getModelAnimationNameAPI(uint32_t modelID) {
    Model* model = world->findModelByID(modelID);
    if(model != nullptr) {
        return model->getAnimationName();
    }
    return "";
}

bool WorldAPIAccessor::getModelAnimationFinishedAPI(uint32_t modelID) {
    Model* model = world->findModelByID(modelID);
    if(model != nullptr) {
        return model->isAnimationFinished();
    }
    return false;
}

float WorldAPIAccessor::getModelAnimationProgressAPI(uint32_t modelID) const {
    Model* model = world->findModelByID(modelID);
    if(model == nullptr) return 0.0f;
    Renderable* renderable = static_cast<Renderable*>(static_cast<PhysicalRenderable*>(model));
    auto it = world->activeAnimations.find(renderable);
    if(it == world->activeAnimations.end()) return 0.0f;
    World::AnimationStatus* status = it->second;
    const AnimationCustom& anim = world->loadedAnimations[status->animationIndex];
    float ticksPerSecond = anim.getTicksPerSecond() != 0.0f ? anim.getTicksPerSecond() : TICK_PER_SECOND;
    float duration = anim.getDuration();
    if(duration <= 0.0f) return 0.0f;
    float elapsed = ((world->gameTime - status->startTime) / 1000.0f) * ticksPerSecond;
    if(status->loop) {
        return std::fmod(elapsed, duration) / duration;
    } else {
        return std::min(1.0f, elapsed / duration);
    }
}

std::vector<std::string> WorldAPIAccessor::listModelAnimationsAPI(uint32_t modelID) const {
    std::vector<std::string> result;
    Model* model = world->findModelByID(modelID);
    if(model == nullptr) return result;
    const auto& anims = model->getAnimations();
    result.reserve(anims.size());
    for(const auto& kv : anims) {
        result.push_back(kv.first);
    }
    return result;
}

bool WorldAPIAccessor::setModelAnimationAPI(uint32_t modelID, const std::string &animationName, bool isLooped) {
    Model* model = world->findModelByID(modelID);
    if(model != nullptr) {
        model->setAnimation(animationName, isLooped);
        refreshBroadphaseAabbs(model);//a ray later in this tick would miss the new clip's box
        return true;
    }
    return false;
}

bool WorldAPIAccessor::setModelAnimationWithBlendAPI(uint32_t modelID, const std::string &animationName, bool isLooped, uint64_t blendTime) {
    Model* model = world->findModelByID(modelID);
    if(model != nullptr) {
        model->setAnimationWithBlend(animationName, isLooped, blendTime);
        refreshBroadphaseAabbs(model);
        return true;
    }
    return false;
}

bool WorldAPIAccessor::setModelAnimationSpeedAPI(uint32_t modelID, float speed) {
    if(speed < 0.001f) {
        return false;
    }
    Model* model = world->findModelByID(modelID);
    if(model != nullptr) {
        model->setAnimationTimeScale(speed);
        return true;
    }
    return false;
}

bool WorldAPIAccessor::setSoundTemporaryAPI(uint32_t soundID, bool temporary) {
    auto it = world->sounds.find(soundID);
    if(it == world->sounds.end()) {
        return false;
    }
    it->second->setTemporary(temporary);
    return true;
}

uint32_t WorldAPIAccessor::playSound(const std::string &soundPath, const glm::vec3 &position, bool positionRelative, bool looped, float referenceDistance, float maxDistance, LimonTypes::AudioChannel channel) {
    if (!FileAccessPolicy::isAllowed(soundPath)) {
        return 0;
    }
    if (channel == LimonTypes::AudioChannel::MASTER ||
        channel == LimonTypes::AudioChannel::MUSIC  ||
        channel >= LimonTypes::AudioChannel::COUNT) {
        std::cerr << "playSound: invalid channel, must be SFX, SPEECH, or AMBIENT." << std::endl;
        return 0;
    }
    std::unique_ptr<Sound> sound = std::make_unique<Sound>(world->getNextObjectID(), world->assetManager, soundPath);
    sound->setLoop(looped);
    sound->setReferenceDistance(referenceDistance);
    sound->setMaxDistance(maxDistance);
    sound->setChannel(channel);
    sound->setWorldPosition(position, positionRelative);
    sound->play();
    uint32_t soundID = sound->getWorldObjectID();
    world->sounds[soundID] = std::move(sound);
    return soundID;
}

uint32_t WorldAPIAccessor::addSoundAPI(const std::string &soundPath, const LimonTypes::Vec4 &position, bool looped,
                                       float referenceDistance, float maxDistance, LimonTypes::AudioChannel channel) {
    if (!FileAccessPolicy::isAllowed(soundPath)) {
        return 0;
    }
    return addSoundInternal(soundPath, GLMConverter::LimonToGLMV3(position), looped, referenceDistance, maxDistance, channel);
}

uint32_t WorldAPIAccessor::addSoundInternal(const std::string &soundPath, const glm::vec3 &position, bool looped,
                                            float referenceDistance, float maxDistance, LimonTypes::AudioChannel channel) {
    if (channel == LimonTypes::AudioChannel::MASTER ||
        channel == LimonTypes::AudioChannel::MUSIC  ||
        channel >= LimonTypes::AudioChannel::COUNT) {
        std::cerr << "addSound: invalid channel, must be SFX, SPEECH, or AMBIENT." << std::endl;
        return 0;
    }
    Sound* sound = new Sound(world->getNextObjectID(), world->assetManager, soundPath);
    sound->setLoop(looped);
    sound->setReferenceDistance(referenceDistance);
    sound->setMaxDistance(maxDistance);
    sound->setChannel(channel);
    sound->setWorldPosition(position, false);
    world->addSound(sound);
    return sound->getWorldObjectID();
}

bool WorldAPIAccessor::removeSoundAPI(uint32_t soundID) {
    std::unordered_map<uint32_t, std::unique_ptr<Sound>>::iterator soundIt = world->sounds.find(soundID);
    if (soundIt == world->sounds.end()) {
        return false;
    }
    Sound* sound = soundIt->second.get();
    world->tagSystem.removeObject(sound);
    sound->stop();
    if (sound->getParentObject() != nullptr) {
        detach(sound);
    }
    world->unusedIDs.push(soundID);
    world->sounds.erase(soundIt);
    return true;
}

bool WorldAPIAccessor::pauseSound(uint32_t soundID) {
    auto it = world->sounds.find(soundID);
    if(it == world->sounds.end()) {
        return false;
    }
    it->second->pause();
    return true;
}

bool WorldAPIAccessor::resumeSound(uint32_t soundID) {
    auto it = world->sounds.find(soundID);
    if(it == world->sounds.end()) {
        return false;
    }
    return it->second->resume();
}

bool WorldAPIAccessor::setSoundLooped(uint32_t soundID, bool looped) {
    auto it = world->sounds.find(soundID);
    if(it == world->sounds.end()) {
        return false;
    }
    it->second->setLoop(looped);
    return true;
}

bool WorldAPIAccessor::stopSound(uint32_t soundID) {
    auto it = world->sounds.find(soundID);
    if(it == world->sounds.end()) {
        return false;
    }
    it->second->stop();
    return true;
}

bool WorldAPIAccessor::setSoundVolume(uint32_t soundID, float volume) {
    auto it = world->sounds.find(soundID);
    if(it == world->sounds.end()) {
        return false;
    }
    return it->second->changeGain(volume);
}

bool WorldAPIAccessor::isSoundPlaying(uint32_t soundID) {
    auto it = world->sounds.find(soundID);
    if(it == world->sounds.end()) {
        return false;
    }
    Sound::State state = it->second->getState();
    return state == Sound::State::PLAYING || state == Sound::State::STOP_AFTER_FINISH;
}

//the editor picks any music asset, so only what plugins and scripts call goes through the check
bool WorldAPIAccessor::setMusicAPI(const std::string &musicPath, float fadeSeconds, bool looped) {
    if (!musicPath.empty() && !FileAccessPolicy::isAllowed(musicPath)) {
        return false;
    }
    return setMusicInternal(musicPath, fadeSeconds, looped);
}

bool WorldAPIAccessor::setMusicInternal(const std::string &musicPath, float fadeSeconds, bool looped) {
    // Single source of truth for switching level music. Editor, scripts, triggers and the loader all route here.
    // Move any currently playing track to the outgoing slot and fade it out, then start the new one.
    if(world->musicOutgoing != nullptr) {
        // A previous crossfade may still be in flight; drop its (now silent or near-silent) wrapper.
        world->musicOutgoing->stop();
        world->musicOutgoing.reset();
    }
    if(world->music != nullptr) {
        if(fadeSeconds > 0.0f) {
            world->musicOutgoing = std::move(world->music);
            world->musicOutgoing->fadeOutAndStop(fadeSeconds);
        } else {
            world->music->stop();
            world->music.reset();
        }
    }

    if(musicPath.empty()) {
        return true; // setMusic("") just clears the music
    }

    world->music = std::make_unique<Sound>(world->getNextObjectID(), world->assetManager, musicPath);
    world->music->setChannel(LimonTypes::AudioChannel::MUSIC);
    world->music->setLoop(looped);
    world->music->setWorldPosition(glm::vec3(0, 0, 0), true);
    world->music->play(fadeSeconds);
    return true;
}

bool WorldAPIAccessor::stopMusic(float fadeSeconds) {
    if(world->musicOutgoing != nullptr) {
        world->musicOutgoing->stop();
        world->musicOutgoing.reset();
    }
    if(world->music == nullptr) {
        return false;
    }
    if(fadeSeconds > 0.0f) {
        world->musicOutgoing = std::move(world->music);
        world->musicOutgoing->fadeOutAndStop(fadeSeconds);
    } else {
        world->music->stop();
        world->music.reset();
    }
    return true;
}

std::string WorldAPIAccessor::getMusicName() const {
    if(world->music == nullptr) {
        return "";
    }
    return world->music->getName();
}

bool WorldAPIAccessor::isMusicPlaying() const {
    if(world->music == nullptr) {
        return false;
    }
    Sound::State state = world->music->getState();
    return state == Sound::State::PLAYING || state == Sound::State::STOP_AFTER_FINISH;
}

Light* WorldAPIAccessor::findLight(uint32_t lightID) const {
    for(size_t i = 0; i < world->lights.size(); ++i) {
        if(world->lights[i]->getWorldObjectID() == lightID) {
            return world->lights[i];
        }
    }
    return nullptr;
}

uint32_t WorldAPIAccessor::addLightPointAPI(const LimonTypes::Vec4 &position, const LimonTypes::Vec4 &color,
                                            float intensity, float radius, float falloff, float edgeBrightness) {
    uint32_t lightID = world->getNextObjectID();
    Light* light = new Light(world->graphicsWrapper, lightID, Light::LightTypes::POINT,
                             GLMConverter::LimonToGLMV3(position),
                             GLMConverter::LimonToGLMV3(color));
    // Order is important. Edge brightness effects the attenuation calculations
    light->setEdgeBrightness(edgeBrightness);
    light->setIntensity(intensity);
    light->setFalloffExponent(falloff);
    light->setRadius(radius);
    if(!world->addLight(light)) {
        world->unusedIDs.push(lightID);
        delete light;
        return 0;
    }
    return lightID;
}

uint32_t WorldAPIAccessor::addLightDirectionalAPI(const LimonTypes::Vec4 &direction, const LimonTypes::Vec4 &color) {
    uint32_t lightID = world->getNextObjectID();
    Light* light = new Light(world->graphicsWrapper, lightID, Light::LightTypes::DIRECTIONAL,
                             GLMConverter::LimonToGLMV3(direction),
                             GLMConverter::LimonToGLMV3(color));
    if(!world->addLight(light)) {//the world already has one
        world->unusedIDs.push(lightID);
        delete light;
        return 0;
    }
    return lightID;
}

/*
  * Removes the light from access. Actual clean-up happens next simulation frame to prevent
  * multi-threaded code to have dangling pointers
 */
bool WorldAPIAccessor::removeLightAPI(uint32_t lightID) {
    for (auto iterator = world->lights.begin(); iterator != world->lights.end(); ++iterator) {
        if ((*iterator)->getWorldObjectID() == lightID) {
            Light* lightToRemove = *iterator;
            world->lights.erase(iterator);
            world->directionalLightIndex = -1;//we don't know what index we deleted, rebuild
            for (size_t lightIndex = 0; lightIndex < world->lights.size(); ++lightIndex) {
                if (world->lights[lightIndex]->getLightType() == Light::LightTypes::DIRECTIONAL) {
                    world->directionalLightIndex = (int32_t)lightIndex;
                    break;
                }
            }
            world->pendingLightRemovals.emplace_back(lightToRemove);
            return true;
        }
    }
    return false;
}

bool WorldAPIAccessor::addLightTranslateAPI(uint32_t lightID, const LimonTypes::Vec4 &position) {
    Light* light = findLight(lightID);
    if(light == nullptr) {
        return false;
    }
    light->setPosition(light->getPosition() + glm::vec3(GLMConverter::LimonToGLM(position)), world->playerCamera);
    return true;
}

bool WorldAPIAccessor::setLightColorAPI(uint32_t lightID, const LimonTypes::Vec4 &color) {
    Light* light = findLight(lightID);
    if(light == nullptr) {
        return false;
    }
    light->setColor(glm::vec3(GLMConverter::LimonToGLM(color)));
    return true;
}

LimonTypes::Vec4 WorldAPIAccessor::getLightPositionAPI(uint32_t lightID) const {
    Light* light = findLight(lightID);
    if(light == nullptr) {
        return LimonTypes::Vec4(0, 0, 0, 0);
    }
    glm::vec3 pos = light->getPosition();
    return LimonTypes::Vec4(pos.x, pos.y, pos.z, 1.0f);
}

LimonTypes::Vec4 WorldAPIAccessor::getLightColorAPI(uint32_t lightID) const {
    Light* light = findLight(lightID);
    if(light == nullptr) {
        return LimonTypes::Vec4(0, 0, 0, 0);
    }
    glm::vec3 col = light->getColor();
    return LimonTypes::Vec4(col.r, col.g, col.b, 1.0f);
}

bool WorldAPIAccessor::setLightTranslateAPI(uint32_t lightID, const LimonTypes::Vec4& position) {
    Light* light = findLight(lightID);
    if(light == nullptr) {
        return false;
    }
    light->setPosition(glm::vec3(GLMConverter::LimonToGLM(position)), world->playerCamera);
    return true;
}

uint32_t WorldAPIAccessor::getLightTypeAPI(uint32_t lightID) const {
    Light* light = findLight(lightID);
    if(light == nullptr) {
        return 0;
    }
    switch(light->getLightType()) {
        case Light::LightTypes::DIRECTIONAL: return 1;
        case Light::LightTypes::POINT: return 2;
        default: return 0;
    }
}

bool WorldAPIAccessor::setLightPointParametersAPI(uint32_t lightID, float intensity, float radius, float falloff, float edgeBrightness) {
    Light* light = findLight(lightID);
    if(light == nullptr || light->getLightType() != Light::LightTypes::POINT) {
        return false;
    }
    // Order is important. Edge brightness effects the attenuation calculations
    light->setEdgeBrightness(edgeBrightness);
    light->setIntensity(intensity);
    light->setFalloffExponent(falloff);
    light->setRadius(radius);
    return true;
}

LimonTypes::Vec4 WorldAPIAccessor::getLightPointParametersAPI(uint32_t lightID) const {
    Light* light = findLight(lightID);
    if(light == nullptr || light->getLightType() != Light::LightTypes::POINT) {
        return LimonTypes::Vec4(0, 0, 0, 0);
    }
    return LimonTypes::Vec4(light->getIntensity(), light->getRadius(),
                            light->getFalloffExponent(), light->getEdgeBrightness());
}

bool WorldAPIAccessor::setLightPointAttenuationAPI(uint32_t lightID, float constant, float linear) {
    Light* light = findLight(lightID);
    if(light == nullptr || light->getLightType() != Light::LightTypes::POINT) {
        return false;
    }
    // setting linear after constant solves for exponential and gives what ever left to it.
    light->setAttenuationComponent(0, constant);
    light->setAttenuationComponent(1, linear);
    return true;
}

LimonTypes::Vec4 WorldAPIAccessor::getLightPointAttenuationAPI(uint32_t lightID) const {
    Light* light = findLight(lightID);
    if(light == nullptr || light->getLightType() != Light::LightTypes::POINT) {
        return LimonTypes::Vec4(0, 0, 0, 0);
    }
    glm::vec3 attenuation = light->getAttenuation();
    return LimonTypes::Vec4(attenuation.x, attenuation.y, attenuation.z, 0.0f);
}

LimonTypes::Vec4 WorldAPIAccessor::solveLightPointAttenuationAPI(uint32_t lightID, float constant, float linear, float exponential) const {
    Light* light = findLight(lightID);
    if(light == nullptr || light->getLightType() != Light::LightTypes::POINT) {
        return LimonTypes::Vec4(0, 0, 0, 0);
    }
    glm::vec4 solved = light->solveAttenuation(constant, linear, exponential);
    return LimonTypes::Vec4(solved.x, solved.y, solved.z, solved.w);
}

bool WorldAPIAccessor::setLightAmbientAPI(uint32_t lightID, const LimonTypes::Vec4 &ambientColor) {
    Light* light = findLight(lightID);
    if(light == nullptr) {
        return false;
    }
    light->setAmbientColor(glm::vec3(GLMConverter::LimonToGLM(ambientColor)));
    return true;
}

LimonTypes::Vec4 WorldAPIAccessor::getLightAmbientAPI(uint32_t lightID) const {
    Light* light = findLight(lightID);
    if(light == nullptr) {
        return LimonTypes::Vec4(0, 0, 0, 0);
    }
    glm::vec3 ambient = light->getAmbientColor();
    return LimonTypes::Vec4(ambient.r, ambient.g, ambient.b, 1.0f);
}
bool WorldAPIAccessor::changeRenderPipeline(const std::string &pipelineFileName) {
    if (!FileAccessPolicy::isAllowed(pipelineFileName)) {
        return false;
    }
    std::vector<std::string> loadErrors;//already printed, the API caller only gets false
    std::unique_ptr<GraphicsPipeline> newPipeline = GraphicsPipeline::deserialize(pipelineFileName, world->graphicsWrapper, world->assetManager.get(), world->options, world->buildRenderMethods(), loadErrors);
    if(newPipeline != nullptr) {
        world->activateRenderPipeline(std::move(newPipeline));
        return true;
    }
    return false;
}

bool WorldAPIAccessor::enableParticleEmitter(uint32_t particleEmitterId) {
    auto emitterIt = world->emitters.find(particleEmitterId);
    if(emitterIt == world->emitters.end()) {
        return false;
    }
    emitterIt->second->setEnabled(true);
    return true;
}

bool WorldAPIAccessor::disableParticleEmitter(uint32_t particleEmitterId) {
    auto emitterIt = world->emitters.find(particleEmitterId);
    if(emitterIt == world->emitters.end()) {
        return false;
    }
    emitterIt->second->setEnabled(false);
    return true;
}

uint32_t WorldAPIAccessor::addParticleEmitter(const std::string &name, const std::string &textureFile,
                                               const LimonTypes::Vec4 &startPosition,
                                               const LimonTypes::Vec4 &maxStartDistances,
                                               const LimonTypes::Vec2 &size,
                                               uint32_t count, uint32_t lifeTime,
                                               float particlePerMs, bool continuouslyEmit) {
    if (!FileAccessPolicy::isAllowed(textureFile)) {
        return 0;
    }
    return addParticleEmitterInternal(name, textureFile, startPosition, maxStartDistances, size, count, lifeTime, particlePerMs, continuouslyEmit);
}

uint32_t WorldAPIAccessor::addParticleEmitterInternal(const std::string &name, const std::string &textureFile,
                                                       const LimonTypes::Vec4 &startPosition,
                                                       const LimonTypes::Vec4 &maxStartDistances,
                                                       const LimonTypes::Vec2 &size,
                                                       uint32_t count, uint32_t lifeTime,
                                                       float particlePerMs, bool continuouslyEmit) {
    if(count > 10000) {
        std::cerr << "Can't create particle emitter with more than 10000 particles" << std::endl;
        return 0;
    }
    if(count < 1) {
        std::cerr << "Can't create particle emitter with 0 particles" << std::endl;
        return 0;
    }
    std::shared_ptr<Emitter> newEmitter;
    if(particlePerMs <= 0) {
        newEmitter = std::make_shared<Emitter>(world->getNextObjectID(), name,
                                               world->assetManager, textureFile,
                                               GLMConverter::LimonToGLMV3(startPosition),
                                               GLMConverter::LimonToGLMV3(maxStartDistances),
                                               GLMConverter::LimonToGLM(size),
                                               count, lifeTime);
    } else {
        newEmitter = std::make_shared<Emitter>(world->getNextObjectID(), name,
                                               world->assetManager, textureFile,
                                               GLMConverter::LimonToGLMV3(startPosition),
                                               GLMConverter::LimonToGLMV3(maxStartDistances),
                                               GLMConverter::LimonToGLM(size), count,
                                               lifeTime, particlePerMs);
    }
    newEmitter->setContinuousEmit(continuouslyEmit);
    world->emitters[newEmitter->getWorldObjectID()] = newEmitter;
    return newEmitter->getWorldObjectID();
}

bool WorldAPIAccessor::removeParticleEmitter(uint32_t emitterID) {
    auto emitterIT = world->emitters.find(emitterID);
    if(emitterIT == world->emitters.end()) {
        return false;
    }
    world->tagSystem.removeObject(emitterIT->second.get());
    world->emitters.erase(emitterIT);
    return true;
}

bool WorldAPIAccessor::setEmitterParticleSpeed(uint32_t emitterID, const LimonTypes::Vec4 &speedMultiplier, const LimonTypes::Vec4 &speedOffset) {
    auto emitterIT = world->emitters.find(emitterID);
    if(emitterIT == world->emitters.end()) {
        return false;
    }
    emitterIT->second->setSpeedMultiplier(GLMConverter::LimonToGLMV3(speedMultiplier));
    emitterIT->second->setSpeedOffset(GLMConverter::LimonToGLMV3(speedOffset));
    return true;
}

bool WorldAPIAccessor::setEmitterParticleGravity(uint32_t emitterID, const LimonTypes::Vec4 &gravity) {
    auto emitterIT = world->emitters.find(emitterID);
    if(emitterIT == world->emitters.end()) {
        return false;
    }
    emitterIT->second->setGravity(GLMConverter::LimonToGLMV3(gravity));
    return true;
}

