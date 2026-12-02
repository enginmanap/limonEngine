//
// Created by Engin Manap on 30/11/2026.
//

#ifndef LIMONENGINE_RENDERLISTINTERFACE_H
#define LIMONENGINE_RENDERLISTINTERFACE_H

enum class RenderOrder { FRONT_TO_BACK, BACK_TO_FRONT };

//what one step draws
enum class RenderGrouping {
    MERGED_MATERIALS,//a mesh and LOD, its materials together. Steps have no material, a program that needs one can't draw them
    PER_MATERIAL//a mesh and LOD with one material
};

#endif //LIMONENGINE_RENDERLISTINTERFACE_H
