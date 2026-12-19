//
// Created by engin on 13.05.2018.
//

#ifndef LIMONENGINE_LIMONAPI_H
#define LIMONENGINE_LIMONAPI_H

#include <utility>
#include <vector>
#include <string>
#include <map>
#include <cstdint>
#include <functional>
#include "Options.h"
#include "InputStates.h"
#include "LimonTypes.h"
#include "ProfileScope.h"
#include "util/NoexceptFunction.h"

class Model;
class AnimationCustom;
class World;
class WorldLoader;
class PhysicalRenderable;
class APISerializer;


class LimonAPI {
public:
    // Player is always ID 1
    static constexpr uint32_t PLAYER_OBJECT_ID = 1;

    const OptionsUtil::Options * getOptions();

    bool saveOptions();

    // Read game files the way the engine does: ./Data/... from the loose ./Data folder first, then Data.pak, and
    // ./Engine/... from ./Engine only. fopen or ifstream only ever see loose files, so they miss everything packed.
    bool readFile(const std::string &path, std::vector<uint8_t> &contents);
    bool readTextFile(const std::string &path, std::string &contents);
    bool fileExists(const std::string &path);
    bool isDirectory(const std::string &path);
    bool listDirectory(const std::string &path, std::vector<LimonTypes::DirectoryEntry> &entries);//names, not paths

    //TODO remove after 0.7 released and 0.8 work starts.
    [[deprecated("Animation indices are positional and depend on load order; use animateModelByName() instead.")]]
    uint32_t animateModel(uint32_t modelID, uint32_t animationID, bool looped, const std::string& soundPath = "");
    uint32_t animateModelByName(uint32_t modelID, const std::string& animationName, bool looped, const std::string& soundPath = "");
    std::vector<std::string> listLoadedAnimations();
    uint32_t addGuiText(const std::string &fontFilePath, uint32_t fontSize,
                        const std::string &name, const std::string &text,
                               const glm::vec3 &color,
                               const glm::vec2 &position, float rotation);
    uint32_t addGuiImage(const std::string &imageFilePath, const std::string &name, const LimonTypes::Vec2 &position,
                             const LimonTypes::Vec2 &scale, float rotation);

    bool updateGuiText(uint32_t guiTextID, const std::string &newText);
    bool removeGuiElement(uint32_t guiElementID);
    LimonTypes::Vec4 getGuiElementPosition(uint32_t guiElementID);
    bool setGuiElementPosition(uint32_t guiElementID, const LimonTypes::Vec4& position);
    bool setGuiElementVisible(uint32_t guiElementID, bool visible);

    //flipAxes mirrors the model, any of "X", "Y", "Z" combined
    uint32_t addObject(const std::string &modelFilePath, float modelWeight, bool physical, const glm::vec3 &position,
                       const glm::vec3 &scale, const glm::quat &orientation, const std::string &flipAxes = "");
    //0 when nothing was copied. The copy is offset from the original, recursive copies the children too
    uint32_t copyObject(uint32_t objectID, bool recursive, const LimonTypes::Vec4 &offset);
    //an empty type name removes the AI. False when there is no such model or the type created no actor
    bool setObjectAI(uint32_t modelID, const std::string &actorTypeName);
    //the faces are file names inside directory
    bool setSkyBox(const std::string &directory, const std::string &right, const std::string &left, const std::string &top,
                   const std::string &down, const std::string &back, const std::string &front);
    bool setObjectTemporary(uint32_t modelID, bool temporary);
    bool removeObject(uint32_t objectID, const bool &removeChildren = true);
    bool attachObjectToObject(uint32_t objectID, uint32_t objectToAttachToID, const std::string &boneName = "");
    bool attachObjectToObjectAtWorldPosition(uint32_t objectID, uint32_t objectToAttachToID, const std::string &boneName = "");
    bool detachObjectFromParent(uint32_t objectID);
    //both stick over what the engine and the materials give the object, false only if there is no such model.
    //A removal is kept even when the object doesn't have the tag yet
    bool addObjectTag(uint32_t objectID, const std::string& tag);
    bool removeObjectTag(uint32_t objectID, const std::string& tag);
    std::vector<std::string> getObjectTags(uint32_t objectID);
    bool removeTriggerObject(uint32_t triggerObjectID);
    LimonTypes::Vec4 getObjectLinearVelocity(uint32_t objectID);
    bool setObjectLinearVelocity(uint32_t objectID, const LimonTypes::Vec4& velocity);
    float getObjectMass(uint32_t objectID);
    bool disconnectObjectFromPhysics(uint32_t modelID);
    bool reconnectObjectToPhysics(uint32_t modelID);

