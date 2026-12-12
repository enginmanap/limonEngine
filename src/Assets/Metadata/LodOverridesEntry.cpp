//
// Created by engin on 12.12.2026.
//

#include "LodOverridesEntry.h"

#include <iostream>
#include <tinyxml2.h>
#include "LodCalibrationEntry.h"

void LodOverridesEntry::writeVariant(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *variantNode) const {
    setFloatAttribute(variantNode, "switchDistanceFactor", switchDistanceFactor);
    for (size_t stepIndex = 0; stepIndex < steps.size(); ++stepIndex) {
        tinyxml2::XMLElement *stepNode = document.NewElement("Step");
        stepNode->SetAttribute("index", (uint32_t) (stepIndex + 1));
        setFloatAttribute(stepNode, "presence", steps[stepIndex].presence);
        LodCalibrationEntry::writePixels(stepNode, "limit", steps[stepIndex].limits);
        setFloatAttribute(stepNode, "triangleTarget", steps[stepIndex].triangleTarget);
        stepNode->SetAttribute("userSet", steps[stepIndex].userSet);
        setFloatAttribute(stepNode, "requestedRatio", steps[stepIndex].requestedRatio);
        variantNode->InsertEndChild(stepNode);
    }
}

bool LodOverridesEntry::readVariant(const tinyxml2::XMLElement *variantNode) {
    switchDistanceFactor = variantNode->FloatAttribute("switchDistanceFactor", 1.0f);
    if (switchDistanceFactor <= 0.0f) {
        std::cerr << "LOD switch distance factor for " << assetPath << " is not positive, using 1" << std::endl;
        switchDistanceFactor = 1.0f;
    }
    steps.clear();
    for (const tinyxml2::XMLElement *stepNode = variantNode->FirstChildElement("Step");
         stepNode != nullptr; stepNode = stepNode->NextSiblingElement("Step")) {
        LodStep step;
        step.presence = stepNode->FloatAttribute("presence");
        LodCalibrationEntry::readPixels(stepNode, "limit", step.limits);
        step.triangleTarget = stepNode->FloatAttribute("triangleTarget");
        step.userSet = stepNode->BoolAttribute("userSet");
        step.requestedRatio = stepNode->FloatAttribute("requestedRatio");
        if (step.presence <= 0.0f) {
            //a level with no presence is never used, so the record is broken rather than strict. Dropping the
            //whole list would hand the model back to the project behind the developer's back
            std::cerr << "LOD override step " << steps.size() + 1 << " for " << assetPath
                      << " has no usable presence, skipping that step" << std::endl;
            continue;
        }
        if (step.userSet && (step.requestedRatio <= 0.0f || step.requestedRatio >= 1.0f)) {
            //a share outside zero to one can never be built, so it is a broken record rather than a strict one. The
            //step keeps its distance and limits, only the share is dropped
            std::cerr << "LOD override step " << steps.size() + 1 << " for " << assetPath
                      << " has no usable triangle share, ignoring it" << std::endl;
            step.userSet = false;
            step.requestedRatio = 0.0f;
        }
        steps.push_back(step);
    }
    return true;
}
