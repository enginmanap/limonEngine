//
// Holds all LimonAPI-exposed World methods, keeping World.cpp focused on simulation logic.
//

#ifndef LIMONENGINE_WORLDAPIACCESSOR_H
#define LIMONENGINE_WORLDAPIACCESSOR_H

#include <string>
#include <vector>
#include <functional>
#include <unordered_map>
#include <cstdint>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "limonAPI/LimonTypes.h"
#include "limonAPI/InputStates.h"
#include "limonAPI/LimonAPI.h"

class World;
class Light;
class Attachable;
class Model;
class PhysicalRenderable;
class ModelGroup;
class GUILayer;
class TriggerObject;

/**
 * A method that reads a file has a twin named ...Internal without the FileAccessPolicy check. Plugins and scripts get the
 * checked one through LimonAPI; the editor calls the Internal one, it adds assets no loaded world references yet.
 */
class WorldAPIAccessor {
    World* world;

    //an empty name means the object itself, a name that is not a bone of this parent fails the attachment
    bool resolveAttachmentBone(const Attachable *parent, const std::string &boneName, int32_t &boneID) const;
    static void collectModelsChildrenFirst(Model* model, std::vector<Model*>& models);
    glm::vec2 toScreenPosition(const glm::vec2 &screenFraction) const;
    void registerTrigger(TriggerObject *trigger);
    //reserves every ID first, so the copies' parameters can be remapped with the whole table
    void buildCopyIDRemap(Attachable* source, bool recursive, std::unordered_map<uint32_t, uint32_t>& idRemap);
    Attachable* copyAttachableRecursive(Attachable* source, Attachable* newParent, bool recursive,
                                        const std::unordered_map<uint32_t, uint32_t>& idRemap);
public:
    WorldAPIAccessor(World* world, LimonAPI* limonAPI);

    // Animation
    uint32_t addAnimationToObjectWithSound(uint32_t modelID, uint32_t animationID, bool looped, bool startOnLoad,
                                           const std::string& soundToPlay);
    uint32_t addAnimationToObject(uint32_t modelID, uint32_t animationID, bool looped, bool startOnLoad) {
        return addAnimationToObjectWithSound(modelID, animationID, looped, startOnLoad, "");
    }
    uint32_t addAnimationToObjectByNameWithSound(uint32_t modelID, const std::string& animationName, bool looped,
                                                 bool startOnLoad, const std::string& soundToPlay);
    std::vector<std::string> listLoadedAnimationsAPI() const;

    // GUI
    uint32_t addGuiText(const std::string& fontFilePath, uint32_t fontSize, const std::string& name,
                        const std::string& text, const glm::vec3& color, const glm::vec2& position, float rotation);
    uint32_t addGuiTextInternal(const std::string& fontFilePath, uint32_t fontSize, const std::string& name,
                                const std::string& text, const glm::vec3& color, const glm::vec2& position, float rotation,
                                GUILayer* layer);
    uint32_t addGuiImageAPI(const std::string& imageFilePath, const std::string& name,
                            const LimonTypes::Vec2& position, const LimonTypes::Vec2& scale, float rotation);
    uint32_t addGuiImageInternal(const std::string& imageFilePath, const std::string& name, const glm::vec2& position,
                                 float rotation, GUILayer* layer);
    //editor only, not in LimonAPI. Positions are screen fractions like the API's
    uint32_t addGuiButton(const std::string& name, const std::vector<std::string>& imageFiles, const glm::vec2& position, GUILayer* layer);
    uint32_t addGuiAnimation(const std::string& name, const std::vector<std::string>& imageFiles, uint32_t frameSpeed,
                             bool looped, const glm::vec2& position, GUILayer* layer);
    GUILayer* addGuiLayer(uint32_t level);
    bool updateGuiText(uint32_t guiTextID, const std::string& newText);
    bool removeGuiElement(uint32_t guiElementID);
    LimonTypes::Vec4 getGuiElementPositionAPI(uint32_t guiElementID) const;
    bool setGuiElementPositionAPI(uint32_t guiElementID, const LimonTypes::Vec4& position);
    bool setGuiElementVisibleAPI(uint32_t guiElementID, bool visible);

