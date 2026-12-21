//
// Created by Engin Manap on 28/10/2024.
//

#ifndef LIMONENGINE_GRAPHICSPROGRAMPREPROCESSOR_H
#define LIMONENGINE_GRAPHICSPROGRAMPREPROCESSOR_H


#include <memory>
#include <regex>
#include <set>
#include <string>
#include <unordered_map>
#include "limonAPI/LimonTypes.h"

class GraphicsProgramPreprocessor {
public:
    /*
     * This preprocessor supports 3 functionality:
     * 1) replace #include "" to contents of the file in same directory
     * or replace #include <> to contents of the file in given path, relative to run directory
     * 2) replace #define_option X to #define X Y, if X is defined in options
     * 3) add header definition from loaded backend to the beginning of the file. This can be multiline
     * 1 depends only on the files, so GraphicsProgramAsset does it once. 2 and 3 are done for each compile.
     */

    //the file with its imports resolved, the options are left as #define_option lines
    static std::string loadSource(const std::string &shaderFile);

    //every #define_option name, set in the options or not
    static void findDefinedOptionNames(const std::string &source, std::set<std::string> &definedOptionNames);

    //"" for an empty source, a program without a geometry shader has one
    static std::string applyOptions(const std::string &source, const std::string &headerString,
                                    const std::unordered_map<std::string, std::shared_ptr<LimonTypes::GenericParameter>> &variablesMap);

private:
    static std::string readShaderCode(const std::string& shaderFile);

    static void replaceIncludes(const std::string &currentShaderFile, std::string &shaderCode);
    static void replaceDefinitions(std::string &shaderCode, const std::unordered_map<std::string, std::shared_ptr<LimonTypes::GenericParameter>>& variablesMap);
    static void addHeader(const std::string &headerString, std::string &shaderCode);

    static void replaceImportPattern(std::string &shaderCode, std::basic_regex<char> &importPattern, const std::string &currentPath);
};


#endif //LIMONENGINE_GRAPHICSPROGRAMPREPROCESSOR_H
