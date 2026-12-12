//
// Created by engin on 12.12.2026.
//

#ifndef LIMONENGINE_LODOVERRIDESENTRY_H
#define LIMONENGINE_LODOVERRIDESENTRY_H

#include <string>
#include <vector>

#include "../Lod/LodLadder.h"
#include "ModelMetadataEntry.h"

//the LOD steps a model owns: presence, limits and any typed share per step, and its switch distance factor
class LodOverridesEntry : public ModelMetadataEntry {
    std::string assetPath;//only to name the model in a warning
    std::vector<LodStep> steps;
    float switchDistanceFactor = 1.0f;

public:
    explicit LodOverridesEntry(const std::string &assetPath) : assetPath(assetPath) {}

    //an empty list removes the overrides, which is how the editor goes back to the project defaults
    const std::vector<LodStep> &getSteps() const {
        return steps;
    }

    void setSteps(const std::vector<LodStep> &newSteps) {
        steps = newSteps;
    }

    //read even when no step is
    float getSwitchDistanceFactor() const {
        return switchDistanceFactor;
    }

    void setSwitchDistanceFactor(float newSwitchDistanceFactor) {
        switchDistanceFactor = newSwitchDistanceFactor;
    }

    const char *getEntryName() const override {
        return "LodOverrides";
    }

    uint32_t getSchemaVersion() const override {
        return 13;
    }

    bool isPerFlip() const override {
        return true;
    }

    void writeVariant(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *variantNode) const override;
    bool readVariant(const tinyxml2::XMLElement *variantNode) override;
};

#endif //LIMONENGINE_LODOVERRIDESENTRY_H
