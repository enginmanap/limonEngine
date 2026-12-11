//
// Created by engin on 31.08.2016.
//

#include <set>
#include "AssetTreeManager.h"
#include <unordered_set>
#include <limits>

#include <assimp/config.h>

#include "ModelAsset.h"

#include <chrono>
#include <fstream>
#ifdef CEREAL_SUPPORT
#include <cereal/archives/binary.hpp>
#endif
#include "Lod/LodMetadata.h"
#include "AssimpFileSystemIO.h"
#include "../LimonFileSystem.h"
#include "../Utils/GLMUtils.h"
#include "Animations/AnimationAssimp.h"
#include "limonAPI/Graphics/GraphicsInterface.h"
#include "limonAPI/util/HashUtil.h"
#include "Animations/AnimationAssimpSection.h"
#include "../../libs/ImGui/imgui.h"

std::string ModelAsset::stripFlipSuffix(const std::string &path, bool &outFlipX, bool &outFlipY, bool &outFlipZ) {
    outFlipX = outFlipY = outFlipZ = false;
    size_t pos = path.rfind("?flip");
    if (pos == std::string::npos) {
        return path;
    }
    std::string suffix = path.substr(pos + 5);
    for (char c : suffix) {
        if (c == 'X') outFlipX = true;
        else if (c == 'Y') outFlipY = true;
        else if (c == 'Z') outFlipZ = true;
    }
    return path.substr(0, pos);
}

ModelAsset::ModelAsset(AssetManager *assetManager, uint32_t assetID, const std::vector<std::string> &fileList)
        : Asset(assetManager, assetID,
                fileList) {
    if (fileList.empty()) {
        std::cerr << "Model load failed because file name vector is empty." << std::endl;
        exit(-1);
    }
    name = stripFlipSuffix(fileList[0], flipX, flipY, flipZ);
    sourcePath = name;
    reverseWinding = (int(flipX) + int(flipY) + int(flipZ)) % 2 == 1;
    if (fileList.size() > 1) {
        std::cerr << "multiple files are sent to Model constructor, extra elements ignored." << std::endl;
    }
}

ModelAsset::ModelAsset(AssetManager *assetManager, const std::string &path)
        : Asset(assetManager, 0, {path}) {
    name = path;
}

const aiScene *ModelAsset::importScene(Assimp::Importer &assimpImporter, const std::string &path) {
    assimpImporter.SetPropertyBool("AI_CONFIG_IMPORT_FBX_EMBEDDED_TEXTURES_LEGACY_NAMING", true);
    assimpImporter.SetPropertyInteger(AI_CONFIG_PP_SLM_VERTEX_LIMIT, 65536);//faces are u16vec3, a bigger submesh wraps its indices and scrambles the mesh
    assimpImporter.SetIOHandler(new AssimpFileSystemIO());//the importer owns and deletes it
    const aiScene *scene = assimpImporter.ReadFile(path, ASSIMP_FLAGS);

    if (!scene || scene->mFlags == AI_SCENE_FLAGS_INCOMPLETE || !scene->mRootNode) {
        std::cerr << "ERROR::ASSIMP::" << path << "::" << assimpImporter.GetErrorString() << std::endl;
        return nullptr;
    }
    return scene;
}

std::vector<std::shared_ptr<const AssetManager::EmbeddedTexture>> ModelAsset::readEmbeddedTextures(const aiScene *scene) {
    std::vector<std::shared_ptr<const AssetManager::EmbeddedTexture>> textures;
    for (size_t i = 0; i < scene->mNumTextures; ++i) {
        aiTexture* currentTexture = scene->mTextures[i];
        std::shared_ptr<AssetManager::EmbeddedTexture> eTexture = std::make_shared<AssetManager::EmbeddedTexture>();

        eTexture->height = currentTexture->mHeight;
        eTexture->width = currentTexture->mWidth;
        memcpy(&eTexture->format, &currentTexture->achFormatHint, sizeof(eTexture->format));
        if(eTexture->height != 0) {
            eTexture->texelData.resize(currentTexture->mHeight * currentTexture->mWidth);
            memcpy(eTexture->texelData.data(), currentTexture->pcData, currentTexture->mHeight * currentTexture->mWidth);
        } else {
            //compressed data
            eTexture->texelData.resize(currentTexture->mWidth);
            memcpy(eTexture->texelData.data(), currentTexture->pcData, currentTexture->mWidth);
        }
        textures.push_back(eTexture);
    }
    return textures;
}

void ModelAsset::computeBoundsFromVertices() {
    boundingBoxMin = glm::vec3(std::numeric_limits<float>::max());
    boundingBoxMax = glm::vec3(std::numeric_limits<float>::lowest());
    for (const std::shared_ptr<MeshAsset> &mesh : meshes) {
        for (const glm::vec3 &vertex : mesh->getVertices()) {
            boundingBoxMin = glm::min(boundingBoxMin, vertex);
            boundingBoxMax = glm::max(boundingBoxMax, vertex);
        }
    }
    centerOffset = (boundingBoxMin + boundingBoxMax) / 2.0f;
}

void ModelAsset::loadCPUPart() {
    if (isConvertedAsset()) {
        loadConvertedCPUPart();
        return;
    }

    //std::cout << "ASSIMP::Loading::" << name << std::endl;
    Assimp::Importer assimpImporter;
    const aiScene *scene = importScene(assimpImporter, name);
    if (scene == nullptr) {
        AssetManager::failLoad("Model " + name + " could not be read, the Assimp error is above.");
        return;
    }

    std::vector<std::shared_ptr<const AssetManager::EmbeddedTexture>> textures = readEmbeddedTextures(scene);
    if(textures.size() > 0 ) {
        assetManager->addEmbeddedTextures(this->sourcePath, textures);
    }

    this->hasAnimation = (scene->mNumAnimations != 0);
    //before createMeshes: a model animated only by mixamo files would otherwise bake its node transforms into the
    //vertices and get measured as static, then be skinned on top of that
    loadMixamoAnimations();

    //std::cout << "ASSIMP::success::" << name << std::endl;

    if (!scene->HasMeshes()) {
        AssetManager::failLoad("Model " + name + " does not contain a mesh. This is not handled.");
        return;
    } else {
        //std::cout << "Model "<< this->name << " has " << scene->mNumMeshes << " mesh(es)." << std::endl;
    }

    this->skeleton.clear();
    appendSkeletonNodes(scene->mRootNode, -1);

    glm::mat4 initialTransform(1.0f);
    if (flipX || flipY || flipZ) {
        if (this->hasAnimation) {
            std::cerr << "WARNING: flip requested for animated model " << name << " — flip is not supported for animated meshes, ignoring." << std::endl;
        } else {
            initialTransform = glm::scale(initialTransform, glm::vec3(flipX ? -1.0f : 1.0f, flipY ? -1.0f : 1.0f, flipZ ? -1.0f : 1.0f));
        }
    }
    createMeshes(scene, scene->mRootNode, initialTransform);
    if (AssetManager::hasLoadFailed()) {
        return;
    }
    buildLodLevels(LodLadder::BuildMode::NORMAL);
    if(scene->mNumAnimations != 0) {
        fillAnimationSet(scene->mNumAnimations, scene->mAnimations);
    }

    if ((flipX || flipY || flipZ) && !this->hasAnimation) {
        computeBoundsFromVertices();
    } else {
        aiVector3D min, max;
        AssimpUtils::get_bounding_box(scene, &min, &max);
        boundingBoxMax = GLMConverter::AssimpToGLM(max);
        boundingBoxMin = GLMConverter::AssimpToGLM(min);
        centerOffset = glm::vec3((max.x + min.x) / 2, (max.y + min.y) / 2, (max.z + min.z) / 2);
    }
    //std::cout << "Model asset: " << name << "Assimp bounding box is " << GLMUtils::vectorToString(boundingBoxMin) << ", " <<  GLMUtils::vectorToString(boundingBoxMax) << std::endl;
    //Implicit call to import.FreeScene(), and removal of scene.

    bindAnimationsToSkeleton();
    indexAnimations();
    if (AssetManager::hasLoadFailed()) {
        return;
    }
    this->deserializeCustomizations();//sections need no binding, their base is bound. They index themselves

    buildPhysicsMeshes();
    bakeClipBounds();
}

void ModelAsset::loadMixamoAnimations() {
    //it is possible that there are mixamo animation files, check if they do, add them too if needed.
    // we get a list of file paths, so we don't hold the lock in asset tree for longer than needed
    std::vector<std::string> mixamoFilePaths = assetManager->getTree()->getMixamoAnimationFilePaths(this->name);

    if (!mixamoFilePaths.empty()) {
        int32_t mixamoCount = 0;
        Assimp::Importer importer2;
        importer2.SetIOHandler(new AssimpFileSystemIO());
        const aiScene *mixamoScene = nullptr;
        for (size_t i = 0; i < mixamoFilePaths.size(); ++i) {
            const std::string &mixamoFilePath = mixamoFilePaths[i];
            mixamoScene = importer2.ReadFile(mixamoFilePath, ASSIMP_FLAGS);
            if (!mixamoScene || !mixamoScene->mRootNode) {//it might have mixamoScene->mFlags == AI_SCENE_FLAGS_INCOMPLETE, but that is expected
                std::cerr << "ERROR::ASSIMP::MIXAMO" << importer2.GetErrorString() << std::endl;
                //delete mixamoScene; don't delete, importer deletes
                continue;
            }
            if (mixamoScene->mNumAnimations != 0) {
                //Since we found an animation, lets first make sure we set this model as animated
                this->hasAnimation = true;
                //get the file name without extension
                size_t slashPosition = mixamoFilePath.find_last_of("/\\");
                std::string mixamoFileName = (slashPosition == std::string::npos) ? mixamoFilePath : mixamoFilePath.substr(slashPosition + 1);
                fillAnimationSet(mixamoScene->mNumAnimations, mixamoScene->mAnimations, mixamoFileName.substr(0, mixamoFileName.find_last_of(".")) + "|");
                mixamoCount++;
            } else {
                std::cout << "No animation in Mixamo file, it won't effect anyting." << std::endl;
            }
        }
        std::cout << mixamoCount << " mixamo animations found for model " << this->name << std::endl;
    }
}


//only the level the option asks for is baked at load, a limonmodel is expected to carry all of them
std::string ModelAsset::getFlipAxes() const {
    std::string flipAxes;
    if (flipX) flipAxes += 'X';
    if (flipY) flipAxes += 'Y';
    if (flipZ) flipAxes += 'Z';
    return flipAxes;
}

