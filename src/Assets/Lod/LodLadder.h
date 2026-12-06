//
// Created by engin on 25.09.2026.
//

#ifndef LIMONENGINE_LODLADDER_H
#define LIMONENGINE_LODLADDER_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <glm/glm.hpp>

#include "LodGenerator.h"

namespace OptionsUtil {
    class Options;
}

//why a step has no mesh, so the panel can say so instead of hiding the step
enum class LodSkipReason : uint8_t {
    NONE,
    NO_GAIN,        //it barely improved on the step before it, so it would cost an index range for nothing
    NOTHING_FITS,   //even the smallest simplification breaks a limit at this step's distance
    EMPTY           //simplified down to no triangles at all
};

//which of the five limits refused a candidate, so the panel can say what to raise for more simplification
enum class LodLimitKind : uint8_t {
    NONE,           //nothing refused, the search reached its coarsest error
    SURFACE,
    OUTLINE,
    HOLES,
    TEXTURE,
    NORMAL,
    FILLED
};

//the five ways a level can differ from the original, in screen pixels at the level's own distance. As limits a
//negative value switches that check off, as a measurement it is what the level actually showed
struct LodPixels {
    float surface = 0.0f;   //how far the visible surface moved, a uv slide included
    float outline = 0.0f;   //how far the silhouette moved, in the worst view
    float holes = 0.0f;     //widest place where something behind shows through, lost coverage included
    float filled = 0.0f;    //widest place drawn over where something behind showed through, a closed window or gained coverage
    float texture = 0.0f;   //widest place where the uv jumped to another part of the texture
    float normal = 0.0f;    //widest place whose shading changed past LOD_normalDeviation

    bool operator==(const LodPixels &other) const {
        return surface == other.surface && outline == other.outline && holes == other.holes && filled == other.filled &&
               texture == other.texture && normal == other.normal;
    }
#ifdef CEREAL_SUPPORT
    template<class Archive>
    void serialize(Archive &archive) {
        archive(surface, outline, holes, filled, texture, normal);
    }
#endif
};

//what was asked of one step and what came out. A welded twin is this step's second outcome, not a step of its own
struct LodStep {
    //asked for, from the options
    float presence = 0.0f;           //reference pixels the model's largest side covers where this step starts. The limits are judged at exactly this size
    float distance = 0.0f;           //meters where the model as authored has that presence, derived from it and never stored
    LodPixels limits;
    float triangleTarget = 0.0f;     //what the project hopes this step keeps, reported but never used to decide
    float requestedRatio = 0.0f;     //triangle share typed in the editor, overrides the limits for this model
    bool userSet = false;            //the gain rule steps aside for these: a 2% saving may be exactly the point

    struct Outcome {
        bool built = false;
        LodSkipReason skipReason = LodSkipReason::NONE;
        float targetError = 0.0f;        //what the generator was handed, so this mesh can be rebuilt exactly
        uint32_t triangleCount = 0;
        uint32_t meshLodIndex = 0;       //the index range every mesh built for it
        float achievedRatio = 0.0f;
        LodPixels measured;              //zero for a step nothing could measure
        bool clipped = false;            //the check ran below screen size because of LOD_calibrationMaxResolution
        LodLimitKind stoppedBy = LodLimitKind::NONE;//what refused the next coarser candidate the search tried
        uint32_t meshRefusals = 0;       //bit per LodLimitKind that refused a mesh, when no mesh passed. No single limit stopped it, so stoppedBy is NONE
        int32_t filledByMesh = -1;       //the model's mesh whose own filled error is measured.filled, -1 when the whole model's is
        std::vector<float> meshTargetErrors;//MeshGeometry order, zero keeps that mesh original. targetError is only the largest

#ifdef CEREAL_SUPPORT
        template<class Archive>
        void serialize(Archive &archive) {
            archive(built, skipReason, targetError, triangleCount, meshLodIndex, achievedRatio, measured, clipped, stoppedBy,
                    filledByMesh, meshTargetErrors, meshRefusals);
        }
#endif
    };
    Outcome structure;
    Outcome welded;

#ifdef CEREAL_SUPPORT
    template<class Archive>
    void serialize(Archive &archive) {
        archive(presence, limits, triangleTarget, requestedRatio, userSet, structure, welded);
    }
#endif
};

