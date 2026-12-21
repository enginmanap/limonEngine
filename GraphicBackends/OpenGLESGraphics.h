//
// Created by engin on 24.09.2019.
//

#ifndef LIMONENGINE_OPENGLESGRAPHICS_H
#define LIMONENGINE_OPENGLESGRAPHICS_H

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <string>
#include <algorithm>
#include <vector>
#include "limonAPI/util/Logger.h"

#include <iostream>
#include <unordered_map>
#define GLEW_NO_GLU
#include <GL/glew.h>

#ifdef __APPLE__
#  include <OpenGL/gl.h>
#else

#include <GL/gl.h>
#include <memory>
#include <map>

#endif/*__APPLE__*/


#include "limonAPI/Options.h"
#include "limonAPI/Graphics/GraphicsInterface.h"
#include "Std140Layout.h"

class Material;

class Light;

class GraphicsProgram;
class Texture;

#ifdef TRACY_ENABLE
namespace tracy { class GpuCtxScope; }
#endif

extern "C" void createGraphicsBackend(OptionsUtil::Options* options, std::shared_ptr<GraphicsInterface>* backend);

const char* getEGLErrorString(GLenum error) {
    switch (error) {
        case GL_NO_ERROR:
            return "No error";
        case GL_INVALID_ENUM:
            return "Invalid enum";
        case GL_INVALID_VALUE:
            return "Invalid value";
        case GL_INVALID_OPERATION:
            return "Invalid operation";
        case GL_OUT_OF_MEMORY:
            return "Out of memory";
        case GL_INVALID_FRAMEBUFFER_OPERATION:
            return "Invalid framebuffer operation";
        default:
            return "Unknown error";
    }
}


class OpenGLESGraphics : public GraphicsInterface {
    friend class Texture;
    class OpenglState {
        unsigned int activeProgram;
        unsigned int activeTextureUnit;
        std::vector<unsigned int> textures;
        RenderStats& frameStats;//Stats are owned by backend, not by world.
        //GL defaults. Every GL_CULL_FACE or glCullFace call has to go through setCullMode or restoreState, or these stop matching the context
        bool cullFaceEnabled = false;
        GLenum cullFace = GL_BACK;
        //same for glDepthMask, GL_SCISSOR_TEST, glClearColor and glDrawBuffers: clears and attaches read these instead of asking the driver
        bool depthWriteEnabled = true;
        bool scissorEnabled = false;
        GLfloat clearColor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        GLint maxDrawBuffers = 1;
        std::unordered_map<GLuint, std::vector<GLenum>> frameBufferDrawBuffers;//framebuffer -> draw buffer n, COLORn or GL_NONE

        /* backup and restore part */
        GLenum last_active_texture;
        GLint last_program;
        GLint last_texture;
        GLint last_Texture2DArray;
        GLint last_sampler;
        GLint last_array_buffer;
        GLint last_element_array_buffer;
        GLint last_vertex_array;
        GLint last_polygon_mode[2];
        GLint last_viewport[4];
        GLint last_scissor_box[4];
        GLenum last_blend_src_rgb;
        GLenum last_blend_dst_rgb;
        GLenum last_blend_src_alpha;
        GLenum last_blend_dst_alpha;
        GLenum last_blend_equation_rgb;
        GLenum last_blend_equation_alpha;
        GLboolean last_enable_blend;
        GLboolean last_enable_cull_face;
        GLboolean last_enable_depth_test;
        GLboolean last_enable_scissor_test;
        /* backup and restore part */

        void attachTexture(GLuint textureID, GLuint textureUnit, GLenum type) {
            if (textureUnit >= textures.size()) {
                std::cerr << "OpenGLESGraphics: texture unit " << textureUnit
                          << " exceeds GL_MAX_TEXTURE_IMAGE_UNITS (" << textures.size()
                          << "). Update the render pipeline XML to use a lower index." << std::endl;
                return;
            }
            ++frameStats.textureBindRequestCount;
            if (textures[textureUnit] != textureID) {
                ++frameStats.textureBindCount;
                textures[textureUnit] = textureID;
                activateTextureUnit(textureUnit);
                glBindTexture(type, textureID);
            }
        }