/**
 * Decides this model's LOD steps, then hands each mesh its plan. Measuring needs the assembled model, so it can
 * only run once every mesh exists, and its result is cached beside the asset because measuring is far more
 * expensive than regenerating from a known error.
 *
 * Runs on both load paths. A model that came from a binary arrives with its steps already filled, so this reads
 * its intent, finds nothing to change, and every mesh keeps the ranges it was deserialized with.
 */
void ModelAsset::buildLodLevels(LodLadder::BuildMode buildMode) {
    OptionsUtil::Options *options = assetManager == nullptr ? nullptr
                                                           : assetManager->getGraphicsWrapper()->getOptions();
    lodLadder.bindAsset(name, getFlipAxes(), hasAnimation, isConvertedAsset());
    lodLadder.readSettings(options);

    std::vector<LodLadder::MeshGeometry> geometry;
    buildLodGeometry(geometry);
    if (geometry.empty()) {
        return;
    }
    std::vector<LodLadder::LevelPlan> plan;
    lodLadder.build(geometry, buildMode, plan);

    //generators and per mesh errors follow geometry order, which skips empty meshes, so never index them by mesh
    for (size_t level = 0; level < plan.size(); ++level) {
        //empty is one shared error, as a typed share builds it. A short list would hand the rest the largest error
        if (!plan[level].meshTargetErrors.empty() && plan[level].meshTargetErrors.size() != geometry.size()) {
            std::cerr << "LOD level " << level << " of " << name << " has " << plan[level].meshTargetErrors.size()
                      << " mesh errors for " << geometry.size() << " meshes, exiting." << std::endl;
            exit(-1);
        }
    }
    std::vector<std::vector<LodLadder::LevelPlan>> meshPlans(geometry.size(), plan);
    bool anyMeshNeedsBuild = false;
    for (size_t geometryIndex = 0; geometryIndex < geometry.size(); ++geometryIndex) {
        for (size_t level = 0; level < plan.size(); ++level) {
            LodLadder::LevelPlan &meshLevel = meshPlans[geometryIndex][level];
            if (!plan[level].meshTargetErrors.empty()) {
                meshLevel.targetError = plan[level].meshTargetErrors[geometryIndex];
            }
            meshLevel.meshTargetErrors.clear();
        }
        if (!meshes[geometry[geometryIndex].sourceMeshIndex]->hasLodsFor(meshPlans[geometryIndex])) {
            anyMeshNeedsBuild = true;
        }
    }
    if (anyMeshNeedsBuild) {
        //preparing the simplifier inputs is the expensive part, so it waits until something actually builds
        lodLadder.prepareGenerators(geometry);
        for (size_t geometryIndex = 0; geometryIndex < geometry.size(); ++geometryIndex) {
            MeshAsset *mesh = meshes[geometry[geometryIndex].sourceMeshIndex].get();
            if (!mesh->hasLodsFor(meshPlans[geometryIndex])) {
                mesh->buildLods(lodLadder.getGenerator(geometryIndex), meshPlans[geometryIndex]);
            }
        }
    }

    int32_t bakeOccluderLodLevel = -1;
    if (options != nullptr) {
        bakeOccluderLodLevel = static_cast<int32_t>(options->getOption<long>(HASH("occlusion_bakeLodLevel")).getOrDefault(-1L));
    }
    for (size_t meshIndex = 0; meshIndex < meshes.size(); ++meshIndex) {
        if (bakeOccluderLodLevel < 0) {
            meshes[meshIndex]->bakeAllOccluderLods();//picked by distance, any level can be asked for
        } else {
            meshes[meshIndex]->bakeOccluderLod(meshes[meshIndex]->getSimplestLodLevel(static_cast<uint32_t>(bakeOccluderLodLevel)));
        }
    }
}

//the geometry the ladder measures and simplifies. One space for the whole model, since a mesh scored alone
//measures something the viewer never sees. A static mesh already carries its node transform, an animated one
//keeps its own space and is placed in its bind pose by its parent transform
void ModelAsset::buildLodGeometry(std::vector<LodLadder::MeshGeometry> &outGeometry) const {
    outGeometry.clear();
    outGeometry.reserve(meshes.size());
    for (size_t meshIndex = 0; meshIndex < meshes.size(); ++meshIndex) {
        const std::vector<glm::vec3> &meshVertices = meshes[meshIndex]->getVertices();
        const std::vector<glm::u16vec3> &meshFaces = meshes[meshIndex]->getFaces();
        size_t lod0IndexCount = meshes[meshIndex]->getTriangleCount()[0] * 3;
        if (meshVertices.empty() || meshFaces.empty() || lod0IndexCount == 0) {
            continue;
        }
        LodLadder::MeshGeometry entry;
        entry.sourceMeshIndex = (uint32_t) meshIndex;
        entry.vertices = &meshVertices;
        entry.normals = &meshes[meshIndex]->getNormals();
        if (meshes[meshIndex]->isAnimatedPart()) {
            entry.transform = &meshes[meshIndex]->getParentTransform();
            entry.boneIDs = &meshes[meshIndex]->getBoneIDs();
            entry.boneWeights = &meshes[meshIndex]->getBoneWeights();
        }
        entry.textureCoordinates = &meshes[meshIndex]->getTextureCoordinates();
        entry.indices = (const uint16_t *) &(meshFaces[0].x);
        entry.indexCount = lod0IndexCount;
        entry.aabbMin = glm::vec3(meshes[meshIndex]->getAabbMin());
        entry.aabbMax = glm::vec3(meshes[meshIndex]->getAabbMax());
        outGeometry.push_back(entry);
    }
}

//the file holds what a source load produced, so this replaces the assimp import and the steps after it
void ModelAsset::loadConvertedCPUPart() {
#ifdef CEREAL_SUPPORT
    if (flipX || flipY || flipZ) {
        //the mirror is applied only while importing, the stored vertices can't take it any more
        AssetManager::failLoad("Flip is not supported on " + name + ", re-export the flipped variant instead.");
        return;
    }
    std::vector<uint8_t> fileContents;
    if (!LimonFileSystem::readFile(name, fileContents)) {
        AssetManager::failLoad("Could not read " + name + ".");
        return;
    }
    LimonFileSystem::MemoryStreamBuffer streamBuffer(fileContents);
    std::istream stream(&streamBuffer);
    cereal::BinaryInputArchive archive(stream);
    uint32_t magic = 0;
    uint32_t version = 0;
    if (fileContents.size() >= sizeof(magic) + sizeof(version)) {//cereal throws reading past the end, and nothing catches it
        archive(magic, version);
    }
    if (magic != LIMONMODEL_MAGIC) {
        AssetManager::failLoad(name + " is not a .limonmodel, or is from before the format had a version. Re-export it from its source model.");
        return;
    }
    if (version != LIMONMODEL_VERSION) {
        AssetManager::failLoad(name + " is .limonmodel version " + std::to_string(version) + ", this engine reads version " +
                               std::to_string(LIMONMODEL_VERSION) + ". Re-export it from its source model.");
        return;
    }
    archive(*this);
    if (AssetManager::hasLoadFailed()) {
        return;
    }
    customizationAfterSave = false;//older files stored it set, but the sections came from this file
    //the same path a source asset takes. The steps arrived with the file, so there is nothing to measure and
    //every mesh keeps the ranges it was deserialized with
    buildLodLevels(LodLadder::BuildMode::NORMAL);
    bindAnimationsToSkeleton();
    indexAnimations();
    if (AssetManager::hasLoadFailed()) {
        return;
    }
    bakeClipBounds();
#else
    std::cerr << "Limon compiled without limonmodel support, " << name << " can't be loaded. Compile should define \"CEREAL_SUPPORT\". Exiting..." << std::endl;
    exit(-1);
#endif
}

bool ModelAsset::isConvertedAsset() const {
    return name.substr(name.find_last_of(".") + 1) == "limonmodel";
}

bool ModelAsset::saveChanges() {
    if (isConvertedAsset()) {
        if (!writeBinary(name)) {
            return false;
        }
        customizationAfterSave = false;
        lodLadder.clearUnsavedChanges();
        return true;
    }
    bool customizationsSaved = serializeCustomizations();
    bool lodIntentSaved = lodLadder.saveIntent();
    return customizationsSaved && lodIntentSaved;
}

bool ModelAsset::writeBinary(const std::string &path) {
    std::ofstream os(path, std::ios::binary);
    if (!os.is_open()) {
        std::cerr << "Could not open " << path << " for writing" << std::endl;
        return false;
    }
    if (!writeBinary(os)) {
        std::cerr << "Writing " << path << " failed" << std::endl;
        return false;
    }
    return true;
}

bool ModelAsset::writeBinary(std::ostream &stream) {
#ifdef CEREAL_SUPPORT
    bakeAllOccluderLods();//load only baked the level the option asked for, the file should carry all of them
    {
        cereal::BinaryOutputArchive archive(stream);
        uint32_t magic = LIMONMODEL_MAGIC;
        uint32_t version = LIMONMODEL_VERSION;
        archive(magic, version, *this);
    }
    stream.flush();
    return stream.good();
#else
    std::cerr << "Cereal support disabled, " << name << " not written" << std::endl;
    return false;
#endif
}

bool ModelAsset::convertToLimon(const std::string &targetKey, std::ostream &stream, LimonConversion &conversion) {
    conversion.assetKey = targetKey;
    conversion.fromOwner = sourcePath;
    conversion.toOwner = targetKey;
    conversion.materialHashes.clear();
    Material::EmbeddedOwnerRename ownerRename;
    ownerRename.from = sourcePath;
    ownerRename.to = targetKey;
    for (const std::pair<const std::string, std::shared_ptr<Material>> &material : materialMap) {
        uint64_t hashBefore = material.second->getHash();
        Material::activeOwnerRename() = &ownerRename;
        conversion.materialHashes[hashBefore] = material.second->getHash();
        Material::activeOwnerRename() = nullptr;
    }
    ownerRename.hashes = &conversion.materialHashes;//the file's own OriginalHash values point at these materials too
    Material::activeOwnerRename() = &ownerRename;
    bool written = writeBinary(stream);
    Material::activeOwnerRename() = nullptr;
    return written;
}

