//
// Created by Engin Manap on 30/11/2026.
//

#ifndef LIMONENGINE_RENDERLISTINTERFACE_H
#define LIMONENGINE_RENDERLISTINTERFACE_H

#include <cstdint>

class GraphicsProgram;

enum class RenderOrder { FRONT_TO_BACK, BACK_TO_FRONT };

//what one step draws
enum class RenderGrouping {
    MERGED_MATERIALS,//a mesh and LOD, its materials together. Steps have no material, a program that needs one can't draw them
    PER_MATERIAL,//a mesh and LOD with one material
    PER_OBJECT//one object's mesh, so one draw call each
};

//no standard library types in here, plugins built with another toolchain see them with a different layout
//the engine owns these, plugins can't delete them
class RenderListInterface {
public:
    virtual void begin(RenderOrder renderOrder, RenderGrouping renderGrouping) = 0;//exits if any list is still being walked, they share the model index UBO
    virtual bool next() = 0;//call it before the first step too. Ends the walk when it returns false
    virtual void end() = 0;//only needed to leave early and begin another walk in the same renderFrame
    virtual void draw(GraphicsProgram *program) = 0;//a step can be skipped, or drawn more than once

    virtual bool hasMaterial() const = 0;//false for MERGED_MATERIALS, the material calls below then exit
    virtual bool isMaterialChanged() const = 0;//compared to the previous step, true for the first one
    virtual const char* getMaterialName() const = 0;//valid until the next call
    virtual uint32_t getMaterialIndex() const = 0;//index in the material UBO

    virtual const char* getMeshName() const = 0;//valid as long as the step
    virtual uint32_t getLod() const = 0;
    virtual bool isAnimated() const = 0;

    virtual uint32_t getObjectCount() const = 0;
    virtual uint32_t getObjectID(uint32_t objectIndex) const = 0;//world object ID, the one LimonAPI uses

protected:
    virtual ~RenderListInterface() = default;
};

#endif //LIMONENGINE_RENDERLISTINTERFACE_H
