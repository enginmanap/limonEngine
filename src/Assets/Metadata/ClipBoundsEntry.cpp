//
// Created by engin on 12.12.2026.
//

#include "ClipBoundsEntry.h"

#include <tinyxml2.h>

void ClipBounds::growByPoseBox(const glm::mat4 &compoundToWorld, const glm::vec3 &scale, float hullMargin, glm::vec3 &boxMin, glm::vec3 &boxMax) const {
    const glm::vec3 localCenter = scale * (aabbMin + aabbMax) * 0.5f;
    //bullet pads each hull twice by its margin along every axis of the hull's rotation, in this frame, before the model turns it
    const glm::vec3 localHalfExtents = glm::abs(scale * (aabbMax - aabbMin) * 0.5f) + glm::vec3(2.0f * 1.7320508f * hullMargin);
    const glm::mat3 rotation(compoundToWorld);
    const glm::mat3 absoluteRotation(glm::abs(rotation[0]), glm::abs(rotation[1]), glm::abs(rotation[2]));
    const glm::vec3 worldCenter = glm::vec3(compoundToWorld * glm::vec4(localCenter, 1.0f));
    const glm::vec3 worldHalfExtents = absoluteRotation * localHalfExtents;
    boxMin = glm::min(boxMin, worldCenter - worldHalfExtents);
    boxMax = glm::max(boxMax, worldCenter + worldHalfExtents);
}

bool ClipBounds::growByBoneRange(int32_t boneID, const glm::mat4 &boneSpaceToWorld, glm::vec3 &boxMin, glm::vec3 &boxMax) const {
    if (boneID < 0 || (size_t) boneID >= boneMin.size()) {
        return false;
    }
    const glm::vec3 &rangeMin = boneMin[boneID];
    const glm::vec3 &rangeMax = boneMax[boneID];
    for (int corner = 0; corner < 8; ++corner) {
        const glm::vec3 point((corner & 1) ? rangeMax.x : rangeMin.x, (corner & 2) ? rangeMax.y : rangeMin.y, (corner & 4) ? rangeMax.z : rangeMin.z);
        const glm::vec3 worldPoint = glm::vec3(boneSpaceToWorld * glm::vec4(point, 1.0f));
        boxMin = glm::min(boxMin, worldPoint);
        boxMax = glm::max(boxMax, worldPoint);
    }
    return true;
}

void ClipBoundsEntry::writeVariant(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *variantNode) const {
    variantNode->SetAttribute("inputsHash", inputsHash);
    for (const std::pair<uint64_t, const ClipBounds *> &clip : boundsToWrite) {
        tinyxml2::XMLElement *clipNode = document.NewElement("Clip");
        clipNode->SetAttribute("keysHash", clip.first);
        setVectorAttribute(clipNode, "min", clip.second->aabbMin);
        setVectorAttribute(clipNode, "max", clip.second->aabbMax);
        for (size_t boneID = 0; boneID < clip.second->boneMin.size(); ++boneID) {
            tinyxml2::XMLElement *boneNode = document.NewElement("Bone");
            setVectorAttribute(boneNode, "min", clip.second->boneMin[boneID]);
            setVectorAttribute(boneNode, "max", clip.second->boneMax[boneID]);
            clipNode->InsertEndChild(boneNode);
        }
        variantNode->InsertEndChild(clipNode);
    }
}

bool ClipBoundsEntry::readVariant(const tinyxml2::XMLElement *variantNode) {
    readBoundsByKeysHash.clear();
    if (variantNode->Unsigned64Attribute("inputsHash") != inputsHash) {
        return false;
    }
    for (const tinyxml2::XMLElement *clipNode = variantNode->FirstChildElement("Clip");
         clipNode != nullptr; clipNode = clipNode->NextSiblingElement("Clip")) {
        ClipBounds bounds;
        bool readable = readVectorAttribute(clipNode, "min", bounds.aabbMin) && readVectorAttribute(clipNode, "max", bounds.aabbMax);
        for (const tinyxml2::XMLElement *boneNode = clipNode->FirstChildElement("Bone");
             readable && boneNode != nullptr; boneNode = boneNode->NextSiblingElement("Bone")) {
            glm::vec3 boneMin, boneMax;
            readable = readVectorAttribute(boneNode, "min", boneMin) && readVectorAttribute(boneNode, "max", boneMax);
            bounds.boneMin.push_back(boneMin);
            bounds.boneMax.push_back(boneMax);
        }
        if (readable) {//an unreadable clip is baked again, a partly read one would be a bound that is too small
            readBoundsByKeysHash[clipNode->Unsigned64Attribute("keysHash")] = bounds;
        }
    }
    return true;
}
