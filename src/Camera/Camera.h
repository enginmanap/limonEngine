//
// Created by engin on 09/02/2023.
//

#ifndef LIMONENGINE_CAMERA_H
#define LIMONENGINE_CAMERA_H

#include "Renderable.h"
#include "vector"
#include "Utils/HashUtil.h"
#include "iostream"
#include "limonAPI/Options.h"

class CameraAttachment;

class Camera {
    std::vector<HashUtil::HashedString> selfTags;

    //what shaders read for a light's camera. It has to match the depth in its layers, so it only follows the camera when it is drawn
    std::vector<glm::mat4> shaderShadowMatrices;
    glm::vec3 shaderPosition = glm::vec3(0.0f);
    float shaderPixelSize = 0.0f;
    float shaderRange = 0.0f;
    int32_t lightSlot = -1;//index in the light block, its layers follow from it. -1 for inactive lights and the player
    uint64_t drawnTick = 0;
    bool drawn = false;
    bool drawPending = false;

protected:
    std::string name;

    static void calculateFrustumCorners(const glm::mat4 &cameraMatrix,
                                        const glm::mat4 &projectionMatrix, std::vector<glm::vec4> &corners) {
        corners.clear();
        const auto inv = glm::inverse(projectionMatrix * cameraMatrix);

        for (unsigned int x = 0; x < 2; ++x)
        {
            for (unsigned int y = 0; y < 2; ++y)
            {
                for (unsigned int z = 0; z < 2; ++z)
                {
                    const glm::vec4 pt =
                            inv * glm::vec4(
                                    2.0f * x - 1.0f,
                                    2.0f * y - 1.0f,
                                    2.0f * z - 1.0f,
                                    1.0f);
                    corners.push_back(pt / pt.w);
                }
            }
        }
    }

    //normalizing the whole vec4 would scale distances down the further the plane is from origin, breaking the sphere test
    static void normalizePlane(glm::vec4 &plane) {
        plane /= glm::length(glm::vec3(plane));
    }

    //signed distance of the AABB corner furthest along the plane normal, negative means whole box is behind the plane
    static float distanceOfFurthestCorner(const glm::vec3 &aabbMin, const glm::vec3 &aabbMax, const glm::vec4 &plane) {
        return (plane.x >= 0.0f ? aabbMax.x : aabbMin.x) * plane.x
             + (plane.y >= 0.0f ? aabbMax.y : aabbMin.y) * plane.y
             + (plane.z >= 0.0f ? aabbMax.z : aabbMin.z) * plane.z
             + plane.w;
    }

