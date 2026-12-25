//
// Created by engin on 28/09/2021.
//

#ifndef LIMONENGINE_EDITOR_H
#define LIMONENGINE_EDITOR_H

#include "ImGui/imgui.h"
#include <algorithm>
#include <set>
#include <memory>
#include <vector>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <glm/glm.hpp>
#include "Assets/Lod/LodLadder.h"
#include "Editor/ImGuiRequest.h"
#include "Editor/EditorCommand.h"
#include "Assets/AssetTreeElementHandle.h"
#include "Editor/Widgets/StageCoverage.h"
#include "Utils/TagEdits.h"
#include "limonAPI/LimonTypes.h"
#include "limonAPI/Options.h"

class InputHandler;
class Attachable;
class GameObject;
class World;
class PhysicalRenderable;
class ModelAsset;
class Texture;
class GraphicsPipelineStage;
class GraphicsPipeline;
class Model;
class GUILayer;
class GraphicsProgram;
class ImGuiImageWrapper;
class Material;
class ClosestNotMeConvexResultCallback;
class NodeGraph;
class NodeType;
class PipelineExtension;
class ImGuiHelper;
class PreviewRenderer;
class AnimationSequenceInterface;
class Renderable;

class PackageBuilder;

class Editor {
    World* world;
    //what each asset tree selects. The asset tree owns them, ~Editor gives them back. Must stay after world, they come from its tree
    AssetTreeElementHandle* addModelHandle;
    AssetTreeElementHandle* addSoundHandle;
    AssetTreeElementHandle* musicHandle;
    AssetTreeElementHandle* loadingImageHandle;
    AssetTreeElementHandle* guiImageHandle;
    AssetTreeElementHandle* guiButtonHandle;
    AssetTreeElementHandle* guiAnimationHandle;
    AssetTreeElementHandle* particleEmitterHandle;
    AssetTreeElementHandle* skyBoxFolderHandle;
    AssetTreeElementHandle* skyBoxFaceHandle;
    AssetTreeElementHandle* stepOnSoundHandle;//shared by every model's panel, it reaches them through the request
    bool skyBoxFolderChosen = false;

    OptionsUtil::Options::Option<bool> occlusionDebugReverseOption;
    OptionsUtil::Options::Option<double> occlusionDebugOverlayOpacityOption;

    //points every mesh in this world that uses baseMaterial at overrideMaterial
    void reseatWorldMeshes(const std::shared_ptr<const Material> &baseMaterial, const std::shared_ptr<Material> &overrideMaterial);

    //splits an asset owned material off into a world owned one carrying the edit, on the first dirty frame
    std::shared_ptr<Material> ensureWorldOwnedMaterial(const std::shared_ptr<Material> &material);

    /**
     * The private material copy made by "Alter material for this model", and its open edit window.
     * Owned here rather than on Model, which has thousands of gameplay instances and no business
     * carrying editor state. Only one object is picked at a time, so one is enough.
     */
    struct AlteredMaterialEdit {
        uint32_t objectID = 0;
        int32_t meshIndex = -1;
        std::shared_ptr<Material> material = nullptr;
        /*
         * What the copy was made from, which is not necessarily the asset's material - the mesh may already
         * have been carrying an override. Closing without an edit has to put the mesh back on this one, and
         * "was it edited" is this one's content against the copy's.
         */
        std::shared_ptr<Material> sourceMaterial = nullptr;
    };
    AlteredMaterialEdit alteredMaterialEdit;

    /*
     * List Materials selection and the material it has armed. Members, not function local statics: an
     * Editor belongs to one World and worlds coexist, so a static here would let one world's editor commit
     * a material another world's editor armed, and reseat the wrong world's models.
     */
    //by registrationID, so a selection can never go stale because the material was edited
    uint32_t selectedRegistrationID = 0;
    //taken when the selection changes, so an asset owned material can be put back exactly when it splits
    std::shared_ptr<Material> selectedMaterialSnapshot = nullptr;
    std::shared_ptr<const Material> snapshotSourceMaterial = nullptr;
    //held while selected, a material no mesh shows has no slot to edit
    std::shared_ptr<Material> heldSelectedMaterial = nullptr;
    void holdSelectedMaterial(const std::shared_ptr<Material> &material);
    std::vector<TagEdit> materialDerivedTags;//the request points at it while a material panel draws
    void fillMaterialDerivedTags(const Material &material);

