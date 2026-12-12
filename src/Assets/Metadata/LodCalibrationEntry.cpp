//
// Created by engin on 12.12.2026.
//

#include "LodCalibrationEntry.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <tinyxml2.h>
#include "limonAPI/util/HashUtil.h"

//identity, not precision: a stale entry can not corrupt a mesh, targetError is relative so meshopt regenerates
//from whatever is there. It costs a level used at the wrong distance, and any real edit moves a count or the bounds
uint64_t LodCalibrationEntry::hashGeometry(const std::vector<LodLadder::MeshGeometry> &meshes) {
    std::string packed;
    char buffer[192];
    //order matters, so the meshes are printed in the order the model holds them
    for (size_t meshIndex = 0; meshIndex < meshes.size(); ++meshIndex) {
        const LodLadder::MeshGeometry &mesh = meshes[meshIndex];
        //%.9g round trips a float, so two different bounds never print the same
        snprintf(buffer, sizeof(buffer), "%zu,%zu,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g;", mesh.indexCount / 3,
                 mesh.vertices == nullptr ? (size_t) 0 : mesh.vertices->size(),
                 mesh.aabbMin.x, mesh.aabbMin.y, mesh.aabbMin.z, mesh.aabbMax.x, mesh.aabbMax.y, mesh.aabbMax.z);
        packed += buffer;
    }
    return hash(packed);
}

//one attribute per kind, prefixed, so a limit and its measurement read side by side in the file
void LodCalibrationEntry::writePixels(tinyxml2::XMLElement *node, const std::string &prefix, const LodPixels &pixels) {
    setFloatAttribute(node, (prefix + "Surface").c_str(), pixels.surface);
    setFloatAttribute(node, (prefix + "Outline").c_str(), pixels.outline);
    setFloatAttribute(node, (prefix + "Holes").c_str(), pixels.holes);
    setFloatAttribute(node, (prefix + "Filled").c_str(), pixels.filled);
    setFloatAttribute(node, (prefix + "Texture").c_str(), pixels.texture);
    setFloatAttribute(node, (prefix + "Normal").c_str(), pixels.normal);
}

void LodCalibrationEntry::readPixels(const tinyxml2::XMLElement *node, const std::string &prefix, LodPixels &pixels) {
    pixels.surface = node->FloatAttribute((prefix + "Surface").c_str());
    pixels.outline = node->FloatAttribute((prefix + "Outline").c_str());
    pixels.holes = node->FloatAttribute((prefix + "Holes").c_str());
    pixels.filled = node->FloatAttribute((prefix + "Filled").c_str());
    pixels.texture = node->FloatAttribute((prefix + "Texture").c_str());
    pixels.normal = node->FloatAttribute((prefix + "Normal").c_str());
}

//%.9g everywhere, because a rounded error would regenerate a different index buffer than the one measured
void LodCalibrationEntry::writeOutcome(tinyxml2::XMLElement *stepNode, const char *prefix, const LodStep::Outcome &outcome) {
    std::string base(prefix);
    stepNode->SetAttribute((base + "Built").c_str(), outcome.built);
    stepNode->SetAttribute((base + "Skip").c_str(), (uint32_t) outcome.skipReason);
    setFloatAttribute(stepNode, (base + "TargetError").c_str(), outcome.targetError);
    stepNode->SetAttribute((base + "Triangles").c_str(), outcome.triangleCount);
    setFloatAttribute(stepNode, (base + "Achieved").c_str(), outcome.achievedRatio);
    writePixels(stepNode, base + "Measured", outcome.measured);
    stepNode->SetAttribute((base + "Clipped").c_str(), outcome.clipped);
    stepNode->SetAttribute((base + "StoppedBy").c_str(), (uint32_t) outcome.stoppedBy);
    stepNode->SetAttribute((base + "MeshRefusals").c_str(), outcome.meshRefusals);
    stepNode->SetAttribute((base + "FilledByMesh").c_str(), outcome.filledByMesh);
    std::string meshErrors;
    for (size_t meshIndex = 0; meshIndex < outcome.meshTargetErrors.size(); ++meshIndex) {
        char numberBuffer[64];
        snprintf(numberBuffer, sizeof(numberBuffer), "%.9g", outcome.meshTargetErrors[meshIndex]);
        meshErrors += (meshIndex == 0 ? "" : " ") + std::string(numberBuffer);
    }
    stepNode->SetAttribute((base + "MeshErrors").c_str(), meshErrors.c_str());
}

