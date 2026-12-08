//
// Created by engin on 22.10.2016.
//

#ifndef LIMONENGINE_BONENODE_H
#define LIMONENGINE_BONENODE_H

#include <cstdint>
#include <string>

#include <glm/glm.hpp>

//one node of ModelAsset's skeleton. The skeleton is stored depth first, so a node's index is its bone ID and its parent comes before it
class BoneNode {
public:
    std::string name;
    glm::mat4 transformation = glm::mat4(1.0f);//local, what a pose keeps for a node the animation doesn't move
    glm::mat4 offset = glm::mat4(1.0f);//skinning offset, only for skinned nodes
    glm::mat4 parentOffset = glm::mat4(1.0f);//frame of the mesh it skins, only for skinned nodes. The bind pose puts the bone here
    int32_t parentIndex = -1;//-1 for the root
    uint32_t subtreeEnd = 0;//one past the last node under this one. The first child is the next index, the next child starts at a child's subtreeEnd
    bool skinned = false;//a mesh weights vertices to it

    template<class Archive>
    void serialize(Archive & archive){
        archive(name, transformation, offset, parentOffset, parentIndex, subtreeEnd, skinned);
    }
};


#endif //LIMONENGINE_BONENODE_H
