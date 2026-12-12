//
// Created by engin on 12.12.2026.
//

#include "ClipBoundsEntry.h"

#include <tinyxml2.h>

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