bool ModelAsset::convertToLimon(const std::string &targetKey, const std::string &path, LimonConversion &conversion) {
    std::ofstream os(path, std::ios::binary);
    if (!os.is_open()) {
        std::cerr << "Could not open " << path << " for writing" << std::endl;
        return false;
    }
    if (!convertToLimon(targetKey, os, conversion)) {
        std::cerr << "Writing " << path << " failed" << std::endl;
        return false;
    }
    return true;
}

void ModelAsset::regenerateLods(LodLadder::BuildMode buildMode) {
    buildLodLevels(buildMode);
    for (size_t meshIndex = 0; meshIndex < meshes.size(); ++meshIndex) {
        meshes[meshIndex]->reuploadGeometryBuffers(assetManager);
    }
}

//only the level the option asks for is baked at load, a limonmodel is expected to carry all of them
void ModelAsset::bakeAllOccluderLods() {
    for (auto mesh = meshes.begin(); mesh != meshes.end(); ++mesh) {
        (*mesh)->bakeAllOccluderLods();
    }
}
void ModelAsset::loadGPUPart() {
    // serialize should save these
    // assetID
    // name
    // textures -> get from assetmanager
    // hasAnimation
    // skeleton
    // boundingBoxMax
    // boundingBoxMin
    // centerOffset
    // simplifiedMeshes
    // meshes
    // animations
    // animationSections
    // customizationAfterSave

    // AssetManager::EmbeddedTexture eTextures should be serializeable
    // Animations should be

    //materials upload when they actually win the override, so we don't upload ourselves. check MaterialRegistry::loadMaterial
    for (auto mesh = meshes.begin(); mesh != meshes.end(); ++mesh) {
        (*mesh)->loadGPUPart(assetManager);
    }
}


//not registered on purpose, registering merges it with any identical one
std::shared_ptr<Material> ModelAsset::readMaterial(const aiMaterial *currentMaterial, const std::string &materialName) {
    aiString texturePath;
    std::shared_ptr<Material> newMaterial = std::make_shared<Material>(assetManager, materialName, 0);//material index is not set, as it will be set by after serialize
    aiColor3D color(0.f, 0.f, 0.f);
    float transferFloat;

    if (AI_SUCCESS == currentMaterial->Get(AI_MATKEY_COLOR_AMBIENT, color)) {
        newMaterial->setAmbientColor(GLMConverter::AssimpToGLM(color));
    } else {
        newMaterial->setAmbientColor(glm::vec3(0,0,0));
    }

    if (AI_SUCCESS == currentMaterial->Get(AI_MATKEY_COLOR_DIFFUSE, color)) {
        newMaterial->setDiffuseColor(GLMConverter::AssimpToGLM(color));
    } else {
        newMaterial->setDiffuseColor(glm::vec3(0,0,0));
    }

    if (AI_SUCCESS == currentMaterial->Get(AI_MATKEY_COLOR_SPECULAR, color)) {
        newMaterial->setSpecularColor(GLMConverter::AssimpToGLM(color));
    } else {
        newMaterial->setSpecularColor(glm::vec3(0,0,0));
    }

    if (AI_SUCCESS == currentMaterial->Get(AI_MATKEY_SHININESS, transferFloat)) {
        newMaterial->setSpecularExponent(transferFloat);
    } else {
        newMaterial->setSpecularExponent(0);
    }

    //no strength field, it lives in the color
    if (AI_SUCCESS == currentMaterial->Get(AI_MATKEY_SHININESS_STRENGTH, transferFloat)) {
        newMaterial->setSpecularColor(newMaterial->getRawSpecularColor() * transferFloat);
    }

    if ((currentMaterial->GetTextureCount(aiTextureType_AMBIENT) > 0)) {
        if (AI_SUCCESS == currentMaterial->GetTexture(aiTextureType_AMBIENT, 0, &texturePath)) {
            if(texturePath.data[0] != '*') {
                newMaterial->setAmbientTextureName(texturePath.C_Str());
                std::cout << "set ambient texture " << texturePath.C_Str() << std::endl;
            } else {
                //embeddedTexture handling
                newMaterial->setAmbientTextureName(texturePath.C_Str(), &this->sourcePath);
                std::cout << "set (embedded) ambient texture " << texturePath.C_Str() << "|" << this->name<< std::endl;
            }

        } else {
            std::cerr << "The model contained ambient texture information, but texture loading failed. \n" <<
                      "TextureAsset path: [" << texturePath.C_Str() << "]" << std::endl;
        }
    }
    if ((currentMaterial->GetTextureCount(aiTextureType_DIFFUSE) > 0)) {
        if (AI_SUCCESS == currentMaterial->GetTexture(aiTextureType_DIFFUSE, 0, &texturePath)) {
            if(texturePath.data[0] != '*') {
                newMaterial->setDiffuseTextureName(texturePath.C_Str());
            } else {
                //embeddedTexture handling
                newMaterial->setDiffuseTextureName(texturePath.C_Str(), &this->sourcePath);
            }
        } else {
            std::cerr << "The model contained diffuse texture information, but texture loading failed. \n" <<
                      "TextureAsset path: [" << texturePath.C_Str() << "]" << std::endl;
        }
    }

    if ((currentMaterial->GetTextureCount(aiTextureType_SPECULAR) > 0)) {
        if (AI_SUCCESS == currentMaterial->GetTexture(aiTextureType_SPECULAR, 0, &texturePath)) {
            if(texturePath.data[0] != '*') {
                newMaterial->setSpecularTextureName(texturePath.C_Str());
                std::cout << "set specular texture " << texturePath.C_Str() << std::endl;
            } else {
                //embeddedTexture handling
                newMaterial->setSpecularTextureName(texturePath.C_Str(), &this->sourcePath);
                std::cout << "set (embedded) setSpecularTexture texture " << texturePath.C_Str() << "|" << this->name<< std::endl;
            }
        } else {
            std::cerr << "The model contained specular texture information, but texture loading failed. \n" <<
                      "TextureAsset path: [" << texturePath.C_Str() << "]" << std::endl;
        }
    }

    if ((currentMaterial->GetTextureCount(aiTextureType_NORMALS) > 0)) {
        if (AI_SUCCESS == currentMaterial->GetTexture(aiTextureType_NORMALS, 0, &texturePath)) {
            if(texturePath.data[0] != '*') {
                newMaterial->setNormalTextureName(texturePath.C_Str());
                std::cout << "set normal texture " << texturePath.C_Str() << std::endl;
            } else {
                //embeddedTexture handling
                newMaterial->setNormalTextureName(texturePath.C_Str(), &this->sourcePath);
                std::cout << "set (embedded) setNormalTexture texture " << texturePath.C_Str() << "|" << this->name<< std::endl;
            }
        } else {
            std::cerr << "The model contained normal texture information, but texture loading failed. \n" <<
                      "TextureAsset path: [" << texturePath.C_Str() << "]" << std::endl;
        }
    }


    if ((currentMaterial->GetTextureCount(aiTextureType_OPACITY) > 0)) {
        if (AI_SUCCESS == currentMaterial->GetTexture(aiTextureType_OPACITY, 0, &texturePath)) {
            if(texturePath.data[0] != '*') {
                newMaterial->setOpacityTextureName(texturePath.C_Str());
            } else {
                //embeddedTexture handling
                newMaterial->setOpacityTextureName(texturePath.C_Str(), &this->sourcePath);
                std::cout << "set (embedded) setOpacityTexture texture " << texturePath.C_Str() << "|" << this->name<< std::endl;
            }
        } else {
            std::cerr << "The model contained opacity texture information, but texture loading failed. \n" <<
                      "TextureAsset path: [" << texturePath.C_Str() << "]" << std::endl;
        }
    }

    if (missingTextureStandIns != nullptr) {
        std::map<std::string, std::string>::const_iterator standIn = missingTextureStandIns->find(materialName);
        if (standIn != missingTextureStandIns->end()) {
            setStandInTexture(*newMaterial, standIn->second);
        }
    }

    uint32_t maps = 0;

    if(newMaterial->hasNormalMap()) {
        maps +=16;
    }
    if(newMaterial->hasAmbientMap()) {
        maps +=8;
    }
    if(newMaterial->hasDiffuseMap()) {
        maps +=4;
    }
    if(newMaterial->hasSpecularMap()) {
        maps +=2;
    }
    if(newMaterial->hasOpacityMap()) {
        maps +=1;
    }

    newMaterial->setMaps(maps);
    return newMaterial;
}

bool ModelAsset::setStandInTexture(Material &material, const std::string &standInPath) {
    //no file there, so it loads the not found texture, and the path keeps this material apart from its identical twins
    if (!material.hasDiffuseMap()) {
        material.setDiffuseTextureName(standInPath);
        return true;
    }
    if (!material.hasAmbientMap()) {
        material.setAmbientTextureName(standInPath);
        return true;
    }
    if (!material.hasSpecularMap()) {
        material.setSpecularTextureName(standInPath);
        return true;
    }
    return false;
}

std::shared_ptr<Material> ModelAsset::loadMaterials(const aiScene *scene, unsigned int materialIndex) {
    const aiMaterial *currentMaterial = scene->mMaterials[materialIndex];
    aiString materialName;
    if (AI_SUCCESS != currentMaterial->Get(AI_MATKEY_NAME, materialName)) {
        AssetManager::failLoad("Model " + this->name + " has a material without a name, this is not handled.");
        return nullptr;
    }

    std::string requestedName = materialName.C_Str();
    std::unordered_map<std::string, std::shared_ptr<Material>>::iterator knownMaterial = materialMap.find(requestedName);
    if (knownMaterial != materialMap.end()) {
        return knownMaterial->second;
    }
    std::shared_ptr<Material> newMaterial = readMaterial(currentMaterial, requestedName);
    //no originalHash, an asset's own material overrides nothing. It gets one only when a world overrides
    //it, set by MaterialRegistry::splitOffOverride, the only place that has the pre edit values
    newMaterial = assetManager->getMaterialRegistry().registerMaterial(newMaterial);
    //key by the name we asked for, not the dedup winner's name, or the next mesh asking for this name
    //misses the lookup above and registers it again. Several names on one Material is fine,
    //~ModelAsset dedups by pointer
    materialMap[requestedName] = newMaterial;
    return newMaterial;
}