//how a camera role judges one kind of error: not at all, against the step's limit, or against a fixed number of
//its own pixels at the object
enum class LodErrorRule : uint8_t {
    OFF,
    STEP,
    FIXED
};

struct LodErrorDeclaration {
    LodErrorRule rule = LodErrorRule::STEP;
    float fixedPixels = 0.0f;
};

//what each kind of error means to the camera drawing the level. A fixed rule is checked past the switch too, the
//step limits only hold where the step was judged
struct LodErrorDeclarations {
    LodErrorDeclaration surface;
    LodErrorDeclaration outline;
    LodErrorDeclaration holes;
    LodErrorDeclaration filled;
    LodErrorDeclaration texture;
    LodErrorDeclaration normal;

    static LodErrorDeclarations forPlayer();
    //a depth pass draws only coverage. Surface would show too, but the receiver's normal offset is tuned, not a
    //bound, and holding levels to it took away all shadow LOD
    static LodErrorDeclarations forShadow();
    //a hole only lets something behind be drawn, gained coverage culls what is visible. Outline mixes the two
    static LodErrorDeclarations forOccluder(float filledPixels);
    bool hasFixedRules() const;
};

struct LodSelectionContext {
    float hysteresis = 0.0f;
    long forceLevel = -1;
    bool isShadowCamera = false;    //depth only, so welded outcomes may be drawn
    float objectDistance = 1.0f;
    float objectScale = 1.0f;
    //with measuredErrors objectDistance is the camera's pixel at the object in reference distance, shadowMapTexel
    //the map's texel in the same unit
    bool measuredErrors = false;
    float shadowMapTexel = 0.0f;
    LodErrorDeclarations errorDeclarations = LodErrorDeclarations::forPlayer();
};

//one model's LOD steps and where each one is used. Never include ModelAsset or MeshAsset here, taking plain
//geometry is what lets a scratch tool drive this against a corpus
class LodLadder {
public:
    //the meshes of a model are scored together in one space: either the vertices already carry the node
    //transform, or transform places them there (an animated mesh in its bind pose). The simplifier works on the
    //mesh as stored, its error is relative to the mesh's own size
    struct MeshGeometry {
        const std::vector<glm::vec3> *vertices = nullptr;
        const std::vector<glm::vec3> *normals = nullptr;
        const std::vector<glm::vec2> *textureCoordinates = nullptr;
        const glm::mat4 *transform = nullptr;   //null when the vertices are already placed
        const uint16_t *indices = nullptr;   //the LOD0 range
        const std::vector<glm::lowp_uvec4> *boneIDs = nullptr;   //null for a static mesh
        const std::vector<glm::vec4> *boneWeights = nullptr;
        size_t indexCount = 0;
        uint32_t sourceMeshIndex = 0;   //the model's own index, empty meshes are left out so the position here can differ
        //what the asset already computed, so telling one version of a mesh from another costs no walk
        glm::vec3 aabbMin = glm::vec3(0.0f);
        glm::vec3 aabbMax = glm::vec3(0.0f);
    };

    //what one mesh has to build, in mesh LOD index order. Index 0 is the original and is never in here
    struct LevelPlan {
        float targetError = 0.0f;
        bool silhouetteOnly = false;
        std::vector<float> meshTargetErrors;//MeshGeometry order, the model splits it into one plan per mesh. Never stored by a mesh

        bool operator==(const LevelPlan &other) const {
            return targetError == other.targetError && silhouetteOnly == other.silhouetteOnly;
        }
#ifdef CEREAL_SUPPORT
        template<class Archive>
        void serialize(Archive &archive) {
            archive(targetError, silhouetteOnly);
        }
#endif
    };