    // Object management
    uint32_t addModelApi(const std::string& modelFilePath, float modelWeight, bool physical,
                         const glm::vec3& position, const glm::vec3& scale, const glm::quat& orientation,
                         const std::string& flipAxes);
    uint32_t addModelInternal(const std::string& modelFilePath, float modelWeight, bool physical,
                              const glm::vec3& position, const glm::vec3& scale, const glm::quat& orientation,
                              const std::string& flipAxes);
    uint32_t copyObjectAPI(uint32_t objectID, bool recursive, const LimonTypes::Vec4& offset);
    //an empty type removes the AI
    bool setObjectAIAPI(uint32_t modelID, const std::string& actorTypeName);
    bool setSkyBoxAPI(const std::string& directory, const std::string& right, const std::string& left,
                      const std::string& top, const std::string& down, const std::string& back, const std::string& front);
    void setSkyBoxInternal(const std::string& directory, const std::string& right, const std::string& left,
                           const std::string& top, const std::string& down, const std::string& back, const std::string& front);
    //editor only, not in LimonAPI
    uint32_t addTriggerVolume(const glm::vec3& position);
    uint32_t addModelGroup(const std::string& name);
    bool setModelTemporaryAPI(uint32_t modelID, bool temporary);
    bool attachObjectToObject(uint32_t objectID, uint32_t objectToAttachToID, const std::string& boneName);
    bool attachObjectToObjectAtWorldPosition(uint32_t objectID, uint32_t objectToAttachToID, const std::string& boneName);
    bool detachObjectFromParent(uint32_t objectID);
    bool addObjectTagAPI(uint32_t objectID, const std::string& tag);
    bool removeObjectTagAPI(uint32_t objectID, const std::string& tag);
    std::vector<std::string> getObjectTagsAPI(uint32_t objectID) const;

    enum class BodyTypes { STATIC, DYNAMIC, KINEMATIC };
    /**
     * Every parent change goes through these two, never Attachable::attachTo/detach directly. A child's body type
     * and its collision pairs depend on its parent, and nothing else would update them. Editor and WorldLoader
     * come in here instead of the ID taking calls above, their bone is an index they already hold.
     */
    //recenterGroup false leaves a group parent off its children's centroid, the caller recenters it later
    void attach(Attachable *child, Attachable *parent, int32_t boneID, bool keepWorldPosition, bool recenterGroup);
    void detach(Attachable *child);

    BodyTypes calculateBodyType(const Model *model) const;
    BodyTypes calculateParentBodyType(const Attachable *parent) const;
    //recurses to children, a parent switching between static and moving changes theirs too
    void applyBodyType(PhysicalRenderable *renderable);
    //bullet doesn't update static bodies and the editor doesn't step, so anything moving an object outside a tick must call this
    void refreshBroadphaseAabbs(Attachable *moved);
    //writes the user index World's HierarchyFilterCallback reads, so one hierarchy doesn't collide with itself
    void setHierarchyRootIndex(Attachable *subtreeRoot, int rootIndex);
    void setOwnHierarchyRootIndex(Attachable *node, int rootIndex);
    //re-resolves CullingEntry::nearestModelGroup for a node whose parent changed and every model below it
    void refreshNearestModelGroup(Attachable *subtreeRoot);
    void assignNearestModelGroup(Attachable *node, ModelGroup *group);
    /**
     * Changes a model's mass, reloading its collision shape (mass 0 = static triangle mesh, >0 = dynamic convex hull).
     * Removes the body from the dynamics world, reloads the shape, then re-adds it with the collision group matching
     * its new static/dynamic state, and drops its stale visibility-culling membership. No-op for animated models.
     * @return false if the object does not exist, is not a Model, or is animated.
     */
    bool changeModelMass(uint32_t objectID, float newMass);
    bool removeObject(uint32_t objectID, const bool& removeChildren = true);
    bool removeTriggerObject(uint32_t triggerobjectID);

    std::vector<LimonTypes::GenericParameter> getResultOfTrigger(uint32_t triggerObjectID, uint32_t triggerCodeID);
    bool isInsideTrigger(uint32_t triggerID) const;
    uint32_t getObjectByName(const std::string& name) const;
    uint32_t getObjectParent(uint32_t objectID) const;
    std::vector<uint32_t> getObjectChildren(uint32_t objectID) const;
    bool isObjectPhysicsConnected(uint32_t objectID) const;
    bool setPhysicsSimulationActive(uint32_t objectID, bool active);