void ModelAsset::createMeshes(const aiScene *scene, const aiNode *node, glm::mat4 parentTransform,
                              const std::set<std::pair<const aiNode *, uint32_t>> *includedMeshes) {
    if (AssetManager::hasLoadFailed()) {
        return;//a material failed in another branch, this one would only fail again
    }
    parentTransform = parentTransform * GLMConverter::AssimpToGLM(node->mTransformation);

    for (unsigned int i = 0; i < node->mNumMeshes; ++i) {
        if (includedMeshes != nullptr && includedMeshes->count(std::make_pair(node, node->mMeshes[i])) == 0) {
            continue;
        }
        aiMesh *currentMesh;
        currentMesh = scene->mMeshes[node->mMeshes[i]];
        for (unsigned int j = 0; j < currentMesh->mNumBones; ++j) {
            int32_t boneID = getBoneIDByName(currentMesh->mBones[j]->mName.C_Str());
            if (boneID < 0) {
                continue;//a bone with no node is never posed
            }
            skeleton[boneID].skinned = true;
            skeleton[boneID].offset = GLMConverter::AssimpToGLM(currentMesh->mBones[j]->mOffsetMatrix);
            skeleton[boneID].parentOffset = parentTransform;
        }
        if(currentMesh->mNumBones == 0 && hasAnimation) {
            //If animated, but a mesh without any bone exits, we should process that mesh specially
            int32_t boneID = getBoneIDByName(node->mName.C_Str());
            if (boneID >= 0) {
                skeleton[boneID].skinned = true;
                skeleton[boneID].offset = glm::mat4(1.0f);
                skeleton[boneID].parentOffset = glm::mat4(1.0f);
            }
        }

        std::shared_ptr<Material> meshMaterial = loadMaterials(scene, currentMesh->mMaterialIndex);
        if (meshMaterial == nullptr) {
            return;
        }
        std::shared_ptr<MeshAsset> mesh;
        mesh = std::make_shared<MeshAsset>(currentMesh, node->mName.C_Str(), skeleton,
                                           parentTransform, hasAnimation, reverseWinding);
        if (mesh->hasNonFiniteVertex()) {
            AssetManager::failLoad("Model " + name + " mesh " + mesh->getName() + " has a vertex position that is not a finite number.");
            return;
        }
        meshMaterialMap[mesh] = meshMaterial;
        if((*mesh->getTriangleCount()) == 0) {
            continue;
        }

        if(!strncmp(node->mName.C_Str(), "UCX_", strlen("UCX_"))) {
            //if starts with "UCX_"
            simplifiedMeshes[mesh->getName()] = mesh;
            //std::cout << "simplified mesh " << currentMesh->mName.C_Str() << " for node " << node->mName.C_Str() << std::endl;
        } else {
            if (meshMaterial->hasOpacityMap()) {
                this->transparentMaterialUsed = true;
                meshes.push_back(mesh);
            } else {
                meshes.insert(meshes.begin(), mesh);
            }
            //std::cout << "set mesh " << currentMesh->mName.C_Str() << " for node " << node->mName.C_Str() << std::endl;
        }

    }

    for (unsigned int i = 0; i < node->mNumChildren; ++i) {
        createMeshes(scene, node->mChildren[i], parentTransform, includedMeshes);
    }
}

void ModelAsset::bindAnimationsToSkeleton() {
    for (const std::pair<const std::string, std::shared_ptr<AnimationInterface>> &animation : animations) {
        animation.second->bindToSkeleton(skeleton);
    }
}

//every pose goes through here, keys that missed their binding would otherwise play the bind pose without a word
const AnimationKeys &ModelAsset::getBoundKeys(const AnimationInterface &animation, float &timeOffset) const {
    const AnimationKeys &keys = animation.getKeys(timeOffset);
    if (keys.getBoundBoneCount() != skeleton.size()) {
        std::cerr << "An animation of " << name << " is bound to " << keys.getBoundBoneCount() << " bones, its skeleton has "
                  << skeleton.size() << ". Exiting." << std::endl;
        std::exit(-1);
    }
    return keys;
}

void ModelAsset::appendSkeletonNodes(const aiNode *node, int32_t parentIndex, const std::set<const aiNode *> *keptNodes) {
    const uint32_t boneID = static_cast<uint32_t>(skeleton.size());
    skeleton.emplace_back();
    skeleton[boneID].name = node->mName.C_Str();
    skeleton[boneID].transformation = GLMConverter::AssimpToGLM(node->mTransformation);
    skeleton[boneID].parentIndex = parentIndex;
    for (unsigned int i = 0; i < node->mNumChildren; ++i) {
        if (keptNodes != nullptr && keptNodes->count(node->mChildren[i]) == 0) {
            continue;
        }
        appendSkeletonNodes(node->mChildren[i], static_cast<int32_t>(boneID), keptNodes);
    }
    skeleton[boneID].subtreeEnd = static_cast<uint32_t>(skeleton.size());//not a reference above, the children grow the vector
}

void ModelAsset::indexAnimations() {
    animationsByNameHash.clear();
    for (std::map<std::string, std::shared_ptr<AnimationInterface>>::const_iterator animation = animations.begin(); animation != animations.end(); ++animation) {
        indexAnimation(animation);
        if (AssetManager::hasLoadFailed()) {
            return;
        }
    }
}

void ModelAsset::indexAnimation(std::map<std::string, std::shared_ptr<AnimationInterface>>::const_iterator animation) {
    const uint64_t animationNameHash = hash(animation->first);
    std::unordered_map<uint64_t, std::map<std::string, std::shared_ptr<AnimationInterface>>::const_iterator>::const_iterator indexed = animationsByNameHash.find(animationNameHash);
    if (animationNameHash == 0 || (indexed != animationsByNameHash.end() && indexed->second->first != animation->first)) {
        //0 is the bind pose, and a second name with the same hash would play the other one's animation
        AssetManager::failLoad("Animation " + animation->first + " of " + name + " hashes the same as another animation name or the bind pose, rename it.");
        return;
    }
    animationsByNameHash[animationNameHash] = animation;
}

const AnimationInterface *ModelAsset::findAnimation(uint64_t animationNameHash) const {
    if (animationNameHash == 0 || animations.empty()) {
        return nullptr;//bind pose
    }
    std::unordered_map<uint64_t, std::map<std::string, std::shared_ptr<AnimationInterface>>::const_iterator>::const_iterator found = animationsByNameHash.find(animationNameHash);
    if (found == animationsByNameHash.end()) {
        return animations.begin()->second.get();//an unknown name plays the first animation, as playback always did
    }
    return found->second->second.get();
}

/**
 * Blends two animations to generate transform matrix vector
 *
 * @param animationNameHashOld ::hash of the name, 0 for the bind pose
 * @param timeOld
 * @param loopedOld
 * @param animationNameHashNew ::hash of the name, 0 for the bind pose
 * @param timeNew
 * @param loopedNew
 * @param blendFactor
 * @param transformMatrixVector
 * @return returns true if both of the animations set their last frames. If any were looped, never returns true.
 */
bool ModelAsset::getTransformBlended(uint64_t animationNameHashOld, float timeOld, bool loopedOld,
                                     uint64_t animationNameHashNew, float timeNew, bool loopedNew,
                                                float blendFactor,
                                                std::vector<glm::mat4> &transformMatrix) const {
    const AnimationInterface *currentAnimationOld = findAnimation(animationNameHashOld);
    const AnimationInterface *currentAnimationNew = findAnimation(animationNameHashNew);
    if(currentAnimationOld == nullptr && currentAnimationNew == nullptr) {
        //if no animation name is provided, we return bind pose by default
        setBindPose(transformMatrix);
        return true;
    }

    float animationTimeOld = 0.0f;
    bool isFinishedOld = false;
    if(currentAnimationOld != nullptr) {
        float ticksPerSecond;
        if (currentAnimationOld->getTicksPerSecond() != 0) {
            ticksPerSecond = currentAnimationOld->getTicksPerSecond();
        } else {
            ticksPerSecond = TICK_PER_SECOND;
        }

        float requestedTime = (timeOld / 1000.0f) * ticksPerSecond;
        if (requestedTime < currentAnimationOld->getDuration()) {
            animationTimeOld = requestedTime;
        } else {
            if (loopedOld) {
                animationTimeOld = fmod(requestedTime, currentAnimationOld->getDuration());
            } else {
                animationTimeOld = currentAnimationOld->getDuration();
                isFinishedOld = true;
            }
        }
    }

    float animationTimeNew = 0.0f;
    bool isFinishedNew = false;
    if(currentAnimationNew != nullptr) {
        float ticksPerSecond;
        if (currentAnimationNew->getTicksPerSecond() != 0) {
            ticksPerSecond = currentAnimationNew->getTicksPerSecond();
        } else {
            ticksPerSecond = TICK_PER_SECOND;
        }

        float requestedTime = (timeNew / 1000.0f) * ticksPerSecond;
        if (requestedTime < currentAnimationNew->getDuration()) {
            animationTimeNew = requestedTime;
        } else {
            if (loopedNew) {
                animationTimeNew = fmod(requestedTime, currentAnimationNew->getDuration());
            } else {
                animationTimeNew = currentAnimationNew->getDuration();
                isFinishedNew = true;
            }
        }
    }

    //one of them may be the bind pose, the other plays alone then. Model reports that, it has the names
    if(currentAnimationOld == nullptr) {
        traverseAndSetTransform(*currentAnimationNew, animationTimeNew, transformMatrix);
    } else if(currentAnimationNew == nullptr) {
        traverseAndSetTransform(*currentAnimationOld, animationTimeOld, transformMatrix);
    } else {
        traverseAndSetTransformBlended(*currentAnimationOld, animationTimeOld,
                                       *currentAnimationNew, animationTimeNew, blendFactor, transformMatrix);
    }
    return isFinishedOld && isFinishedNew;
}


/**
 * This method is used to request a specific animations transform array for a specific time. If looped is false,
 * it will return if the given time was after or equals final frame. It interpolates by time automatically.
 *
 * @param animationNameHash ::hash of the animation name, 0 for the bind pose. An unknown one plays the first animation
 * @param time Requested animation time in miliseconds.
 * @param looped if animation should loop or not. Effects return.
 * @param transformMatrix transform matrix list for bones
 *
 * @return if last frame of animation is played for not looped animation. Always false for looped ones, true for the bind pose.
 */