    //EDITOR_CHANGE measures whatever the cache can not supply even with LOD_calibrate off, FULL_RECALIBRATE
    //drops the cache outright
    enum class BuildMode { NORMAL, EDITOR_CHANGE, FULL_RECALIBRATE };

    //storeIsBinary marks an asset whose levels live in its own file, so it never reads or writes a sidecar
    void bindAsset(const std::string &newAssetPath, const std::string &newFlipAxes, bool newSkinned,
                   bool newStoreIsBinary);

    //project defaults and search settings. Read once per build, so an option change is picked up on reload
    void readSettings(OptionsUtil::Options *options);

    void build(const std::vector<MeshGeometry> &meshes, BuildMode buildMode, std::vector<LevelPlan> &outPlan);

    //builds the simplifier inputs if they are not built yet. Preparing them is the expensive part, so a load
    //that changes nothing never gets here
    void prepareGenerators(const std::vector<MeshGeometry> &meshes);

    //records the share only, the next build finds the simplification that lands there. Caller rebuilds after
    void requestTriangleTarget(size_t stepIndex, float targetRatio);

    //the step's presence and limits for this model alone. Like a typed share, the first edit hands the whole
    //ladder to the model: no project option applies to it again until clearOverrides. Caller rebuilds after
    void requestStepSettings(size_t stepIndex, float presence, const LodPixels &limits);

    //every level of this model switches this many times farther. Levels stay as they are, so nothing rebuilds,
    //and the project steps still apply
    void requestSwitchDistanceFactor(float factor);

    //back to the project defaults, dropping this model's own targets. Leaves the step list empty, so the caller
    //calls readSettings again before rebuilding
    void clearOverrides();

    //coarsest step this camera admits, as a mesh LOD index. previousLevel is the dead band, so an object sitting
    //on a threshold doesn't flip every frame
    uint32_t selectLevel(const LodSelectionContext &context, uint32_t previousLevel) const;

    //options count levels as if every step was built: 0 original, then each visual step, then each shadow step.
    //Slots skip what this model didn't build, so a raw option value lands on a different step per model
    uint32_t getMeshLodIndexForFullLadderLevel(uint32_t fullLadderLevel) const;

    float getReferencePixelsPerMeter() const {
        return referencePixelsPerMeter;
    }

    //largest side of the model as authored, zero until the first build
    float getAuthoredExtent() const {
        return authoredExtent;
    }

    float getSwitchDistanceFactor() const {
        return switchDistanceFactor;
    }

    const std::vector<LodStep> &getSteps() const {
        return steps;
    }

    uint32_t getOriginalTriangleCount() const {
        return originalTriangleCount;
    }

    //how many index ranges the meshes hold, the original included
    uint32_t getMeshLodCount() const {
        return meshLodCount;
    }

    //true once the model owns its steps: distances, limits and shares all its own, the project options ignored
    bool hasOverrides() const {
        return overridesPresent;
    }

    //edits only change memory until the asset is saved, by the panel or by a world save
    bool hasUnsavedChanges() const {
        return unsavedChanges;
    }

    //a binary is saved by writing the whole asset, so this is cleared from outside
    void clearUnsavedChanges() {
        unsavedChanges = false;
    }

    //writes the targets to a source asset's sidecar. Does nothing for a binary or when nothing changed
    bool saveIntent();

