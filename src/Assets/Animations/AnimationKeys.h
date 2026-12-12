#ifndef LIMONENGINE_ANIMATIONKEYS_H
#define LIMONENGINE_ANIMATIONKEYS_H

#include <cstdint>
#include <string>
#include <vector>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#ifdef CEREAL_SUPPORT
#include <cereal/types/vector.hpp>
#include <cereal/types/string.hpp>
#include "../../Utils/GLMCerealConverters.hpp"
#endif

#include "../BoneNode.h"
#include "../Metadata/ClipBoundsEntry.h"

struct AnimationNode;

//the keys of a skeletal animation. Every channel has a key at every time any channel has one, the added ones sampled from
//the channel's own curve, so a pose searches the times once and reads two blocks next to each other
class AnimationKeys {
public:
    struct ChannelKey {
        glm::vec3 translate;
        glm::vec3 scale;
        glm::quat rotation;

        template<class Archive>
        void serialize(Archive &ar) {
            ar(translate, scale, rotation);
        }
    };

    //the two key blocks a time falls between, found once per pose
    struct KeyInterval {
        const ChannelKey *before;
        const ChannelKey *after;
        float factor;
        bool interpolate;
    };

private:
    std::vector<std::string> channelNames;
    std::vector<float> keyTimes;//ascending, never empty. A time repeats where a track steps, findInterval never lands between the copies
    std::vector<ChannelKey> keys;//keyTimes.size() blocks of channelNames.size()
    std::vector<int32_t> channelOfBone;//per bone ID, -1 where nothing moves it. Not stored, bindToSkeleton fills it
    ClipBounds bounds;//no bones until the owning ModelAsset bakes or loads them

public:
    AnimationKeys() = default;

    //channels are read one curve each, the names in the same order
    AnimationKeys(const std::vector<std::string> &channelNames, const std::vector<AnimationNode> &channels);

    void bindToSkeleton(const std::vector<BoneNode> &skeleton);

    //0 until bindToSkeleton runs
    size_t getBoundBoneCount() const {
        return channelOfBone.size();
    }

    KeyInterval findInterval(float timeInTicks) const;

    //counts, end times and the extremes of every component, so a changed clip is told apart without hashing every key.
    //An edit that keeps all of those is missed
    uint64_t summaryHash() const;

    //nullptr until set
    const ClipBounds *getBounds() const {
        return bounds.boneMin.empty() ? nullptr : &bounds;
    }

    void setBounds(const ClipBounds &newBounds) {
        bounds = newBounds;
    }

    //false where nothing moves the bone, the caller keeps its bind transform then. Only for keys bound to the caller's skeleton
    bool sample(const KeyInterval &interval, uint32_t boneID, glm::vec3 &translate, glm::vec3 &scale, glm::quat &rotation) const {
        if (channelOfBone[boneID] < 0) {
            return false;
        }
        const ChannelKey &start = interval.before[channelOfBone[boneID]];
        if (!interval.interpolate) {
            translate = start.translate;
            scale = start.scale;
            rotation = start.rotation;
            return true;
        }
        const ChannelKey &end = interval.after[channelOfBone[boneID]];
        translate = start.translate + interval.factor * (end.translate - start.translate);
        scale = start.scale + interval.factor * (end.scale - start.scale);
        rotation = glm::normalize(glm::slerp(start.rotation, end.rotation, interval.factor));
        return true;
    }

#ifdef CEREAL_SUPPORT
    template<class Archive>
    void serialize(Archive &ar) {
        ar(channelNames, keyTimes, keys, bounds);
    }
#endif
};

#endif //LIMONENGINE_ANIMATIONKEYS_H