bool ModelAsset::getTransform(uint64_t animationNameHash, float time, bool looped, std::vector<glm::mat4> &transformMatrix) const {
    const AnimationInterface *currentAnimation = findAnimation(animationNameHash);
    if(currentAnimation == nullptr) {
        setBindPose(transformMatrix);
        return true;
    }

    float animationTime;
    float ticksPerSecond;
    if (currentAnimation->getTicksPerSecond() != 0) {
        ticksPerSecond = currentAnimation->getTicksPerSecond();
    } else {
        ticksPerSecond = TICK_PER_SECOND;
    }

    bool result = false;
    float requestedTime = (time / 1000.0f) * ticksPerSecond;
    if(requestedTime < currentAnimation->getDuration()) {
        animationTime = requestedTime;
    } else {
        if (looped) {
            animationTime = fmod(requestedTime, currentAnimation->getDuration());
        } else {
            animationTime = currentAnimation->getDuration();
            result = true;
        }
    }

    traverseAndSetTransform(*currentAnimation, animationTime, transformMatrix);
    return result;
}

bool ModelAsset::isAnimationFinished(uint64_t animationNameHash, float time, bool looped) const {
    const AnimationInterface *currentAnimation = findAnimation(animationNameHash);
    if (currentAnimation == nullptr) {
        return true;//bind pose
    }
    float ticksPerSecond = currentAnimation->getTicksPerSecond() != 0 ? currentAnimation->getTicksPerSecond() : TICK_PER_SECOND;
    float requestedTime = (time / 1000.0f) * ticksPerSecond;
    return requestedTime >= currentAnimation->getDuration() && !looped;
}

void ModelAsset::getJointTransforms(float time, bool looped, const std::string &animationName, std::vector<glm::mat4> &outJointTransforms) const {
    if (animationName.empty()) {
        traverseAndSetBindPoseJointTransform(outJointTransforms);
        return;
    }

    std::shared_ptr<const AnimationInterface> currentAnimation;
    if (animations.find(animationName) != animations.end()) {
        currentAnimation = animations.at(animationName);
    } else {
        currentAnimation = animations.begin()->second;
    }

    float ticksPerSecond = currentAnimation->getTicksPerSecond() != 0 ? currentAnimation->getTicksPerSecond() : TICK_PER_SECOND;

    float animationTime;
    float requestedTime = (time / 1000.0f) * ticksPerSecond;
    if (requestedTime < currentAnimation->getDuration()) {
        animationTime = requestedTime;
    } else if (looped) {
        animationTime = fmod(requestedTime, currentAnimation->getDuration());
    } else {
        animationTime = currentAnimation->getDuration();
    }

    traverseAndSetJointTransform(*currentAnimation, animationTime, outJointTransforms);
}

//same as translate * mat4_cast * scale, without the two full matrix products
static glm::mat4 composeNodeTransform(const glm::vec3 &translate, const glm::vec3 &scale, const glm::quat &normalizedOrientation) {
    glm::mat4 nodeTransform = glm::mat4_cast(normalizedOrientation);
    nodeTransform[0] *= scale.x;
    nodeTransform[1] *= scale.y;
    nodeTransform[2] *= scale.z;
    nodeTransform[3] = glm::vec4(translate, 1.0f);
    return nodeTransform;
}

//every node's frame in model space while a pose is built, only one pose is built at a time per thread
static thread_local std::vector<glm::mat4> skeletonFrames;

void ModelAsset::traverseAndSetTransform(const AnimationInterface &animation, float timeInTicks, std::vector<glm::mat4> &transforms) const {
    float timeOffset = 0.0f;
    const AnimationKeys &keys = getBoundKeys(animation, timeOffset);
    const AnimationKeys::KeyInterval interval = keys.findInterval(timeInTicks + timeOffset);
    skeletonFrames.resize(skeleton.size());
    for (uint32_t boneID = 0; boneID < skeleton.size(); ++boneID) {
        const BoneNode &boneNode = skeleton[boneID];
        glm::mat4 localTransform = boneNode.transformation;//children are posed even if the parent has no channel
        glm::vec3 translate, scale;
        glm::quat orientation;
        if (keys.sample(interval, boneID, translate, scale, orientation)) {
            localTransform = composeNodeTransform(translate, scale, glm::normalize(orientation));
        }
        skeletonFrames[boneID] = boneNode.parentIndex < 0 ? localTransform : skeletonFrames[boneNode.parentIndex] * localTransform;
        writeBoneSlot(boneID, skeletonFrames[boneID], transforms);
    }
}

void ModelAsset::traverseAndSetTransformBlended(const AnimationInterface &animationOld, float timeInTicksOld,
                                                const AnimationInterface &animationNew, float timeInTicksNew,
                                                float blendFactor, std::vector<glm::mat4> &transforms) const {
    float timeOffsetOld = 0.0f;
    float timeOffsetNew = 0.0f;
    const AnimationKeys &keysOld = getBoundKeys(animationOld, timeOffsetOld);
    const AnimationKeys &keysNew = getBoundKeys(animationNew, timeOffsetNew);
    const AnimationKeys::KeyInterval intervalOld = keysOld.findInterval(timeInTicksOld + timeOffsetOld);
    const AnimationKeys::KeyInterval intervalNew = keysNew.findInterval(timeInTicksNew + timeOffsetNew);
    skeletonFrames.resize(skeleton.size());
    for (uint32_t boneID = 0; boneID < skeleton.size(); ++boneID) {
        const BoneNode &boneNode = skeleton[boneID];
        glm::vec3 translateOld, scaleOld, translateNew, scaleNew;
        glm::quat orientationOld, orientationNew;
        bool hasOld = keysOld.sample(intervalOld, boneID, translateOld, scaleOld, orientationOld);
        bool hasNew = keysNew.sample(intervalNew, boneID, translateNew, scaleNew, orientationNew);
        glm::mat4 localTransform;
        if (!hasOld && !hasNew) {
            localTransform = boneNode.transformation;
        } else if (!hasOld) {
            localTransform = composeNodeTransform(translateNew, scaleNew, glm::normalize(orientationNew));
        } else if (!hasNew) {
            localTransform = composeNodeTransform(translateOld, scaleOld, glm::normalize(orientationOld));
        } else {
            localTransform = composeNodeTransform(translateOld + blendFactor * (translateNew - translateOld),
                                                  scaleOld + blendFactor * (scaleNew - scaleOld),
                                                  glm::normalize(glm::slerp(glm::normalize(orientationOld), glm::normalize(orientationNew), blendFactor)));
        }
        skeletonFrames[boneID] = boneNode.parentIndex < 0 ? localTransform : skeletonFrames[boneNode.parentIndex] * localTransform;
        writeBoneSlot(boneID, skeletonFrames[boneID], transforms);
    }
}

void ModelAsset::writeBoneSlot(uint32_t boneID, const glm::mat4 &nodeFrame, std::vector<glm::mat4> &transforms) const {
    if (skeleton[boneID].skinned) {
        /*
         * Assimp tutorials compute globalInverse * nodeTransform * offset, with globalInverse being the inverse of the
         * root node's transform. That strips the root transform out, so the skin ends up in the root's local space.
         * It is fine for a single skinned mesh, but we keep the root transform: static meshes bake their whole node
         * chain, root included, into their vertices (MeshAsset), bone attachments use node frames that include it, and
         * roots often carry the exporter's axis and unit conversion. Skinned meshes have to land in that same space,
         * or a model mixing skinned and static meshes falls apart whenever the root isn't identity.
         *
         * We used to multiply globalMeshInverse * parentOffset in front of this. parentOffset is the mesh node's frame
         * and globalMeshInverse was its inverse (74a89843 replaced the tutorial's root inverse with that, which fixed
         * multi mesh models), so the pair was always identity and globalMeshInverse is not stored since .limonmodel
         * version 9. Never multiply parentOffset alone in here, that applies the mesh frame twice and breaks
         * animations. The bind pose is the one place it is used alone.
         */
        transforms[boneID] = nodeFrame * skeleton[boneID].offset;
    } else if (boneID < transforms.size()) {
        transforms[boneID] = nodeFrame;//no vertex uses an unskinned slot, it holds the node frame so bone attachment works (zero otherwise, NaN on attach)
    }
}

void ModelAsset::bakeClipBounds() {
    clipBounds.clear();
    if (!isAnimated() || bulletHullMap.empty()) {
        return;
    }
    std::vector<glm::mat4> transforms(skeleton.size());
    std::vector<glm::mat4> inverseBindOffsets(skeleton.size());
    for (uint32_t boneID = 0; boneID < skeleton.size(); ++boneID) {
        inverseBindOffsets[boneID] = glm::inverse(skeleton[boneID].offset);
    }
    //from the points, bullet's own boxes carry the margin twice and it doesn't scale with the model
    std::map<uint32_t, std::pair<glm::vec3, glm::vec3>> hullCenterAndHalfExtents;
    for (const std::pair<const uint32_t, btConvexHullShape *> &boneHull : bulletHullMap) {
        glm::vec3 pointMin(std::numeric_limits<float>::max());
        glm::vec3 pointMax(std::numeric_limits<float>::lowest());
        const btVector3 *points = boneHull.second->getUnscaledPoints();
        for (int pointIndex = 0; pointIndex < boneHull.second->getNumPoints(); ++pointIndex) {
            pointMin = glm::min(pointMin, GLMConverter::BltToGLM(points[pointIndex]));
            pointMax = glm::max(pointMax, GLMConverter::BltToGLM(points[pointIndex]));
        }
        hullCenterAndHalfExtents[boneHull.first] = std::make_pair((pointMin + pointMax) * 0.5f, (pointMax - pointMin) * 0.5f);
    }
    for (const std::pair<const std::string, std::shared_ptr<AnimationInterface>> &animation : animations) {
        if (dynamic_cast<const AnimationAssimpSection *>(animation.second.get()) != nullptr) {
            continue;//plays its base's keys, baking only its own span would leave the base's bound short
        }
        float timeOffset = 0.0f;
        const AnimationKeys &keys = getBoundKeys(*animation.second, timeOffset);
        if (clipBounds.find(&keys) != clipBounds.end()) {
            continue;
        }
        ClipBounds &bounds = clipBounds[&keys];
        bounds.aabbMin = glm::vec3(std::numeric_limits<float>::max());
        bounds.aabbMax = glm::vec3(std::numeric_limits<float>::lowest());
        bounds.boneMin.assign(skeleton.size(), glm::vec3(std::numeric_limits<float>::max()));
        bounds.boneMax.assign(skeleton.size(), glm::vec3(std::numeric_limits<float>::lowest()));

        const float ticksPerSecond = animation.second->getTicksPerSecond() != 0 ? animation.second->getTicksPerSecond() : (float) TICK_PER_SECOND;
        const float stepInTicks = ticksPerSecond / (float) TICK_PER_SECOND;//one game tick of clip time, whatever speed it plays at
        const float duration = animation.second->getDuration();
        const uint32_t stepCount = (uint32_t) std::ceil(duration / stepInTicks);
        for (uint32_t stepIndex = 0; stepIndex <= stepCount; ++stepIndex) {
            traverseAndSetTransform(*animation.second, std::min(stepIndex * stepInTicks, duration), transforms);
            for (const std::pair<const uint32_t, std::pair<glm::vec3, glm::vec3>> &hullBox : hullCenterAndHalfExtents) {
                //split like Model::poseBoneHull: the scale goes on the hull, the rest is rigid. Before centerOffset
                const glm::mat4 &skinMatrix = transforms[hullBox.first];
                const glm::vec3 boneScale(glm::length(glm::vec3(skinMatrix[0])), glm::length(glm::vec3(skinMatrix[1])), glm::length(glm::vec3(skinMatrix[2])));
                const glm::mat3 rotation(glm::vec3(skinMatrix[0]) / boneScale.x, glm::vec3(skinMatrix[1]) / boneScale.y, glm::vec3(skinMatrix[2]) / boneScale.z);
                const glm::mat3 absoluteRotation(glm::abs(rotation[0]), glm::abs(rotation[1]), glm::abs(rotation[2]));
                const glm::vec3 center = rotation * (boneScale * hullBox.second.first) + glm::vec3(skinMatrix[3]);
                const glm::vec3 halfExtents = absoluteRotation * (boneScale * hullBox.second.second);
                bounds.aabbMin = glm::min(bounds.aabbMin, center - halfExtents);
                bounds.aabbMax = glm::max(bounds.aabbMax, center + halfExtents);
            }
            for (uint32_t boneID = 0; boneID < skeleton.size(); ++boneID) {
                const glm::vec3 boneOrigin = glm::vec3((transforms[boneID] * inverseBindOffsets[boneID])[3]);
                bounds.boneMin[boneID] = glm::min(bounds.boneMin[boneID], boneOrigin);
                bounds.boneMax[boneID] = glm::max(bounds.boneMax[boneID], boneOrigin);
            }
        }
    }
}

