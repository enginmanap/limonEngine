//
// Created by engin on 12.12.2026.
//

#ifndef LIMONENGINE_ANIMATIONSECTIONSENTRY_H
#define LIMONENGINE_ANIMATIONSECTIONSENTRY_H

#include <string>
#include <vector>

#include "ModelMetadataEntry.h"

//a named span of another clip, what an AnimationAssimpSection is built from
struct AnimationSection {
    std::string baseAnimationName;
    std::string animationName;
    float startTime;
    float endTime;

    AnimationSection(const std::string &sourceAnimationName, const std::string &animationName,
                     float startTime, float endTime) : baseAnimationName(
            sourceAnimationName), animationName(animationName), startTime(startTime), endTime(endTime) {}
    //cereal uses
    AnimationSection() : startTime(0), endTime(0){}
    template<class Archive>
    void serialize( Archive & ar ) {
        ar( baseAnimationName, animationName, startTime, endTime);
    }
};

//the sections a model defines on top of its clips, shared by every flip of it
class AnimationSectionsEntry : public ModelMetadataEntry {
    std::string assetPath;//only to name the model in a warning
    std::vector<AnimationSection> sections;

public:
    explicit AnimationSectionsEntry(const std::string &assetPath) : assetPath(assetPath) {}

    const std::vector<AnimationSection> &getSections() const {
        return sections;
    }

    void setSections(const std::vector<AnimationSection> &newSections) {
        sections = newSections;
    }

    const char *getEntryName() const override {
        return "AnimationSections";
    }

    uint32_t getSchemaVersion() const override {
        return 1;
    }

    bool isPerFlip() const override {
        return false;
    }

    void writeVariant(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *variantNode) const override;
    bool readVariant(const tinyxml2::XMLElement *variantNode) override;
};

#endif //LIMONENGINE_ANIMATIONSECTIONSENTRY_H