    uint32_t createCameraRig(const std::string& cameraRigTypeName);
    bool activateCameraRig(uint32_t cameraRigId);
    void deactivateCameraRig();
    bool removeCameraRig(uint32_t rigID);

    bool applyForce(uint32_t modelID, const LimonTypes::Vec4 &forcePosition, const LimonTypes::Vec4 &forceAmount);
    bool applyForceToPlayer(const LimonTypes::Vec4 &forceAmount);


    uint32_t playSound(const std::string &soundPath, const glm::vec3 &position, bool positionRelative = false, bool looped = false, float referenceDistance = 2.0f, float maxDistance = 50.0f, LimonTypes::AudioChannel channel = LimonTypes::AudioChannel::SFX);
    bool stopSound(uint32_t soundID);
    bool pauseSound(uint32_t soundID);
    //a paused sound continues, a stopped, finished or never played one starts from the beginning
    bool resumeSound(uint32_t soundID);
    bool setSoundVolume(uint32_t soundID, float volume);
    bool setSoundLooped(uint32_t soundID, bool looped);
    bool isSoundPlaying(uint32_t soundID);
    bool setSoundTemporary(uint32_t soundID, bool temporary);
    //places a sound object the way the editor's Add Sound does. Unlike playSound, it doesn't start playing, resumeSound starts it
    uint32_t addSound(const std::string &soundPath, const LimonTypes::Vec4 &position, bool looped = false, float referenceDistance = 2.0f,
                      float maxDistance = 50.0f, LimonTypes::AudioChannel channel = LimonTypes::AudioChannel::SFX);
    bool removeSound(uint32_t soundID);

    /** Switch the level music on the dedicated MUSIC channel. fadeSeconds > 0 crossfades. */
    bool setMusic(const std::string &musicPath, float fadeSeconds = 0.0f, bool looped = true);
    bool stopMusic(float fadeSeconds = 0.0f);
    std::string getMusicName();
    bool isMusicPlaying();
    // Channel (bus) volumes are not set directly through the API. They are global options
    // ("audio_volumeMaster/Music/SFX/Speech/Ambient"); change them via getOptions()/saveOptions() and
    // the engine applies them to the audio mixer.

    bool interactWithAI(uint32_t AIID, std::vector<LimonTypes::GenericParameter> &interactionInformation);

    bool disableParticleEmitter(uint32_t particleEmitterId);
    bool enableParticleEmitter(uint32_t particleEmitterId);

    uint32_t addParticleEmitter(const std::string &name,
                                const std::string& textureFile,
                                const LimonTypes::Vec4& startPosition,
                                const LimonTypes::Vec4& maxStartDistances,
                                const LimonTypes::Vec2& size,
                                uint32_t count,
                                uint32_t lifeTime,
                                float particlePerMs,
                                bool continuouslyEmit);
    bool removeParticleEmitter(uint32_t emitterID);
    bool setEmitterParticleSpeed(uint32_t emitterID, const LimonTypes::Vec4& speedMultiplier, const LimonTypes::Vec4& speedOffset);
    bool setEmitterParticleGravity(uint32_t emitterID, const LimonTypes::Vec4& gravity);