const ModelAsset::ClipBounds *ModelAsset::getClipBounds(uint64_t animationNameHash) const {
    const AnimationInterface *animation = findAnimation(animationNameHash);
    if (animation == nullptr) {
        return nullptr;
    }
    float timeOffset = 0.0f;
    std::unordered_map<const AnimationKeys *, ClipBounds>::const_iterator found = clipBounds.find(&animation->getKeys(timeOffset));
    return found != clipBounds.end() ? &found->second : nullptr;
}

void ModelAsset::setBindPose(std::vector<glm::mat4> &transforms) const {
    //FIXME calculating bind pose for each frame is wrong, but I am assuming this part will be removed, and idle pose
    //will be used instead. If bind pose requirement arises, it should set once, and reused.
    skeletonFrames.resize(skeleton.size());
    for (uint32_t boneID = 0; boneID < skeleton.size(); ++boneID) {
        const BoneNode &boneNode = skeleton[boneID];
        skeletonFrames[boneID] = boneNode.parentIndex < 0 ? boneNode.transformation : skeletonFrames[boneNode.parentIndex] * boneNode.transformation;
        if (boneNode.skinned) {
            transforms[boneID] = boneNode.parentOffset;//parent here means the mesh node's frame, not the parent bone
        } else if (boneID < transforms.size()) {
            transforms[boneID] = skeletonFrames[boneID];
        }
    }
}

void ModelAsset::traverseAndSetJointTransform(const AnimationInterface &animation, float timeInTicks,
                                              std::vector<glm::mat4> &outJointTransforms) const {
    float timeOffset = 0.0f;
    const AnimationKeys &keys = getBoundKeys(animation, timeOffset);
    const AnimationKeys::KeyInterval interval = keys.findInterval(timeInTicks + timeOffset);
    skeletonFrames.resize(skeleton.size());
    for (uint32_t boneID = 0; boneID < skeleton.size(); ++boneID) {
        const BoneNode &boneNode = skeleton[boneID];
        glm::mat4 localTransform = boneNode.transformation;
        glm::vec3 translate, scale;
        glm::quat orientation;
        if (keys.sample(interval, boneID, translate, scale, orientation)) {
            localTransform = composeNodeTransform(translate, scale, glm::normalize(orientation));
        }
        skeletonFrames[boneID] = boneNode.parentIndex < 0 ? localTransform : skeletonFrames[boneNode.parentIndex] * localTransform;
        if (boneID < outJointTransforms.size()) {
            outJointTransforms[boneID] = skeletonFrames[boneID];
        }
    }
}

void ModelAsset::traverseAndSetBindPoseJointTransform(std::vector<glm::mat4> &outJointTransforms) const {
    skeletonFrames.resize(skeleton.size());
    for (uint32_t boneID = 0; boneID < skeleton.size(); ++boneID) {
        const BoneNode &boneNode = skeleton[boneID];
        skeletonFrames[boneID] = boneNode.parentIndex < 0 ? boneNode.transformation : skeletonFrames[boneNode.parentIndex] * boneNode.transformation;
        if (boneID < outJointTransforms.size()) {
            outJointTransforms[boneID] = skeletonFrames[boneID];
        }
    }
}

bool ModelAsset::isAnimated() const {
    return hasAnimation;
}

//the same lookup and tick rate getTransform plays with, so a time scrubbed to the end is the clip's last frame
float ModelAsset::getAnimationDurationMilliseconds(const std::string &animationName) const {
    if (animations.empty()) {
        return 0.0f;
    }
    std::map<std::string, std::shared_ptr<AnimationInterface>>::const_iterator found = animations.find(animationName);
    const std::shared_ptr<AnimationInterface> &animation = found != animations.end() ? found->second : animations.begin()->second;
    float ticksPerSecond = animation->getTicksPerSecond() != 0 ? animation->getTicksPerSecond() : (float) TICK_PER_SECOND;
    return animation->getDuration() / ticksPerSecond * 1000.0f;
}

void
ModelAsset::fillAnimationSet(unsigned int numAnimation, aiAnimation **pAnimations, const std::string &animationNamePrefix) {
    aiAnimation* currentAnimation;
    for (unsigned int i = 0; i < numAnimation; ++i) {
        currentAnimation = pAnimations[i];
        std::string animationName = animationNamePrefix;
        //std::cout << "add animation with name " << animationNamePrefix << animationName << std::endl;

        std::shared_ptr<AnimationAssimp> animationObject = std::make_shared<AnimationAssimp>(currentAnimation);
        animations[animationName] = animationObject;
        //Appearently Mixamo changed some logic, and some models that used to work no longer works.
        // Simple work around is to add both.
        animationName = animationNamePrefix + currentAnimation->mName.C_Str();
        animations[animationName] = animationObject;
    }
    //validate
}

bool ModelAsset::addAnimationAsSubSequence(const std::string &baseAnimationName, const std::string newAnimationName,
                                           float startTime, float endTime) {
    if(this->animations.find(baseAnimationName) == this->animations.end()) {
        //base animation not found
        return false;
    }
    std::shared_ptr<AnimationInterface> animationAssimp = this->animations[baseAnimationName];
    std::shared_ptr<AnimationAssimpSection> animation = std::make_shared<AnimationAssimpSection>(animationAssimp, startTime, endTime);

    this->animations[newAnimationName] = animation;
    indexAnimation(this->animations.find(newAnimationName));//outside a load a failure here exits
    if (AssetManager::hasLoadFailed()) {
        return false;
    }

    this->animationSections.push_back(AnimationSection(baseAnimationName, newAnimationName, startTime, endTime));
    std::cout << "animation created and added to sections" << std::endl;
    this->customizationAfterSave = true;
    return true;
}

bool ModelAsset::serializeCustomizations() {
    if(!customizationAfterSave) {
        return true;//nothing changed since the last save
    }
    //the LOD calibration and the overrides live in the same file, writing a fresh document would drop both
    const std::lock_guard<std::mutex> lock(LodMetadata::getFileMutex());
    std::string customizationPath = name + ".limon";
    tinyxml2::XMLDocument customizationDocument;
    tinyxml2::XMLElement * rootNode = nullptr;
    if (LimonFileSystem::loadXML(customizationPath, customizationDocument) == tinyxml2::XML_SUCCESS) {
        rootNode = customizationDocument.FirstChildElement("ModelCustomizations");
    }
    if (rootNode == nullptr) {
        customizationDocument.Clear();
        rootNode = customizationDocument.NewElement("ModelCustomizations");
        customizationDocument.InsertFirstChild(rootNode);
    }
    tinyxml2::XMLElement * previousAnimationsNode = rootNode->FirstChildElement("Animation");
    if (previousAnimationsNode != nullptr) {
        rootNode->DeleteChild(previousAnimationsNode);
    }

    tinyxml2::XMLElement * animationsSectionsNode = customizationDocument.NewElement("Animation");
    rootNode->InsertEndChild(animationsSectionsNode);
    for(auto it=this->animationSections.begin(); it != this->animationSections.end(); ++it) {
        tinyxml2::XMLElement *sectionElement = customizationDocument.NewElement("Section");
        animationsSectionsNode->InsertEndChild(sectionElement);

        tinyxml2::XMLElement *currentElement = customizationDocument.NewElement("BaseName");
        currentElement->SetText(it->baseAnimationName.c_str());
        sectionElement->InsertEndChild(currentElement);

        currentElement = customizationDocument.NewElement("Name");
        currentElement->SetText(it->animationName.c_str());
        sectionElement->InsertEndChild(currentElement);

        currentElement = customizationDocument.NewElement("StartTime");
        currentElement->SetText(std::to_string(it->startTime).c_str());
        sectionElement->InsertEndChild(currentElement);

        currentElement = customizationDocument.NewElement("EndTime");
        currentElement->SetText(std::to_string(it->endTime).c_str());
        sectionElement->InsertEndChild(currentElement);
    }

    tinyxml2::XMLError eResult = customizationDocument.SaveFile(customizationPath.c_str());
    if(eResult != tinyxml2::XML_SUCCESS) {
        std::cerr << "ERROR saving model customization: " << eResult << std::endl;
        return false;
    }
    customizationAfterSave = false;
    return true;
}

