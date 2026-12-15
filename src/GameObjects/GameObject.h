//
// Created by engin on 8.03.2018.
//

#ifndef LIMONENGINE_GAMEOBJECT_H
#define LIMONENGINE_GAMEOBJECT_H

#include <string>
#include <vector>

#include "limonAPI/LimonAPI.h"
#include "Editor/ImGuiRequest.h"
#include "Editor/ImGuiResult.h"
#include "Editor/EditorRenderable.h"
#include "Utils/HashUtil.h"
#include "Utils/TagEdits.h"

/**
 * This class is used to provide a polymorphic way of determining type and name of the object.
 */
class GameObject : public EditorRenderable {
    friend class TagSystem;//the only writer of tags and tagEdits
public:
    enum class ObjectTypes { PLAYER, LIGHT, MODEL, SKYBOX, TRIGGER, GUI_TEXT, GUI_IMAGE, GUI_BUTTON, GUI_ANIMATION, SOUND, MODEL_GROUP, PARTICLE_EMITTER, GPU_PARTICLE_EMITTER, CAMERA_RIG };

    virtual ObjectTypes getTypeID() const = 0;
    virtual std::string getName() const = 0;
    virtual ImGuiResult addImGuiEditorElements(const ImGuiRequest &request [[gnu::unused]]) override {ImGuiResult imGuiResult; return imGuiResult;};

    virtual void interact(LimonAPI *limonAPI [[gnu::unused]], std::vector<LimonTypes::GenericParameter> &interactionData [[gnu::unused]]) {};

    virtual uint32_t getWorldObjectID() const = 0;
    virtual ~GameObject() = default;

    bool hasTag(uint64_t hash) const {
        for (const HashUtil::HashedString& hashedString:tags) {
            if(hashedString.hash == hash) {
                return true;
            }
        }
        return false;
    }

    /**
     *
     * @return all tags, including hardcoded ones
     */
    const std::vector<HashUtil::HashedString>& getTags() const {
        return tags;
    }

    const std::vector<TagEdit> &getTagEdits() const {
        return tagEdits;
    }

protected:
    std::vector<TagEdit> tagEdits;//this object's own, saved with it. The resolved tags below are rebuilt from these
private:
    std::vector<HashUtil::HashedString> tags;//culling matches against this for every object, a list made each check a cache miss per tag

};

#endif //LIMONENGINE_GAMEOBJECT_H
