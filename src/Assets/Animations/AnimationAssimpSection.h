//
// Created by engin on 11.09.2018.
//

#ifndef LIMONENGINE_ANIMATIONASSIMPSECTION_H
#define LIMONENGINE_ANIMATIONASSIMPSECTION_H


#include "AnimationAssimp.h"
#ifdef CEREAL_SUPPORT
#include <cereal/access.hpp>
#endif


class AnimationAssimpSection : public AnimationInterface {
    std::shared_ptr<AnimationInterface> baseAnimation;
    float startTime = 0;
    float endTime = 0;
#ifdef CEREAL_SUPPORT
    friend class cereal::access;
#endif

    AnimationAssimpSection() {}
public:
    AnimationAssimpSection(std::shared_ptr<AnimationInterface> base, float startTime, float endTime);

    AnimationAssimpSection(const AnimationAssimpSection&) = default;
    AnimationAssimpSection& operator=(const AnimationAssimpSection&) = default;
    AnimationAssimpSection(AnimationAssimpSection&&) noexcept = default;
    AnimationAssimpSection& operator=(AnimationAssimpSection&&) noexcept = default;

    float getTicksPerSecond() const override {
        return baseAnimation->getTicksPerSecond();
    }

    float getDuration() const override {
        return endTime - startTime;
    }

    const AnimationKeys &getKeys(float &timeOffset) const override {
        timeOffset += startTime;
        return baseAnimation->getKeys(timeOffset);
    }

    //the base is in the same ModelAsset animations map, it binds itself
    void bindToSkeleton(const std::vector<BoneNode> &skeleton [[gnu::unused]]) override {}
#ifdef CEREAL_SUPPORT
    template<class Archive>
    void serialize( Archive & ar ) {
        ar(baseAnimation, startTime, endTime);
    }
#endif

};

#ifdef CEREAL_SUPPORT
#include <cereal/types/polymorphic.hpp>
CEREAL_REGISTER_TYPE(AnimationAssimpSection)
CEREAL_REGISTER_POLYMORPHIC_RELATION(AnimationInterface, AnimationAssimpSection)
#endif

#endif //LIMONENGINE_ANIMATIONASSIMPSECTION_H