    //the material list's own copy of the registry, rebuilt only when the registry's version moves
    std::vector<std::pair<uint32_t, std::shared_ptr<Material>>> materialsSnapshot;
    uint32_t materialsSnapshotVersion = 0;
    //per registration ID, only materials with a problem are in it. Checking stats the files, so the tooltip reads the lines kept here
    struct MaterialTextureProblem {
        std::vector<std::string> missingFiles;
        std::vector<std::pair<std::string, std::string>> textureRepairs;//asked for, using
    };
    std::unordered_map<uint32_t, MaterialTextureProblem> materialTextureProblems;
    //files on disk only change for us when the asset tree reloads
    uint32_t materialsAssetListVersion = 0;
    bool materialListDirty = true;
    //materialsSnapshot split by whether a mesh in the world shows it, rebuilt with the problems above, never kept in sync between rebuilds
    std::vector<std::pair<uint32_t, std::shared_ptr<Material>>> materialsInUseRows;
    std::vector<std::pair<uint32_t, std::shared_ptr<Material>>> materialsNotInUseRows;
    void collectMaterialsInUse(std::unordered_set<uint32_t> &registrationIDs) const;
    static void drawMaterialRowIcon(ImDrawList *rowDrawList, ImGuiImageWrapper *iconWrapper, float &iconX, float rowY, float iconSize);
    //draws one list box of material rows. A row that is selected sets selectedMaterial
    void showMaterialRows(const std::vector<std::pair<uint32_t, std::shared_ptr<Material>>> &rows, const char *listBoxID,
                          std::shared_ptr<Material> &selectedMaterial);
    //what each row shows, base_ included, and what both lists sort by. Rebuilt with the lists
    std::unordered_map<uint32_t, std::string> materialRowLabels;
    //once per selection, or the list snaps back every time the user scrolls away from it
    uint32_t lastScrolledRegistrationID = 0;
    //what the material list currently has picked, handed to the object pane so "Switch material" can apply it
    std::shared_ptr<Material> materialSelectedInList = nullptr;
    //a mesh pick from the object pane, which the list follows. Carried on a member because the object pane
    //is drawn after the list, so it is consumed on the next frame
    std::shared_ptr<const Material> selectedMeshMaterial = nullptr;

    //creates the copy, points the mesh at it, opens its window
    void beginAlteredMaterialEdit(Model* model, int32_t meshIndex);

    //the Revert button: discard the alteration and put the mesh back on what it had
    void revertAlteredMaterialEdit();
    void resetModelMaterials(Model* model);

    //the panel is going away for another reason. The alteration stands, we just let go of it
    void releaseAlteredMaterialEdit();

    //owns the Logger line buffer previewing a picked Emitter's spawn volume/velocity/despawn extents
    uint32_t particleEmitterDebugLineBufferId = 0;

    void clearParticleEmitterDebugBuffer();
    uint32_t lightDebugLineBufferId = 0;

    void clearLightDebugBuffer();

    // If selected object has line visualization, we this method will render it
    void renderSelectedObjectLineVisualization();

    std::vector<EditorCommand> pendingCommands;//in the order they were asked for
    void queueRemovalOfPickedObject();
    //commands fail a tick after the click, past the panel that queued them, so this goes to the debug output
    void reportCommandFailure(const std::string &message);
    //every add command ends here: 0 means the API refused it
    void finishAdd(const EditorCommand &command, uint32_t addedObjectID);
    GUILayer* guiLayerAt(size_t layerIndex);
    void applyRevertAlteredMaterial(const EditorCommand &command);
    void forgetRemovedModelTree(Model *model);
    void forgetRemovedObject(uint32_t objectID);

public:
    bool showNodeGraph = false;
    PipelineExtension *pipelineExtension = nullptr;
    NodeGraph* nodeGraph = nullptr;
    ImGuiHelper *imgGuiHelper = nullptr;
    //Declared after imgGuiHelper on purpose: PreviewRenderer's constructor needs imgGuiHelper already built (to
    //share its font atlas for the bone-preview's dedicated ImGui context), and members are destroyed in reverse
    //declaration order, so previewRenderer (which tears down that dedicated context) is guaranteed to be
    //destroyed before imgGuiHelper is -- matching the ordering the code relied on before this was extracted.
    std::unique_ptr<PreviewRenderer> previewRenderer;
    ImGuiRequest* request = nullptr;

