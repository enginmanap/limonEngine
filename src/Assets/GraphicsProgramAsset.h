//
// Created by engin on 10.10.2020.
//

#ifndef LIMONENGINE_GRAPHICSPROGRAMASSET_H
#define LIMONENGINE_GRAPHICSPROGRAMASSET_H


#include <iostream>
#include <set>
#include <string>
#include <vector>
#include "Asset.h"

//what depends only on the shader files. Uniform locations depend on the option values too, each GraphicsProgram reads its own
class GraphicsProgramAsset : public Asset {
    std::string vertexShader;
    std::string geometryShader;
    std::string fragmentShader;
    std::string programName;
    //imports resolved, #define_option lines kept. Read once, an edit on disk is seen when the asset is loaded again
    std::string vertexShaderSource;
    std::string geometryShaderSource;
    std::string fragmentShaderSource;
    std::set<std::string> definedOptionNames;
    void loadCPUPart() override;
    void loadGPUPart() override {} //compiling needs the option values, each GraphicsProgram does it
public:
    GraphicsProgramAsset(AssetManager *assetManager, uint32_t assetID, const std::vector<std::string> &fileList);

    const std::string &getVertexShaderSource() const {
        return vertexShaderSource;
    }

    //"" when the program has no geometry shader
    const std::string &getGeometryShaderSource() const {
        return geometryShaderSource;
    }

    const std::string &getFragmentShaderSource() const {
        return fragmentShaderSource;
    }

    //a program built from these sources reads these options, whatever their values
    const std::set<std::string> &getDefinedOptionNames() const {
        return definedOptionNames;
    }

    const std::string &getVertexShaderFile() const {
        return vertexShader;
    }

    const std::string &getGeometryShaderFile() const {
        return geometryShader;
    }

    const std::string &getFragmentShaderFile() const {
        return fragmentShader;
    }

    const std::string &getProgramName() const {
        return programName;
    }
};


#endif //LIMONENGINE_GRAPHICSPROGRAMASSET_H
