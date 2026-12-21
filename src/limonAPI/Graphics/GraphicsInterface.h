//
// Created by Engin Manap on 10.02.2016.
//

#ifndef LIMONENGINE_GRAPHICSINTERFACE_H
#define LIMONENGINE_GRAPHICSINTERFACE_H


#include <memory>
#include <map>
#include <unordered_map>
#include <vector>
#include <functional>


#define NR_MAX_MODELS (65536)//also the highest world object ID, each one has a transform slot
#define NR_MAX_RIGS 4096
//4x2 block per model, world transform in the left 2x2 quad, normal matrix in the right one. Depth passes only fetch the world quad. Width must stay a multiple of 4
#define MODEL_TRANSFORM_TEXTURE_WIDTH 1024
#define MODEL_TRANSFORM_TEXTURE_HEIGHT ((8 * NR_MAX_MODELS) / MODEL_TRANSFORM_TEXTURE_WIDTH)
#define NR_MAX_MODEL_INDEX_BATCH 4096
#define NR_MAX_MATERIALS 200//RenderList packs the slot into its keys, raising this past what fits stops the build in RenderListData.h
#define NR_BONE 128

#include "limonAPI/Options.h"
#include "Uniform.h"
#include "UniformBlockData.h"
#include <sstream>
#include <iomanip>

class Material;

class Light;

class GraphicsProgram;
class Texture;
class RenderMethodInterface;


class GraphicsInterface {
    friend class GraphicsProgram; //TODO This is to allow access of protected method createGraphicsProgram we should come up with something better
public:
    enum class TextureTypes {T2D, T2D_ARRAY, TCUBE_MAP, TCUBE_MAP_ARRAY};//Starting with digits is illegal
    enum class InternalFormatTypes {RED, RG8, R32F, RGB, RGBA, SRGB8_ALPHA8, RGB16F, RGBA16F, RGB32F, RGBA32F, DEPTH, COMPRESSED_RGB, COMPRESSED_RGBA };
    enum class FormatTypes {RED, RG, RGB, RGBA, DEPTH};
    enum class DataTypes {UNSIGNED_BYTE, FLOAT, HALF_FLOAT, UNSIGNED_SHORT, UNSIGNED_INT};
    enum class FrameBufferAttachPoints {NONE, COLOR0, COLOR1, COLOR2, COLOR3, COLOR4, COLOR5, COLOR6, DEPTH };
    enum class TextureWrapModes {NONE, REPEAT, BORDER, EDGE};
    enum class FilterModes {NEAREST, LINEAR, TRILINEAR};
    enum class CullModes {FRONT, BACK, NONE};
    enum class ScreenColorFormat {UNORM, sRGB};
    enum class ColorTextureFormat {UNORM, sRGB};

    //We reserve texture unit 0 as scratch pad, uploads bind there.
    // 1 -> Model transform texture
    // 2 -> Bone transform texture
    // 5 to 9 -> material, only in stages that draw with materials
    // every other unit is handed out at pipeline load by GraphicsPipeline::assignTextureUnits, never hardcode one
    static constexpr int32_t MODEL_BONE_TRANSFORM_TEXTURE_UNIT_START = 1;
    static constexpr int32_t FIRST_PIPELINE_TEXTURE_UNIT = MODEL_BONE_TRANSFORM_TEXTURE_UNIT_START + 2; // +2: model, bone
    //binding points of the shared blocks in Lights.glsl and PlayerInformation.glsl
    static constexpr uint32_t LIGHT_BLOCK_BINDING = 0;
    static constexpr uint32_t PLAYER_BLOCK_BINDING = 1;

protected:
    friend class Texture;
    friend class RenderMethodInterface;
    virtual uint32_t createTexture(int height, int width, TextureTypes type, InternalFormatTypes internalFormat, FormatTypes format, DataTypes dataType, uint32_t textureLayers) = 0;

    virtual bool deleteTexture(uint32_t textureID) = 0;

    virtual void setWrapMode(uint32_t textureID, TextureTypes textureType, TextureWrapModes wrapModeS,
                             TextureWrapModes wrapModeT, TextureWrapModes wrapModeR) = 0;

    virtual void setTextureBorder(uint32_t textureID, TextureTypes textureType, bool isBorderColorSet,
                                  const std::vector<float> &borderColors) = 0;