    static void calculateFrustumPlanes(const glm::mat4 &cameraMatrix, const glm::mat4 &projectionMatrix, std::vector<glm::vec4> &planes) {
        assert(planes.size() == 6);
        glm::mat4 clipMat;

        for(int i = 0; i < 4; i++) {
            glm::vec4 cameraRow = cameraMatrix[i];
            clipMat[i].x =  cameraRow.x * projectionMatrix[0].x + cameraRow.y * projectionMatrix[1].x +
                            cameraRow.z * projectionMatrix[2].x + cameraRow.w * projectionMatrix[3].x;
            clipMat[i].y =  cameraRow.x * projectionMatrix[0].y + cameraRow.y * projectionMatrix[1].y +
                            cameraRow.z * projectionMatrix[2].y + cameraRow.w * projectionMatrix[3].y;
            clipMat[i].z =  cameraRow.x * projectionMatrix[0].z + cameraRow.y * projectionMatrix[1].z +
                            cameraRow.z * projectionMatrix[2].z + cameraRow.w * projectionMatrix[3].z;
            clipMat[i].w =  cameraRow.x * projectionMatrix[0].w + cameraRow.y * projectionMatrix[1].w +
                            cameraRow.z * projectionMatrix[2].w + cameraRow.w * projectionMatrix[3].w;
        }

        planes[RIGHT].x = clipMat[0].w - clipMat[0].x;
        planes[RIGHT].y = clipMat[1].w - clipMat[1].x;
        planes[RIGHT].z = clipMat[2].w - clipMat[2].x;
        planes[RIGHT].w = clipMat[3].w - clipMat[3].x;
        normalizePlane(planes[RIGHT]);

        planes[LEFT].x = clipMat[0].w + clipMat[0].x;
        planes[LEFT].y = clipMat[1].w + clipMat[1].x;
        planes[LEFT].z = clipMat[2].w + clipMat[2].x;
        planes[LEFT].w = clipMat[3].w + clipMat[3].x;
        normalizePlane(planes[LEFT]);

        planes[BOTTOM].x = clipMat[0].w + clipMat[0].y;
        planes[BOTTOM].y = clipMat[1].w + clipMat[1].y;
        planes[BOTTOM].z = clipMat[2].w + clipMat[2].y;
        planes[BOTTOM].w = clipMat[3].w + clipMat[3].y;
        normalizePlane(planes[BOTTOM]);

        planes[TOP].x = clipMat[0].w - clipMat[0].y;
        planes[TOP].y = clipMat[1].w - clipMat[1].y;
        planes[TOP].z = clipMat[2].w - clipMat[2].y;
        planes[TOP].w = clipMat[3].w - clipMat[3].y;
        normalizePlane(planes[TOP]);

        planes[BACK].x = clipMat[0].w - clipMat[0].z;
        planes[BACK].y = clipMat[1].w - clipMat[1].z;
        planes[BACK].z = clipMat[2].w - clipMat[2].z;
        planes[BACK].w = clipMat[3].w - clipMat[3].z;
        normalizePlane(planes[BACK]);

        planes[FRONT].x = clipMat[0].w + clipMat[0].z;
        planes[FRONT].y = clipMat[1].w + clipMat[1].z;
        planes[FRONT].z = clipMat[2].w + clipMat[2].z;
        planes[FRONT].w = clipMat[3].w + clipMat[3].z;
        normalizePlane(planes[FRONT]);
    }

public:

    enum FrustumSide
    {
        RIGHT	= 0,		// The RIGHT side of the frustum
        LEFT	= 1,		// The LEFT	 side of the frustum
        BOTTOM	= 2,		// The BOTTOM side of the frustum
        TOP		= 3,		// The TOP side of the frustum
        BACK	= 4,		// The BACK	side of the frustum
        FRONT	= 5			// The FRONT side of the frustum
    };

    enum class CameraTypes {PERSPECTIVE, ORTHOGRAPHIC, CUBE, INVALID};

    // moved here so both perpective and orthographic can use it
    static std::vector<float> readCascadeLimits(OptionsUtil::Options* options) {
        std::vector<float> cascadeLimits;
        const long cascadeCount = options->getOption<long>(HASH("shadow_cascadeCount")).getOrDefault(4L);
        const OptionsUtil::Options::Option<std::vector<float>> cascadeLimitListOption = options->getOption<std::vector<float>>(HASH("shadow_cascadeLimitList"));
        if(cascadeLimitListOption.isUsable()) {
            const std::vector<float> cascadeListOption = cascadeLimitListOption.get();
            if(cascadeListOption.size() != static_cast<size_t>(cascadeCount)) {
                std::cerr << "\"CascadeLimitList doesn't contain same number of elements as cascade count. Cascade setup will use defaults" << std::endl;
                cascadeLimits = {0.01f, 10.0f, 100.0f, 1000.0f, 10000.0f};
            } else {
                cascadeLimits.emplace_back(0.01f);
                for (size_t i = 0; i < cascadeListOption.size(); ++i) {
                    cascadeLimits.emplace_back(cascadeListOption[i]);
                }
            }
        } else {
            std::cerr << "\"CascadeLimitList option not found, cascade setup will use defaults" << std::endl;
            cascadeLimits = {0.01f, 10.0f, 100.0f, 1000.0f, 10000.0f};
        }
        return cascadeLimits;
    }

    const std::string& getName() const {
        return name;
    }

    virtual ~Camera() = default;

    virtual CameraTypes getType() const = 0;

    virtual bool isDirty() const = 0;

    virtual void clearDirty() = 0;

    virtual bool isVisible(const glm::vec3& position, float radius) const = 0;
    virtual bool isVisible(const glm::vec3& aabbMin, const glm::vec3& aabbMax) const = 0;

