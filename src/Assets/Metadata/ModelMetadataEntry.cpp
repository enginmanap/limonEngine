//
// Created by engin on 12.12.2026.
//

#include "ModelMetadataEntry.h"

#include <cstdio>
#include <tinyxml2.h>

void ModelMetadataEntry::setFloatAttribute(tinyxml2::XMLElement *node, const char *name, float value) {
    char buffer[64];
    snprintf(buffer, sizeof(buffer), "%.9g", value);
    node->SetAttribute(name, buffer);
}

void ModelMetadataEntry::setVectorAttribute(tinyxml2::XMLElement *node, const char *name, const glm::vec3 &value) {
    char buffer[96];
    snprintf(buffer, sizeof(buffer), "%.9g %.9g %.9g", value.x, value.y, value.z);
    node->SetAttribute(name, buffer);
}

bool ModelMetadataEntry::readVectorAttribute(const tinyxml2::XMLElement *node, const char *name, glm::vec3 &value) {
    const char *text = node->Attribute(name);
    return text != nullptr && std::sscanf(text, "%f %f %f", &value.x, &value.y, &value.z) == 3;
}