    //the prepared simplifier inputs for one mesh, in the order they were handed to build
    const LodGenerator *getGenerator(size_t meshIndex) const {
        return meshIndex < generators.size() ? generators[meshIndex].get() : nullptr;
    }

#ifdef CEREAL_SUPPORT
    template<class Archive>
    void serialize(Archive &archive) {
        archive(steps, originalTriangleCount, meshLodCount, builtSettingsHash, overridesPresent, switchDistanceFactor);
    }
#endif

private:
    //indices and what they look like at the step's distance, so nothing is re-described between generating and
    //measuring
    struct Candidate {
        std::vector<std::vector<uint16_t>> meshIndices;
        size_t triangleCount = 0;
        bool silhouetteOnly = false;     //welded, so its uvs and normals are not what it would be drawn with
        LodPixels measured;
        bool clipped = false;
        LodLimitKind failedBy = LodLimitKind::NONE;
        int32_t filledByMesh = -1;
    };

    struct View {
        glm::vec3 right;
        glm::vec3 up;
        glm::vec3 forward;
    };

    //what the nearest surface shows at each pixel. A mesh without uvs or normals leaves its pixels unmarked, so
    //nothing is compared against an attribute that doesn't exist
    struct RasterTarget {
        std::vector<float> depth;
        std::vector<glm::vec2> textureCoordinates;
        std::vector<glm::vec3> normals;
        std::vector<float> positionPerUv;   //model units per uv unit of the mesh drawn there, zero without uvs
        std::vector<uint8_t> attributeMask;

        void reset(uint32_t resolution);
    };
    static const uint8_t RASTER_HAS_UV = 1;
    static const uint8_t RASTER_HAS_NORMAL = 2;

    void appendDefaultSteps();
    void readStepsFromOptions(OptionsUtil::Options *options);
    //every step's distance from its presence, the model's extent and the reference screen. Selection and
    //calibration both read the distance, so it has to follow any of the three
    void deriveStepDistances();
    static float computeExtent(const std::vector<MeshGeometry> &meshes);
    void computeSettingsHash();
    //the coarse steps get a welded twin, depth cameras use the original and the finer steps as they are
    bool isWeldedStep(size_t stepIndex) const;

    static size_t countTriangles(const std::vector<MeshGeometry> &meshes);
    //the user's limits at this reach, read between the two steps around it. False before the first step
    bool toleranceAt(float reach, float objectScale, LodPixels &tolerance) const;
    //a negative limit isn't checked, it stays negative
    static float limitBetween(float nearLimit, float farLimit, const LodStep &nearer, const LodStep *farther,
                              float stepFraction, float unscaledReach);
    //only the kinds the context declares with this rule. limits are the step's at reach, a fixed rule brings its own
    static bool errorsHidden(const LodPixels &limits, const LodPixels &measured, float switchDistance, float reach,
                             const LodSelectionContext &context, LodErrorRule rule);
    static bool isDeclaredErrorHidden(const LodErrorDeclaration &declaration, LodErrorRule rule, float stepLimit,
                                      float error, bool countedOnGrid, bool roundsToTexel, float switchDistance,
                                      float reach, float shadowMapTexel, bool &anyChecked);
    //anyChecked is only ever set, never cleared
    static bool isErrorHidden(float limit, float error, bool countedOnGrid, bool roundsToTexel, float switchDistance,
                              float reach, float shadowMapTexel, bool &anyChecked);
    void generateCandidate(const std::vector<MeshGeometry> &meshes, LodGenerator::GeneratorKind kind,
                           float targetError, Candidate &candidate) const;
    //coarsest target error whose candidate keeps at most this many triangles. Free, nothing is rendered
    float bisectForTriangleCount(const std::vector<MeshGeometry> &meshes, float wantedTriangles,
                                 Candidate &outBest) const;
    void generateCandidateWithErrors(const std::vector<MeshGeometry> &meshes, LodGenerator::GeneratorKind kind,
                                     const std::vector<float> &meshErrors, Candidate &candidate) const;
    bool passesStep(const std::vector<MeshGeometry> &meshes, const LodStep &step, Candidate &candidate) const;
    //coarsest simplification that passes every limit of the step at its distance, or why there is none
    bool searchStep(const std::vector<MeshGeometry> &meshes, const LodStep &step, LodGenerator::GeneratorKind kind,
                    size_t originalTriangles, LodStep::Outcome &outOutcome) const;
    //lands on a triangle share typed in the editor instead of the limits. Measures what it got, so the panel
    //still shows the cost
    bool buildForTriangleShare(const std::vector<MeshGeometry> &meshes, const LodStep &step, float share,
                               size_t originalTriangles, LodStep::Outcome &outOutcome) const;
    static void fillOutcome(const Candidate &candidate, float targetError, size_t originalTriangles,
                            LodStep::Outcome &outOutcome);
    //the only place that decides whether an outcome is kept
    bool acceptOutcome(const LodStep &step, size_t previousTriangleCount, LodStep::Outcome &outcome) const;
    void buildOneLadder(const std::vector<MeshGeometry> &meshes, LodGenerator::GeneratorKind kind,
                        size_t originalTriangles, const std::vector<LodStep> &cachedSteps, bool generationAllowed,
                        uint32_t &outMeasuredCount);
    //every step either built or carrying a reason it could not be, so nothing is left to look up
    bool isLadderComplete() const;
    //the developer's targets, which outlive any change to the search
    void loadIntent();
    //a cached step asked for the same thing describes the same mesh, so its outcome is taken as it is
    static bool findCachedOutcome(const std::vector<LodStep> &cachedSteps, const LodStep &step,
                                  bool welded, LodStep::Outcome &outOutcome);
    void assignMeshLodIndices(std::vector<LevelPlan> &outPlan);

