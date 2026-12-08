//
// Created by engin on 11.09.2018.
//

#ifndef LIMONENGINE_ANIMATIONINTERFACE_H
#define LIMONENGINE_ANIMATIONINTERFACE_H


#include <vector>
#include "../BoneNode.h"
#include "AnimationKeys.h"
#ifdef CEREAL_SUPPORT
#include <cereal/archives/binary.hpp>
#include <cereal/archives/xml.hpp>
#endif

//what a ModelAsset plays on its skeleton. Object animations (AnimationCustom) are not these
class AnimationInterface {
public:
    virtual float getTicksPerSecond() const = 0;

    virtual float getDuration() const = 0;

    //the keys this animation plays, timeOffset gets where its time 0 is in them. A section is a time range of its base
    virtual const AnimationKeys &getKeys(float &timeOffset) const = 0;

    //once at load, on the loader thread before the asset is handed out. Nothing changes an animation after that
    virtual void bindToSkeleton(const std::vector<BoneNode> &skeleton) = 0;

    virtual ~AnimationInterface() = default;

    AnimationInterface() = default;
    AnimationInterface(const AnimationInterface&) = default;
    AnimationInterface& operator=(const AnimationInterface&) = default;
    AnimationInterface(AnimationInterface&&) noexcept = default;
    AnimationInterface& operator=(AnimationInterface&&) noexcept = default;
};


#endif //LIMONENGINE_ANIMATIONINTERFACE_H