    /**
     * * If nothing is hit, returns empty vector
     * returns these values:
     * 1) objectID for what is under the cursor
     * 2) hit coordinates
     * 3) hit normal
     * 4) If object has AI, id of that AI
     */
    std::vector<LimonTypes::GenericParameter> rayCastToCursor();

    /**
 * * If nothing is hit, returns empty vector
 * returns these values:
 * 1) objectID for what is under the cursor
 * 2) hit coordinates
 * 3) hit normal
 * 4) If object has AI, id of that AI
 */
    std::vector<LimonTypes::GenericParameter> rayCastFirstHit(const LimonTypes::Vec4& start, const LimonTypes::Vec4& direction);

    /**
     * If object not found, returns empty vector
     *
     * Returns these values:
     * 1) translate
     * 2) scale
     * 3) orientation
     */
    std::vector<LimonTypes::GenericParameter> getObjectTransformation(uint32_t objectID);

    LimonTypes::Vec4 getObjectPosition(uint32_t objectID);
    LimonTypes::Vec4 getObjectFrontVector(uint32_t objectID);
    /**
     * World space, follows the object's physics body. If object not found, returns empty vector
     *
     * Returns these values:
     * 1) aabb min
     * 2) aabb max
     */
    std::vector<LimonTypes::GenericParameter> getObjectAABB(uint32_t objectID);
    /**
     * AI route nodes sit this high above the ground the grid was built on.
     */
    float getAIGridFloatingHeight();
    bool setObjectTranslate(uint32_t objectID, const LimonTypes::Vec4& position);
    bool setObjectScale(uint32_t objectID, const LimonTypes::Vec4& scale);
    /**
     * Changes a model's mass. 0 makes it a static triangle-mesh collider, >0 makes it a dynamic convex-hull body.
     * Reloads the collision shape and re-registers the body. No effect on animated models.
     */
    bool setObjectMass(uint32_t objectID, float mass);
    bool setObjectOrientation(uint32_t objectID, const LimonTypes::Vec4& orientation);

    bool addObjectTranslate(uint32_t objectID, const LimonTypes::Vec4& position);
    bool addObjectScale(uint32_t objectID, const LimonTypes::Vec4& scale);
    bool addObjectOrientation(uint32_t objectID, const LimonTypes::Vec4& orientation);

    /**
     * Returns mat4 with objects transform
     *
     * It might be required for object that has custom matrix generation
     * @param objectID
     * @return
     */
    std::vector<LimonTypes::GenericParameter> getObjectTransformationMatrix(uint32_t objectID);

    /**
     * Sets value for position of the player, but also center, up and right that are used for camera variable determination
     * @param position
     * @param center
     * @param up
     * @param right
     */
    void getPlayerPosition(glm::vec3& position, glm::vec3& center, glm::vec3& up, glm::vec3& right);
    LimonTypes::Vec4 getPlayerPosition();
    LimonTypes::Vec4 getPlayerLookDirection();
    LimonTypes::Vec4 getCameraPosition();
    LimonTypes::Vec4 getCameraLookDirection();
    uint32_t getPlayerObjectID();
    uint32_t getTicksPerSecond();
    void killPlayer();

    std::string getModelAnimationName(uint32_t modelID);
    bool getModelAnimationFinished(uint32_t modelID);
    float getModelAnimationProgress(uint32_t modelID);
    std::vector<std::string> listModelAnimations(uint32_t modelID);
    bool setModelAnimation(uint32_t modelID, const std::string& animationName, bool isLooped = true);
    bool setModelAnimationWithBlend(uint32_t modelID, const std::string& animationName, bool isLooped = true, uint64_t blendTime = 100);
    bool setModelAnimationSpeed(uint32_t modelID, float speed);


    long addTimedEvent(uint64_t waitTime, bool useWallTime, std::function<void(const std::vector<LimonTypes::GenericParameter>&)> methodToCall, std::vector<LimonTypes::GenericParameter> parameters);
    bool cancelTimedEvent(long handleId);


    void interactWithPlayer(std::vector<LimonTypes::GenericParameter>& input);
    void simulateInput(const InputStates& input);