    virtual void setFilterMode(uint32_t textureID, TextureTypes textureType, FilterModes filterMode) = 0;

    //true when an sRGB image was stored as its bytes, sampling gives them back encoded
    virtual bool loadTextureData(uint32_t textureID, int height, int width, TextureTypes type, InternalFormatTypes internalFormat, FormatTypes format, DataTypes dataType, uint32_t depth,
                         void *data, void *data2, void *data3, void *data4, void *data5, void *data6) = 0;

    //2D only, data is tightly packed rows of the region
    virtual void updateTextureRegion(uint32_t textureID, int x, int y, int width, int height, FormatTypes format, DataTypes dataType, const void *data) = 0;

    //Should be used by GraphicsProgramOnly
    virtual uint32_t createGraphicsProgram(const std::string &vertexShaderContent, const std::string &vertexShaderName, const std::string &geometryShaderContent, const std::string &geometryShaderName, const std::string &fragmentShaderContent, const std::string &fragmentShaderName) = 0;
public:

    static std::string formatShaderCode(const std::string& shaderCode) {
        std::istringstream shaderStream(shaderCode);
        std::ostringstream formattedStream;
        std::string line;
        int lineNum = 1;
        while (std::getline(shaderStream, line)) {
            formattedStream << std::setw(4) << lineNum++ << " | " << line << "\n";
        }
        return formattedStream.str();
    }

    struct ContextInformation {
        int SDL_GL_ACCELERATED_VISUAL = 1;
        int SDL_GL_CONTEXT_MAJOR_VERSION = 3;
        int SDL_GL_CONTEXT_MINOR_VERSION = 3;
        int SDL_GL_CONTEXT_PROFILE_MASK = 1;
        int SDL_GL_CONTEXT_FLAGS = 1;
        int SDL_GL_FRAMEBUFFER_SRGB_CAPABLE = 0;//the baseline screen doesn't encode, backends ask for 1 with render_screenColorFormat sRGB
    };

    //per frame counters, all reset in clearFrame. the *RequestCount pairs are what the state cache was asked for,
    //the plain ones what it let through, so the difference is what the cache saved
    struct RenderStats {
        uint32_t triangleCount = 0;
        uint32_t lineCount = 0;
        uint32_t drawCallCount = 0;
        uint32_t instanceCount = 0;
        uint32_t batchCount = 0;
        uint32_t programSwitchCount = 0;
        uint32_t programSwitchRequestCount = 0;
        uint32_t textureBindCount = 0;
        uint32_t textureBindRequestCount = 0;
        uint32_t materialSwitchCount = 0;
        uint32_t uniformSetCount = 0;
    };

    virtual const RenderStats& getFrameStats() const = 0;
    //counters of the frame still being rendered, only meaningful as the difference of two reads
    virtual const RenderStats& getCurrentFrameStats() const = 0;
    //batches and material switches are decided above the backend, RenderList reports them here
    virtual void reportBatch(uint32_t materialSwitchCount) = 0;
    explicit GraphicsInterface(OptionsUtil::Options *options [[gnu::unused]]) {};
    virtual ContextInformation getContextInformation() = 0;
    //only valid after createGraphicsBackend, the header carries limits we can't know before there is a context
    virtual std::string getShaderHeader() const = 0;

    //render_screenColorFormat. With sRGB the screen encodes what is written to it, pipelines without linear color output don't load then
    virtual ScreenColorFormat getScreenColorFormat() const = 0;
    virtual ColorTextureFormat getColorTextureFormat() const = 0;
    virtual bool getFallbackContextInformation(ContextInformation& fallbackContext) = 0;
    virtual bool verifyContext() = 0;
    virtual bool createGraphicsBackend() = 0;
    virtual ~GraphicsInterface() {};

    virtual void attachModelTexture(const uint32_t program) = 0;
    virtual void attachRigTexture(const uint32_t program) = 0;
    virtual void attachMaterialUBO(const uint32_t program) = 0;
    virtual void initializeProgramAsset(const uint32_t programId,
                                        std::unordered_map<std::string, std::shared_ptr<Uniform>> &uniformMap, std::unordered_map<std::string, uint32_t> &attributesMap,
                                        std::unordered_map<std::string, std::pair<Uniform::VariableTypes, FrameBufferAttachPoints>> &outputMap) = 0;
    virtual void destroyProgram(uint32_t programID) = 0;