void ModelAsset::deserializeCustomizations() {
    tinyxml2::XMLDocument xmlDoc;
    tinyxml2::XMLError eResult = LimonFileSystem::loadXML(name + ".limon", xmlDoc);
    if (eResult != tinyxml2::XML_SUCCESS) {
        if(eResult == tinyxml2::XML_ERROR_FILE_NOT_FOUND) {
            //if no customization, this happens.
            return;
        } else {
            std::cerr << "Error loading XML " << (name + ".limon") << ": " << tinyxml2::XMLDocument::ErrorIDToName(eResult) << ". Customizations not loaded." << std::endl;
            return;
        }
    }

    tinyxml2::XMLNode * rootNode = xmlDoc.FirstChild();
    if (rootNode == nullptr) {
        std::cerr << "customization xml " << (name + ".limon") << " is not a valid XML." << std::endl;
        return;
    }

    tinyxml2::XMLElement* animationsNode =  rootNode->FirstChildElement("Animation");
    if (animationsNode == nullptr) {
        return;//a metadata file that only carries LOD calibration is normal, there is nothing to read here
    }
    tinyxml2::XMLElement* sectionNode =  animationsNode->FirstChildElement("Section");

    while(sectionNode != nullptr) {
        tinyxml2::XMLElement* baseNameNode = sectionNode->FirstChildElement("BaseName");
        if(baseNameNode == nullptr) {
            std::cerr << "Animation section without a base animation name can't be read. Animation loading not possible, skipping" << std::endl;
        } else {
            std::string baseName = baseNameNode->GetText();

            tinyxml2::XMLElement *animationNameNode = sectionNode->FirstChildElement("Name");
            if (animationNameNode == nullptr) {
                std::cerr << "Animation section name can't be read. Animation loading not possible, skipping"  << std::endl;
            } else {
                std::string animationSectionName = animationNameNode->GetText();
                tinyxml2::XMLElement *startTimeNode = sectionNode->FirstChildElement("StartTime");
                if (startTimeNode == nullptr) {
                    std::cerr << "Animation section start time can't be read. Animation loading not possible, skipping"  << std::endl;
                } else {
                    float startTime = std::stof(startTimeNode->GetText());

                    tinyxml2::XMLElement *endTimeNode = sectionNode->FirstChildElement("EndTime");
                    if (endTimeNode == nullptr) {
                        std::cerr << "Animation section end timecan't be read. Animation loading not possible, skipping"  << std::endl;
                    } else {
                        float endTime = std::stof(endTimeNode->GetText());
                        this->addAnimationAsSubSequence(baseName, animationSectionName, startTime, endTime);
                        if (AssetManager::hasLoadFailed()) {
                            return;
                        }
                    }
                }
            }
        }
        sectionNode = sectionNode->NextSiblingElement("Section");
    } // end of while (Section)




}

int32_t ModelAsset::buildEditorBoneTree(int32_t selectedBoneNodeID, bool followSelection) {
   if(!skeleton.empty()) {
       return buildEditorBoneTreeRecursive(0, selectedBoneNodeID, followSelection);
   }
   return -1;//not found
}

int32_t ModelAsset::buildEditorBoneTreeRecursive(uint32_t boneID, int32_t selectedBoneNodeID, bool followSelection) {
    int32_t result = -1;
    const BoneNode &boneNode = skeleton[boneID];
    bool isSelected = (selectedBoneNodeID == (int32_t)boneID);
    ImGuiTreeNodeFlags node_flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | (isSelected ? ImGuiTreeNodeFlags_Selected : 0);

    if(boneNode.subtreeEnd == boneID + 1) {
        node_flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
        ImGui::TreeNodeEx((boneNode.name + "##BoneTree" + std::to_string(boneID)).c_str(), node_flags);
        if (followSelection && isSelected) {
            ImGui::SetScrollHereY();
        }
        if (ImGui::IsItemClicked()) {
            result = boneID;
            return result;
        }
    } else {
        //the selected node itself counts too, so every level down to it opens
        if (followSelection && selectedBoneNodeID >= (int32_t)boneID && selectedBoneNodeID < (int32_t)boneNode.subtreeEnd) {
            //Force this branch open so navigating here from a preview-image click reveals the target node, even
            //if the user had this branch collapsed. Only forced for the one frame followSelection is true.
            ImGui::SetNextItemOpen(true, ImGuiCond_Always);
        }
        bool nodeOpen = ImGui::TreeNodeEx((boneNode.name + "##BoneTree" + std::to_string(boneID)).c_str(), node_flags);
        if (followSelection && isSelected) {
            ImGui::SetScrollHereY();
        }
        if(nodeOpen) {
            if (ImGui::IsItemClicked()) {
                result = boneID;
            }
            for (uint32_t childID = boneID + 1; childID < boneNode.subtreeEnd; childID = skeleton[childID].subtreeEnd) {
                result = std::max(buildEditorBoneTreeRecursive(childID, selectedBoneNodeID, followSelection), result);
            }
            ImGui::TreePop();
        } else {
            if (ImGui::IsItemClicked()) {
                result = boneID;
            }
        }

    }
    return result;
}

bool ModelAsset::isHullInsidePoints(const btShapeHull *hull, const glm::vec3 &pointsMin, const glm::vec3 &pointsMax, float margin) const {
    glm::vec3 pointsExtent = pointsMax - pointsMin;
    float tolerance = 0.001f * std::max(pointsExtent.x, std::max(pointsExtent.y, pointsExtent.z)) + margin;
    for (int hullPointIndex = 0; hullPointIndex < hull->numVertices(); ++hullPointIndex) {
        glm::vec3 hullPoint = GLMConverter::BltToGLM(hull->getVertexPointer()[hullPointIndex]);
        if (glm::any(glm::lessThan(hullPoint, pointsMin - tolerance)) ||
            glm::any(glm::greaterThan(hullPoint, pointsMax + tolerance))) {
            return false;
        }
    }
    return true;
}

btConvexHullShape *ModelAsset::buildConvexHull(const std::vector<glm::vec3> &points, const std::string &partName) const {
    if (points.empty()) {
        return nullptr;
    }
    glm::vec3 pointsMin(std::numeric_limits<float>::max());
    glm::vec3 pointsMax(-std::numeric_limits<float>::max());
    for (size_t pointIndex = 0; pointIndex < points.size(); ++pointIndex) {
        pointsMin = glm::min(pointsMin, points[pointIndex]);
        pointsMax = glm::max(pointsMax, points[pointIndex]);
    }
    //far from the origin a float can't hold the 0.001 margin below, so the hull is built around the points' own center
    glm::vec3 pointsCenter = (pointsMin + pointsMax) * 0.5f;
    btConvexHullShape *sourceShape = new btConvexHullShape();
    for (size_t pointIndex = 0; pointIndex < points.size(); ++pointIndex) {
        sourceShape->addPoint(GLMConverter::GLMToBlt(points[pointIndex] - pointsCenter), false);
    }
    sourceShape->recalcLocalAabb();
    glm::vec3 localMin = pointsMin - pointsCenter;
    glm::vec3 localMax = pointsMax - pointsCenter;

    sourceShape->setMargin(0.0f);//btShapeHull samples with margin included, the hull shape adds its own on top
    btShapeHull *hull = new btShapeHull(sourceShape);
    //with no margin every hull point is a source point, so one outside their box is the cube
    //HullLibrary::CleanupVertices puts in place of flat input, twice the points' size
    bool hullBuilt = hull->buildHull(sourceShape->getMargin()) && isHullInsidePoints(hull, localMin, localMax, 0.0f);
    if (!hullBuilt) {
        //sampling with a margin gives flat input thickness, so bullet builds a real hull
        sourceShape->setMargin(0.001f);
        hullBuilt = hull->buildHull(sourceShape->getMargin()) && isHullInsidePoints(hull, localMin, localMax, sourceShape->getMargin());
    }
    btConvexHullShape *hullShape;
    if (hullBuilt) {
        hullShape = new btConvexHullShape();
        for (int hullPointIndex = 0; hullPointIndex < hull->numVertices(); ++hullPointIndex) {
            hullShape->addPoint(hull->getVertexPointer()[hullPointIndex] + GLMConverter::GLMToBlt(pointsCenter), false);
        }
        hullShape->recalcLocalAabb();
    } else {
        std::cerr << "convex hull of " << name << " " << partName << " can't be simplified, using all " << points.size()
                  << " points, every collision test walks them" << std::endl;
        hullShape = new btConvexHullShape(reinterpret_cast<const btScalar *>(points.data()), (int) points.size(), sizeof(glm::vec3));
    }
    delete hull;
    delete sourceShape;
    return hullShape;
}