    public:

        void backupState() {
            glGetIntegerv(GL_ACTIVE_TEXTURE, (GLint*)&last_active_texture);
            glGetIntegerv(GL_CURRENT_PROGRAM, &last_program);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &last_texture);
            glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY, &last_Texture2DArray);
            glGetIntegerv(GL_SAMPLER_BINDING, &last_sampler);
            glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &last_array_buffer);
            glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &last_element_array_buffer);
            glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &last_vertex_array);
            glGetIntegerv(GL_POLYGON_MODE, last_polygon_mode);
            glGetIntegerv(GL_VIEWPORT, last_viewport);
            glGetIntegerv(GL_SCISSOR_BOX, last_scissor_box);
            glGetIntegerv(GL_BLEND_SRC_RGB, (GLint*)&last_blend_src_rgb);
            glGetIntegerv(GL_BLEND_DST_RGB, (GLint*)&last_blend_dst_rgb);
            glGetIntegerv(GL_BLEND_SRC_ALPHA, (GLint*)&last_blend_src_alpha);
            glGetIntegerv(GL_BLEND_DST_ALPHA, (GLint*)&last_blend_dst_alpha);
            glGetIntegerv(GL_BLEND_EQUATION_RGB, (GLint*)&last_blend_equation_rgb);
            glGetIntegerv(GL_BLEND_EQUATION_ALPHA, (GLint*)&last_blend_equation_alpha);
            last_enable_blend = glIsEnabledi(GL_BLEND, 0);
            last_enable_cull_face = glIsEnabled(GL_CULL_FACE);
            last_enable_depth_test = glIsEnabled(GL_DEPTH_TEST);
            last_enable_scissor_test = glIsEnabled(GL_SCISSOR_TEST);
        }

        void restoreState() {
            // Restore modified GL state
            glUseProgram(last_program);
            glBindTexture(GL_TEXTURE_2D, last_texture);
            glBindTexture(GL_TEXTURE_2D_ARRAY, last_Texture2DArray);
            glBindSampler(0, last_sampler);
            glActiveTexture(last_active_texture);
            activeTextureUnit = last_active_texture;
            glBindVertexArray(last_vertex_array);
            glBindBuffer(GL_ARRAY_BUFFER, last_array_buffer);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, last_element_array_buffer);
            glBlendEquationSeparate(last_blend_equation_rgb, last_blend_equation_alpha);
            glBlendFuncSeparate(last_blend_src_rgb, last_blend_dst_rgb, last_blend_src_alpha, last_blend_dst_alpha);
            if (last_enable_blend) glEnablei(GL_BLEND,0); else glDisablei(GL_BLEND,0);
            if (last_enable_cull_face) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
            cullFaceEnabled = last_enable_cull_face;
            if (last_enable_depth_test) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
            if (last_enable_scissor_test) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
            scissorEnabled = last_enable_scissor_test;
            glPolygonMode(GL_FRONT_AND_BACK, last_polygon_mode[0]);
            glViewport(last_viewport[0], last_viewport[1], (GLsizei)last_viewport[2], (GLsizei)last_viewport[3]);
            glScissor(last_scissor_box[0], last_scissor_box[1], (GLsizei)last_scissor_box[2], (GLsizei)last_scissor_box[3]);
        }
        OpenglState(GLint textureUnitCount, RenderStats& frameStats) : activeProgram(0), frameStats(frameStats) {
            textures.resize(textureUnitCount);
            memset(textures.data(), 0, textureUnitCount * sizeof(int));
            activeTextureUnit = 0;
            glActiveTexture(GL_TEXTURE0);
            glGetIntegerv(GL_MAX_DRAW_BUFFERS, &maxDrawBuffers);
        }

        void setDepthWriteEnabled(bool enabled) {
            if (depthWriteEnabled != enabled) {
                glDepthMask(enabled ? GL_TRUE : GL_FALSE);
                depthWriteEnabled = enabled;
            }
        }

        bool isDepthWriteEnabled() const {
            return depthWriteEnabled;
        }

        void setScissorEnabled(bool enabled) {
            if (scissorEnabled != enabled) {
                if (enabled) {
                    glEnable(GL_SCISSOR_TEST);
                } else {
                    glDisable(GL_SCISSOR_TEST);
                }
                scissorEnabled = enabled;
            }
        }

        bool isScissorEnabled() const {
            return scissorEnabled;
        }

        void setClearColor(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha) {
            clearColor[0] = red;
            clearColor[1] = green;
            clearColor[2] = blue;
            clearColor[3] = alpha;
            glClearColor(red, green, blue, alpha);
        }

        const GLfloat* getClearColor() const {
            return clearColor;
        }

        GLint getMaxDrawBuffers() const {
            return maxDrawBuffers;
        }

        void addFrameBuffer(GLuint frameBufferID) {
            frameBufferDrawBuffers[frameBufferID] = std::vector<GLenum>(maxDrawBuffers, GL_NONE);//what createFrameBuffer sets
        }

        void removeFrameBuffer(GLuint frameBufferID) {
            frameBufferDrawBuffers.erase(frameBufferID);
        }

        //frameBufferID must be the bound one, a framebuffer addFrameBuffer never saw is asked once
        std::vector<GLenum>& getDrawBuffers(GLuint frameBufferID) {
            std::unordered_map<GLuint, std::vector<GLenum>>::iterator drawBuffers = frameBufferDrawBuffers.find(frameBufferID);
            if (drawBuffers != frameBufferDrawBuffers.end()) {
                return drawBuffers->second;
            }
            std::vector<GLenum> currentDrawBuffers(maxDrawBuffers, GL_NONE);
            for (GLint drawBufferIndex = 0; drawBufferIndex < maxDrawBuffers; ++drawBufferIndex) {
                GLint currentAttachment;
                glGetIntegerv(GL_DRAW_BUFFER0 + drawBufferIndex, &currentAttachment);
                currentDrawBuffers[drawBufferIndex] = (GLenum)currentAttachment;
            }
            return frameBufferDrawBuffers[frameBufferID] = currentDrawBuffers;
        }

        void activateTextureUnit(GLuint textureUnit) {
            if (activeTextureUnit != textureUnit) {
                activeTextureUnit = textureUnit;
                //https://www.khronos.org/opengles/sdk/1.1/docs/man/glActiveTexture.xml guarantees below works for texture selection
                glActiveTexture(GL_TEXTURE0 + textureUnit);
            }
        }

        void attach1DTexture(GLuint textureID, GLuint textureUnit) {
            attachTexture(textureID, textureUnit, GL_TEXTURE_1D);
        }

        void attachTexture(GLuint textureID, GLuint textureUnit) {
            attachTexture(textureID, textureUnit, GL_TEXTURE_2D);
        }

        void attach2DTextureArray(GLuint textureID, GLuint textureUnit) {
            attachTexture(textureID, textureUnit, GL_TEXTURE_2D_ARRAY);
        }

        void attachCubemap(GLuint textureID, GLuint textureUnit) {
            attachTexture(textureID, textureUnit, GL_TEXTURE_CUBE_MAP);
        }

        bool deleteTexture(GLuint textureID) {
            //clear this textures attachment state
            for (size_t i = 0; i < textures.size(); ++i) {
                if(textures[i] == textureID) {
                    textures[i] = 0;
                }
            }
            if (glIsTexture(textureID)) {
                glDeleteTextures(1, &textureID);
                return true;
            } else {

                return false;
            }
        }

        void attachCubemapArray(GLuint textureID, GLuint textureUnit) {
            attachTexture(textureID, textureUnit, GL_TEXTURE_CUBE_MAP_ARRAY_ARB);
        }


        void setCullMode(CullModes cullMode) {
            if (cullMode == CullModes::NONE) {
                if (cullFaceEnabled) {
                    glDisable(GL_CULL_FACE);
                    cullFaceEnabled = false;
                }
                return;
            }
            const GLenum requestedCullFace = cullMode == CullModes::FRONT ? GL_FRONT : GL_BACK;
            if (!cullFaceEnabled) {
                glEnable(GL_CULL_FACE);
                cullFaceEnabled = true;
            }
            if (cullFace != requestedCullFace) {
                glCullFace(requestedCullFace);
                cullFace = requestedCullFace;
            }
        }

        void setProgram(GLuint program) {
            ++frameStats.programSwitchRequestCount;
            if (program != this->activeProgram) {
                ++frameStats.programSwitchCount;
                glUseProgram(program);
                this->activeProgram = program;
            }
        }
    };

