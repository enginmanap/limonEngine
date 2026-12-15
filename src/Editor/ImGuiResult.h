//
// Created by engin on 14/01/2024.
//

#ifndef IMGUIRESULT_H
#define IMGUIRESULT_H

#include <string>
#include <cstdint>
#include <memory>
#include "Assets/Lod/LodLadder.h"

class Material;

/**
 * Since the world is not passed with ImGui request, changes to world must be returned using this struct
 */
struct ImGuiResult {
    bool addAI = false;
    bool removeAI = false;
    bool updated = false;
    bool remove = false; //If removal requested
    int32_t switchMaterialForMeshIndex = -1;//user pressed "Switch material", the list's selection goes on this mesh
    //a material editor widget changed a value this frame. The pane uses it to split an asset owned material
    //off into a world owned one before the edit can reach anybody else
    bool materialDirty = false;
    //the copy and its edit window are owned by the Editor, these only say what the user asked for
    int32_t alterMaterialForMeshIndex = -1;//user pressed "Alter material for this model" for this mesh
    bool revertAlteredMaterial = false;
    bool resetModelMaterials = false;//user pressed "Reset model"
    //user picked a mesh, so the material list can follow along. Null means the pick did not change
    std::shared_ptr<const Material> selectedMeshMaterial = nullptr;
    bool recalculateTranslateForOnTop = false;
    bool putOnTop = false;
    bool flipChanged = false;
    bool massChanged = false;
    std::string editedTag;//the tag box changed this one, empty when it didn't
    bool editedTagAdded = false;
    struct ModelPreviewInput {
        bool clicked = false;      //user clicked inside the model preview image; pixel coords are local to it
        float clickPixelX = 0.0f;
        float clickPixelY = 0.0f;
        bool orbitDragging = false;//user is right-click-dragging inside the preview image this frame
        float orbitDeltaX = 0.0f;  //raw ImGui mouse-delta pixels for this frame, only meaningful if orbitDragging
        float orbitDeltaY = 0.0f;
        float zoomDelta = 0.0f;    //raw ImGui.io.MouseWheel for this frame, 0 means no scroll
    };
    ModelPreviewInput modelPreview;
    /**
     * What the LOD panel asked for this frame. Nothing here happens in place: rebuilding a model's levels
     * invalidates the index ranges every render list is holding, so the Editor hands it to World's queue.
     */
    struct LodPanelInput {
        bool recalibrate = false;      //rebuild the levels with the targets it already has
        bool clearOverrides = false;   //back to the project options
        bool saveChanges = false;      //writes the asset's own store, a limonmodel only after the panel confirmed
        //one step at a time: the developer types a triangle share, the engine finds the simplification that hits it
        int32_t triangleTargetLevel = -1;
        float triangleTargetRatio = 0.0f;
        //one step at a time as well: its presence and limits for this model. The first such edit hands the whole
        //ladder to the model
        int32_t stepSettingsLevel = -1;
        float stepPresence = 0.0f;
        LodPixels stepLimits;
        float switchDistanceFactor = 0.0f;  //zero when not typed this frame
    };
    LodPanelInput lodPanel;
    std::string actorTypeName;
    std::string newFlipAxes;
};



#endif //IMGUIRESULT_H
