//
// Created by engin on 12.12.2026.
//

#ifndef LIMONENGINE_MODELMETADATAENTRY_H
#define LIMONENGINE_MODELMETADATAENTRY_H

#include <cstdint>
#include <glm/glm.hpp>

namespace tinyxml2 {
    class XMLDocument;
    class XMLElement;
}

//one kind of data in a model's ModelMetadataFile. It knows its own XML, never the file, the lock or the other entries
class ModelMetadataEntry {
public:
    virtual ~ModelMetadataEntry() = default;

    virtual const char *getEntryName() const = 0;
    //an entry stored under another version is neither read nor kept
    virtual uint32_t getSchemaVersion() const = 0;
    //false: one variant serves every flip of the model
    virtual bool isPerFlip() const = 0;
    virtual void writeVariant(tinyxml2::XMLDocument &document, tinyxml2::XMLElement *variantNode) const = 0;
    //false when the variant can't be used, a stale hash or unreadable values. The entry is left to be rebuilt then
    virtual bool readVariant(const tinyxml2::XMLElement *variantNode) = 0;

protected:
    //%.9g round trips a float
    static void setFloatAttribute(tinyxml2::XMLElement *node, const char *name, float value);
    static void setVectorAttribute(tinyxml2::XMLElement *node, const char *name, const glm::vec3 &value);
    static bool readVectorAttribute(const tinyxml2::XMLElement *node, const char *name, glm::vec3 &value);
};

#endif //LIMONENGINE_MODELMETADATAENTRY_H
