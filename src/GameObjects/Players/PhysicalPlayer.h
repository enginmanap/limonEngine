//
// Created by engin on 12.02.2018.
//

#ifndef LIMONENGINE_PHYSICALPLAYER_H
#define LIMONENGINE_PHYSICALPLAYER_H


#include <vector>
#include <memory>

#include "Player.h"
#include "limonAPI/Options.h"
#include "limonAPI/CameraAttachment.h"
#include "../../Utils/GLMConverter.h"
#include "../Sound.h"
#include "../Model.h"

static const int GROUND_RAY_COUNT = 25;
static const float MINIMUM_CLIMP_NORMAL_Y = 0.707f; // cant climb more than 45 degrees

class LimonAPI;

class PhysicalPlayer : public Player {
    glm::vec3 center, up, right;
    glm::quat view;
    btVector3 inputMovementSpeed;
    btVector3 groundFrictionMovementSpeed; //this is for emulating ground friction
    float groundFrictionFactor = 2.0f;
    float movementSpeedFactor = 1000;
    bool movementSpeedFull = true;
    btVector3 slowDownFactor = btVector3(2.0f, 1.0f, 2.0f);

    btRigidBody *player;
    btGeneric6DofSpring2Constraint *spring;
    float springStandPoint;
    float startingHeight;
    int collisionGroup;
    int collisionMask;
    int collisionMaskGround;

    std::vector<btCollisionWorld::ClosestRayResultCallback> rayCallbackArray;
    btVector3 groundRayOffsets[GROUND_RAY_COUNT];//fixed, so the standing height doesn't change while standing still
    btCollisionWorld::ClosestRayResultCallback horizontalRayCallback = btCollisionWorld::ClosestRayResultCallback(btVector3(), btVector3());
    btTransform worldTransformHolder;
    bool onAir;
    bool positionSet = false;
    std::shared_ptr<Sound> currentSound = nullptr;

    bool dirty;
    bool skipSpringByJump = false;
    bool whileJump = false;

    static const float CAPSULE_HEIGHT;
    static const float CAPSULE_RADIUS;
    static const float STANDING_HEIGHT;
    static const float EYE_HEIGHT;//above the capsule center, ownControl takes it back off

public:
    glm::vec3 getPosition() const override {
        return GLMConverter::BltToGLM(player->getCenterOfMassPosition()) + glm::vec3(0.0f, EYE_HEIGHT, 0.0f);
    }

    void move(moveDirections) override;

    void rotate(float xPosition, float yPosition, float xChange, float yChange) override;

    btRigidBody* getRigidBody() const {
        return player;
    }

    /**
     * This method is used to render the placeholder in editor mode
     * all parameters are references.
     *
     * I should/could build a model here, but then it whould be harder to extract this class with the API
     */


    void getRenderProperties(std::string& assetPath, glm::vec3& scale) {
        assetPath = "./Engine/Models/Capsule/Capsule2.obj"; //since this file is required by the engine itself.
        scale = glm::vec3(CAPSULE_RADIUS, CAPSULE_RADIUS, CAPSULE_RADIUS);//the file is the old 2.54 times bigger player
    }

    void registerToPhysicalWorld(btDiscreteDynamicsWorld *world, int collisionGroup, int collisionMaskForSelf,
                                     int collisionMaskForGround, const glm::vec3 &worldAABBMin [[gnu::unused]], const glm::vec3 &worldAABBMax [[gnu::unused]]) override;

    void processPhysicsWorld(const btDiscreteDynamicsWorld *world) override;

    bool isCameraDirty() const override {
        return dirty;
    }

    void clearCameraDirty() override {
        this->dirty = false;
    }

    void fillCameraPose(glm::vec3& position, glm::vec3 &center, glm::vec3& up, glm::vec3& right) override {
        position = GLMConverter::BltToGLM(this->getRigidBody()->getWorldTransform().getOrigin());
        position.y += EYE_HEIGHT;//for putting the camera up portion of capsule
        center = this->center;
        up = this->up;
        right = this->right;
    };

    /**
     * This method requires the world, because it raytests for closest object below the camera.
     * This is required because single sided spring constrain automatically attaches to world itself,
     * and we need to calculate an equilibrium point.
     *
     * @param world
     * @return
     */
    btGeneric6DofSpring2Constraint *getSpring(float minY);

    glm::vec3 getLookDirection() const override {
        return this->center;
    };

    glm::quat getLookDirectionQuaternion() const {
        return calculateLookRotation();
    }

    void getWhereCameraLooks(glm::vec3 &fromPosition, glm::vec3 &lookDirection) const override {
        fromPosition = this->getPosition();
        lookDirection = this->center;
    }

    void ownControl(const glm::vec3& position, const glm::vec3 &lookDirection) override;

    PhysicalPlayer(OptionsUtil::Options *options, GUIRenderable *cursor, const glm::vec3 &position,
                   const glm::vec3 &lookDirection, uint32_t worldObjectID);

    ~PhysicalPlayer() override {
        delete player;
        delete spring;
    }

    ImGuiResult addImGuiEditorElements(const ImGuiRequest &request) override;

    void processInput(const InputStates &inputHandler, uint32_t time) override;

    void interact(LimonAPI *limonAPI, std::vector<LimonTypes::GenericParameter> &interactionData) override;

    void setDead() override;

};


#endif //LIMONENGINE_PHYSICALPLAYER_H
