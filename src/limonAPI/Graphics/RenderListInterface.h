//
// Created by Engin Manap on 30/11/2026.
//

#ifndef LIMONENGINE_RENDERLISTINTERFACE_H
#define LIMONENGINE_RENDERLISTINTERFACE_H

#include <cstdint>

class GraphicsProgram;

enum class RenderOrder { FRONT_TO_BACK, BACK_TO_FRONT };

//no standard library types in here, plugins built with another toolchain see them with a different layout
//the engine owns all of these, plugins can't delete them

/**
 * The visible instances of one mesh at one LOD, drawn with one draw call.
 * A group bigger than the model index batch comes as several groups in a row, one per batch.
 * Only valid inside the loop body that hands it out.
 */
class MeshInstanceGroup {
public:
    virtual void draw(GraphicsProgram *program) = 0;//a group can be skipped, or drawn more than once

    virtual const char* getMeshName() const = 0;//valid as long as the group
    virtual uint32_t getLod() const = 0;
    virtual bool isAnimated() const = 0;

    virtual uint32_t getObjectCount() const = 0;
    virtual uint32_t getWorldObjectID(uint32_t objectIndex) const = 0;//the ID LimonAPI uses. exits past getObjectCount

protected:
    virtual ~MeshInstanceGroup() = default;
};

//the same, all with one material
class MeshInstanceGroupWithMaterial : public MeshInstanceGroup {
public:
    virtual bool isMaterialDifferentFromPreviousGroup() const = 0;//true for the first group
    virtual const char* getMaterialName() const = 0;//valid until the next call
    virtual uint32_t getMaterialIndexInUBO() const = 0;

protected:
    ~MeshInstanceGroupWithMaterial() override = default;
};

//lets range-for walk a sequence, and ends the walk when the loop is left, break and return included
template<typename Sequence, typename Group>
class InstanceGroupRange {
    Sequence* sequence;

public:
    class Iterator {
        Sequence* sequence;
        Group* group;

    public:
        Iterator(Sequence* sequence, Group* group) : sequence(sequence), group(group) {}

        Group& operator*() const {
            return *group;
        }

        Iterator& operator++() {
            group = sequence->next();
            return *this;
        }

        bool operator!=(const Iterator &other) const {
            return group != other.group;
        }
    };

    explicit InstanceGroupRange(Sequence* sequence) : sequence(sequence) {}
    InstanceGroupRange(const InstanceGroupRange&) = delete;
    InstanceGroupRange& operator=(const InstanceGroupRange&) = delete;

    ~InstanceGroupRange() {
        sequence->end();
    }

    Iterator begin() {
        return Iterator(sequence, sequence->next());
    }

    Iterator end() {
        return Iterator(sequence, nullptr);
    }
};

//what the ranges walk, plugins use the helpers on RenderListInterface instead
class MeshInstanceGroupSequence {
    template<typename Sequence, typename Group> friend class InstanceGroupRange;

protected:
    virtual MeshInstanceGroup* next() = 0;//nullptr ends the walk
    virtual void end() = 0;
    virtual ~MeshInstanceGroupSequence() = default;
};

class MeshInstanceGroupWithMaterialSequence {
    template<typename Sequence, typename Group> friend class InstanceGroupRange;

protected:
    virtual MeshInstanceGroupWithMaterial* next() = 0;//nullptr ends the walk
    virtual void end() = 0;
    virtual ~MeshInstanceGroupWithMaterialSequence() = default;
};

/**
 * for (MeshInstanceGroupWithMaterial& group : renderList->groupByMeshAndMaterial()) {
 *     group.draw(program);
 * }
 * Only one walk at a time, over all lists: they share the model index UBO, a second one exits.
 */
class RenderListInterface {
protected:
    virtual MeshInstanceGroupSequence* beginGroupByMeshIgnoringMaterials(RenderOrder renderOrder) = 0;
    virtual MeshInstanceGroupWithMaterialSequence* beginGroupByMeshAndMaterial(RenderOrder renderOrder) = 0;
    virtual MeshInstanceGroupWithMaterialSequence* beginGroupEachMeshInstanceSeparately(RenderOrder renderOrder) = 0;
    virtual RenderOrder getStageRenderOrder() const = 0;

public:
    virtual bool isEmpty() const = 0;//nothing of the stage's tags was culled in for this camera

    //a program that needs a material exits when it draws these
    InstanceGroupRange<MeshInstanceGroupSequence, MeshInstanceGroup> groupByMeshIgnoringMaterials() {
        return InstanceGroupRange<MeshInstanceGroupSequence, MeshInstanceGroup>(beginGroupByMeshIgnoringMaterials(getStageRenderOrder()));
    }

    InstanceGroupRange<MeshInstanceGroupSequence, MeshInstanceGroup> groupByMeshIgnoringMaterials(RenderOrder renderOrder) {
        return InstanceGroupRange<MeshInstanceGroupSequence, MeshInstanceGroup>(beginGroupByMeshIgnoringMaterials(renderOrder));
    }

    InstanceGroupRange<MeshInstanceGroupWithMaterialSequence, MeshInstanceGroupWithMaterial> groupByMeshAndMaterial() {
        return InstanceGroupRange<MeshInstanceGroupWithMaterialSequence, MeshInstanceGroupWithMaterial>(beginGroupByMeshAndMaterial(getStageRenderOrder()));
    }

    InstanceGroupRange<MeshInstanceGroupWithMaterialSequence, MeshInstanceGroupWithMaterial> groupByMeshAndMaterial(RenderOrder renderOrder) {
        return InstanceGroupRange<MeshInstanceGroupWithMaterialSequence, MeshInstanceGroupWithMaterial>(beginGroupByMeshAndMaterial(renderOrder));
    }

    //one mesh of one object per group, so one draw call each. An object with several meshes comes several times, not together
    InstanceGroupRange<MeshInstanceGroupWithMaterialSequence, MeshInstanceGroupWithMaterial> groupEachMeshInstanceSeparately() {
        return InstanceGroupRange<MeshInstanceGroupWithMaterialSequence, MeshInstanceGroupWithMaterial>(beginGroupEachMeshInstanceSeparately(getStageRenderOrder()));
    }

    InstanceGroupRange<MeshInstanceGroupWithMaterialSequence, MeshInstanceGroupWithMaterial> groupEachMeshInstanceSeparately(RenderOrder renderOrder) {
        return InstanceGroupRange<MeshInstanceGroupWithMaterialSequence, MeshInstanceGroupWithMaterial>(beginGroupEachMeshInstanceSeparately(renderOrder));
    }

protected:
    virtual ~RenderListInterface() = default;
};

#endif //LIMONENGINE_RENDERLISTINTERFACE_H
