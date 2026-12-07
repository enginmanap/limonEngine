//
// Created by engin on 11.09.2018.
//

#ifndef LIMONENGINE_ANIMATIONINTERFACE_H
#define LIMONENGINE_ANIMATIONINTERFACE_H


#include "../../Transformation.h"
#include <glm/glm.hpp>
#ifdef CEREAL_SUPPORT
#include <cereal/archives/binary.hpp>
#include <cereal/archives/xml.hpp>
#endif

class AnimationInterface {
public:
    //false when the node has no channel in this animation, the outputs are left untouched then
    virtual bool calculateNodeTransform(const std::string& nodeName, float time, glm::vec3& translate, glm::vec3& scale, glm::quat& orientation) const = 0;

    //writes into an existing Transformation, like an animated object's. Per bone code calls calculateNodeTransform, a temporary Transformation per bone costs a heap allocation
    bool calculateTransform(const std::string& nodeName, float time, Transformation& transformation) const {
        glm::vec3 translate;
        glm::vec3 scale;
        glm::quat orientation;
        if (!calculateNodeTransform(nodeName, time, translate, scale, orientation)) {
            return false;
        }
        transformation.setTransformations(translate, scale, orientation);
        return true;
    }

    virtual float getTicksPerSecond() const = 0;

    virtual float getDuration() const = 0;

    virtual ~AnimationInterface(){}

    AnimationInterface() = default;
    AnimationInterface(const AnimationInterface&) = default;
    AnimationInterface& operator=(const AnimationInterface&) = default;
    AnimationInterface(AnimationInterface&&) noexcept = default;
    AnimationInterface& operator=(AnimationInterface&&) noexcept = default;
};


#endif //LIMONENGINE_ANIMATIONINTERFACE_H
