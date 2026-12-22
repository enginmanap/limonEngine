//
// Created by Engin Manap on 2/12/2026.
//

#ifndef LIMONENGINE_WORLDRENDERSOURCE_H
#define LIMONENGINE_WORLDRENDERSOURCE_H

#include <vector>
#include <string>
#include <memory>
#include <unordered_map>
#include "PipelineRenderContext.h"
#include "../VisibilityRequest.h"

class World;
class GraphicsInterface;
class GraphicsProgram;
class RenderList;

//what render methods draw of the world: the render lists of their camera and tags, and the content the context hands out
class WorldRenderHolder {
    World& world;//sky, grid and player are replaced at runtime, so they are read through it
    GraphicsInterface* graphicsWrapper;
    PipelineRenderContext renderContext;

    static const RenderList* findRenderListForTags(const std::unordered_map<std::vector<uint64_t>, RenderList, VisibilityRequest::uint64_vector_hasher> &renderLists,
                                                   const std::vector<HashUtil::HashedString> &tags);

public:
    WorldRenderHolder(World& world, GraphicsInterface* graphicsWrapper)
            : world(world), graphicsWrapper(graphicsWrapper), renderContext(graphicsWrapper, this) {}

    WorldRenderHolder(const WorldRenderHolder&) = delete;//the context points back here
    WorldRenderHolder& operator=(const WorldRenderHolder&) = delete;

    PipelineRenderContext& fillRenderContext(const std::string &cameraName, const std::vector<HashUtil::HashedString> &tags, RenderOrder renderOrder,
                                             bool clearsOwnLayers, const std::shared_ptr<GraphicsProgram> &program, GraphicsPipelineStage* stage,
                                             bool withLists);//without, for the culling request: the cameras are known, their lists aren't culled yet

    uint64_t getTick() const;

    void drawLight(const PipelineRenderContext::CameraEntry &cameraEntry, const std::shared_ptr<GraphicsProgram> &renderProgram) const;
    bool hasWorldContent(WorldContent content) const;
    void drawWorldContent(WorldContent content, const std::shared_ptr<GraphicsProgram> &renderProgram) const;
    void drawFullScreenQuad(const std::shared_ptr<GraphicsProgram> &renderProgram) const;
};

#endif //LIMONENGINE_WORLDRENDERSOURCE_H
