//
// Created by engin on 12.05.2018.
//

#ifndef LIMONENGINE_ANIMATIONASSIMP_H
#define LIMONENGINE_ANIMATIONASSIMP_H


#include <assimp/anim.h>
#include <vector>
#ifdef CEREAL_SUPPORT
#include <cereal/access.hpp>
#endif

#include "AnimationInterface.h"
#include "AnimationKeys.h"

class AnimationAssimp : public AnimationInterface {
    float ticksPerSecond;
    float duration;
    AnimationKeys keys;
#ifdef CEREAL_SUPPORT
    friend class cereal::access;
#endif

    AnimationAssimp(){}
public:
    explicit AnimationAssimp(aiAnimation *assimpAnimation);

    float getTicksPerSecond() const override {
        return ticksPerSecond;
    }

    float getDuration() const override {
        return duration;
    }

    const AnimationKeys &getKeys(float &timeOffset [[gnu::unused]]) const override {
        return keys;
    }

    //for the owning ModelAsset to set the bounds
    AnimationKeys &getKeys() {
        return keys;
    }

    void bindToSkeleton(const std::vector<BoneNode> &skeleton) override {
        keys.bindToSkeleton(skeleton);
    }
#ifdef CEREAL_SUPPORT
    template<class Archive>
    void serialize( Archive & ar ) {
        ar(ticksPerSecond, duration, keys);
    }
#endif
};

#ifdef CEREAL_SUPPORT
#include <cereal/types/polymorphic.hpp>
CEREAL_REGISTER_TYPE(AnimationAssimp)
CEREAL_REGISTER_POLYMORPHIC_RELATION(AnimationInterface, AnimationAssimp)
#endif

#endif //LIMONENGINE_ANIMATIONASSIMP_H