    virtual void bufferVertexData(const std::vector<glm::vec3> &vertices,
                          const std::vector<glm::u16vec3> &faces,
                          uint32_t &vao, uint32_t &vbo, const uint32_t attachPointer, uint32_t &ebo) = 0;
    virtual void bufferNormalData(const std::vector<glm::vec3> &colors,
                                  uint32_t &vao, uint32_t &vbo, const uint32_t attachPointer) = 0;
    virtual void bufferExtraVertexData(const std::vector<glm::vec4> &extraData,
                                       uint32_t &vao, uint32_t &vbo, const uint32_t attachPointer) = 0;
    virtual void bufferExtraVertexData(const std::vector<glm::lowp_uvec4> &extraData,
                                       uint32_t &vao, uint32_t &vbo, const uint32_t attachPointer) = 0;
    virtual void bufferVertexTextureCoordinates(const std::vector<glm::vec2> &textureCoordinates,
                                                uint32_t &vao, uint32_t &vbo, const uint32_t attachPointer) = 0;
    virtual void updateVertexData(const std::vector<glm::vec3> &vertices, const std::vector<glm::u16vec3> &faces,
                                  uint32_t &vbo, uint32_t &ebo) = 0;
    virtual void updateNormalData(const std::vector<glm::vec3> &colors, uint32_t &vbo) = 0;
    virtual void updateExtraVertexData(const std::vector<glm::vec4> &extraData, uint32_t &vbo) = 0;
    virtual void updateExtraVertexData(const std::vector<glm::lowp_uvec4> &extraData, uint32_t &vbo) = 0;
    virtual void updateVertexTextureCoordinates(const std::vector<glm::vec2> &textureCoordinates, uint32_t &vbo) = 0;
    virtual bool freeBuffer(const uint32_t bufferID) = 0;

    virtual bool freeVAO(const uint32_t VAO) = 0;

    virtual void clearFrame() = 0;

    virtual void render(const uint32_t program, const uint32_t vao, const uint32_t ebo, const uint32_t elementCount) = 0;
    virtual void render(const uint32_t program, const uint32_t vao, const uint32_t ebo, const uint32_t elementCount, const uint16_t *startIndex) = 0;

    virtual void reshape() = 0;

    virtual uint32_t createFrameBuffer(uint32_t width, uint32_t height) = 0;
    virtual void deleteFrameBuffer(uint32_t frameBufferID) = 0;
    virtual void attachDrawTextureToFrameBuffer(uint32_t frameBufferID, TextureTypes textureType, uint32_t textureID,
                                        FrameBufferAttachPoints attachPoint, int32_t layer = 0 , bool clear = false) = 0;
    //clears only this attachment, whatever is attached there now. Write masks and scissor of the stage don't apply
    virtual void clearFrameBufferAttachment(uint32_t frameBufferID, FrameBufferAttachPoints attachPoint) = 0;

    virtual void attachTexture(unsigned int textureID, unsigned int attachPoint) = 0;
    virtual void attach2DArrayTexture(unsigned int textureID, unsigned int attachPoint) = 0;
    virtual void attachCubeMap(unsigned int cubeMapID, unsigned int attachPoint) = 0;
    virtual void attachCubeMapArrayTexture(unsigned int textureID, unsigned int attachPoint) = 0;
    //debug label only, so GPU debuggers show the pipeline texture name instead of the GL id
    virtual void setTextureLabel(uint32_t textureID, const std::string& label) = 0;

    virtual bool getUniformLocation(const uint32_t programID, const std::string &uniformName, uint32_t &location) = 0;

    virtual const glm::mat4& getGUIOrthogonalProjectionMatrix() const  = 0;

    virtual void createDebugVAOVBO(uint32_t &vao, uint32_t &vbo, uint32_t bufferSize) = 0;
    virtual void drawLines(GraphicsProgram &program, uint32_t vao, uint32_t vbo, const std::vector<Line> &lines) = 0;

    virtual void clearDepthBuffer() = 0; //FIXME this should be removed