private:
    GLenum error;
    GLint maxTextureImageUnits;
    OpenglState *state;

    unsigned int screenHeight, screenWidth;
    float aspect;
    std::vector<GLuint> bufferObjects;
    std::vector<GLuint> vertexArrays;
    //every handle has one copy per frame in flight, writes and binds use the current one
    struct FrameResources {
        static constexpr uint32_t COPY_COUNT = 3;
        struct UniformBufferCopies {
            GLuint copies[COPY_COUNT];
            size_t copySizes[COPY_COUNT];//0 until the first write sizes the copy
        };
        struct TextureCopies {
            GLuint copies[COPY_COUNT];
        };
        uint32_t index = 0;
        std::unordered_map<uint32_t, UniformBufferCopies> uniformBuffers;//keyed by the handle we gave out
        std::unordered_map<uint32_t, TextureCopies> textures;
        std::unordered_map<uint32_t, uint32_t> uniformBindings;//binding point to handle, rebound on swap
        std::unordered_map<uint32_t, uint32_t> textureUnits;//texture unit to handle, rebound on swap
        std::vector<uint8_t> blockBytes;//std140 bytes of the block being written, reused so the per frame writes don't allocate
    };
    FrameResources frameResources;

    GLuint allMaterialsUBOLocation;
    GLuint allModelIndexesUBOLocation;
    GLuint combineFrameBuffer;

    OptionsUtil::Options *options;

    int32_t materialUniformSize = 2 * sizeof(glm::vec4);
    int32_t modelUniformSize = sizeof(glm::mat4);
    //Set here so checks before initialize don't get garbage. Real value will set after initialization
    uint32_t modelIndexBatchCapacity = NR_MAX_MODEL_INDEX_BATCH;

    std::vector<glm::vec4>frustumPlanes;
    glm::mat4 orthogonalProjectionMatrix;
    RenderStats frameStats;
    RenderStats lastFrameStats;//what getFrameStats reports, so readers get a complete frame wherever in the frame they ask

    bool isProgramInterfaceQuerySupported = false;
    bool isFrameBufferParameterSupported = false;
    bool isDebugOutputSupported = false;
    bool isTimerQuerySupported = false;
    bool isIndexedBlendSupported = false;//glEnablei is ES 3.2 or GL_EXT_draw_buffers_indexed, we fall back to the global switch