    uint32_t addLightPoint(const LimonTypes::Vec4& position, const LimonTypes::Vec4& color,
                           float intensity = 1.0f, float radius = 20.0f, float falloff = 4.0f, float edgeBrightness = 0.5f);
    //if returns 0, means the add failed, because world already has a directional light. Remove that first to add
    uint32_t addLightDirectional(const LimonTypes::Vec4& direction, const LimonTypes::Vec4& color);
    bool removeLight(uint32_t lightID);
    bool addLightTranslate(uint32_t lightID, const LimonTypes::Vec4& translate);
    bool setLightColor(uint32_t lightID, const LimonTypes::Vec4& color);
    LimonTypes::Vec4 getLightPosition(uint32_t lightID);
    LimonTypes::Vec4 getLightColor(uint32_t lightID);
    bool setLightTranslate(uint32_t lightID, const LimonTypes::Vec4& position);
    uint32_t getLightType(uint32_t lightID);
    // Using point light methods on non-point lights returns false or zero vector
    bool setLightPointParameters(uint32_t lightID, float intensity, float radius, float falloff, float edgeBrightness);
    LimonTypes::Vec4 getLightPointParameters(uint32_t lightID);//x,y,z,w = intensity, radius, falloff, edgeBrightness
    bool setLightPointAttenuation(uint32_t lightID, float constant, float linear); //exponential attenuation is auto calculated
    LimonTypes::Vec4 getLightPointAttenuation(uint32_t lightID);//x,y,z = constant, linear, exponential
    // Negative means auto calculate, zero means I want zero. Use it for getting what values for constant/linear you need, if you know the exponent you want
    // Can be just ignored. W indicates success. If w=0 means values you provided can't be used, and xyz is the closest that can be.
    LimonTypes::Vec4 solveLightPointAttenuation(uint32_t lightID, float constant, float linear, float exponential);
    bool setLightAmbient(uint32_t lightID, const LimonTypes::Vec4& ambientColor);
    LimonTypes::Vec4 getLightAmbient(uint32_t lightID);

    bool changeRenderPipeline(const std::string& pipelineFileName);

    ProfileScope profileScope(const std::string& name);

    void log(Logger::Subsystem subsystem, Logger::Level level, const std::string& text);

    uint32_t drawDebugLine(const LimonTypes::Vec4& from, const LimonTypes::Vec4& to,
                           const LimonTypes::Vec4& fromColor, const LimonTypes::Vec4& toColor,
                           bool requireCameraTransform);
    bool addToDebugLine(uint32_t bufferIndex,
                        const LimonTypes::Vec4& from, const LimonTypes::Vec4& to,
                        const LimonTypes::Vec4& fromColor, const LimonTypes::Vec4& toColor,
                        bool requireCameraTransform);
    bool clearDebugLines(uint32_t bufferIndex);

    bool loadAndSwitchWorld(const std::string& worldFileName);
    bool returnToWorld(const std::string& worldFileName);//if world is not loaded, loads first
    bool loadAndRemove(const std::string& worldFileName); // removes current world after loading the new one

    void returnPreviousWorld();
    void quitGame();




    std::vector<LimonTypes::GenericParameter> getResultOfTrigger(uint32_t triggerObjectID, uint32_t triggerCodeID);
    bool isInsideTrigger(uint32_t triggerID);
    uint32_t getObjectByName(const std::string& name);
    uint32_t getObjectParent(uint32_t objectID);
    //return order is not guaranteed
    std::vector<uint32_t> getObjectChildren(uint32_t objectID);
    bool isObjectPhysicsConnected(uint32_t objectID);
    // Used to manually activate physics simulation on an object.
    bool setPhysicsSimulationActive(uint32_t objectID, bool active);

