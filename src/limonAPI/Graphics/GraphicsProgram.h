//
// Created by Engin Manap on 2.03.2016.
//

#ifndef LIMONENGINE_GRAPHICSPROGRAM_H
#define LIMONENGINE_GRAPHICSPROGRAM_H

#include <string>
#include <iostream>
#include <vector>
#include <unordered_map>
#include <memory>
#include <set>
#include <Assets/GraphicsProgramAsset.h>
#include "limonAPI/Graphics/GraphicsInterface.h"
#include "limonAPI/Graphics/Uniform.h"

class GraphicsProgramLoader;

class GraphicsProgram {
    friend class GraphicsProgramLoader;
    AssetManager* assetManager;
    GraphicsInterface* graphicsWrapper;
    std::shared_ptr<GraphicsProgramAsset> graphicsProgramAsset;
    //read from this program after it links, another program from the same files may be built with other option values
    std::unordered_map<std::string, std::shared_ptr<Uniform>> uniformMap;
    std::unordered_map<std::string, uint32_t> attributesMap;
    std::unordered_map<std::string, std::pair<Uniform::VariableTypes, GraphicsInterface::FrameBufferAttachPoints>> outputMap;
    std::unordered_map<std::shared_ptr<Uniform>, std::string> presetUniformValues;
    std::unordered_map<std::string, int32_t> textureUnits;//filled by GraphicsPipeline::assignTextureUnits, for samplers the render method binds itself
    bool materialRequired;
    bool modelBoneTransformUsed;
    bool shadowDirectionalUsed;
    bool shadowPointUsed;
    uint32_t programID;
    std::string vertexShaderContent, geometryShaderContent, fragmentShaderContent;

    void applyOptionsToSources();
    void setMaterialRequired();
    //detects, from the reflected uniform map, whether this program reads the model/bone transform textures or shadow maps
    void detectReservedTextureUnitUsage();

public:
    GraphicsProgram(AssetManager* assetManager, const std::string& vertexShader, const std::string& fragmentShader);
    GraphicsProgram(AssetManager* assetManager, const std::string& vertexShader, const std::string& geometryShader, const std::string& fragmentShader);

    uint32_t getAttributeLocation(const std::string& attributeName) {
        std::unordered_map<std::string, uint32_t>::const_iterator attributeIt = attributesMap.find(attributeName);
        if(attributeIt != attributesMap.end()) {
            return attributeIt->second;
        }
        return 0;
    }

    ~GraphicsProgram();

    uint32_t getID() const { return programID; }

    const std::unordered_map<std::string, std::shared_ptr<Uniform>> &getUniformMap() const {
        return uniformMap;
    }

    const std::unordered_map<std::string, std::pair<Uniform::VariableTypes, GraphicsInterface::FrameBufferAttachPoints>> &getOutputMap() const {
        return outputMap;
    }

    bool setUniform(const std::string &uniformName, const glm::mat4 &matrix) {
        std::unordered_map<std::string, std::shared_ptr<Uniform>>::const_iterator uniformIt = uniformMap.find(uniformName);
        if(uniformIt != uniformMap.end() && uniformIt->second->type == Uniform::VariableTypes::FLOAT_MAT4) {
            return graphicsWrapper->setUniform(programID, uniformIt->second->location, matrix);
        }
        return false;
    }

    bool setUniform(const std::string &uniformName, const glm::vec3 &vector) {
        std::unordered_map<std::string, std::shared_ptr<Uniform>>::const_iterator uniformIt = uniformMap.find(uniformName);
        if(uniformIt != uniformMap.end() && uniformIt->second->type == Uniform::VariableTypes::FLOAT_VEC3) {
            return graphicsWrapper->setUniform(programID, uniformIt->second->location, vector);
        }
        return false;
    }

    bool setUniform(const std::string &uniformName, const std::vector<glm::vec3> &vectorArray) {
        std::unordered_map<std::string, std::shared_ptr<Uniform>>::const_iterator uniformIt = uniformMap.find(uniformName);
        if(uniformIt != uniformMap.end() && uniformIt->second->type == Uniform::VariableTypes::FLOAT_VEC3) {
            return graphicsWrapper->setUniform(programID, uniformIt->second->location, vectorArray);
        }
        return false;
    }