    virtual bool setUniform(const uint32_t programID, const uint32_t uniformID, const glm::mat4 &matrix) = 0;
    virtual bool setUniform(const uint32_t programID, const uint32_t uniformID, const glm::vec3 &vector) = 0;
    virtual bool setUniform(const uint32_t programID, const uint32_t uniformID, const std::vector<glm::vec3> &vectorArray) = 0;
    virtual bool setUniform(const uint32_t programID, const uint32_t uniformID, const float value) = 0;
    virtual bool setUniform(const uint32_t programID, const uint32_t uniformID, const int value) = 0;
    virtual bool setUniformArray(const uint32_t programID, const uint32_t uniformID, const std::vector<glm::mat4> &matrixArray) = 0;

    //these keep a copy per frame in flight and write and bind the current one. After swapFrameResources the
    //current copy holds data from frames ago, so everything must be written again before it is drawn with
    virtual uint32_t createUniformBuffer() = 0;
    virtual void deleteUniformBuffer(uint32_t bufferID) = 0;
    virtual void writeUniformBuffer(uint32_t bufferID, const UniformBlockData &data) = 0;
    virtual void bindUniformBuffer(uint32_t bufferID, uint32_t bindingPoint) = 0;
    //T2D with nearest filtering, bound with attachTexture like any other texture
    virtual uint32_t createFrameBufferedTexture(int height, int width, InternalFormatTypes internalFormat, FormatTypes format, DataTypes dataType) = 0;
    //2D region, data is tightly packed rows
    virtual void writeFrameBufferedTexture(uint32_t textureID, int x, int y, int width, int height, FormatTypes format, DataTypes dataType, const void *data) = 0;
    virtual void deleteFrameBufferedTexture(uint32_t textureID) = 0;
    virtual void swapFrameResources() = 0;

    virtual void switchRenderStage(uint32_t width, uint32_t height, uint32_t frameBufferID, bool blendEnabled, bool depthTestEnabled, bool depthWriteEnabled, bool scissorEnabled, bool framebufferSRGBEnabled,
                                   bool clearColor, bool clearDepth, CullModes cullMode, std::map<uint32_t, std::shared_ptr<Texture>> &inputs, const std::string &name) = 0;
    virtual void switchRenderStage(uint32_t width, uint32_t height, uint32_t frameBufferID, bool blendEnabled, bool depthTestEnabled, bool depthWriteEnabled, bool scissorEnabled, bool framebufferSRGBEnabled,
                                   bool clearColor, bool clearDepth, CullModes cullMode, const std::map<uint32_t, std::shared_ptr<Texture>> &inputs,
                                   const std::map<std::shared_ptr<Texture>,
                                           std::pair<FrameBufferAttachPoints, int>> &attachmentLayerMap, const std::string &name) = 0;

    virtual int getMaxTextureImageUnits() const = 0;

    virtual void setMaterial(const Material& material) = 0;
    virtual void setModelIndexesUBO(const std::vector<glm::uvec4> & modelIndicesList) = 0;
    virtual void attachModelIndicesUBO(const uint32_t programID) = 0;
    //The batch size for model index buffer. If you push more than this limit, it will be dropped because driver can't handle it.
    virtual uint32_t getModelIndexBatchCapacity() const = 0;

    virtual void renderInstanced(uint32_t program, uint32_t VAO, uint32_t EBO, uint32_t elementCount,
                                 uint32_t instanceCount) = 0;

    virtual void renderInstanced(uint32_t program, uint32_t VAO, uint32_t EBO, uint32_t elementCount, uint32_t startOffset,
                                 uint32_t instanceCount) = 0;

    virtual void setScissorRect(int32_t x, int32_t y, uint32_t width, uint32_t height) = 0;

    virtual void backupCurrentState() = 0;
    virtual void restoreLastState() = 0;

    virtual OptionsUtil::Options* getOptions() = 0;

    // GPU profiling hooks. Default no-ops so backends without GPU profiling support compile unchanged.
    // Vulkan backend should override these using TracyVkZone / vkCmdWriteTimestamp internally.
    virtual void initGpuContext() {}
    //zones nest, every begin needs exactly one end even when active is false
    virtual void beginGpuProfileZone(const char* name [[gnu::unused]], bool active [[gnu::unused]]) {}
    virtual void endGpuProfileZone() {}
    virtual void collectGpuProfilingData() {}
};

#endif //LIMONENGINE_GRAPHICSINTERFACE_H