    /**
     * This method Returns a parameter request reference that you can update. If the variable was never set,
     * it creates one with the default values. There are no safety checks, user is fully responsible for the variables.
     *
     * Don't forget, these variables are not saved in world save, so they should be considered temporary.
     *
     * @param variableName
     * @return variable itself
     */
    LimonTypes::GenericParameter& getVariable(const std::string& variableName) {
        if(variableStore.find(variableName) == variableStore.end()) {
            variableStore[variableName] = LimonTypes::GenericParameter();
        }
        return variableStore[variableName];
    }

    static inline std::vector<LimonTypes::GenericParameter> buildMultiSelect(
            const std::string& description,
            const std::vector<std::string>& options,
            size_t selectedIndex) {
        std::vector<LimonTypes::GenericParameter> result;
        // First element: currently selected value
        LimonTypes::GenericParameter selected;
        selected.requestType = LimonTypes::GenericParameter::RequestParameterTypes::MULTI_SELECT;
        selected.valueType = LimonTypes::GenericParameter::ValueTypes::STRING;
        selected.description = description;
        if(selectedIndex < options.size()) {
            strncpy(selected.value.stringValue, options[selectedIndex].c_str(), sizeof(selected.value.stringValue) - 1);
        }
        selected.isSet = true;
        result.push_back(selected);
        // One element per option
        for(const auto& opt : options) {
            LimonTypes::GenericParameter param;
            param.requestType = LimonTypes::GenericParameter::RequestParameterTypes::MULTI_SELECT;
            param.valueType = LimonTypes::GenericParameter::ValueTypes::STRING;
            param.description = description;
            strncpy(param.value.stringValue, opt.c_str(), sizeof(param.value.stringValue) - 1);
            param.isSet = true;
            result.push_back(param);
        }
        return result;
    }

    LimonAPI(std::function<bool (const std::string&)> worldLoadMethod,
             std::function<bool (const std::string&)> worldReturnOrLoadMethod,
             std::function<bool (const std::string&)> worldLoadNewAndRemoveCurrentMethod,
             std::function<void ()> worldExitMethod,
             std::function<void ()> worldReturnPreviousMethod,
             std::function<const OptionsUtil::Options*()> worldGetOptions,
             std::function<bool ()> worldSaveOptions,
             std::function<bool (const std::string&, std::vector<uint8_t>&)> readFileMethod,
             std::function<bool (const std::string&, std::string&)> readTextFileMethod,
             std::function<bool (const std::string&)> fileExistsMethod,
             std::function<bool (const std::string&)> isDirectoryMethod,
             std::function<bool (const std::string&, std::vector<LimonTypes::DirectoryEntry>&)> listDirectoryMethod) {
        limonGetOptions = std::move(worldGetOptions);
        limonSaveOptions = std::move(worldSaveOptions);
        limonReadFile = std::move(readFileMethod);
        limonReadTextFile = std::move(readTextFileMethod);
        limonFileExists = std::move(fileExistsMethod);
        limonIsDirectory = std::move(isDirectoryMethod);
        limonListDirectory = std::move(listDirectoryMethod);
        limonLoadWorld = std::move(worldLoadMethod);
        limonReturnOrLoadWorld = std::move(worldReturnOrLoadMethod);
        limonLoadNewAndRemoveCurrentWorld = std::move(worldLoadNewAndRemoveCurrentMethod);
        limonExitGame = std::move(worldExitMethod);
        limonReturnPrevious = std::move(worldReturnPreviousMethod);
    }
private:
    friend class WorldAPIAccessor;

    std::map<std::string, LimonTypes::GenericParameter> variableStore;