    // Physics
    LimonTypes::Vec4 getObjectLinearVelocity(uint32_t objectID) const;
    bool setObjectLinearVelocity(uint32_t objectID, const LimonTypes::Vec4& velocity);
    float getObjectMass(uint32_t objectID) const;
    bool disconnectObjectFromPhysics(uint32_t objectWorldID);
    bool reconnectObjectToPhysics(uint32_t objectWorldID);
    bool disconnectObjectFromPhysicsRequest(uint32_t objectWorldID);
    bool reconnectObjectToPhysicsRequest(uint32_t objectWorldID);
    bool applyForceAPI(uint32_t objectID, const LimonTypes::Vec4& forcePosition, const LimonTypes::Vec4& forceAmount);
    bool applyForceToPlayerAPI(const LimonTypes::Vec4& forceAmount);

    uint32_t createCameraRig(const std::string& cameraRigTypeName);
    bool activateCameraRig(uint32_t cameraRigId);
    void deactivateCameraRig();
    bool removeCameraRig(uint32_t rigID);

    // Raycasting
    std::vector<LimonTypes::GenericParameter> rayCastToCursorAPI() const;
    std::vector<LimonTypes::GenericParameter> rayCastAPI(const LimonTypes::Vec4& start, const LimonTypes::Vec4& direction) const;

    // Object transform
    std::vector<LimonTypes::GenericParameter> getObjectTransformationAPI(uint32_t objectID) const;
    std::vector<LimonTypes::GenericParameter> getObjectTransformationMatrixAPI(uint32_t objectID) const;
    std::vector<LimonTypes::GenericParameter> getObjectAABBAPI(uint32_t objectID) const;
    float getAIGridFloatingHeightAPI() const;
    bool setObjectTranslateAPI(uint32_t objectID, const LimonTypes::Vec4& position);
    bool setObjectMassAPI(uint32_t objectID, float mass);
    bool setObjectScaleAPI(uint32_t objectID, const LimonTypes::Vec4& scale);
    bool setObjectOrientationAPI(uint32_t objectID, const LimonTypes::Vec4& orientation);
    bool addObjectTranslateAPI(uint32_t objectID, const LimonTypes::Vec4& position);
    bool addObjectScaleAPI(uint32_t objectID, const LimonTypes::Vec4& scale);
    bool addObjectOrientationAPI(uint32_t objectID, const LimonTypes::Vec4& orientation);

    // AI / Player interaction
    bool interactWithAIAPI(uint32_t AIID, std::vector<LimonTypes::GenericParameter>& interactionInformation) const;
    void interactWithPlayerAPI(std::vector<LimonTypes::GenericParameter>& interactionInformation) const;
    void simulateInputAPI(InputStates input);

    // Timed events
    long addTimedEventAPI(uint64_t waitTime, bool useWallTime,
                          std::function<void(const std::vector<LimonTypes::GenericParameter>&)> methodToCall,
                          std::vector<LimonTypes::GenericParameter> parameters);
    bool cancelTimedEventAPI(long handleId);

    // Player queries
    void getPlayerPositionAPI(glm::vec3& position, glm::vec3& center, glm::vec3& up, glm::vec3& right);
    LimonTypes::Vec4 getPlayerPositionVec4API();
    LimonTypes::Vec4 getPlayerLookDirectionAPI();
    LimonTypes::Vec4 getCameraPositionAPI();
    LimonTypes::Vec4 getCameraLookDirectionAPI();
    uint32_t getPlayerObjectIDAPI() const;
    uint32_t getTicksPerSecondAPI() const;
    void killPlayerAPI();

    // Animation queries / control
    std::string getModelAnimationNameAPI(uint32_t modelID);
    bool getModelAnimationFinishedAPI(uint32_t modelID);
    float getModelAnimationProgressAPI(uint32_t modelID) const;
    std::vector<std::string> listModelAnimationsAPI(uint32_t modelID) const;
    bool setModelAnimationAPI(uint32_t modelID, const std::string& animationName, bool isLooped);
    bool setModelAnimationWithBlendAPI(uint32_t modelID, const std::string& animationName, bool isLooped, uint64_t blendTime);
    bool setModelAnimationSpeedAPI(uint32_t modelID, float speed);

