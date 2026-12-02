//
// Created by engin on 25.10.2020.
//

#ifndef LIMONENGINE_RENDERMETHODS_H
#define LIMONENGINE_RENDERMETHODS_H


#include <string>
#include <functional>
#include <utility>
#include <algorithm>
#include <limonAPI/Graphics/GraphicsProgram.h>
#include <limonAPI/Graphics/RenderMethodInterface.h>
#include <limonAPI/Graphics/RenderListInterface.h>
#include "../GameObjects/Light.h"
#include "GraphicsPipelineStage.h"


class RenderMethods {
    friend class World;//so it can fill it up.
public:
    class RenderMethod {
        std::string name;
        std::string cameraName;//FIXME I am not sure if we want multiple tags in single call or single, needs decision.
        std::vector<HashUtil::HashedString> renderTags;
        RenderOrder renderOrder = RenderOrder::FRONT_TO_BACK;
        std::function<void(const std::shared_ptr<GraphicsProgram>&, const std::vector<LimonTypes::GenericParameter>&)> initializer;
        std::function<void(const std::shared_ptr<GraphicsProgram>&, const std::string &cameraName [[gnu::unused]], const std::vector<HashUtil::HashedString> &tags [[gnu::unused]], RenderOrder renderOrder [[gnu::unused]])> method;
        std::function<void(const std::shared_ptr<GraphicsProgram>&, const std::vector<LimonTypes::GenericParameter>&)> finalizer;
        std::shared_ptr<GraphicsProgram> glslProgram;
        std::vector<LimonTypes::GenericParameter> parameters;
        uint32_t priority{};
        bool isInitialized = false;

    public:
        RenderMethod(std::string  name,
                     uint32_t priority,
                     std::function<void(const std::shared_ptr<GraphicsProgram> &, const std::vector<LimonTypes::GenericParameter> &)> initializer,
                     std::function<void(const std::shared_ptr<GraphicsProgram> &, const std::string &cameraName [[gnu::unused]], const std::vector<HashUtil::HashedString> &tags [[gnu::unused]], RenderOrder renderOrder [[gnu::unused]])> method,
                     std::function<void(const std::shared_ptr<GraphicsProgram> &, const std::vector<LimonTypes::GenericParameter> &)> finalizer,
                     std::shared_ptr<GraphicsProgram> glslProgram) :
                     name(std::move(name)), initializer(std::move(initializer)), method(std::move(method)), finalizer(std::move(finalizer)),
                     glslProgram(std::move(glslProgram)), priority(priority) {
            if(!this->initializer) {
                isInitialized = true;
            }
        }

    public:
        void operator()() {
#ifndef NDEBUG
        //only check on debug builds
            if(!isInitialized) {
                if(initializer == nullptr) {
                    isInitialized = true;
                } else {
                    std::cerr << "RenderMethod " << name << " is not initialized, skipping." << std::endl;
                }
            }
#endif
            method(glslProgram, cameraName, renderTags, renderOrder);
        }

        void initialize() {
            if(this->initializer != nullptr) {
                initializer(glslProgram, parameters);
            }
            isInitialized = true;
        }

        void finalize() {
            if(isInitialized && this->finalizer != nullptr) {//an editor build that was never activated has nothing to clean
                finalizer(glslProgram, parameters);
            }
            isInitialized = false;
        }

        void setParameters(const std::vector<LimonTypes::GenericParameter>& parameters) {
            this->parameters = parameters;
        }

        const std::vector<LimonTypes::GenericParameter>& getParameters() const {
            return parameters;
        }

        const std::string &getName() const {
            return name;
        }

        uint32_t getPriority() const {
            return priority;
        }

        const std::shared_ptr<GraphicsProgram> &getGlslProgram() const {
            return glslProgram;
        }

        bool getInitialized() const {
            return isInitialized;
        }

        const std::string &getCameraName() const {
            return cameraName;
        }

        void setCameraName(const std::string &cameraName) {
            RenderMethod::cameraName = cameraName;
        }

        const std::vector<HashUtil::HashedString> &getRenderTags() const {
            return renderTags;
        }

        void setRenderOrder(RenderOrder renderOrder) {
            this->renderOrder = renderOrder;
        }