    std::function<uint32_t(uint32_t , uint32_t , bool, const std::string&)> worldAddAnimationToObject;
    std::function<uint32_t(uint32_t , const std::string&, bool, const std::string&)> worldAddAnimationToObjectByName;
    std::function<std::vector<std::string>()> worldListLoadedAnimations;
    std::function<uint32_t(const std::string &, uint32_t, const std::string &, const std::string &, const glm::vec3 &, const glm::vec2 &, float)> worldAddGuiText;
    std::function<uint32_t(const std::string &, const std::string &, const LimonTypes::Vec2 &, const LimonTypes::Vec2 &, float)> worldAddGuiImage;
    std::function<uint32_t(const std::string &, float, bool, const glm::vec3 &, const glm::vec3 &, const glm::quat &, const std::string &)> worldAddModel;
    std::function<uint32_t(uint32_t, bool, const LimonTypes::Vec4 &)> worldCopyObject;
    std::function<bool(uint32_t, const std::string &)> worldSetObjectAI;
    std::function<bool(const std::string &, const std::string &, const std::string &, const std::string &,
                       const std::string &, const std::string &, const std::string &)> worldSetSkyBox;
    std::function<uint32_t(const std::string &, const LimonTypes::Vec4 &, bool, float, float, LimonTypes::AudioChannel)> worldAddSound;
    std::function<bool(uint32_t)> worldRemoveSound;
    std::function<bool(uint32_t, bool)> worldSetModelTemporary;
    std::function<bool(uint32_t, const std::string &)> worldUpdateGuiText;
    std::function<bool (uint32_t)> worldRemoveGuiElement;
    std::function<LimonTypes::Vec4(uint32_t)> worldGetGuiElementPosition;
    std::function<bool(uint32_t, const LimonTypes::Vec4&)> worldSetGuiElementPosition;
    std::function<bool(uint32_t, bool)> worldSetGuiElementVisible;
    std::function<std::vector<LimonTypes::GenericParameter>(uint32_t , uint32_t )> worldGetResultOfTrigger;
    std::function<bool(uint32_t)> worldIsInsideTrigger;
    std::function<uint32_t(const std::string&)> worldGetObjectByName;
    std::function<uint32_t(uint32_t)> worldGetObjectParent;
    std::function<bool(uint32_t)> worldIsObjectPhysicsConnected;
    std::function<bool(uint32_t, bool)> worldSetPhysicsSimulationActive;
    std::function<bool (uint32_t, bool)> worldRemoveObject;
    std::function<std::vector<LimonTypes::GenericParameter>(uint32_t)> worldGetObjectTransformation;
    std::function<std::vector<LimonTypes::GenericParameter>(uint32_t)> worldGetObjectAABB;
    std::function<float()> worldGetAIGridFloatingHeight;
    std::function<bool (uint32_t, const LimonTypes::Vec4&)> worldSetObjectTranslate;
    std::function<bool (uint32_t, float)> worldSetObjectMass;
    std::function<bool (uint32_t, const LimonTypes::Vec4&)> worldSetObjectScale;
    std::function<bool (uint32_t, const LimonTypes::Vec4&)> worldSetObjectOrientation;
    std::function<bool (uint32_t, const LimonTypes::Vec4&)> worldAddObjectTranslate;
    std::function<bool (uint32_t, const LimonTypes::Vec4&)> worldAddObjectScale;
    std::function<bool (uint32_t, const LimonTypes::Vec4&)> worldAddObjectOrientation;

    std::function<std::vector<LimonTypes::GenericParameter>(uint32_t)> worldGetObjectTransformationMatrix;
    std::function<bool (uint32_t, uint32_t, const std::string&)> worldAttachObjectToObject;
    std::function<bool (uint32_t, uint32_t, const std::string&)> worldAttachObjectToObjectAtWorldPosition;
    std::function<bool (uint32_t)> worldDetachObjectFromParent;
    std::function<bool (uint32_t, const std::string&)> worldAddObjectTag;
    std::function<bool (uint32_t, const std::string&)> worldRemoveObjectTag;
    std::function<std::vector<std::string> (uint32_t)> worldGetObjectTags;
    std::function<bool (uint32_t)> worldRemoveTriggerObject;
    std::function<LimonTypes::Vec4 (uint32_t)> worldGetObjectLinearVelocity;
    std::function<bool (uint32_t, const LimonTypes::Vec4&)> worldSetObjectLinearVelocity;
    std::function<float (uint32_t)> worldGetObjectMass;
    std::function<bool (uint32_t)> worldDisconnectObjectFromPhysics;
    std::function<bool (uint32_t)> worldReconnectObjectToPhysics;