#ifdef TRACY_ENABLE
    std::vector<tracy::GpuCtxScope*> gpuZoneStack;//inactive begins push nullptr, so toggling tracing mid-frame can't unbalance the ends
#endif

public:

    const RenderStats& getFrameStats() const override {
        return lastFrameStats;
    }

    const RenderStats& getCurrentFrameStats() const override {
        return frameStats;
    }

    void reportBatch(uint32_t materialSwitchCount) override {
        ++frameStats.batchCount;
        frameStats.materialSwitchCount += materialSwitchCount;
    }

    bool getFrameBufferParameterSupported() const {
        return isFrameBufferParameterSupported;
    }



private:

    ScreenColorFormat screenColorFormat;
    ColorTextureFormat colorTextureFormat;
    bool linearColor;
    bool isSRGBWriteControlSupported = false;//GL_EXT_sRGB_write_control, only an sRGB screen requires it

    //sRGB screen: exits when the default framebuffer would not encode the linear colors the pipeline writes
    void verifyDefaultFramebufferSRGB();

    void applyFramebufferSRGB(bool framebufferSRGBEnabled);

    inline bool checkErrors(const std::string &callerFunc __attribute((unused))) {
#ifndef NDEBUG
        GLenum fbStatus = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (fbStatus != GL_FRAMEBUFFER_COMPLETE) {
            std::cerr << "FB status while " << callerFunc << " is " << fbStatus << std::endl;
        }
        bool hasError = false;
        while ((error = glGetError()) != GL_NO_ERROR) {
            std::cerr << "error found on GL context while " << callerFunc << ":" << error << ": " << getEGLErrorString(error)
                      << std::endl;
            hasError = true;
        }
        return hasError;
#else
        return false;
#endif
    };

    inline void pushDebugGroup(const std::string& groupName) {
#ifndef NDEBUG
        if(isDebugOutputSupported) {
            glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0, groupName.length(), groupName.c_str());
        }
