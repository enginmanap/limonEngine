//
// Created by engin on 11.12.2026.
//

#include "ModelMetadataFile.h"

#include <iostream>
#include <tinyxml2.h>
#include <SDL3/SDL_filesystem.h>
#include "../../LimonFileSystem.h"

std::mutex ModelMetadataFile::writeMutex;

std::string ModelMetadataFile::pathOf(const std::string &assetPath) {
    return assetPath + ".limon";
}

const std::string &ModelMetadataFile::variantKeyOf(const ModelMetadataEntry &entry, const std::string &flipAxes) {
    static const std::string sharedByEveryFlip;
    return entry.isPerFlip() ? flipAxes : sharedByEveryFlip;
}

bool ModelMetadataFile::read(const std::string &assetPath, const std::string &flipAxes, ModelMetadataEntry &entry) {
    tinyxml2::XMLDocument document;
    if (LimonFileSystem::loadXML(pathOf(assetPath), document) != tinyxml2::XML_SUCCESS) {
        return false;//no metadata yet, which is the normal first load
    }
    const tinyxml2::XMLElement *rootNode = document.FirstChildElement("ModelCustomizations");
    if (rootNode == nullptr) {
        return false;
    }
    const tinyxml2::XMLElement *entryNode = rootNode->FirstChildElement(entry.getEntryName());
    //a block written against another layout would be read field by field into zeros. Discarding it is the only safe reading
    if (entryNode == nullptr || entryNode->UnsignedAttribute("schemaVersion") != entry.getSchemaVersion()) {
        return false;
    }
    const std::string &variantKey = variantKeyOf(entry, flipAxes);
    for (const tinyxml2::XMLElement *variantNode = entryNode->FirstChildElement("Variant");
         variantNode != nullptr; variantNode = variantNode->NextSiblingElement("Variant")) {
        if (variantFlipOf(variantNode) == variantKey) {
            return entry.readVariant(variantNode);
        }
    }
    return false;
}

bool ModelMetadataFile::write(const std::string &assetPath, const std::string &flipAxes, const ModelMetadataEntry &entry) {
    const std::lock_guard<std::mutex> lock(writeMutex);
    const std::string path = pathOf(assetPath);
    tinyxml2::XMLDocument document;
    tinyxml2::XMLElement *rootNode = openForMerge(path, document);
    tinyxml2::XMLElement *entryNode = rootNode->FirstChildElement(entry.getEntryName());
    if (entryNode != nullptr && entryNode->UnsignedAttribute("schemaVersion") != entry.getSchemaVersion()) {
        //everything in there was written against another layout, keeping parts of it would mix two definitions
        rootNode->DeleteChild(entryNode);
        entryNode = nullptr;
    }
    if (entryNode == nullptr) {
        entryNode = document.NewElement(entry.getEntryName());
        entryNode->SetAttribute("schemaVersion", entry.getSchemaVersion());
        rootNode->InsertEndChild(entryNode);
    }
    const std::string &variantKey = variantKeyOf(entry, flipAxes);
    dropVariant(entryNode, variantKey);
    tinyxml2::XMLElement *variantNode = document.NewElement("Variant");
    variantNode->SetAttribute("flip", variantKey.c_str());
    entryNode->InsertEndChild(variantNode);
    entry.writeVariant(document, variantNode);
    return saveOverExisting(document, path);
}

//re-read rather than write from memory, so an entry written meanwhile by the other flip variant survives
tinyxml2::XMLElement *ModelMetadataFile::openForMerge(const std::string &path, tinyxml2::XMLDocument &document) {
    tinyxml2::XMLElement *rootNode = nullptr;
    if (LimonFileSystem::loadXML(path, document) == tinyxml2::XML_SUCCESS) {
        rootNode = document.FirstChildElement("ModelCustomizations");
    }
    if (rootNode == nullptr) {
        document.Clear();
        rootNode = document.NewElement("ModelCustomizations");
        document.InsertFirstChild(rootNode);
    }
    return rootNode;
}

bool ModelMetadataFile::saveOverExisting(tinyxml2::XMLDocument &document, const std::string &path) {
    std::string temporaryPath = path + ".tmp";
    if (document.SaveFile(temporaryPath.c_str()) != tinyxml2::XML_SUCCESS) {
        std::cerr << "Could not write model metadata " << temporaryPath << std::endl;
        return false;
    }
    //SDL replaces the target in one step, so a reader never sees the file missing or half written. Doing it
    //with remove then rename left exactly that window, and the two flip variants of one model share this path
    if (!SDL_RenamePath(temporaryPath.c_str(), path.c_str())) {
        std::cerr << "Could not replace model metadata " << path << std::endl;
        return false;
    }
    return true;
}

std::string ModelMetadataFile::variantFlipOf(const tinyxml2::XMLElement *variantNode) {
    const char *flipAttribute = variantNode->Attribute("flip");
    return flipAttribute == nullptr ? "" : flipAttribute;
}

void ModelMetadataFile::dropVariant(tinyxml2::XMLElement *entryNode, const std::string &flipAxes) {
    for (tinyxml2::XMLElement *variantNode = entryNode->FirstChildElement("Variant");
         variantNode != nullptr; variantNode = variantNode->NextSiblingElement("Variant")) {
        if (variantFlipOf(variantNode) == flipAxes) {
            entryNode->DeleteChild(variantNode);
            return;
        }
    }
}