void ModelAsset::buildPhysicsMeshes() {
    baseTransform.setIdentity();
    baseTransform.setOrigin(GLMConverter::GLMToBlt(-1.0f * centerOffset));

    std::vector<std::shared_ptr<MeshAsset>> physicalMeshes = getPhysicsMeshes();
        //we can end up here if mass is 0, but if mass is not 0, we will not be using this one but the other one, so we need both
        // For animated, we can't get the triangles, so we just get the convex hull
    // This shape can be used for animated objects, or dynamic physical objects(non zero mass).
    // If it is a static object (mass 0), we will use the convex tringle mesh shale
    compoundShapeForConvex = new btCompoundShape();

    for(auto iter = physicalMeshes.begin(); iter != physicalMeshes.end(); ++iter) {

        if (this->isAnimated() || (*iter)->isAnimatedPart()) {
            continue;//collides through the per bone hulls below
        }
        btTriangleMesh *rawCollisionMesh = new btTriangleMesh();
        collisionTriangleMeshes.push_back(rawCollisionMesh);
        const std::vector<glm::vec3> &meshVertices = (*iter)->getVertices();
        const std::vector<glm::u16vec3> &meshFaces = (*iter)->getFaces();
        //faces holds every LOD's index range after LOD0, collision only wants the original
        for (uint32_t faceIndex = 0; faceIndex < (*iter)->getTriangleCount()[0]; ++faceIndex) {
            rawCollisionMesh->addTriangle(GLMConverter::GLMToBlt(meshVertices[meshFaces[faceIndex][0]]),
                                          GLMConverter::GLMToBlt(meshVertices[meshFaces[faceIndex][1]]),
                                          GLMConverter::GLMToBlt(meshVertices[meshFaces[faceIndex][2]]));
        }
        //btTriangleIndexVertexArray *indexArray = new btTriangleIndexVertexArray(rawCollisionMesh->getIndexedMeshArray()[0];
        btBvhTriangleMeshShape* bvhTriangleMeshShape = new btBvhTriangleMeshShape(rawCollisionMesh, true, true);
        meshCollisionShapesForTriangle.emplace_back(bvhTriangleMeshShape);

        //btConvexTriangleMeshShape only points at the striding mesh, and setLocalScaling writes the scale into
        //that mesh, so every shape sharing it (including the bvh one above) ends up with the last writer's
        //scale. Both branches below build a shape that owns its own points instead.
        //measured off the points themselves. getAabbMin/Max box the transformed source box, which a rotating
        //node transform makes larger than the mesh
        glm::vec3 meshMin(std::numeric_limits<float>::max());
        glm::vec3 meshMax(-std::numeric_limits<float>::max());
        for (size_t pointIndex = 0; pointIndex < meshVertices.size(); ++pointIndex) {
            meshMin = glm::min(meshMin, meshVertices[pointIndex]);
            meshMax = glm::max(meshMax, meshVertices[pointIndex]);
        }
        btCollisionShape *meshCollisionShape;
        if (rawCollisionMesh->getNumTriangles() > 24) {
            meshCollisionShape = buildConvexHull(meshVertices, "mesh " + (*iter)->getName());
            if (meshCollisionShape == nullptr) {
                continue;
            }
        } else {
            //few enough points for the support function to walk them all, so we skip building a hull
            meshCollisionShape = new btConvexHullShape(reinterpret_cast<const btScalar *>(meshVertices.data()),
                                                       (int) meshVertices.size(), sizeof(glm::vec3));
        }
        //a convex shape can not be bigger than the points it was built from, so if it is, the wrong points went in
        btVector3 shapeMin, shapeMax;
        meshCollisionShape->getAabb(btTransform::getIdentity(), shapeMin, shapeMax);
        //getAabb counts the margin twice for the broadphase, the shape itself only has it once
        btVector3 shapeSize = shapeMax - shapeMin - btVector3(2.0f, 2.0f, 2.0f) * meshCollisionShape->getMargin();
        glm::vec3 meshSize = meshVertices.empty() ? glm::vec3(0.0f) : meshMax - meshMin;
        float allowed = 1.2f;//margins and the hull's own padding make an exact match unreasonable
        if (shapeSize.x() > meshSize.x * allowed + 0.2f || shapeSize.y() > meshSize.y * allowed + 0.2f ||
            shapeSize.z() > meshSize.z * allowed + 0.2f) {
            std::cerr << "collision shape of " << name << " mesh " << (*iter)->getName()
                      << " is " << shapeSize.x() << "x" << shapeSize.y() << "x" << shapeSize.z()
                      << " while the mesh is " << meshSize.x << "x" << meshSize.y << "x" << meshSize.z
                      << ", triangles " << rawCollisionMesh->getNumTriangles() << std::endl;
        }
        compoundShapeForConvex->addChildShape(baseTransform, meshCollisionShape);
        reusableMeshes.emplace_back(meshCollisionShape);
    }

    if (this->isAnimated()) {
        //collected over every mesh first, a bone several meshes share would otherwise keep only the last mesh's part
        std::map<uint32_t, std::vector<glm::vec3>> bonePoints;
        for (std::vector<std::shared_ptr<MeshAsset>>::iterator meshIterator = physicalMeshes.begin(); meshIterator != physicalMeshes.end(); ++meshIterator) {
            if (!(*meshIterator)->isAnimatedPart()) {
                continue;
            }
            const std::vector<glm::vec3> &meshVertices = (*meshIterator)->getVertices();
            const std::vector<glm::lowp_uvec4> &vertexBoneIDs = (*meshIterator)->getBoneIDs();
            const std::vector<glm::vec4> &vertexBoneWeights = (*meshIterator)->getBoneWeights();
            size_t weightedVertexCount = std::min(meshVertices.size(), std::min(vertexBoneIDs.size(), vertexBoneWeights.size()));
            for (size_t vertexIndex = 0; vertexIndex < weightedVertexCount; ++vertexIndex) {
                float largestWeight = vertexBoneWeights[vertexIndex][0];//addWeightToVertex keeps them largest first
                for (int slot = 0; slot < 4; ++slot) {
                    float weight = vertexBoneWeights[vertexIndex][slot];
                    //a joint vertex goes to both bones, so the hulls overlap instead of leaving a gap
                    if (weight > 0.0f && weight >= 0.5f * largestWeight) {
                        uint32_t boneID = vertexBoneIDs[vertexIndex][slot];
                        bonePoints[boneID].push_back(meshVertices[vertexIndex]);
                        if (bulletTransformMap.find(boneID) == bulletTransformMap.end()) {
                            bulletTransformMap[boneID].setFromOpenGLMatrix(glm::value_ptr((*meshIterator)->getParentTransform()));
                        }
                    }
                }
            }
        }
        for (std::map<uint32_t, std::vector<glm::vec3>>::iterator boneIterator = bonePoints.begin(); boneIterator != bonePoints.end(); ++boneIterator) {
            btConvexHullShape *boneHull = buildConvexHull(boneIterator->second, "bone " + std::to_string(boneIterator->first));
            if (boneHull == nullptr) {
                continue;
            }
            bulletHullMap[boneIterator->first] = boneHull;
            reusableMeshes.emplace_back(boneHull);
            boneIdCompoundChildMap[boneIterator->first] = compoundShapeForConvex->getNumChildShapes();//get numchild actually increase with each new child add below
            compoundShapeForConvex->addChildShape(bulletTransformMap[boneIterator->first], boneHull);
        }
    }
}

btCompoundShape * ModelAsset::getCompoundShapeForMass(uint32_t mass, std::map<uint32_t, uint32_t> &boneIdCompoundChildMap, std::vector<btCollisionShape *>& childrenShapes) {

    btCompoundShape *copyMesh =new btCompoundShape();
    if (!this->isAnimated() && mass==0) {
        for(size_t i= 0; i < meshCollisionShapesForTriangle.size(); ++i) {
            //the wrapper is per instance, the bvh it points to is shared and stays with the asset
            btScaledBvhTriangleMeshShape *scaledChild = new btScaledBvhTriangleMeshShape(
                    reinterpret_cast<btBvhTriangleMeshShape *>(meshCollisionShapesForTriangle[i]), btVector3(1, 1, 1));
            childrenShapes.emplace_back(scaledChild);
            copyMesh->addChildShape(baseTransform, scaledChild);
        }
    } else {

        for(int i= 0; i < compoundShapeForConvex->getNumChildShapes(); ++i) {
            btCollisionShape *newChild;
            //no convex triangle mesh shape here on purpose, copies of one would all share a single striding mesh
            if(compoundShapeForConvex->getChildShape(i)->getShapeType() == CONVEX_HULL_SHAPE_PROXYTYPE) {
                newChild = new btConvexHullShape(*(static_cast<btConvexHullShape *>(compoundShapeForConvex->getChildShape(i))));
            } else {
                newChild = new btBoxShape(btVector3(1,1,1));
                std::cerr << "Unknown type of shape found" << std::endl;
            }
            childrenShapes.emplace_back(newChild);
            copyMesh->addChildShape(baseTransform, newChild);
        }
    }
    if (this->isAnimated()) {
        for(auto it = this->boneIdCompoundChildMap.begin(); it != this->boneIdCompoundChildMap.end(); ++it) {
            boneIdCompoundChildMap[it->first] = it->second;
        }
    }

    return copyMesh;
}

uint32_t ModelAsset::getMeshOrdinal(size_t meshIndex) const {
    const std::string &meshName = meshes[meshIndex]->getName();
    std::shared_ptr<Material> baseMaterial = getMeshMaterial(meshes[meshIndex]);
    if (baseMaterial == nullptr) {
        std::cerr << "Mesh " << meshName << " of " << name << " has no material. This should not happen." << std::endl;
        return 0;
    }
    uint32_t ordinal = 0;
    for (size_t earlierIndex = 0; earlierIndex < meshIndex; ++earlierIndex) {
        std::shared_ptr<Material> earlierBaseMaterial = getMeshMaterial(meshes[earlierIndex]);
        if (earlierBaseMaterial == nullptr) {
            std::cerr << "Mesh " << meshes[earlierIndex]->getName() << " of " << name << " has no material. This should not happen." << std::endl;
            continue;
        }
        if (meshes[earlierIndex]->getName() == meshName && earlierBaseMaterial->getHash() == baseMaterial->getHash()) {
            ++ordinal;
        }
    }
    return ordinal;
}

std::vector<size_t> ModelAsset::findMeshesOfOverride(const std::string &meshName, uint64_t baseMaterialHash, uint32_t ordinal) const {
    std::vector<size_t> meshIndices;
    for (size_t meshIndex = 0; meshIndex < meshes.size(); ++meshIndex) {
        if (meshes[meshIndex]->getName() != meshName) {
            continue;
        }
        if (baseMaterialHash != 0) {
            std::shared_ptr<Material> baseMaterial = getMeshMaterial(meshes[meshIndex]);
            if (baseMaterial == nullptr || baseMaterial->getHash() != baseMaterialHash || getMeshOrdinal(meshIndex) != ordinal) {
                continue;
            }
        }
        meshIndices.push_back(meshIndex);
    }
    return meshIndices;
}

ModelAsset::~ModelAsset() {
    //materialMap can have multiple names pointing at the same deduplicated Material (see registerMaterial()),
    // so unregister each distinct Material once, not once per name that happens to reference it.
    //Keyed by registrationID, the same identity the registry files them under. Safe because assignment is
    //deleted, so no two live materials can share one.
    std::unordered_set<uint32_t> unregisteredMaterials;
    for (auto materialIt: materialMap) {
        if (unregisteredMaterials.insert(materialIt.second->getRegistrationID()).second) {
            assetManager->getMaterialRegistry().unregisterMaterial(materialIt.second);
        }
    }

    for (unsigned int i = 0; i < shapeCopies.size(); ++i) {
        delete shapeCopies[i];
    }

    delete compoundShapeForConvex;

    for (btCollisionShape* shape:reusableMeshes) {
        delete shape;
    }

    for (btBvhTriangleMeshShape* shape:meshCollisionShapesForTriangle) {
        delete shape;
    }

    for (btTriangleMesh *triangleMesh : collisionTriangleMeshes) {
        delete triangleMesh;
    }
    //FIXME GPU side is not freed
}