    std::function<uint32_t (const std::string&)> worldCreateCameraRig;
    std::function<bool (uint32_t)> worldActivateCameraRig;
    std::function<void ()> worldDeactivateCameraRig;
    std::function<bool (uint32_t)> worldRemoveCameraRig;

    std::function<bool (uint32_t, const LimonTypes::Vec4&, const LimonTypes::Vec4&)> worldApplyForce;
    std::function<bool (const LimonTypes::Vec4&)> worldApplyForceToPlayer;

    std::function<uint32_t (const std::string&, const glm::vec3&, bool, bool, float, float, LimonTypes::AudioChannel)> worldPlaySound;
    std::function<bool (uint32_t)> worldStopSound;
    std::function<bool (uint32_t)> worldPauseSound;
    std::function<bool (uint32_t)> worldResumeSound;
    std::function<bool (uint32_t, float)> worldSetSoundVolume;
    std::function<bool (uint32_t, bool)> worldSetSoundLooped;
    std::function<bool (uint32_t)> worldIsSoundPlaying;
    std::function<bool (uint32_t, bool)> worldSetSoundTemporary;

    std::function<bool (const std::string&, float, bool)> worldSetMusic;
    std::function<bool (float)> worldStopMusic;
    std::function<std::string ()> worldGetMusicName;
    std::function<bool ()> worldIsMusicPlaying;

    std::function<std::vector<LimonTypes::GenericParameter>()> worldRayCastToCursor;
    std::function<std::vector<LimonTypes::GenericParameter>(const LimonTypes::Vec4&, const LimonTypes::Vec4&)> worldRayCast;
    std::function<bool (uint32_t, std::vector<LimonTypes::GenericParameter>&)> worldInteractWithAI;
    std::function<void (std::vector<LimonTypes::GenericParameter>&)> worldInteractWithPlayer;
    std::function<void (InputStates)> worldSimulateInput;

    std::function<uint32_t(const LimonTypes::Vec4&, const LimonTypes::Vec4&, float, float, float, float)> worldAddLightPoint;
    std::function<uint32_t(const LimonTypes::Vec4&, const LimonTypes::Vec4&)> worldAddLightDirectional;
    std::function<bool(uint32_t)> worldRemoveLight;
    std::function<bool (uint32_t, const LimonTypes::Vec4&)> worldAddLightTranslate;
    std::function<bool (uint32_t, const LimonTypes::Vec4&)> worldSetLightColor;
    std::function<LimonTypes::Vec4(uint32_t)> worldGetLightPosition;
    std::function<LimonTypes::Vec4(uint32_t)> worldGetLightColor;
    std::function<bool(uint32_t, const LimonTypes::Vec4&)> worldSetLightTranslate;
    std::function<uint32_t(uint32_t)> worldGetLightType;
    std::function<bool(uint32_t, float, float, float, float)> worldSetLightPointParameters;
    std::function<LimonTypes::Vec4(uint32_t)> worldGetLightPointParameters;
    std::function<bool(uint32_t, float, float)> worldSetLightPointAttenuation;
    std::function<LimonTypes::Vec4(uint32_t)> worldGetLightPointAttenuation;
    std::function<LimonTypes::Vec4(uint32_t, float, float, float)> worldSolveLightPointAttenuation;
    std::function<bool(uint32_t, const LimonTypes::Vec4&)> worldSetLightAmbient;
    std::function<LimonTypes::Vec4(uint32_t)> worldGetLightAmbient;

    std::function<long (uint64_t, bool, std::function<void(const std::vector<LimonTypes::GenericParameter>&)>, std::vector<LimonTypes::GenericParameter>)> worldAddTimedEvent;
    std::function<bool (long)> worldCancelTimedEvent;