#endif
    }
    inline void popDebugGroup() {
#ifndef NDEBUG
        if(isDebugOutputSupported) {
            glPopDebugGroup();
        }
#endif
    }

    GLuint createShader(GLenum eShaderType, const std::string &strShaderContent, const std::string& shaderName);

    GLuint createProgram(const std::vector<GLuint> &);

    GLuint generateBuffer(const GLuint number);

    bool deleteBuffer(const GLuint number, const GLuint bufferID);

    GLuint generateVAO(const GLuint number);

    bool deleteVAO(const GLuint number, const GLuint bufferID);

    void fillUniformAndOutputMaps(const GLuint program,
            std::unordered_map<std::string, std::shared_ptr<Uniform>> &uniformMap,
            std::unordered_map<std::string, uint32_t> &attributesMap,
            std::unordered_map<std::string, std::pair<Uniform::VariableTypes, FrameBufferAttachPoints>> &outputMap);

    void attachGeneralUBOs(const GLuint program);
    void bufferExtraVertexData(uint32_t elementPerVertexCount, GLenum elementType, uint32_t dataSize,
                               const void *extraData, uint32_t &vao, uint32_t &vbo,
                               const uint32_t attachPointer);


    Uniform::VariableTypes getVariableType(const GLenum typeEnum) const;

    Uniform::VariableTypes getSamplerVariableType(const GLint *queryResults) const;
protected:
    uint32_t createTexture(int height, int width, TextureTypes type, InternalFormatTypes internalFormat, FormatTypes format, DataTypes dataType, uint32_t textureLayers) override;

    bool deleteTexture(GLuint textureID) override;

    void setWrapMode(uint32_t textureID, TextureTypes textureType, TextureWrapModes wrapModeS,
                     TextureWrapModes wrapModeT, TextureWrapModes wrapModeR) override;

    void setTextureBorder(uint32_t textureID, TextureTypes textureType, bool isBorderColorSet,
                          const std::vector<float> &borderColors) override;

    void setFilterMode(uint32_t textureID, TextureTypes textureType, FilterModes filterMode) override;

    bool loadTextureData(uint32_t textureID, int height, int width, TextureTypes type, InternalFormatTypes internalFormat, FormatTypes format, DataTypes dataType, uint32_t depth,
                         void *data, void *data2, void *data3, void *data4, void *data5, void *data6) override;

    void updateTextureRegion(uint32_t textureID, int x, int y, int width, int height, FormatTypes format, DataTypes dataType, const void *data) override;

    uint32_t createGraphicsProgram(const std::string &vertexShaderContent, const std::string &vertexShaderName, const std::string &geometryShaderFileContent, const std::string &geometryShaderFileName, const std::string &fragmentShaderFileContent, const std::string &fragmentShaderFileName) override;