    bool setUniform(const std::string &uniformName, const float value) {
        std::unordered_map<std::string, std::shared_ptr<Uniform>>::const_iterator uniformIt = uniformMap.find(uniformName);
        if(uniformIt != uniformMap.end() && uniformIt->second->type == Uniform::VariableTypes::FLOAT) {
            return graphicsWrapper->setUniform(programID, uniformIt->second->location, value);
        }
        return false;
    }
/**
 * This method is used to set samplers, so it can alter int uniforms, and sampler uniforms.
 * @param uniformName
 * @param value
 * @return
 */
    bool setUniform(const std::string &uniformName, const int value) {
        std::unordered_map<std::string, std::shared_ptr<Uniform>>::const_iterator uniformIt = uniformMap.find(uniformName);
        if(uniformIt != uniformMap.end() &&
            (uniformIt->second->type == Uniform::VariableTypes::BOOL ||
             uniformIt->second->type == Uniform::VariableTypes::INT ||
             uniformIt->second->type == Uniform::VariableTypes::CUBEMAP ||
             uniformIt->second->type == Uniform::VariableTypes::CUBEMAP_ARRAY ||
             uniformIt->second->type == Uniform::VariableTypes::TEXTURE_2D ||
             uniformIt->second->type == Uniform::VariableTypes::TEXTURE_2D_ARRAY))  {
            return graphicsWrapper->setUniform(programID, uniformIt->second->location, value);
        }
        return false;
    }

    bool setUniformArray(const std::string &uniformArrayName, const std::vector<glm::mat4> &matrix) {
        std::unordered_map<std::string, std::shared_ptr<Uniform>>::const_iterator uniformIt = uniformMap.find(uniformArrayName);
        if(uniformIt != uniformMap.end() && uniformIt->second->type == Uniform::VariableTypes::FLOAT_MAT4) {
            //FIXME this should have a control of some sort
            return graphicsWrapper->setUniformArray(programID, uniformIt->second->location, matrix);
        }
        return false;
    }

    const std::string &getProgramName() const {
        return graphicsProgramAsset->getProgramName();
    }

    bool isMaterialRequired() const {
        return materialRequired;
    }

    //Since model transform matrix and bone transform matrix are used together, this flag means both
    bool isModelBoneTransformUsed() const {
        return modelBoneTransformUsed;
    }

    bool isShadowDirectionalUsed() const {
        return shadowDirectionalUsed;
    }

    bool isShadowPointUsed() const {
        return shadowPointUsed;
    }

    const std::string &getVertexShaderFile() const {
        return graphicsProgramAsset->getVertexShaderFile();
    }

    const std::string &getGeometryShaderFile() const {
        return graphicsProgramAsset->getGeometryShaderFile();
    }

    const std::string &getFragmentShaderFile() const {
        return graphicsProgramAsset->getFragmentShaderFile();
    }

    //the options its shaders define with #define_option
    const std::set<std::string> &getDefinedOptionNames() const {
        return graphicsProgramAsset->getDefinedOptionNames();
    }

    void setFragmentShaderContent(const std::string &fragmentShaderContent) {
        GraphicsProgram::fragmentShaderContent = fragmentShaderContent;
    }

    void setGeometryShaderContent(const std::string &geometryShaderContent) {
        GraphicsProgram::geometryShaderContent = geometryShaderContent;
    }

    void setVertexShaderContent(const std::string &vertexShaderContent) {
        GraphicsProgram::vertexShaderContent = vertexShaderContent;
    }

    bool addPresetValue(const std::string& uniformName, const std::string& value);

    void setTextureUnit(const std::string& samplerName, int32_t textureUnit) {
        textureUnits[samplerName] = textureUnit;
    }

    //-1 if the pipeline didn't assign one, a program used outside a pipeline has none
    int32_t getTextureUnit(const std::string& samplerName) const {
        std::unordered_map<std::string, int32_t>::const_iterator unitIterator = textureUnits.find(samplerName);
        if (unitIterator == textureUnits.end()) {
            std::cerr << "No texture unit assigned for sampler " << samplerName << " of program " << getProgramName() << ", it won't be bound." << std::endl;
            return -1;
        }
        return unitIterator->second;
    }

};

#endif //LIMONENGINE_GRAPHICSPROGRAM_H