        void setRenderTags(const std::vector<HashUtil::HashedString> &renderTags) {
            this->renderTags.clear();
            for (const auto &item: renderTags) {
                this->renderTags.emplace_back(item);
            }
        }
    };
private:
    std::function<void(const std::shared_ptr<GraphicsProgram>&, const std::string&, const std::vector<HashUtil::HashedString> &, RenderOrder)> renderParticleEmitters;
    std::function<void(const std::shared_ptr<GraphicsProgram>&, const std::string&, const std::vector<HashUtil::HashedString> &, RenderOrder)> renderGPUParticleEmitters;
    std::function<void(const std::shared_ptr<GraphicsProgram>&, const std::string&, const std::vector<HashUtil::HashedString> &, RenderOrder)> renderGUITexts;
    std::function<void(const std::shared_ptr<GraphicsProgram>&, const std::string&, const std::vector<HashUtil::HashedString> &, RenderOrder)> renderGUIImages;
    std::function<void(const std::shared_ptr<GraphicsProgram>&, const std::string&, const std::vector<HashUtil::HashedString> &, RenderOrder)> renderSky;
    std::function<void(const std::shared_ptr<GraphicsProgram>&, const std::string&, const std::vector<HashUtil::HashedString> &, RenderOrder)> renderEditor;
    std::function<void(const std::shared_ptr<GraphicsProgram>&, const std::string&, const std::vector<HashUtil::HashedString> &, RenderOrder)> renderDebug;

    std::function<void(const std::shared_ptr<GraphicsProgram>&, const std::string&, const std::vector<HashUtil::HashedString> &, RenderOrder)> renderQuad;//For offscreen stuff

    std::function<void(const std::shared_ptr<GraphicsProgram>&, const std::string&, const std::vector<HashUtil::HashedString> &, RenderOrder)> renderCameraByTag;//For 3d rendering

    LimonAPI* limonAPI = nullptr;//For plugin render methods

    //These methods are not exposed to the interface
    //They are also not possible to add to render pipeline, so a method should be created and assigned.
    std::function<std::vector<size_t>(Light::LightTypes)> getLightsByType;
    std::function<void(unsigned int, unsigned int, std::shared_ptr<GraphicsProgram>, const std::vector<HashUtil::HashedString> &)> renderLight;

    /**
     * Always returns a method, even if not found. If not found, the parameter is set to false.
     * @param name      Method name to search for
     * @param found     Is the method found
     * @return          The given method, or noop method
     */
    std::function<void(const std::shared_ptr<GraphicsProgram>&, const std::string &cameraName, const std::vector<HashUtil::HashedString> &, RenderOrder)> getRenderMethodByName(const std::string& name, bool& found, uint32_t& priority) const {
        found = false;
        for (const BuiltInRenderMethod &builtInMethod : getBuiltInRenderMethods()) {
            if (name != builtInMethod.name) {
                continue;
            }
            priority = builtInMethod.priority;
            if (builtInMethod.method != nullptr) {
                found = true;
                return this->*builtInMethod.method;
            }
            if (name == "None") {
                found = true;
                std::cerr << "Building graphics pipeline with empty method, are you sure that was set correctly?" << std::endl;
            }
            break;//the shadow methods are built by getRenderMethodAll*Lights, they need the stage
        }
        return [](const std::shared_ptr<GraphicsProgram>& notUsed[[gnu::unused]], const std::string &cameraName [[gnu::unused]], const std::vector<HashUtil::HashedString> &tags [[gnu::unused]], RenderOrder renderOrder [[gnu::unused]]){};//this is returned for both None and not found
    }

    std::vector<size_t> getLightIndexes(Light::LightTypes lightType) const {
        return getLightsByType(lightType);
    }

    RenderMethod getBuiltInRenderMethod(const std::string& methodName, const std::shared_ptr<GraphicsProgram>& glslProgram, bool& isFound) const {
        uint32_t priority = 0;
        std::function<void(const std::shared_ptr<GraphicsProgram>&, const std::string &cameraName [[gnu::unused]], const std::vector<HashUtil::HashedString> &tags [[gnu::unused]], RenderOrder renderOrder [[gnu::unused]])> method = getRenderMethodByName(methodName, isFound, priority);
        if(!isFound) {
            return RenderMethod("NotFound", priority, nullptr, method, nullptr, glslProgram);
        }
        return RenderMethod(methodName, priority, nullptr, method, nullptr, glslProgram);
    }

public:
    LimonAPI* getLimonAPI() const {
        return limonAPI;
    }

    struct BuiltInRenderMethod {
        std::string name;
        uint32_t priority;
        std::function<void(const std::shared_ptr<GraphicsProgram>&, const std::string&, const std::vector<HashUtil::HashedString> &, RenderOrder)> RenderMethods::* method;//null for None and the shadow methods
    };