    /**
     * Asset side work that rewrites LOD ranges or writes a model back out. A render list carries a level index
     * into the mesh and the culling threads read the baked occluders, so none of this may happen while the
     * panel is being drawn. It is collected here and drained from applyDeferredAssetChanges, which World::play
     * calls before the tick starts, so the ranges are already rebuilt when culling reads them later that frame.
     */
    struct LodRegenerationRequest {
        std::shared_ptr<ModelAsset> modelAsset;
        bool clearOverrides = false;//back to the project options, otherwise recalibrate what it already has
        //-1 when this is not a triangle target request, otherwise the level whose count was typed
        int32_t triangleTargetLevel = -1;
        float triangleTargetRatio = 0.0f;
        //-1 when this is not a step settings request, otherwise the level whose presence or limits were typed
        int32_t stepSettingsLevel = -1;
        float stepPresence = 0.0f;
        LodPixels stepLimits;
        float switchDistanceFactor = 0.0f;//zero when this is not a factor request
    };
    std::vector<LodRegenerationRequest> pendingLodRequests;
    std::set<std::shared_ptr<ModelAsset>> pendingAssetSaves;//a set, a world save and the panel can ask for the same asset
    bool worldSaveRequested = false;
    std::string pendingWorldSaveName;//copied at the click, the name box can change before the save runs
    bool modelConversionRequested = false;

    //suggestions for the tag inputs, filled at the first editor frame. Only grows, so a tag nobody uses any more stays until restart
    std::set<std::string> knownTags;
    bool knownTagsCollected = false;
    std::vector<PipelineStageTags> pipelineStageTags;
    std::vector<std::string> suggestedTags;//player camera stage tags an object can add itself, no player attachment or picked_object

    //the packer lives in GameEngine, and only while it runs
    PackageBuilder *activePackage = nullptr;
    bool exportRequested = false;//starts once the world save it waits for is done
    bool showExportWindow = false;
    char exportPathBuffer[256] = "./Export/Data.pak";
    std::string exportReleaseStartingWorld;//read when the confirmation opens, empty if Release.xml has none
    bool exportFromCurrentWorld = false;
    std::string exportMessage;//a refusal, or how the last export ended
    std::vector<std::string> exportProblems;
    std::vector<std::string> exportSummary;
    static constexpr float EXPORT_WINDOW_WIDTH = 700.0f;

    GameObject* pickedObject = nullptr;
    //World calls this for every change to which material a world mesh shows, the list has no other way to know
    void markMaterialListDirty() {
        materialListDirty = true;
    }

    GameObject* pendingPickedObject = nullptr;
    bool hasPendingPick = false;
    uint32_t pickedObjectID = 0xFFFFFFFF;
    Attachable* objectToAttach = nullptr;

    char worldSaveNameBuffer[256] = {0};
    char quitWorldNameBuffer[256] = {0};
    char objectFilterBuffer[128] = {0};
    char extensionNameBuffer[32] = {0};
    std::string shownExtensionParametersName;//tracks which extension's parameters are currently mirrored in startingPlayer.parameters

    char cameraExtensionNameBuffer[32] = {0};//selected csm type in the "Add Camera Rig" creation combo

    std::weak_ptr<GraphicsPipeline> fallbackPipeline;//editor only pipeline the world fell back to, reasons are shown while it is the one rendering
    std::vector<std::string> fallbackReasons;
    long pipelineTrialTimerID = 0;//0 is no trial, the Keep or Revert popup is open while there is one

    Editor(World* world);
    ~Editor();
    bool generateEditorElementsForParameters(std::vector<LimonTypes::GenericParameter> &runParameters, uint32_t index);

