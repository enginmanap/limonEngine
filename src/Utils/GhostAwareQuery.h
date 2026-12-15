//
// Created by engin on 12.12.2026.
//

#ifndef LIMONENGINE_GHOSTAWAREQUERY_H
#define LIMONENGINE_GHOSTAWAREQUERY_H

#include <BulletCollision/CollisionDispatch/btCollisionWorld.h>

class GameObject;

//every ray and sweep has to come through here. A skipped animated model's body is masked off, calling bullet directly misses it.
//The result never holds an animation ghost, only bodies
class GhostAwareQuery {
public:
    //ignoredObject is never hit and never posed, same for every body whose user index is ignoredHierarchyRoot (when > 0)
    static void rayTest(const btCollisionWorld &collisionWorld, const btVector3 &rayFrom, const btVector3 &rayTo,
                        btCollisionWorld::RayResultCallback &resultCallback, const GameObject *ignoredObject = nullptr,
                        int ignoredHierarchyRoot = -1);

    static void convexSweepTest(const btCollisionWorld &collisionWorld, const btConvexShape *castShape, const btTransform &sweepFrom,
                                const btTransform &sweepTo, btCollisionWorld::ConvexResultCallback &resultCallback);
};

#endif //LIMONENGINE_GHOSTAWAREQUERY_H
