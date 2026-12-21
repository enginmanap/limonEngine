//
// Created by Engin Manap on 30/11/2026.
//

#ifndef LIMONENGINE_RENDERCONTEXT_H
#define LIMONENGINE_RENDERCONTEXT_H

#include <cstdint>
#include "RenderListInterface.h"

//only valid during the renderFrame it is passed to
class RenderContext {
public:
    virtual uint32_t getRenderListCount() const = 0;//one per camera of the stage, only active lights' cameras. 0 for stages without object tags
    virtual RenderListInterface* getRenderList(uint32_t renderListIndex) const = 0;//nullptr past the count
    //a light camera's list draws right only with these set as the renderLightIndex and renderLightLayer uniforms
    virtual int32_t getLightIndex(uint32_t renderListIndex) const = 0;//-1 for a camera that isn't a light's
    virtual uint32_t getLightLayer(uint32_t renderListIndex) const = 0;//the cascade, 0 for point lights
    virtual RenderOrder getRenderOrder() const = 0;//what the stage asks for, back to front when it blends. begin can still use either
    virtual bool shouldClearOwnLayers() const = 0;//the node is set to Method clears. nothing clears for the method, it has to do it itself
    //the layers a camera owns: its cascade of a 2D array, its 6 faces of a cube array, all of every other output.
    //clearOwnLayers does nothing unless shouldClearOwnLayers, and changes the attachments, call attachOwnLayers after it and before drawing
    virtual void clearOwnLayers(uint32_t renderListIndex) const = 0;
    virtual void attachOwnLayers(uint32_t renderListIndex) const = 0;

    //world content, drawn with the render method's own program
    virtual bool hasSky() const = 0;
    virtual bool hasParticleEmitters() const = 0;
    virtual bool hasGPUParticleEmitters() const = 0;
    virtual void drawSky() const = 0;
    virtual void drawGUIImages() const = 0;
    virtual void drawGUITexts() const = 0;
    virtual void drawParticleEmitters() const = 0;
    virtual void drawGPUParticleEmitters() const = 0;
    virtual void drawDebugInformation() const = 0;
    virtual void drawFullScreenQuad() const = 0;

protected:
    virtual ~RenderContext() = default;
};

#endif //LIMONENGINE_RENDERCONTEXT_H