    //the LOD panel asks for these while it is being drawn, they run at the next frame boundary
    void requestLodRegeneration(std::shared_ptr<ModelAsset> modelAsset, bool clearOverrides);
    void requestLodTriangleTarget(std::shared_ptr<ModelAsset> modelAsset, size_t levelIndex, float targetRatio);
    void requestLodStepSettings(std::shared_ptr<ModelAsset> modelAsset, size_t levelIndex, float presence, const LodPixels &limits);
    void requestLodSwitchDistanceFactor(std::shared_ptr<ModelAsset> modelAsset, float factor);
    void requestAssetSave(std::shared_ptr<ModelAsset> modelAsset);
    //assets first, so the log only says successful when the world and everything it uses reached disk. False if either failed
    bool saveWorldFile(const std::string &worldName, bool allAssetsSaved);

    //while it is true the editor is locked: no leaving editor mode, no quitting, no edits
    bool isPacking() const {
        return activePackage != nullptr;
    }

    void startExport();

    void drawExportWindow();

    void drawWorldStatistics() const;
    static void drawAabbText(const char *label, const glm::vec3 &aabbMin, const glm::vec3 &aabbMax);

    void requestModelConversionToBinary() {
        modelConversionRequested = true;
    }

    //World calls these at the start of every tick, before anything reads the world. Commands first, a save in the same frame must see them
    void applyPendingCommands();
    void applyDeferredAssetChanges();
    ImGuiImageWrapper* renderModelPreview(Model* model, int32_t forcedLodLevel, uint32_t width, uint32_t height, ModelPreviewPlayback &playback, std::shared_ptr<GraphicsProgram> graphicsProgram);
    LodComparisonImages renderLodComparison(Model* model, int32_t forcedLodLevel, uint32_t designSizePixels, std::shared_ptr<GraphicsProgram> graphicsProgram);
    void renderEditor(std::shared_ptr<GraphicsProgram> graphicsProgram);
    //World calls this every frame, editor shown or not, so occlusion_debugReverse works with the editor closed
    void renderOcclusionDebugOverlay(const std::shared_ptr<GraphicsProgram> &graphicsProgram) const;
    bool hasRenderWork() const;//false means World::ImGuiFrameSetup would draw nothing
    void applyPendingPick();

    void addGUITextControls();
    void addGUIImageControls();
    void addGUIButtonControls();
    void addGUIAnimationControls();
    void addGUILayerControls();
    void addParticleEmitterEditor(const glm::vec3 &newObjectPosition);
    void addSkyBoxControls();
    void drawNodeEditor();
    void createNodeGraph();
    //for when no render pipeline could be loaded, the node editor is where it gets rebuilt
    void showPipelineFallback(const std::shared_ptr<GraphicsPipeline> &fallbackPipeline, const std::vector<std::string> &reasons);

    void update(InputHandler &inputHandler);

    //called by World::switchPlayer when leaving editor mode
    void onEditorDisabled();

    //both do nothing before the editor was first shown
    void addKnownTag(const std::string &tag);
    //World calls it for every pipeline it starts using, nothing after this sees the pipeline
    void extractPipelineStages(GraphicsPipeline &pipeline);

private:
    void collectKnownTags();

    void buildTreeFromAllGameObjects();
    void putPickReferencedObjectButton(GameObject* referencedObject, const std::string& label);
    std::unique_ptr<ClosestNotMeConvexResultCallback> convexSweepTestDown(Model * selectedObject) const;
    void addAnimationDefinitionToEditor();
    void renderAnimationDefinitionWindow();
    void cancelAnimationDefinitionFor(uint32_t objectID);
    void saveAnimationDefinitionPoseFor(uint32_t objectID);//call after every editor move of the object
    void startAnimationDefinition(AnimationSequenceInterface *sequence);
    void discardAnimationDefinition(bool reapply);
    void editActiveCustomAnimation(Renderable *animatedObject);
    void createObjectTreeRecursive(Attachable *attachable, uint32_t pickedObjectID,
                                          ImGuiTreeNodeFlags nodeFlags, ImGuiTreeNodeFlags leafFlags,
                                          std::vector<uint32_t> parentage,
                                          const std::string& filterText,
                                          const std::unordered_set<uint32_t>& filteredVisibleIDs);

    bool isListedUnderParent(const Attachable *attachable) const;

    bool buildFilteredVisibleIDs(Attachable *attachable, const std::string& filterText,
                                 std::unordered_set<uint32_t>& visibleIDs);

    void loadNodeGraphFile(const std::string &fileName);
    std::vector<NodeType*> buildAvailableNodeTypes();
};




#endif //LIMONENGINE_EDITOR_H
