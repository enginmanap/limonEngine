//
// Created by Engin Manap on 30/11/2026.
//

#ifndef LIMONENGINE_RENDERCONTEXT_H
#define LIMONENGINE_RENDERCONTEXT_H

#include <cstdint>
#include "RenderListInterface.h"

//what the world draws itself. Only append, a plugin built against an older header keeps its numbers
enum class WorldContent { SKY, PARTICLE_EMITTERS, GPU_PARTICLE_EMITTERS, GUI_IMAGES, GUI_TEXTS, DEBUG_INFORMATION, EDITOR };

//only valid during the renderFrame it is passed to
class RenderContext {
public:
    virtual uint32_t getRenderListCount() const = 0;//one per camera of the stage, only active lights' cameras. 0 for stages without object tags
    virtual RenderListInterface* getRenderList(uint32_t cameraIndex) const = 0;//nullptr past the count
    //a light camera's list draws right only with these set as the renderLightIndex and renderLightLayer uniforms
    virtual int32_t getLightIndex(uint32_t cameraIndex) const = 0;//-1 for a camera that isn't a light's
    virtual uint32_t getLightLayer(uint32_t cameraIndex) const = 0;//the cascade, 0 for point lights
    virtual RenderOrder getRenderOrder() const = 0;//what the stage asks for, back to front when it blends. begin can still use either
    //the engine's tick count, it also counts ticks other worlds played. With getTicksSinceDrawn, for methods drawing cameras on turns
    virtual uint64_t getTick() const = 0;
    //ticks since the camera was last needed and drawn, -1 if it never was since it became active or the pipeline became current.
    //What shaders read for it is what it was drawn with, so a camera not needed keeps matching its layers
    virtual int64_t getTicksSinceDrawn(uint32_t cameraIndex) const = 0;
    //a method needed it, so it is culled and its shader data written for this frame. false on frames without a tick, its layers are already drawn
    virtual bool isDrawPending(uint32_t cameraIndex) const = 0;
    virtual bool shouldClearOwnLayers() const = 0;//the node is set to Method clears. nothing clears for the method, it has to do it itself
    //the layers a camera owns: its cascade of a 2D array, its 6 faces of a cube array, all of every other output.
    //clearOwnLayers does nothing unless shouldClearOwnLayers, and changes the attachments, call attachOwnLayers after it and before drawing
    virtual void clearOwnLayers(uint32_t cameraIndex) const = 0;
    virtual void attachOwnLayers(uint32_t cameraIndex) const = 0;

    virtual bool hasWorldContent(WorldContent content) const = 0;
    virtual void drawWorldContent(WorldContent content) const = 0;//with the render method's own program
    virtual void drawFullScreenQuad() const = 0;

protected:
    virtual ~RenderContext() = default;
};

#endif //LIMONENGINE_RENDERCONTEXT_H
