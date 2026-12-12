#include "AnimationKeys.h"
#include <algorithm>
#include <iterator>
#include <limits>
#include <unordered_map>
#include "AnimationNode.h"
#include "limonAPI/util/HashUtil.h"

uint64_t AnimationKeys::summaryHash() const {
    glm::vec3 translateMin(std::numeric_limits<float>::max()), translateMax(std::numeric_limits<float>::lowest());
    glm::vec3 scaleMin(std::numeric_limits<float>::max()), scaleMax(std::numeric_limits<float>::lowest());
    glm::vec4 rotationMin(std::numeric_limits<float>::max()), rotationMax(std::numeric_limits<float>::lowest());
    for (const ChannelKey &key : keys) {
        translateMin = glm::min(translateMin, key.translate);
        translateMax = glm::max(translateMax, key.translate);
        scaleMin = glm::min(scaleMin, key.scale);
        scaleMax = glm::max(scaleMax, key.scale);
        const glm::vec4 rotation(key.rotation.x, key.rotation.y, key.rotation.z, key.rotation.w);
        rotationMin = glm::min(rotationMin, rotation);
        rotationMax = glm::max(rotationMax, rotation);
    }
    const float summary[] = {(float) channelNames.size(), (float) keyTimes.size(), keyTimes.front(), keyTimes.back(),
                             translateMin.x, translateMin.y, translateMin.z, translateMax.x, translateMax.y, translateMax.z,
                             scaleMin.x, scaleMin.y, scaleMin.z, scaleMax.x, scaleMax.y, scaleMax.z,
                             rotationMin.x, rotationMin.y, rotationMin.z, rotationMin.w,
                             rotationMax.x, rotationMax.y, rotationMax.z, rotationMax.w};
    return hash(summary, sizeof(summary));
}

//the n-th copy of a time takes the track's n-th key there, its last one if it has fewer. A time with no key is sampled from the curve
template<typename Value>
static Value trackValueAt(const std::vector<float> &times, const std::vector<Value> &values, float time, size_t copyIndex,
                          const AnimationNode &channel, Value (AnimationNode::*sample)(float) const) {
    std::vector<float>::const_iterator first = std::lower_bound(times.begin(), times.end(), time);
    std::vector<float>::const_iterator end = std::upper_bound(first, times.end(), time);
    if (first == end) {
        return (channel.*sample)(time);
    }
    return values[(first - times.begin()) + std::min(copyIndex, (size_t) (end - first) - 1)];
}

//set_union keeps a time as often as the input that has it most, so tracks sharing a time give one block and a step in a track keeps two
static void mergeKeyTimes(std::vector<float> &keyTimes, const std::vector<float> &trackTimes, std::vector<float> &mergeBuffer) {
    mergeBuffer.clear();
    std::set_union(keyTimes.begin(), keyTimes.end(), trackTimes.begin(), trackTimes.end(), std::back_inserter(mergeBuffer));
    keyTimes.swap(mergeBuffer);
}

AnimationKeys::AnimationKeys(const std::vector<std::string> &channelNames, const std::vector<AnimationNode> &channels)
        : channelNames(channelNames) {
    std::vector<float> mergeBuffer;
    for (const AnimationNode &channel : channels) {
        mergeKeyTimes(keyTimes, channel.translateTimes, mergeBuffer);
        mergeKeyTimes(keyTimes, channel.scaleTimes, mergeBuffer);
        mergeKeyTimes(keyTimes, channel.rotationTimes, mergeBuffer);
    }
    if (keyTimes.empty()) {
        keyTimes.push_back(0.0f);//no channel has a key, the blocks are empty anyway
    }

    keys.resize(keyTimes.size() * channels.size());
    size_t copyIndex = 0;
    for (size_t keyIndex = 0; keyIndex < keyTimes.size(); ++keyIndex) {
        copyIndex = (keyIndex > 0 && keyTimes[keyIndex - 1] == keyTimes[keyIndex]) ? copyIndex + 1 : 0;
        for (size_t channelIndex = 0; channelIndex < channels.size(); ++channelIndex) {
            const AnimationNode &channel = channels[channelIndex];
            ChannelKey &key = keys[keyIndex * channels.size() + channelIndex];
            key.translate = trackValueAt(channel.translateTimes, channel.translates, keyTimes[keyIndex], copyIndex, channel, &AnimationNode::getPositionVector);
            key.scale = trackValueAt(channel.scaleTimes, channel.scales, keyTimes[keyIndex], copyIndex, channel, &AnimationNode::getScalingVector);
            key.rotation = trackValueAt(channel.rotationTimes, channel.rotations, keyTimes[keyIndex], copyIndex, channel, &AnimationNode::getRotationQuat);
        }
    }
}

void AnimationKeys::bindToSkeleton(const std::vector<BoneNode> &skeleton) {
    std::unordered_map<std::string, int32_t> channelByName;
    for (size_t channelIndex = 0; channelIndex < channelNames.size(); ++channelIndex) {
        channelByName[channelNames[channelIndex]] = static_cast<int32_t>(channelIndex);//a repeated name plays its last channel, like the name map before
    }
    channelOfBone.assign(skeleton.size(), -1);
    for (size_t boneID = 0; boneID < skeleton.size(); ++boneID) {
        std::unordered_map<std::string, int32_t>::const_iterator channel = channelByName.find(skeleton[boneID].name);
        if (channel != channelByName.end()) {
            channelOfBone[boneID] = channel->second;
        }
    }
}

//same rules as AnimationNode sampling: before the first key or at and after the last, that key alone
AnimationKeys::KeyInterval AnimationKeys::findInterval(float timeInTicks) const {
    KeyInterval interval;
    interval.interpolate = false;
    interval.factor = 0.0f;
    if (keyTimes.size() == 1 || timeInTicks < keyTimes.front()) {
        interval.before = interval.after = keys.data();
    } else if (timeInTicks >= keyTimes.back()) {
        interval.before = interval.after = keys.data() + (keyTimes.size() - 1) * channelNames.size();
    } else {
        size_t keyIndex = (size_t) (std::upper_bound(keyTimes.begin(), keyTimes.end(), timeInTicks) - keyTimes.begin()) - 1;
        interval.before = keys.data() + keyIndex * channelNames.size();
        interval.after = interval.before + channelNames.size();
        interval.factor = (timeInTicks - keyTimes[keyIndex]) / (keyTimes[keyIndex + 1] - keyTimes[keyIndex]);
        interval.interpolate = true;
    }
    return interval;
}
