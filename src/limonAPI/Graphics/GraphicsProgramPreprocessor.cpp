//
// Created by Engin Manap on 28/10/2024.
//

#include "GraphicsProgramPreprocessor.h"
#include <regex>
#include "LimonFileSystem.h"

std::string GraphicsProgramPreprocessor::loadSource(const std::string &shaderFile) {
    if (shaderFile.empty()) {
        return "";
    }
    std::string source = readShaderCode(shaderFile);
    // Process includes first to create a single source string, definitions need all of it
    replaceIncludes(shaderFile, source);
    return source;
}

void GraphicsProgramPreprocessor::findDefinedOptionNames(const std::string &source, std::set<std::string> &definedOptionNames) {
    //lookahead, so a match doesn't eat the newline the next #define_option line starts with
    std::regex definePattern("\\n#define_option ([^\\n]*)(?=\\n)");
    for (std::sregex_iterator matchIt(source.begin(), source.end(), definePattern); matchIt != std::sregex_iterator(); ++matchIt) {
        definedOptionNames.insert((*matchIt)[1].str());
    }
}

std::string GraphicsProgramPreprocessor::applyOptions(const std::string &source, const std::string &headerString,
                                                      const std::unordered_map<std::string, std::shared_ptr<LimonTypes::GenericParameter>> &variablesMap) {
    if (source.empty()) {
        return "";
    }
    std::string shaderCode = source;
    replaceDefinitions(shaderCode, variablesMap);
    addHeader(headerString, shaderCode);
    return shaderCode;
}

std::string GraphicsProgramPreprocessor::readShaderCode(const std::string& shaderFile){
    std::string shaderCode;
    if (LimonFileSystem::readFile(shaderFile, shaderCode)) {
        if(shaderCode.empty()){
            return "";
        }
        // Normalize line endings to \n
        shaderCode = std::regex_replace(shaderCode, std::regex("\\r\\n|\\r"), "\n");
    } else {
        std::cerr << shaderFile.c_str() << " could not be read. Please ensure run directory if you used relative paths." << std::endl;
        getchar();
        return "";
    }
    return "\n" + shaderCode;
}

void GraphicsProgramPreprocessor::replaceIncludes(const std::string &currentShaderFile, std::string &shaderCode) {
    std::regex relativeImportPattern("\\n#import \\\"([^\\\"]*)\\\"\\n");
    std::regex rootImportPattern("\\n#import \\<([^\\>]*)\\>\\n");

    while (true) {
        std::smatch matches;
        bool found = false;

        if (std::regex_search(shaderCode, matches, relativeImportPattern)) {
            size_t lastIndex = currentShaderFile.find_last_of('/');
            std::string currentPath;
            if(lastIndex != std::string::npos) {
                currentPath = currentShaderFile.substr(0, lastIndex+1);
            }
            std::string importfile = matches[1].str();
            std::string importedShaderCode = readShaderCode(currentPath + importfile);
            if (!importedShaderCode.empty()) {
                importedShaderCode += "\n";
            }
            shaderCode.replace(matches[0].first, matches[0].second, importedShaderCode);
            found = true;
        } else if (std::regex_search(shaderCode, matches, rootImportPattern)) {
            std::string importfile = matches[1].str();
            std::string importedShaderCode = readShaderCode(importfile);
            if (!importedShaderCode.empty()) {
                importedShaderCode += "\n";
            }
            shaderCode.replace(matches[0].first, matches[0].second, importedShaderCode);
            found = true;
        }

        if (!found) {
            break;
        }
    }
}

void GraphicsProgramPreprocessor::replaceDefinitions(std::string &shaderCode, const std::unordered_map<std::string, std::shared_ptr<LimonTypes::GenericParameter>>& variablesMap) {
    std::regex definePattern("\\n#define_option (.*)\\n");

    std::smatch matches;
    while(std::regex_search(shaderCode, matches, definePattern)) {//while because changing the shader code invalidates the matches
        if (matches.size() > 1) {
            std::string optionName = matches[1].str();
            std::unordered_map<std::string, std::shared_ptr<LimonTypes::GenericParameter>>::const_iterator optionIt = variablesMap.find(optionName);
            if(optionIt != variablesMap.cend()) {
                //now get the value of the option
                std::string optionStringValue = optionIt->second->to_string();
                if(optionStringValue.find('[') != optionStringValue.npos) {
                    //this contains [ and ], it needs to be removed to be used in shaders
                    optionStringValue = optionStringValue.substr(1, optionStringValue.length() - 2);
                }
                shaderCode.replace(matches[0].first, matches[0].second, "\n#ifndef "+optionName+"\n#define " + optionName + " " + optionStringValue + "\n#endif\n");
            } else {
                //option not found, remove the whole line
                shaderCode.replace(matches[0].first, matches[0].second, "\n");
            }
        }
    }

}

void GraphicsProgramPreprocessor::addHeader(const std::string &headerString, std::string &shaderCode) {
    if (!headerString.empty() && shaderCode.rfind(headerString, 0) == 0) {
        // it already has the header string, don't add again.
        return;
    }

    // Since we normalized line endings to \n, we can safely add \n.
    shaderCode.insert(0, headerString + "\n");
}
