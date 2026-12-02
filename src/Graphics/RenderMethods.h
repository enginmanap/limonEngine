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
#include "../GameObjects/Light.h"
#include "GraphicsPipelineStage.h"
#include "PipelineRenderContext.h"
#include "WorldRenderHolder.h"


class RenderMethods {
    friend class World;//so it can fill it up.
public:
    class RenderMethod {
        std::string name;
        std::string cameraName;//FIXME I am not sure if we want multiple tags in single call or single, needs decision.
        std::vector<HashUtil::HashedString> renderTags;
        RenderOrder renderOrder = RenderOrder::FRONT_TO_BACK;
        std::function<void(const std::shared_ptr<GraphicsProgram>&, const std::vector<LimonTypes::GenericParameter>&)> initializer;
        std::function<void(const std::shared_ptr<GraphicsProgram>&, const PipelineRenderContext&)> method;
        std::function<void(const std::shared_ptr<GraphicsProgram>&, const std::vector<LimonTypes::GenericParameter>&)> finalizer;
        std::shared_ptr<GraphicsProgram> glslProgram;
        std::vector<LimonTypes::GenericParameter> parameters;
        uint32_t priority{};
        bool isInitialized = false;

    public:
        RenderMethod(std::string  name,
                     uint32_t priority,
                     std::function<void(const std::shared_ptr<GraphicsProgram> &, const std::vector<LimonTypes::GenericParameter> &)> initializer,
                     std::function<void(const std::shared_ptr<GraphicsProgram>&, const PipelineRenderContext&)> method,
                     std::function<void(const std::shared_ptr<GraphicsProgram> &, const std::vector<LimonTypes::GenericParameter> &)> finalizer,
                     std::shared_ptr<GraphicsProgram> glslProgram) :
                     name(std::move(name)), initializer(std::move(initializer)), method(std::move(method)), finalizer(std::move(finalizer)),
                     glslProgram(std::move(glslProgram)), priority(priority) {
            if(!this->initializer) {
                isInitialized = true;
            }
        }

    public:
        void operator()(const PipelineRenderContext& context) {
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
            method(glslProgram, context);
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

        RenderOrder getRenderOrder() const {
            return renderOrder;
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
    WorldRenderHolder* worldRenderSource = nullptr;
    LimonAPI* limonAPI = nullptr;//For plugin render methods

public:
    LimonAPI* getLimonAPI() const {
        return limonAPI;
    }

    //clear it after the call, a plugin may leave its walk open
    PipelineRenderContext& fillRenderContextFor(const RenderMethod &renderMethod) const {
        return worldRenderSource->fillRenderContext(renderMethod.getCameraName(), renderMethod.getRenderTags(), renderMethod.getRenderOrder(), renderMethod.getGlslProgram());
    }

    //the ones not in the registry, the shadow methods are built by getRenderMethodAll*Lights because they need the stage
    static const std::vector<std::string>& getUnregisteredRenderMethodNames() {
        static const std::vector<std::string> unregisteredNames = {"None", "All point shadows", "All directional shadows"};
        return unregisteredNames;
    }

    static bool isBuiltInRenderMethodName(const std::string &methodName);//in RenderMethods.cpp, next to the registrations

    RenderMethod getRenderMethod(GraphicsInterface* graphicsInterface, const std::string& methodName, const std::shared_ptr<GraphicsProgram>& glslProgram, bool& isFound) const {
        isFound = false;
        if (methodName == "None") {
            isFound = true;
            std::cerr << "Building graphics pipeline with empty method, are you sure that was set correctly?" << std::endl;
            return RenderMethod(methodName, 0, nullptr, [](const std::shared_ptr<GraphicsProgram>& notUsed[[gnu::unused]], const PipelineRenderContext &context [[gnu::unused]]){}, nullptr, glslProgram);
        }
        {
            //one instance per use, two stages sharing one would run initRender twice on the same state
            std::shared_ptr<RenderMethodInterface> methodInterface(RenderMethodInterface::createRenderMethodInterfaceInstance(methodName, graphicsInterface, limonAPI));
            if(methodInterface != nullptr) {
                isFound = true;
                return RenderMethod(methodName,
                                    methodInterface->getPriority(),
                                    [methodInterface](const std::shared_ptr<GraphicsProgram>& program, const std::vector<LimonTypes::GenericParameter> & params)
                                    {return methodInterface->initRender(program.get(), params);},
                                    [methodInterface](const std::shared_ptr<GraphicsProgram>& program, const PipelineRenderContext &context)
                                    {return methodInterface->renderFrame(program.get(), context);},
                                    [methodInterface](const std::shared_ptr<GraphicsProgram>& program, const std::vector<LimonTypes::GenericParameter> &params)
                                    {return methodInterface->cleanupRender(program.get(), params);},
                                    glslProgram
                );
            }
        }
        return RenderMethod("NotFound", 0, nullptr, [](const std::shared_ptr<GraphicsProgram>& notUsed[[gnu::unused]], const PipelineRenderContext &context [[gnu::unused]]){}, nullptr, glslProgram);
    }

    RenderMethod getRenderMethodAllDirectionalLights(std::shared_ptr<GraphicsPipelineStage> &stage, std::shared_ptr<Texture> &layeredDepthMap,
                                                     const std::shared_ptr<GraphicsProgram> &glslProgram,
                                                     OptionsUtil::Options *options) const {

        OptionsUtil::Options::Option<long> optionNewSet = options->getOption<long>(HASH("shadow_cascadeCount"));
        WorldRenderHolder* source = worldRenderSource;//RenderMethods is copied around, so not through this
        return RenderMethod("All directional shadows",
                            2,
                            nullptr,
                            [stage, layeredDepthMap, optionNewSet, source](const std::shared_ptr<GraphicsProgram> &renderProgram, const PipelineRenderContext &context) {
                                long cascadeCount = optionNewSet.get();
                                int32_t directionalLightIndex = -1;
                                for (uint32_t entryIndex = 0; entryIndex < context.getCameraCount(); ++entryIndex) {
                                    const PipelineRenderContext::CameraEntry& cameraEntry = context.getCameraEntry(entryIndex);
                                    if (directionalLightIndex == -1) {
                                        directionalLightIndex = cameraEntry.lightIndex;
                                    } else if (cameraEntry.lightIndex != directionalLightIndex) {//entries come light by light, the first light's cascades are done
                                        std::cerr << "only one directional light is supported since CSM, this will not work correctly" << std::endl;
                                        break;
                                    }
                                    if ((long)cameraEntry.lightLayer >= cascadeCount) {//the light made its cameras with the count it had then
                                        continue;
                                    }
                                    stage->setOutput(GraphicsInterface::FrameBufferAttachPoints::DEPTH, layeredDepthMap, false, cameraEntry.lightLayer);
                                    source->drawLight(cameraEntry, renderProgram);
                                }

                            },
                            nullptr,
                            glslProgram
        );
    }

    RenderMethod getRenderMethodAllPointLights(const std::shared_ptr<GraphicsProgram>& glslProgram) const {
        WorldRenderHolder* source = worldRenderSource;
        return RenderMethod("All point shadows",
                            1,
                            nullptr,
                            [source] (const std::shared_ptr<GraphicsProgram> &renderProgram, const PipelineRenderContext &context) {
                                for (uint32_t entryIndex = 0; entryIndex < context.getCameraCount(); ++entryIndex) {
                                    source->drawLight(context.getCameraEntry(entryIndex), renderProgram);
                                }
                            },
                            nullptr,
                            glslProgram);
    }


};

#endif //LIMONENGINE_RENDERMETHODS_H