bool LodCalibrationEntry::readOutcome(const tinyxml2::XMLElement *stepNode, const char *prefix, LodStep::Outcome &outcome) {
    std::string base(prefix);
    outcome.built = stepNode->BoolAttribute((base + "Built").c_str());
    outcome.skipReason = (LodSkipReason) stepNode->UnsignedAttribute((base + "Skip").c_str());
    outcome.targetError = stepNode->FloatAttribute((base + "TargetError").c_str());
    outcome.triangleCount = stepNode->UnsignedAttribute((base + "Triangles").c_str());
    outcome.achievedRatio = stepNode->FloatAttribute((base + "Achieved").c_str());
    readPixels(stepNode, base + "Measured", outcome.measured);
    outcome.clipped = stepNode->BoolAttribute((base + "Clipped").c_str());
    outcome.stoppedBy = (LodLimitKind) stepNode->UnsignedAttribute((base + "StoppedBy").c_str());
    outcome.meshRefusals = stepNode->UnsignedAttribute((base + "MeshRefusals").c_str());
    outcome.filledByMesh = stepNode->IntAttribute((base + "FilledByMesh").c_str(), -1);
    outcome.meshTargetErrors.clear();
    const char *meshErrors = stepNode->Attribute((base + "MeshErrors").c_str());
    while (meshErrors != nullptr && *meshErrors != '\0') {
        char *end = nullptr;
        float meshError = std::strtof(meshErrors, &end);
        if (end == meshErrors) {
            return false;//a list cut short would hand the meshes after it the largest error
        }
        outcome.meshTargetErrors.push_back(meshError);
        meshErrors = end;
    }
    //the mesh index is assigned fresh on every build, since which steps are built decides it
    outcome.meshLodIndex = 0;
    return true;
}

void LodCalibrationEntry::writeVariant(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *variantNode) const {
    variantNode->SetAttribute("settingsHash", settingsHash);
    variantNode->SetAttribute("geometryHash", geometryHash);
    for (size_t stepIndex = 0; stepIndex < steps.size(); ++stepIndex) {
        tinyxml2::XMLElement *stepNode = document.NewElement("Step");
        stepNode->SetAttribute("index", (uint32_t) (stepIndex + 1));
        setFloatAttribute(stepNode, "presence", steps[stepIndex].presence);
        writePixels(stepNode, "limit", steps[stepIndex].limits);
        setFloatAttribute(stepNode, "triangleTarget", steps[stepIndex].triangleTarget);
        setFloatAttribute(stepNode, "requestedRatio", steps[stepIndex].requestedRatio);
        stepNode->SetAttribute("userSet", steps[stepIndex].userSet);
        writeOutcome(stepNode, "structure", steps[stepIndex].structure);
        writeOutcome(stepNode, "welded", steps[stepIndex].welded);
        variantNode->InsertEndChild(stepNode);
    }
}

bool LodCalibrationEntry::readVariant(const tinyxml2::XMLElement *variantNode) {
    if (variantNode->Unsigned64Attribute("geometryHash") != geometryHash) {
        return false;//the model itself changed, nothing measured against the old one describes it
    }
    if (variantNode->Unsigned64Attribute("settingsHash") != settingsHash) {
        return false;//a different scorer, search or reference produced these, so they are not ours to reuse
    }
    steps.clear();
    for (const tinyxml2::XMLElement *stepNode = variantNode->FirstChildElement("Step");
         stepNode != nullptr; stepNode = stepNode->NextSiblingElement("Step")) {
        LodStep step;
        step.presence = stepNode->FloatAttribute("presence");
        readPixels(stepNode, "limit", step.limits);
        step.triangleTarget = stepNode->FloatAttribute("triangleTarget");
        step.requestedRatio = stepNode->FloatAttribute("requestedRatio");
        step.userSet = stepNode->BoolAttribute("userSet");
        if (!readOutcome(stepNode, "structure", step.structure) || !readOutcome(stepNode, "welded", step.welded)) {
            std::cerr << "LOD metadata of " << assetPath << " has unreadable mesh errors, recalibrating" << std::endl;
            steps.clear();
            return false;
        }
        steps.push_back(step);
    }
    return !steps.empty();
}
