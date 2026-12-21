//
// Created by engin on 23.09.2019.
//

#ifndef LIMONENGINE_SSAOKERNELRENDERMETHOD_H
#define LIMONENGINE_SSAOKERNELRENDERMETHOD_H

#include "limonAPI/Graphics/RenderMethodInterface.h"

class GraphicsInterface;

class SSAOKernelRenderMethod : public RenderMethodInterface{
    uint32_t vao, ebo;
    std::vector<uint32_t> bufferObjects;
    uint32_t ssaoNoiseTexture;

    std::vector<glm::vec3> generateSSAOKernels(uint32_t kernelSize);
    void generateSSAONoiseTexture();

public:
    SSAOKernelRenderMethod(GraphicsInterface* graphicsInterface, LimonAPI* limonAPI) : RenderMethodInterface(graphicsInterface, limonAPI) {}

    std::vector<LimonTypes::GenericParameter> getParameters() const override {
        return std::vector<LimonTypes::GenericParameter>();
    }

    bool initRender(GraphicsProgram *program, std::vector<LimonTypes::GenericParameter> parameters [[gnu::unused]]) override;

    void renderFrame(GraphicsProgram *program, const RenderContext &context [[gnu::unused]]) override {
        int32_t noiseUnit = program->getTextureUnit("ssaoNoiseSampler");
        if (noiseUnit < 0) {
            return;
        }
        graphicsInterface->attachTexture(ssaoNoiseTexture, noiseUnit);

        graphicsInterface->render(program->getID(), vao, ebo, 3 * 2);//2 triangles
    };

    bool cleanupRender(GraphicsProgram *program, std::vector<LimonTypes::GenericParameter> parameters [[gnu::unused]]) override;

    std::string getName() const override {
        return "SSAOKernelRenderMethod";
    }

    bool canClearOwnLayers() const override {
        return false;
    }

    void setupQuad();
};

extern "C" void registerRenderMethodTypes(std::map<std::string, RenderMethodInterface::Registration>* renderMethodMap);


#endif //LIMONENGINE_SSAOKERNELRENDERMETHOD_H