    //renders the candidate against the original from fourteen directions, at the size it has on the reference
    //screen at this distance, and fills what differs. True when every limit holds
    bool measureCandidate(const std::vector<MeshGeometry> &meshes, float distance, const LodPixels &limits,
                          Candidate &candidate) const;
    //each changed mesh rendered alone, raising measured.filled to the worst of them. False when that is past the limit
    bool measureFilledAlone(const std::vector<MeshGeometry> &meshes, float distance, const LodPixels &limits,
                            Candidate &candidate) const;
    static void buildViews(std::vector<View> &views);
    static float averagePositionPerUv(const MeshGeometry &mesh);
    static float largestRegionWidth(std::vector<uint8_t> &damaged, uint32_t resolution);
    static void rasterize(const std::vector<MeshGeometry> &meshes, const Candidate *candidate, const View &view,
                          const glm::vec3 &center, float scale, uint32_t resolution,
                          const std::vector<float> &meshPositionPerUv, RasterTarget &target);

    std::vector<LodStep> steps;
    float authoredExtent = 0.0f;
    float switchDistanceFactor = 1.0f;
    uint32_t originalTriangleCount = 0;
    uint32_t meshLodCount = 1;
    std::vector<std::unique_ptr<LodGenerator>> generators;//prepared inputs, reused by every candidate and mesh
    //our own copy of every mesh's LOD0 range: building a mesh's levels appends to the buffer the caller handed
    //us, and a generator holding a pointer into it would be left reading freed storage
    std::vector<std::vector<uint16_t>> sourceIndices;

    std::string assetPath;
    std::string flipAxes;
    bool skinned = false;           //no welded levels: a position weld merges vertices with different weights
    bool overridesPresent = false;
    bool storeIsBinary = false;
    bool unsavedChanges = false;

    bool calibrationEnabled = true;
    uint32_t searchSteps = 7;
    uint32_t maximumResolution = 2048;
    uint32_t referenceHeight = 1080;
    float referenceFov = 60.0f;
    float referencePixelsPerMeter = 935.3f;//at one meter, derived from the two above, never part of the cache key
    bool shadowWeldedLevels = true;
    uint32_t shadowWeldedFromLevel = 2;
    float normalDeviation = 0.2f;
    float boneWeightDeviation = 0.5f;
    uint64_t settingsHash = 0;
    uint64_t builtSettingsHash = 0;//what the outcomes above were produced under, so a settings change drops them
};

#endif //LIMONENGINE_LODLADDER_H
