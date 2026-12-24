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
        std::shared_ptr<RenderMethodInterface> workSource;//nullptr for None, which never has work nor needs a camera
        std::vector<LimonTypes::GenericParameter> parameters;
        uint32_t priority{};
        bool clearsOwnLayers = false;
        bool canClearOwnLayers = false;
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

        bool isClearsOwnLayers() const {
            return clearsOwnLayers;
        }

        void setClearsOwnLayers(bool clearsOwnLayers) {
            this->clearsOwnLayers = clearsOwnLayers;
        }

        bool isCanClearOwnLayers() const {
            return canClearOwnLayers;
        }

        void setWorkSource(const std::shared_ptr<RenderMethodInterface> &workSource) {
            this->workSource = workSource;
        }

        bool hasWork(const PipelineRenderContext &context) const {
            return workSource != nullptr && workSource->hasWork(context);
        }

        bool needsCulling(const PipelineRenderContext &context, uint32_t cameraIndex) {
            return workSource != nullptr && workSource->needsCulling(context, cameraIndex);
        }

        void setCanClearOwnLayers(bool canClearOwnLayers) {
            this->canClearOwnLayers = canClearOwnLayers;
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
    PipelineRenderContext& fillRenderContextFor(const RenderMethod &renderMethod, GraphicsPipelineStage* stage, bool withLists) const {
        return worldRenderSource->fillRenderContext(renderMethod.getCameraName(), renderMethod.getRenderTags(), renderMethod.getRenderOrder(),
                                                    renderMethod.isClearsOwnLayers(), renderMethod.getGlslProgram(), stage, withLists);
    }

    //the ones not in the registry
    static const std::vector<std::string>& getUnregisteredRenderMethodNames() {
        static const std::vector<std::string> unregisteredNames = {"None"};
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
        const RenderMethodInterface::Registration *registration = RenderMethodInterface::findRegistration(methodName);
        if (registration != nullptr) {
            //one instance per use, two stages sharing one would run initRender twice on the same state
            std::shared_ptr<RenderMethodInterface> methodInterface(registration->factory(graphicsInterface, limonAPI));
            if(methodInterface != nullptr) {
                isFound = true;
                RenderMethod method(methodName,
                                    registration->priority,
                                    [methodInterface](const std::shared_ptr<GraphicsProgram>& program, const std::vector<LimonTypes::GenericParameter> & params)
                                    {return methodInterface->initRender(program.get(), params);},
                                    [methodInterface](const std::shared_ptr<GraphicsProgram>& program, const PipelineRenderContext &context)
                                    {return methodInterface->renderFrame(program.get(), context);},
                                    [methodInterface](const std::shared_ptr<GraphicsProgram>& program, const std::vector<LimonTypes::GenericParameter> &params)
                                    {return methodInterface->cleanupRender(program.get(), params);},
                                    glslProgram
                );
                method.setCanClearOwnLayers(registration->canClearOwnLayers);
                method.setWorkSource(methodInterface);
                return method;
            }
        }
        return RenderMethod("NotFound", 0, nullptr, [](const std::shared_ptr<GraphicsProgram>& notUsed[[gnu::unused]], const PipelineRenderContext &context [[gnu::unused]]){}, nullptr, glslProgram);
    }

};

#endif //LIMONENGINE_RENDERMETHODS_H