public:


    explicit OpenGLESGraphics(OptionsUtil::Options *options);

    GraphicsInterface::ContextInformation getContextInformation() override;

    std::string getShaderHeader() const override;

    ScreenColorFormat getScreenColorFormat() const override {
        return screenColorFormat;
    }

    ColorTextureFormat getColorTextureFormat() const override {
        return colorTextureFormat;
    }
    bool getFallbackContextInformation(GraphicsInterface::ContextInformation& fallbackContext) override;
    bool verifyContext() override;
    bool createGraphicsBackend() override;

    ~OpenGLESGraphics() override;

    void attachModelTexture(const uint32_t program) override;
    void attachRigTexture(const uint32_t program) override;

    void attachMaterialUBO(const uint32_t program) override;

    void initializeProgramAsset(const uint32_t programId,
                                std::unordered_map<std::string, std::shared_ptr<Uniform>> &uniformMap,
                                std::unordered_map<std::string, uint32_t> &attributesMap,
                                std::unordered_map<std::string, std::pair<Uniform::VariableTypes, FrameBufferAttachPoints>> &outputMap) override;

    void destroyProgram(uint32_t programID) override;

    void bufferVertexData(const std::vector<glm::vec3> &vertices,
                          const std::vector<glm::u16vec3> &faces,
                          uint32_t &vao, uint32_t &vbo, const uint32_t attachPointer, uint32_t &ebo) override;

    void bufferNormalData(const std::vector<glm::vec3> &colors,
                          uint32_t &vao, uint32_t &vbo, const uint32_t attachPointer) override;

    void bufferExtraVertexData(const std::vector<glm::vec4> &extraData,
                               uint32_t &vao, uint32_t &vbo, const uint32_t attachPointer) override;

    void bufferExtraVertexData(const std::vector<glm::lowp_uvec4> &extraData,
                               uint32_t &vao, uint32_t &vbo, const uint32_t attachPointer) override;

    void bufferVertexTextureCoordinates(const std::vector<glm::vec2> &textureCoordinates,
                                        uint32_t &vao, uint32_t &vbo, const uint32_t attachPointer) override;
    void updateVertexData(const std::vector<glm::vec3> &vertices, const std::vector<glm::u16vec3> &faces,
                          uint32_t &vbo, uint32_t &ebo) override;
    void updateNormalData(const std::vector<glm::vec3> &normals, uint32_t &vbo) override;
    void updateExtraVertexData(const std::vector<glm::vec4> &extraData, uint32_t &vbo) override;
    void updateExtraVertexData(const std::vector<glm::lowp_uvec4> &extraData, uint32_t &vbo) override;
    void updateVertexTextureCoordinates(const std::vector<glm::vec2> &textureCoordinates, uint32_t &vbo) override;
    bool freeBuffer(const uint32_t bufferID) override;

    bool freeVAO(const uint32_t VAO) override;

    void backupCurrentState() override;

    void restoreLastState() override;

    void initGpuContext() override;
    void beginGpuProfileZone(const char* name, bool active) override;
    void endGpuProfileZone() override;
    void collectGpuProfilingData() override;

    void clearFrame() override {

        //additional depths for Directional is not needed, but depth for point is reqired, because there is no way to clear
        //it per layer, so we are clearing per frame. This also means, lights should not reuse the textures.
        glBindFramebuffer(GL_FRAMEBUFFER, 0);//combining doesn't need depth test either
        glClear(GL_COLOR_BUFFER_BIT);//clear for default

        lastFrameStats = frameStats;
        frameStats = RenderStats();
        checkErrors("clearFrame");
    }

    void render(const uint32_t program, const uint32_t vao, const uint32_t ebo, const uint32_t elementCount) override {
        this->render(program, vao, ebo, elementCount, nullptr);
    }

    void render(const uint32_t program, const uint32_t vao, const uint32_t ebo, const uint32_t elementCount, const uint16_t *startIndex) override;

    void reshape() override;

    uint32_t createFrameBuffer(uint32_t width, uint32_t height) override;
    void deleteFrameBuffer(uint32_t frameBufferID) override;
    void attachDrawTextureToFrameBuffer(uint32_t frameBufferID, TextureTypes textureType, uint32_t textureID,
                                        FrameBufferAttachPoints attachPoint, int32_t layer = 0 , bool clear = false) override;
    void clearFrameBufferAttachment(uint32_t frameBufferID, FrameBufferAttachPoints attachPoint) override;

    void attachTexture(unsigned int textureID, unsigned int attachPoint) override;

    void setTextureLabel(uint32_t textureID, const std::string& label) override {
#ifndef NDEBUG
        if(isDebugOutputSupported) {
            glObjectLabel(GL_TEXTURE, textureID, (GLsizei)label.length(), label.c_str());
        }
#endif
    }
    void attach2DArrayTexture(unsigned int textureID, unsigned int attachPoint) override;

    void attachCubeMap(unsigned int cubeMapID, unsigned int attachPoint) override;
    void attachCubeMapArrayTexture(unsigned int textureID, unsigned int attachPoint) override;


    bool getUniformLocation(const uint32_t programID, const std::string &uniformName, uint32_t &location) override;


    const glm::mat4& getGUIOrthogonalProjectionMatrix() const override { return orthogonalProjectionMatrix; }

    void createDebugVAOVBO(uint32_t &vao, uint32_t &vbo, uint32_t bufferSize) override;

    void drawLines(GraphicsProgram &program, uint32_t vao, uint32_t vbo, const std::vector<Line> &lines) override;

    void clearDepthBuffer() override {
        glClear(GL_DEPTH_BUFFER_BIT);
    }

    bool setUniform(const uint32_t programID, const uint32_t uniformID, const glm::mat4 &matrix) override;

    bool setUniform(const uint32_t programID, const uint32_t uniformID, const glm::vec3 &vector) override;

    bool setUniform(const uint32_t programID, const uint32_t uniformID, const std::vector<glm::vec3> &vectorArray) override;

    bool setUniform(const uint32_t programID, const uint32_t uniformID, const float value) override;

    bool setUniform(const uint32_t programID, const uint32_t uniformID, const int value) override;

    bool setUniformArray(const uint32_t programID, const uint32_t uniformID, const std::vector<glm::mat4> &matrixArray) override;

    uint32_t createUniformBuffer() override;

    void deleteUniformBuffer(uint32_t bufferID) override;

    void writeUniformBuffer(uint32_t bufferID, const UniformBlockData &data) override;

    void bindUniformBuffer(uint32_t bufferID, uint32_t bindingPoint) override;

    uint32_t createFrameBufferedTexture(int height, int width, InternalFormatTypes internalFormat, FormatTypes format, DataTypes dataType) override;

    void writeFrameBufferedTexture(uint32_t textureID, int x, int y, int width, int height, FormatTypes format, DataTypes dataType, const void *data) override;

    void deleteFrameBufferedTexture(uint32_t textureID) override;

    void swapFrameResources() override;

    void switchRenderStage(uint32_t width, uint32_t height, uint32_t frameBufferID, bool blendEnabled, bool depthTestEnabled, bool depthWriteEnabled, bool scissorEnabled, bool framebufferSRGBEnabled,
                           bool clearColor, bool clearDepth, CullModes cullMode, std::map<uint32_t, std::shared_ptr<Texture>> &inputs, const std::string &name) override;
    void switchRenderStage(uint32_t width, uint32_t height, uint32_t frameBufferID, bool blendEnabled, bool depthTestEnabled, bool depthWriteEnabled, bool scissorEnabled, bool framebufferSRGBEnabled,
                           bool clearColor, bool clearDepth, CullModes cullMode, const std::map<uint32_t, std::shared_ptr<Texture>> &inputs,
                           const std::map<std::shared_ptr<Texture>,
                                   std::pair<FrameBufferAttachPoints, int>> &attachmentLayerMap, const std::string &name) override;

    int getMaxTextureImageUnits() const override {
        return maxTextureImageUnits;
    }

    uint32_t getModelIndexBatchCapacity() const override {
        return modelIndexBatchCapacity;
    }

    void setMaterial(const Material& material) override;

    void setModelIndexesUBO(const std::vector<glm::uvec4> &modelIndicesList) override;

    void attachModelIndicesUBO(const uint32_t programID) override;

    void renderInstanced(uint32_t program, uint32_t VAO, uint32_t EBO, uint32_t elementCount,
                         uint32_t instanceCount) override;

    void renderInstanced(uint32_t program, uint32_t VAO, uint32_t EBO, uint32_t elementCount, uint32_t startOffset,
                         uint32_t instanceCount) override;

    void setScissorRect(int32_t x, int32_t y, uint32_t width, uint32_t height) override {
        glScissor(x,y,width,height);
    }

    OptionsUtil::Options* getOptions() override {
        return options;
    }
};


#endif //LIMONENGINE_OPENGLESGRAPHICS_H
