//
// Created by engin on 12.12.2026.
//

#include "GhostAwareQuery.h"

#include <algorithm>
#include <utility>
#include <vector>
#include <LinearMath/btAabbUtil2.h>

#include "../GameObjects/Model.h"

static const GameObject *getGameObject(const btCollisionObject *collisionObject) {
    return static_cast<const GameObject *>(collisionObject->getUserPointer());
}

static bool isInIgnoredHierarchy(const btCollisionObject *collisionObject, int ignoredHierarchyRoot) {
    return ignoredHierarchyRoot > 0 && collisionObject->getUserIndex() == ignoredHierarchyRoot;
}

//passes everything to the caller's callback, but keeps the ghosts aside
struct GhostCollectingRayCallback : public btCollisionWorld::RayResultCallback {
    btCollisionWorld::RayResultCallback &resultCallback;
    const GameObject *ignoredObject;
    int ignoredHierarchyRoot;
    mutable std::vector<const btBroadphaseProxy *> ghostProxies;

    GhostCollectingRayCallback(btCollisionWorld::RayResultCallback &resultCallback, const GameObject *ignoredObject, int ignoredHierarchyRoot)
            : resultCallback(resultCallback), ignoredObject(ignoredObject), ignoredHierarchyRoot(ignoredHierarchyRoot) {
        m_closestHitFraction = resultCallback.m_closestHitFraction;
        m_flags = resultCallback.m_flags;
    }

    bool needsCollision(btBroadphaseProxy *proxy) const override {
        const btCollisionObject *candidate = static_cast<const btCollisionObject *>(proxy->m_clientObject);
        if (ignoredObject != nullptr && getGameObject(candidate) == ignoredObject) {
            return false;
        }
        if (proxy->m_collisionFilterGroup != Model::ANIMATION_GHOST_COLLISION_GROUP && isInIgnoredHierarchy(candidate, ignoredHierarchyRoot)) {
            return false;//ghosts are checked by their body in poseMaskedBody, their own index is only copied at creation
        }
        if (proxy->m_collisionFilterGroup == Model::ANIMATION_GHOST_COLLISION_GROUP) {
            ghostProxies.push_back(proxy);
            return false;
        }
        return resultCallback.needsCollision(proxy);
    }

    btScalar addSingleResult(btCollisionWorld::LocalRayResult &rayResult, bool normalInWorldSpace) override {
        const btScalar hitFraction = resultCallback.addSingleResult(rayResult, normalInWorldSpace);
        m_closestHitFraction = resultCallback.m_closestHitFraction;//bullet prunes by ours
        m_collisionObject = resultCallback.m_collisionObject;
        return hitFraction;
    }
};

struct GhostCollectingConvexCallback : public btCollisionWorld::ConvexResultCallback {
    btCollisionWorld::ConvexResultCallback &resultCallback;
    mutable std::vector<const btBroadphaseProxy *> ghostProxies;

    explicit GhostCollectingConvexCallback(btCollisionWorld::ConvexResultCallback &resultCallback) : resultCallback(resultCallback) {
        m_closestHitFraction = resultCallback.m_closestHitFraction;
    }

    bool needsCollision(btBroadphaseProxy *proxy) const override {
        if (proxy->m_collisionFilterGroup == Model::ANIMATION_GHOST_COLLISION_GROUP) {
            ghostProxies.push_back(proxy);
            return false;
        }
        return resultCallback.needsCollision(proxy);
    }

    btScalar addSingleResult(btCollisionWorld::LocalConvexResult &convexResult, bool normalInWorldSpace) override {
        const btScalar hitFraction = resultCallback.addSingleResult(convexResult, normalInWorldSpace);
        m_closestHitFraction = resultCallback.m_closestHitFraction;
        return hitFraction;
    }
};

//poses the ghost's model and returns its body, nullptr if the query already tested that body or filters it out
static btRigidBody *poseMaskedBody(const btBroadphaseProxy *ghostProxy, int collisionFilterMask, int ignoredHierarchyRoot) {
    const btCollisionObject *ghost = static_cast<const btCollisionObject *>(ghostProxy->m_clientObject);
    Model *model = dynamic_cast<Model *>(static_cast<GameObject *>(ghost->getUserPointer()));
    if (model == nullptr) {
        return nullptr;
    }
    btRigidBody *body = model->getRigidBody();
    if (isInIgnoredHierarchy(body, ignoredHierarchyRoot)) {
        return nullptr;
    }
    const btBroadphaseProxy *bodyProxy = body->getBroadphaseHandle();
    if (bodyProxy == nullptr || bodyProxy->m_collisionFilterMask != 0 || (bodyProxy->m_collisionFilterGroup & collisionFilterMask) == 0) {
        return nullptr;
    }
    model->posePhysicsBody();
    return body;
}

void GhostAwareQuery::rayTest(const btCollisionWorld &collisionWorld, const btVector3 &rayFrom, const btVector3 &rayTo,
                              btCollisionWorld::RayResultCallback &resultCallback, const GameObject *ignoredObject,
                              int ignoredHierarchyRoot) {
    GhostCollectingRayCallback collectingCallback(resultCallback, ignoredObject, ignoredHierarchyRoot);
    collisionWorld.rayTest(rayFrom, rayTo, collectingCallback);
    if (collectingCallback.ghostProxies.empty()) {
        return;
    }

    std::vector<std::pair<btScalar, const btBroadphaseProxy *>> ghostsByDistance;
    for (const btBroadphaseProxy *ghostProxy : collectingCallback.ghostProxies) {
        btScalar enterFraction = 1.0f;
        btVector3 enterNormal;
        if (btRayAabb(rayFrom, rayTo, ghostProxy->m_aabbMin, ghostProxy->m_aabbMax, enterFraction, enterNormal)) {//the tree's boxes are fatter
            ghostsByDistance.emplace_back(enterFraction, ghostProxy);
        }
    }
    std::sort(ghostsByDistance.begin(), ghostsByDistance.end());

    btTransform fromTransform, toTransform;
    fromTransform.setIdentity();
    fromTransform.setOrigin(rayFrom);
    toTransform.setIdentity();
    toTransform.setOrigin(rayTo);
    for (const std::pair<btScalar, const btBroadphaseProxy *> &ghost : ghostsByDistance) {
        if (ghost.first > resultCallback.m_closestHitFraction) {
            break;//something nearer is hit already, posing the rest would be wasted
        }
        btRigidBody *body = poseMaskedBody(ghost.second, resultCallback.m_collisionFilterMask, ignoredHierarchyRoot);
        if (body != nullptr) {
            btCollisionWorld::rayTestSingle(fromTransform, toTransform, body, body->getCollisionShape(), body->getWorldTransform(), resultCallback);
        }
    }
}

void GhostAwareQuery::convexSweepTest(const btCollisionWorld &collisionWorld, const btConvexShape *castShape, const btTransform &sweepFrom,
                                      const btTransform &sweepTo, btCollisionWorld::ConvexResultCallback &resultCallback) {
    GhostCollectingConvexCallback collectingCallback(resultCallback);
    collisionWorld.convexSweepTest(castShape, sweepFrom, sweepTo, collectingCallback);
    for (const btBroadphaseProxy *ghostProxy : collectingCallback.ghostProxies) {
        btRigidBody *body = poseMaskedBody(ghostProxy, resultCallback.m_collisionFilterMask, -1);
        if (body != nullptr) {
            btCollisionWorld::objectQuerySingle(castShape, sweepFrom, sweepTo, body, body->getCollisionShape(), body->getWorldTransform(), resultCallback, 0.0f);
        }
    }
}
