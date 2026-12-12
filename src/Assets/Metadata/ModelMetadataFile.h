//
// Created by engin on 11.12.2026.
//

#ifndef LIMONENGINE_MODELMETADATAFILE_H
#define LIMONENGINE_MODELMETADATAFILE_H

#include <mutex>
#include <string>

#include "ModelMetadataEntry.h"

//<asset path>.limon beside a source model, an element per entry and a variant per flip in each. The two flip
//variants of one model load in parallel, so a write re-reads the file and merges into it, never writes from memory
class ModelMetadataFile {
public:
    //flipAxes is empty for the unflipped asset, and ignored for an entry that is not per flip
    static bool read(const std::string &assetPath, const std::string &flipAxes, ModelMetadataEntry &entry);

    //replaces this flip's variant of the entry, every other entry and flip is kept
    static bool write(const std::string &assetPath, const std::string &flipAxes, const ModelMetadataEntry &entry);

private:
    static std::mutex writeMutex;

    static std::string pathOf(const std::string &assetPath);
    static const std::string &variantKeyOf(const ModelMetadataEntry &entry, const std::string &flipAxes);
    static tinyxml2::XMLElement *openForMerge(const std::string &path, tinyxml2::XMLDocument &document);
    static bool saveOverExisting(tinyxml2::XMLDocument &document, const std::string &path);
    static std::string variantFlipOf(const tinyxml2::XMLElement *variantNode);
    static void dropVariant(tinyxml2::XMLElement *entryNode, const std::string &flipAxes);
};

#endif //LIMONENGINE_MODELMETADATAFILE_H