    //the editor lists these and the loader finds them here, so a name can't be offered that doesn't load
    static const std::vector<BuiltInRenderMethod>& getBuiltInRenderMethods() {
        static const std::vector<BuiltInRenderMethod> builtInRenderMethods = {
                {"None",                         0,  nullptr},
                {"All point shadows",            1,  nullptr},
                {"All directional shadows",      2,  nullptr},
                {"Render Tagged Objects",        5,  &RenderMethods::renderCameraByTag},
                {"Render quad",                  10, &RenderMethods::renderQuad},
                {"Render Particle Emitters",     13, &RenderMethods::renderParticleEmitters},
                {"Render GPU Particle Emitters", 14, &RenderMethods::renderGPUParticleEmitters},
                {"Render Sky",                   20, &RenderMethods::renderSky},
                {"Render GUI Images",            21, &RenderMethods::renderGUIImages},
                {"Render GUI Texts",             22, &RenderMethods::renderGUITexts},
                {"Render Debug Information",     24, &RenderMethods::renderDebug},
                {"Render Editor",                90, &RenderMethods::renderEditor},
        };
        return builtInRenderMethods;
    }

    RenderMethod getRenderMethod(GraphicsInterface* graphicsInterface, const std::string& methodName, const std::shared_ptr<GraphicsProgram>& glslProgram, bool& isFound) const {
        std::vector<std::string> pluginMethodNames = RenderMethodInterface::getRenderMethodNames();
        if (std::find(pluginMethodNames.begin(), pluginMethodNames.end(), methodName) != pluginMethodNames.end()) {
            //one instance per use, two stages sharing one would run initRender twice on the same state
            std::shared_ptr<RenderMethodInterface> methodInterface(RenderMethodInterface::createRenderMethodInterfaceInstance(methodName, graphicsInterface, limonAPI));
            if(methodInterface != nullptr) {
                return RenderMethod(methodName,
                                    methodInterface->getPriority(),
                                    [methodInterface](const std::shared_ptr<GraphicsProgram>& program, const std::vector<LimonTypes::GenericParameter> & params)
                                    {return methodInterface->initRender(program.get(), params);},
                                    [methodInterface](const std::shared_ptr<GraphicsProgram>& program, const std::string &cameraName [[gnu::unused]], const std::vector<HashUtil::HashedString> &tags [[gnu::unused]], RenderOrder renderOrder [[gnu::unused]])
                                    {return methodInterface->renderFrame(program.get());},
                                    [methodInterface](const std::shared_ptr<GraphicsProgram>& program, const std::vector<LimonTypes::GenericParameter> &params)
                                    {return methodInterface->cleanupRender(program.get(), params);},
                                    glslProgram
                );
            }
            std::cerr << "Dynamic render method found but instance creation failed, check API doc for proper register steps." << std::endl;
        }

        //if we hit here, no dynamic match found, search for built in
        return getBuiltInRenderMethod(methodName, glslProgram, isFound);
    }

    RenderMethod getRenderMethodAllDirectionalLights(std::shared_ptr<GraphicsPipelineStage> &stage, std::shared_ptr<Texture> &layeredDepthMap,
                                                     const std::shared_ptr<GraphicsProgram> &glslProgram,
                                                     OptionsUtil::Options *options) const {

        OptionsUtil::Options::Option<long> optionNewSet = options->getOption<long>(HASH("shadow_cascadeCount"));
        return RenderMethod("All directional shadows",
                            2,
                            nullptr,
                            [=](const std::shared_ptr<GraphicsProgram> &renderProgram, const std::string &cameraName [[gnu::unused]], const std::vector<HashUtil::HashedString> &tags, RenderOrder renderOrder [[gnu::unused]]) {
                                long cascadeCount = optionNewSet.get();

                                std::vector<size_t> lights = getLightIndexes(Light::LightTypes::DIRECTIONAL);
                                if(lights.size() > 1) {
                                    std::cerr << "only one directional light is supported since CSM, this will not work correctly" << std::endl;
                                }
                                if(lights.empty() ) {
                                    return;
                                }
                                size_t lightId = lights[0];
                                for (int i = 0; i < cascadeCount; ++i) {
                                    stage->setOutput(GraphicsInterface::FrameBufferAttachPoints::DEPTH, layeredDepthMap, false, i);
                                    renderLight(lightId, i, renderProgram, tags);
                                }

                            },
                            nullptr,
                            glslProgram
        );
    }

    RenderMethod getRenderMethodAllPointLights(const std::shared_ptr<GraphicsProgram>& glslProgram) const {
        return RenderMethod("All point shadows",
                            1,
                            nullptr,
                            [&] (const std::shared_ptr<GraphicsProgram> &renderProgram, const std::string &cameraName [[gnu::unused]], const std::vector<HashUtil::HashedString> &tags, RenderOrder renderOrder [[gnu::unused]]) {
                                std::vector<size_t> lights = getLightIndexes(Light::LightTypes::POINT);
                                for (size_t light:lights) {
                                    renderLight(light, 0, renderProgram, tags);
                                }
                            },
                            nullptr,
                            glslProgram);
    }


};

#endif //LIMONENGINE_RENDERMETHODS_H
