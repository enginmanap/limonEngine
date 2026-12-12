//
// Created by engin on 12.12.2026.
//

#include "AnimationSectionsEntry.h"

#include <iostream>
#include <tinyxml2.h>

void AnimationSectionsEntry::writeVariant(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *variantNode) const {
    for (const AnimationSection &section : sections) {
        tinyxml2::XMLElement *sectionNode = document.NewElement("Section");
        sectionNode->SetAttribute("baseName", section.baseAnimationName.c_str());
        sectionNode->SetAttribute("name", section.animationName.c_str());
        setFloatAttribute(sectionNode, "startTime", section.startTime);
        setFloatAttribute(sectionNode, "endTime", section.endTime);
        variantNode->InsertEndChild(sectionNode);
    }
}

bool AnimationSectionsEntry::readVariant(const tinyxml2::XMLElement *variantNode) {
    sections.clear();
    for (const tinyxml2::XMLElement *sectionNode = variantNode->FirstChildElement("Section");
         sectionNode != nullptr; sectionNode = sectionNode->NextSiblingElement("Section")) {
        const char *baseName = sectionNode->Attribute("baseName");
        const char *name = sectionNode->Attribute("name");
        if (baseName == nullptr || name == nullptr || sectionNode->Attribute("startTime") == nullptr ||
            sectionNode->Attribute("endTime") == nullptr) {
            std::cerr << "An animation section of " << assetPath << " is missing a name or a time, skipping it" << std::endl;
            continue;
        }
        sections.emplace_back(baseName, name, sectionNode->FloatAttribute("startTime"), sectionNode->FloatAttribute("endTime"));
    }
    return true;
}
