//
// Created by engin on 12.12.2026.
//

#ifndef LIMONENGINE_CLIPBOUNDSENTRY_H
#define LIMONENGINE_CLIPBOUNDSENTRY_H

#include <unordered_map>
#include <utility>
#include <vector>
#ifdef CEREAL_SUPPORT
#include <cereal/types/vector.hpp>
#include "../../Utils/GLMCerealConverters.hpp"
#endif

#include "ModelMetadataEntry.h"

//every pose of one clip fits in these, at model scale 1 and before centerOffset. The box is hull geometry only:
//bullet's margin is absolute, the reader adds it after scaling. Bone ranges are the origin of the bone's own frame
struct ClipBounds {
    glm::vec3 aabbMin = glm::vec3(0.0f);
    glm::vec3 aabbMax = glm::vec3(0.0f);
    std::vector<glm::vec3> boneMin;//per bone ID
    std::vector<glm::vec3> boneMax;

    //compoundToWorld is rigid, the compound's scale comes separately like bullet keeps it
    void growByPoseBox(const glm::mat4 &compoundToWorld, const glm::vec3 &scale, float hullMargin, glm::vec3 &boxMin, glm::vec3 &boxMax) const;
    //false for a bone the clip has no range for
    bool growByBoneRange(int32_t boneID, const glm::mat4 &boneSpaceToWorld, glm::vec3 &boxMin, glm::vec3 &boxMax) const;

#ifdef CEREAL_SUPPORT
    template<class Archive>
    void serialize(Archive &ar) {
        ar(aabbMin, aabbMax, boneMin, boneMax);
    }
#endif
};

//the bounds of every clip of a source model, keyed by the clip's keys summary
class ClipBoundsEntry : public ModelMetadataEntry {
    uint64_t inputsHash;
    std::unordered_map<uint64_t, ClipBounds> readBoundsByKeysHash;
    std::vector<std::pair<uint64_t, const ClipBounds *>> boundsToWrite;

public:
    //everything the bounds depend on but the clips themselves: skeleton and hulls
    explicit ClipBoundsEntry(uint64_t inputsHash) : inputsHash(inputsHash) {}

    const std::unordered_map<uint64_t, ClipBounds> &getReadBounds() const {
        return readBoundsByKeysHash;
    }

    //pointed to, not copied, they have to outlive the write
    void setBoundsToWrite(const std::vector<std::pair<uint64_t, const ClipBounds *>> &bounds) {
        boundsToWrite = bounds;
    }

    const char *getEntryName() const override {
        return "ClipBounds";
    }

    uint32_t getSchemaVersion() const override {
        return 1;
    }

    bool isPerFlip() const override {
        return true;//the mirror is in the vertices, so the hulls differ
    }

    void writeVariant(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *variantNode) const override;
    bool readVariant(const tinyxml2::XMLElement *variantNode) override;
};

#endif //LIMONENGINE_CLIPBOUNDSENTRY_H