    virtual const glm::mat4& getCameraMatrix() = 0;

    virtual const glm::mat4& getCameraMatrixConst() const = 0;

    virtual const glm::mat4& getProjectionMatrix() const = 0;

    //world size of one pixel, per meter of getDepthTo where the pixel grows with depth. 0 is no pixel
    virtual float getPixelSize() const {
        return 0.0f;
    }

    virtual bool isPixelGrowingWithDepth() const {
        return false;
    }

    virtual float getDepthTo(const glm::vec3& aabbMin [[gnu::unused]], const glm::vec3& aabbMax [[gnu::unused]]) const {
        return 0.0f;
    }

    //a light's camera: the box's size over the biggest its shadow can be drawn, 1 for a directional light
    virtual float getSmallestShadowScale(const glm::vec3& aabbMin [[gnu::unused]], const glm::vec3& aabbMax [[gnu::unused]]) const {
        return 1.0f;
    }

    //a light's camera: the nearest the box's shadow can land to the viewer, over its magnification there
    virtual float getNearestShadowTo(const glm::vec3& viewer [[gnu::unused]], const glm::vec3& aabbMin [[gnu::unused]], const glm::vec3& aabbMax [[gnu::unused]]) const {
        return 0.0f;
    }

    virtual const glm::vec3& getPosition() const = 0;

    virtual const glm::vec3& getCenter() const = 0;

    virtual const glm::vec3& getUp() const = 0;

    virtual void setCameraAttachment(CameraAttachment* cameraAttachment) = 0;

    // We support cascades on both types of camera
    // It might not be ideal for orthographic cameras, but it allows us to align the rendering without knowing camera type
    virtual const std::vector<std::vector<glm::vec4>>& getFrustumCorners() const {
        static const std::vector<std::vector<glm::vec4>> empty;
        return empty;
    }

    void addTag(const std::string& text) {
        HashUtil::HashedString tag(text);
        if(!hasTag(tag.hash)) {
            selfTags.emplace_back(tag);
        }
    }

    //FIXME this is slower than it needs to be
    bool hasTag(uint64_t hash) const {
        for (const HashUtil::HashedString& hashedString:selfTags) {
            if(hashedString.hash == hash) {
                return true;
            }
        }
        return false;
    }

    const std::vector<HashUtil::HashedString>& getTags() const{
        return selfTags;
    }

    //a light's camera: the matrices its layers are drawn with
    virtual void copyShadowMatricesTo(std::vector<glm::mat4>& shadowMatrices) const {
        shadowMatrices.clear();
    }

    //a point light's camera: the distance its depth is divided by
    virtual float getRange() const {
        return 0.0f;
    }

    //only when it will be drawn, or was never drawn. Otherwise shaders read values its layers weren't drawn with
    void updateShaderView(uint64_t tick, bool willBeDrawn) {
        copyShadowMatricesTo(shaderShadowMatrices);
        shaderPosition = getPosition();
        shaderPixelSize = getPixelSize();
        shaderRange = getRange();
        if (willBeDrawn) {
            drawnTick = tick;
            drawn = true;
        }
    }

    const std::vector<glm::mat4>& getShaderShadowMatrices() const {
        return shaderShadowMatrices;
    }

    const glm::vec3& getShaderPosition() const {
        return shaderPosition;
    }

    float getShaderPixelSize() const {
        return shaderPixelSize;
    }

    float getShaderRange() const {
        return shaderRange;
    }

    int32_t getLightSlot() const {
        return lightSlot;
    }

    void setLightSlot(int32_t lightSlot) {
        this->lightSlot = lightSlot;
        resetDrawn();//the new slot's layers hold another light's depth
    }

    bool wasDrawn() const {
        return drawn;
    }

    uint64_t getDrawnTick() const {
        return drawnTick;
    }

    //needed by a render method: culled for this frame and drawn in it
    bool isDrawPending() const {
        return drawPending;
    }

    void setDrawPending(bool drawPending) {
        this->drawPending = drawPending;
    }

    void resetDrawn() {
        drawn = false;
        drawPending = false;
    }

};


#endif //LIMONENGINE_CAMERA_H
