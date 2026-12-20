//
// Created by engin on 19.12.2026.
//

#ifndef LIMONENGINE_ASSETTREEELEMENTHANDLE_H
#define LIMONENGINE_ASSETTREEELEMENTHANDLE_H

#include <string>
#include "AssetTreeManager.h"

//an element of the asset tree that survives a refresh. The tree makes, writes and deletes them: after a refresh it
//points each at the new node, or clears it if the file is gone
class AssetTreeElementHandle {
    friend class AssetTreeManager;

    std::string path;
    const AssetTreeManager::AvailableAssetsNode* node = nullptr;//in the full tree, a filtered copy is gone after a refresh

    AssetTreeElementHandle() = default;
    ~AssetTreeElementHandle() = default;

public:
    AssetTreeElementHandle(const AssetTreeElementHandle &other) = delete;//the tree's list holds this address
    AssetTreeElementHandle &operator=(const AssetTreeElementHandle &other) = delete;

    bool isSet() const {
        return node != nullptr;
    }

    const std::string &getPath() const {
        return path;
    }

    std::string getName() const {
        if (node == nullptr) {
            return "";
        }
        return node->name;
    }
};


#endif //LIMONENGINE_ASSETTREEELEMENTHANDLE_H
