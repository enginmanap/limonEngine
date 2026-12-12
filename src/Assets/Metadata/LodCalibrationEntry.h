//
// Created by engin on 12.12.2026.
//

#ifndef LIMONENGINE_LODCALIBRATIONENTRY_H
#define LIMONENGINE_LODCALIBRATIONENTRY_H

#include <string>
#include <vector>

#include "../Lod/LodLadder.h"
#include "ModelMetadataEntry.h"

//what the calibrator measured for each LOD step. Survives neither a calibrator version bump nor a geometry change,
//unlike LodOverridesEntry
class LodCalibrationEntry : public ModelMetadataEntry {
    std::string assetPath;//only to name the model in a warning
    uint64_t settingsHash;
    uint64_t geometryHash;
    std::vector<LodStep> steps;

    static void writePixels(tinyxml2::XMLElement *node, const std::string &prefix, const LodPixels &pixels);
    static void readPixels(const tinyxml2::XMLElement *node, const std::string &prefix, LodPixels &pixels);
    static void writeOutcome(tinyxml2::XMLElement *stepNode, const char *prefix, const LodStep::Outcome &outcome);
    static bool readOutcome(const tinyxml2::XMLElement *stepNode, const char *prefix, LodStep::Outcome &outcome);

public:
    LodCalibrationEntry(const std::string &assetPath, uint64_t settingsHash, uint64_t geometryHash)
            : assetPath(assetPath), settingsHash(settingsHash), geometryHash(geometryHash) {}

    //tells one version of a model from another by its counts and bounds, per mesh in order. Deliberately not an
    //exact comparison, see the definition
    static uint64_t hashGeometry(const std::vector<LodLadder::MeshGeometry> &meshes);

    const std::vector<LodStep> &getSteps() const {
        return steps;
    }

    void setSteps(const std::vector<LodStep> &newSteps) {
        steps = newSteps;
    }

    const char *getEntryName() const override {
        return "LodCalibration";
    }

    uint32_t getSchemaVersion() const override {
        return 13;
    }

    bool isPerFlip() const override {
        return true;//mirrored geometry measures differently
    }

    void writeVariant(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *variantNode) const override;
    bool readVariant(const tinyxml2::XMLElement *variantNode) override;

    friend class LodOverridesEntry;//the same step attributes
};

#endif //LIMONENGINE_LODCALIBRATIONENTRY_H