    // Sound
    uint32_t playSound(const std::string& soundPath, const glm::vec3& position, bool positionRelative, bool looped, float referenceDistance, float maxDistance, LimonTypes::AudioChannel channel = LimonTypes::AudioChannel::SFX);
    bool stopSound(uint32_t soundID);
    bool pauseSound(uint32_t soundID);
    bool resumeSound(uint32_t soundID);
    bool setSoundVolume(uint32_t soundID, float volume);
    bool setSoundLooped(uint32_t soundID, bool looped);
    bool isSoundPlaying(uint32_t soundID);
    bool setSoundTemporaryAPI(uint32_t soundID, bool temporary);
    uint32_t addSoundAPI(const std::string& soundPath, const LimonTypes::Vec4& position, bool looped, float referenceDistance,
                         float maxDistance, LimonTypes::AudioChannel channel);
    //the defaults are playSound's
    uint32_t addSoundInternal(const std::string& soundPath, const glm::vec3& position, bool looped = false, float referenceDistance = 2.0f,
                              float maxDistance = 50.0f, LimonTypes::AudioChannel channel = LimonTypes::AudioChannel::SFX);
    bool removeSoundAPI(uint32_t soundID);

    // Music (dedicated MUSIC channel, single level track, optional crossfade)
    bool setMusicAPI(const std::string& musicPath, float fadeSeconds, bool looped);
    bool setMusicInternal(const std::string& musicPath, float fadeSeconds, bool looped);
    bool stopMusic(float fadeSeconds);
    std::string getMusicName() const;
    bool isMusicPlaying() const;
    // Channel (bus) volumes are option-driven (see World::applyAudioVolumeOptionsIfChanged), not set here.

    // Lights
    Light* findLight(uint32_t lightID) const;
    uint32_t addLightPointAPI(const LimonTypes::Vec4& position, const LimonTypes::Vec4& color,
                              float intensity, float radius, float falloff, float edgeBrightness);
    uint32_t addLightDirectionalAPI(const LimonTypes::Vec4& direction, const LimonTypes::Vec4& color);
    bool removeLightAPI(uint32_t lightID);
    bool addLightTranslateAPI(uint32_t lightID, const LimonTypes::Vec4& position);
    bool setLightColorAPI(uint32_t lightID, const LimonTypes::Vec4& color);
    LimonTypes::Vec4 getLightPositionAPI(uint32_t lightID) const;
    LimonTypes::Vec4 getLightColorAPI(uint32_t lightID) const;
    bool setLightTranslateAPI(uint32_t lightID, const LimonTypes::Vec4& position);
    uint32_t getLightTypeAPI(uint32_t lightID) const;
    bool setLightPointParametersAPI(uint32_t lightID, float intensity, float radius, float falloff, float edgeBrightness);
    LimonTypes::Vec4 getLightPointParametersAPI(uint32_t lightID) const;
    bool setLightPointAttenuationAPI(uint32_t lightID, float constant, float linear);
    LimonTypes::Vec4 getLightPointAttenuationAPI(uint32_t lightID) const;
    LimonTypes::Vec4 solveLightPointAttenuationAPI(uint32_t lightID, float constant, float linear, float exponential) const;
    bool setLightAmbientAPI(uint32_t lightID, const LimonTypes::Vec4& ambientColor);
    LimonTypes::Vec4 getLightAmbientAPI(uint32_t lightID) const;

    // Render pipeline
    bool changeRenderPipeline(const std::string& pipelineFileName);

    // Particle emitters
    bool enableParticleEmitter(uint32_t particleEmitterId);
    bool disableParticleEmitter(uint32_t particleEmitterId);
    uint32_t addParticleEmitter(const std::string& name, const std::string& textureFile,
                                const LimonTypes::Vec4& startPosition, const LimonTypes::Vec4& maxStartDistances,
                                const LimonTypes::Vec2& size, uint32_t count, uint32_t lifeTime,
                                float particlePerMs, bool continuouslyEmit);
    uint32_t addParticleEmitterInternal(const std::string& name, const std::string& textureFile,
                                        const LimonTypes::Vec4& startPosition, const LimonTypes::Vec4& maxStartDistances,
                                        const LimonTypes::Vec2& size, uint32_t count, uint32_t lifeTime,
                                        float particlePerMs, bool continuouslyEmit);
    bool removeParticleEmitter(uint32_t emitterID);
    bool setEmitterParticleSpeed(uint32_t emitterID, const LimonTypes::Vec4& speedMultiplier, const LimonTypes::Vec4& speedOffset);
    bool setEmitterParticleGravity(uint32_t emitterID, const LimonTypes::Vec4& gravity);
};

#endif //LIMONENGINE_WORLDAPIACCESSOR_H
