//
// Created by engin on 25.12.2026.
//

#include "GraphicsPipelineAsset.h"
#include <cstring>
#include <unordered_map>
#include "AssetManager.h"
#include "../Graphics/GraphicsPipelineLayout.h"
#include "../LimonFileSystem.h"

GraphicsPipelineAsset::GraphicsPipelineAsset(AssetManager *assetManager, uint32_t assetID, const std::vector<std::string> &fileList) :
        Asset(assetManager, assetID, fileList) {
    if (fileList.size() != 1) {
        std::cerr << "Render pipeline load failed because it needs exactly one file, it got " << fileList.size() << "." << std::endl;
        exit(-1);
    }
}

GraphicsPipelineAsset::~GraphicsPipelineAsset() {
    delete layout;
}

bool GraphicsPipelineAsset::readFile(std::string &content, std::vector<std::string> &errors) const {
    if (LimonFileSystem::readFile(fileList[0], content)) {
        return true;
    }
    errors.emplace_back(fileList[0] + ": Render pipeline file can't be read.");
    std::cerr << errors.back() << std::endl;
    return false;
}

void GraphicsPipelineAsset::loadCPUPart() {
    readFile(fileContent, loadErrors);
}

void GraphicsPipelineAsset::loadGPUPart() {
    if (loadErrors.empty()) {
        build(fileContent, loadErrors);
    }
}

bool GraphicsPipelineAsset::build(const std::string &content, std::vector<std::string> &errors) {
    GraphicsInterface* graphicsWrapper = assetManager->getGraphicsWrapper();
    OptionsUtil::Options* options = graphicsWrapper->getOptions();
    GraphicsPipelineLayout* newLayout = GraphicsPipelineLayout::deserialize(fileList[0], content, graphicsWrapper, assetManager, options, errors);
    if (newLayout == nullptr) {
        return false;
    }
    delete layout;
    layout = newLayout;
    fileContent = content;
    ++buildNumber;
    usedOptions.clear();
    const std::unordered_map<std::string, std::shared_ptr<LimonTypes::GenericParameter>> allOptions = options->getAllOptions();
    for (const std::string &optionName : layout->collectUsedOptionNames()) {
        std::unordered_map<std::string, std::shared_ptr<LimonTypes::GenericParameter>>::const_iterator option = allOptions.find(optionName);
        if (option != allOptions.end() && option->second != nullptr) {//a shader can ask for one nobody defined
            usedOptions.push_back(UsedOption{option->second, *option->second});
        }
    }
    return true;
}

bool GraphicsPipelineAsset::isBuiltWithCurrentOptions() const {
    for (const UsedOption &usedOption : usedOptions) {
        const LimonTypes::GenericParameter &live = *usedOption.live;
        const LimonTypes::GenericParameter &builtWith = usedOption.builtWith;
        if (live.valueType != builtWith.valueType || live.isSet != builtWith.isSet ||
            std::memcmp(&live.value, &builtWith.value, sizeof(live.value)) != 0) {
            return false;
        }
    }
    return true;
}

void GraphicsPipelineAsset::rebuildWithCurrentOptions() {
    std::vector<std::string> errors;//already printed
    if (build(fileContent, errors)) {
        return;
    }
    std::cerr << fileList[0] << " can't be built with the changed options, the last working build stays." << std::endl;
    for (UsedOption &usedOption : usedOptions) {
        usedOption.builtWith = *usedOption.live;//or every check would try the same values again
    }
}

bool GraphicsPipelineAsset::reload(std::vector<std::string> &errors) {
    std::string content;
    return readFile(content, errors) && build(content, errors);
}