    std::function<bool (uint32_t)> worldEnableParticleEmitter;
    std::function<bool (uint32_t)> worldDisableParticleEmitter;
    std::function<uint32_t (const std::string&, const std::string&, const LimonTypes::Vec4&, const LimonTypes::Vec4&, const LimonTypes::Vec2&, uint32_t, uint32_t, float, bool)> worldAddParticleEmitter;
    std::function<bool (uint32_t)> worldRemoveParticleEmitter;
    std::function<bool (uint32_t, const LimonTypes::Vec4& speedMultiplier, const LimonTypes::Vec4& speedOffset)> worldSetEmitterParticleSpeed;
    std::function<bool (uint32_t, const LimonTypes::Vec4& gravity)> worldSetEmitterParticleGravity;

    std::function<void(glm::vec3&, glm::vec3&, glm::vec3&, glm::vec3&)> worldGetPlayerPosition;
    std::function<LimonTypes::Vec4()> worldGetPlayerPositionVec4;
    std::function<LimonTypes::Vec4()> worldGetPlayerLookDirection;
    std::function<LimonTypes::Vec4()> worldGetCameraPosition;
    std::function<LimonTypes::Vec4()> worldGetCameraLookDirection;
    std::function<uint32_t ()> worldGetPlayerObjectID;
    std::function<uint32_t ()> worldGetTicksPerSecond;
    std::function<std::vector<uint32_t> (uint32_t)> worldGetObjectChildren;
    std::function<void ()> worldKillPlayer;

    std::function<std::string(uint32_t)> worldGetModelAnimationName;
    std::function<bool(uint32_t)> worldGetModelAnimationFinished;
    std::function<float(uint32_t)> worldGetModelAnimationProgress;
    std::function<std::vector<std::string>(uint32_t)> worldListModelAnimations;
    std::function<bool(uint32_t, const std::string&, bool)> worldSetAnimationOfModel;
    std::function<bool(uint32_t, const std::string&, bool, uint64_t)> worldSetAnimationOfModelWithBlend;
    std::function<bool(uint32_t, float)> worldSetModelAnimationSpeed;

    std::function<bool(const std::string&)> worldChangeRenderPipeline;

    std::function<uint64_t(const char*, size_t)> worldBeginProfileZone;
    NoexceptFunction<void(uint64_t)> worldEndProfileZone;

    std::function<void(Logger::Subsystem, Logger::Level, const std::string&)> worldLog;
    std::function<uint32_t(const LimonTypes::Vec4&, const LimonTypes::Vec4&, const LimonTypes::Vec4&, const LimonTypes::Vec4&, bool)> worldDrawDebugLine;
    std::function<bool(uint32_t, const LimonTypes::Vec4&, const LimonTypes::Vec4&, const LimonTypes::Vec4&, const LimonTypes::Vec4&, bool)> worldAddToDebugLine;
    std::function<bool(uint32_t)> worldClearDebugLines;

    /*** Non World API calls *******************************************************/
    std::function<const OptionsUtil::Options*()> limonGetOptions;
    std::function<bool ()> limonSaveOptions;
    std::function<bool (const std::string&)> limonLoadWorld;
    std::function<bool (const std::string&)> limonReturnOrLoadWorld;
    std::function<bool (const std::string&)> limonLoadNewAndRemoveCurrentWorld;

    std::function<void ()> limonExitGame;
    std::function<void ()> limonReturnPrevious;
    //last on purpose, plugins built before these were added keep the offsets of everything above
    std::function<bool (const std::string&, std::vector<uint8_t>&)> limonReadFile;
    std::function<bool (const std::string&, std::string&)> limonReadTextFile;
    std::function<bool (const std::string&)> limonFileExists;
    std::function<bool (const std::string&)> limonIsDirectory;
    std::function<bool (const std::string&, std::vector<LimonTypes::DirectoryEntry>&)> limonListDirectory;
    /*** Non World API calls *******************************************************/
};


#endif //LIMONENGINE_LIMONAPI_H
