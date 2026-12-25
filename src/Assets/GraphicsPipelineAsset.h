//
// Created by engin on 25.12.2026.
//

#ifndef LIMONENGINE_GRAPHICSPIPELINEASSET_H
#define LIMONENGINE_GRAPHICSPIPELINEASSET_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "Asset.h"
#include "limonAPI/LimonTypes.h"

class GraphicsPipelineLayout;

//a render pipeline file, every world running it draws with this layout. Building it again deletes the old one, so only
//between frames. A GraphicsPipeline made before that is outdated and can't render anymore
class GraphicsPipelineAsset : public Asset {
    struct UsedOption {
        std::shared_ptr<LimonTypes::GenericParameter> live;//Option::set writes this one
        LimonTypes::GenericParameter builtWith;
    };

    std::string fileContent;//an option change builds from this, the file may hold a save nobody activated
    GraphicsPipelineLayout* layout = nullptr;//null when the file can't be used
    std::vector<UsedOption> usedOptions;
    uint32_t buildNumber = 0;//a paused world compares it on resume
    std::vector<std::string> loadErrors;

    void loadCPUPart() override;
    void loadGPUPart() override;
    bool readFile(std::string &content, std::vector<std::string> &errors) const;
    //false with errors if the content can't be used, the current layout stays then
    bool build(const std::string &content, std::vector<std::string> &errors);

public:
    GraphicsPipelineAsset(AssetManager *assetManager, uint32_t assetID, const std::vector<std::string> &fileList);
    ~GraphicsPipelineAsset() override;

    //a file that can't be used is not a failed load, the world falls back to another pipeline
    const GraphicsPipelineLayout* getLayout() const {
        return layout;
    }

    const std::vector<std::string> &getLoadErrors() const {
        return loadErrors;
    }

    uint32_t getBuildNumber() const {
        return buildNumber;
    }

    //sizes and shader defines are read while building
    bool isBuiltWithCurrentOptions() const;

    //keeps the old layout if the new values don't build, and doesn't try them again
    void rebuildWithCurrentOptions();

    //the file changed. False with errors if it can't be used, nothing changes then
    bool reload(std::vector<std::string> &errors);
};


#endif //LIMONENGINE_GRAPHICSPIPELINEASSET_H
