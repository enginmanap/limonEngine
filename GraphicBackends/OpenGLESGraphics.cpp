//
// Created by engin on 24.09.2019.
//

#include "OpenGLESGraphics.h"
#include "limonAPI/Graphics/GraphicsProgram.h"

#include "Material.h"
#include "Graphics/Texture.h"

#ifdef TRACY_ENABLE
#include "tracy/TracyOpenGL.hpp"
#endif

void createGraphicsBackend(OptionsUtil::Options* options, std::shared_ptr<GraphicsInterface>* backend) {
    *backend = std::make_shared<OpenGLESGraphics>(options);
}

GLuint OpenGLESGraphics::createShader(GLenum eShaderType, const std::string &strShaderContent, const std::string& shaderName) {
    GLuint shader = glCreateShader(eShaderType);

    const char *shaderCodePtr = strShaderContent.c_str();
    glShaderSource(shader, 1, &shaderCodePtr, nullptr);

    glCompileShader(shader);

    GLint status;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &status);

    if (status == GL_FALSE) {
        GLint infoLogLength;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &infoLogLength);

        GLchar *strInfoLog = new GLchar[infoLogLength + 1];
        glGetShaderInfoLog(shader, infoLogLength, nullptr, strInfoLog);
        const char *strShaderType = nullptr;

        switch (eShaderType) {
            case GL_VERTEX_SHADER:
                strShaderType = "vertex";
                break;

            case GL_GEOMETRY_SHADER:
                strShaderType = "geometry";
                break;

            case GL_FRAGMENT_SHADER:
                strShaderType = "fragment";
                break;
            default: break;
        }

        std::cerr << "File: " << shaderName << "\n"
                  << strShaderType << " type shader could not be compiled:\n"
                  << strInfoLog << "\n--- Shader Code ---\n"
                  << GraphicsInterface::formatShaderCode(strShaderContent) << std::endl;
        delete[] strInfoLog;
        glDeleteShader(shader);
        shader = 0;

    }
    checkErrors("createShader");
    return shader;
}


GLuint OpenGLESGraphics::createProgram(const std::vector<GLuint> &shaderList) {
    GLuint program = glCreateProgram();

    for (size_t iLoop = 0; iLoop < shaderList.size(); iLoop++) {
        glAttachShader(program, shaderList[iLoop]);
    }

    glLinkProgram(program);

    GLint status;
    glGetProgramiv(program, GL_LINK_STATUS, &status);

    if (status == GL_FALSE) {
        GLint infoLogLength;
        glGetProgramiv(program, GL_INFO_LOG_LENGTH, &infoLogLength);

        GLchar *strInfoLog = new GLchar[infoLogLength + 1];
        glGetProgramInfoLog(program, infoLogLength, nullptr, strInfoLog);
        std::cerr << "Linking failed: \n" << strInfoLog << std::endl;
        delete[] strInfoLog;
    } else {
        //std::cout << "Program compiled successfully" << std::endl;
    }

    for (size_t iLoop = 0; iLoop < shaderList.size(); iLoop++) {
        glDetachShader(program, shaderList[iLoop]);
    }

    checkErrors("createProgram");
    return program;
}

uint32_t OpenGLESGraphics::createGraphicsProgram(const std::string &vertexShaderContent, const std::string &vertexShaderName, const std::string &geometryShaderContent, const std::string &geometryShaderName, const std::string &fragmentShaderContent, const std::string &fragmentShaderName) {
    GLuint program;
    std::vector<GLuint> shaderList;
    checkErrors("before create shaders");
    shaderList.push_back(createShader(GL_VERTEX_SHADER, vertexShaderContent, vertexShaderName));
    if(!geometryShaderContent.empty()){
        shaderList.push_back(createShader(GL_GEOMETRY_SHADER, geometryShaderContent, geometryShaderName));
    }
    shaderList.push_back(createShader(GL_FRAGMENT_SHADER, fragmentShaderContent, fragmentShaderName));

    program = createProgram(shaderList);
    std::for_each(shaderList.begin(), shaderList.end(), glDeleteShader);
    attachGeneralUBOs(program);
    checkErrors("createGraphicsProgram");
    return program;
}


void OpenGLESGraphics::initializeProgramAsset(const uint32_t programId,
                                            std::unordered_map<std::string, std::shared_ptr<Uniform>> &uniformMap, std::unordered_map<std::string, uint32_t> &attributesMap,
                                            std::unordered_map<std::string, std::pair<Uniform::VariableTypes, FrameBufferAttachPoints>> &outputMap) {

    fillUniformAndOutputMaps(programId, uniformMap, attributesMap, outputMap);
    checkErrors("initializeProgramAsset");
}

void OpenGLESGraphics::destroyProgram(uint32_t programID) {
    glDeleteProgram(programID);
    checkErrors("destroyProgram");
}

void OpenGLESGraphics::fillUniformAndOutputMaps(const GLuint program,
        std::unordered_map<std::string, std::shared_ptr<Uniform>> &uniformMap,
        std::unordered_map<std::string, uint32_t> &attributesMap,
        std::unordered_map<std::string, std::pair<Uniform::VariableTypes, FrameBufferAttachPoints>> &outputMap) {
    GLint i;
    GLint count;

    GLint size; // size of the variable
    GLenum type; // type of the variable (float, vec3 or mat4, etc)

    GLint maxLength;

    glGetProgramiv(program, GL_ACTIVE_UNIFORM_MAX_LENGTH, &maxLength);

    GLchar* name = new GLchar[maxLength]; // variable name in GLSL
    GLsizei length; // name length

    glGetProgramiv(program, GL_ACTIVE_UNIFORMS, &count);
    //std::cout << "Active Uniforms:" << count << std::endl;

    uint32_t uniformLocation;
    for (i = 0; i < count; i++) {
        glGetActiveUniform(program, (GLuint)i, maxLength, &length, &size, &type, name);
        uniformLocation = glGetUniformLocation(program, name);

        //std::cout << "Uniform " << i << " Location: " << uniformLocation << " Type: " << type << " Name: " << name << std::endl;
        uniformMap[name] = std::make_shared<Uniform>(uniformLocation, name, getVariableType(type), size);
    }


    delete[] name;

    glGetProgramiv(program, GL_ACTIVE_ATTRIBUTE_MAX_LENGTH, &maxLength);
    name = new GLchar[maxLength];

    glGetProgramiv(program, GL_ACTIVE_ATTRIBUTES, &count);
    //std::cout << "Active Uniforms:" << count << std::endl;

    uint32_t attributeLocation;
    for (i = 0; i < count; i++) {
        glGetActiveAttrib(program, (GLuint)i, maxLength, &length, &size, &type, name);
        attributeLocation = glGetAttribLocation(program, name);

        attributesMap[name] = attributeLocation;
    }

    delete[] name;

    if (isProgramInterfaceQuerySupported) {
        glGetProgramInterfaceiv(program, GL_PROGRAM_OUTPUT, GL_MAX_NAME_LENGTH, &maxLength);
        name = new GLchar[maxLength];

        glGetProgramInterfaceiv(program, GL_PROGRAM_OUTPUT, GL_ACTIVE_RESOURCES, &count);
        bool depthAdded = false;
        for(i = 0; i < count; i++) {
            glGetProgramResourceName(program, GL_PROGRAM_OUTPUT, i, maxLength, &size, name);
            const GLenum properties[2] = {GL_TYPE, GL_LOCATION};
            GLint queryResults[2];
            Uniform::VariableTypes variableType;
            glGetProgramResourceiv(program, GL_PROGRAM_OUTPUT, i, 2, properties, 2, nullptr, queryResults);
            variableType = getSamplerVariableType(queryResults);
            FrameBufferAttachPoints attachPoint;
            switch (queryResults[1]) {
                case 0:     attachPoint=FrameBufferAttachPoints::COLOR0;  break;
                case 1:     attachPoint=FrameBufferAttachPoints::COLOR1;  break;
                case 2:     attachPoint=FrameBufferAttachPoints::COLOR2;  break;
                case 3:     attachPoint=FrameBufferAttachPoints::COLOR3;  break;
                case 4:     attachPoint=FrameBufferAttachPoints::COLOR4;  break;
                case 5:     attachPoint=FrameBufferAttachPoints::COLOR5;  break;
                case 6:     attachPoint=FrameBufferAttachPoints::COLOR6;  break;
                default:    attachPoint=FrameBufferAttachPoints::NONE;
            }

            if(strcmp(name, "gl_FragDepth") == 0) {
                depthAdded = true;
                outputMap["Depth"] = std::make_pair(variableType, FrameBufferAttachPoints::DEPTH);
            } else {
                outputMap[name] = std::make_pair(variableType, attachPoint);
            }

        }
        if(!depthAdded) {
            /**
             * FIXME this is causing a lot of headache. We need a better way to detect if a program writes to depth or not.
             */
            outputMap["Depth"] =std::make_pair(Uniform::VariableTypes::TEXTURE_2D, FrameBufferAttachPoints::DEPTH);//Depth is always written
        }
        delete[] name;
    }

    checkErrors("fillUniformAndOutputMaps");
}


Uniform::VariableTypes OpenGLESGraphics::getVariableType(const GLenum typeEnum) const {
    switch (typeEnum) {
        case GL_SAMPLER_CUBE:
        case GL_SAMPLER_CUBE_SHADOW:
            return Uniform::VariableTypes::CUBEMAP;
        case GL_SAMPLER_CUBE_MAP_ARRAY_ARB:
        case GL_SAMPLER_CUBE_MAP_ARRAY_SHADOW:
            return Uniform::VariableTypes::CUBEMAP_ARRAY;
        case GL_SAMPLER_2D:
        case GL_SAMPLER_2D_SHADOW:
            return Uniform::VariableTypes::TEXTURE_2D;
        case GL_SAMPLER_2D_ARRAY:
        case GL_SAMPLER_2D_ARRAY_SHADOW:
            return Uniform::VariableTypes::TEXTURE_2D_ARRAY;
        case GL_BOOL:                       return Uniform::VariableTypes::BOOL;
        case GL_INT:                        return Uniform::VariableTypes::INT;
        case GL_FLOAT:                      return Uniform::VariableTypes::FLOAT;
        case GL_FLOAT_VEC2:                 return Uniform::VariableTypes::FLOAT_VEC2;
        case GL_FLOAT_VEC3:                 return Uniform::VariableTypes::FLOAT_VEC3;
        case GL_FLOAT_VEC4:                 return Uniform::VariableTypes::FLOAT_VEC4;
        case GL_FLOAT_MAT4:                 return Uniform::VariableTypes::FLOAT_MAT4;
        default:                            return Uniform::VariableTypes::UNDEFINED;
    }
}

Uniform::VariableTypes OpenGLESGraphics::getSamplerVariableType(const GLint *queryResults) const {
    Uniform::VariableTypes variableType;
    switch (queryResults[0]) {
        case GL_SAMPLER_CUBE:
        case GL_SAMPLER_CUBE_SHADOW:
            variableType = Uniform::VariableTypes::CUBEMAP;
            break;
        case GL_SAMPLER_CUBE_MAP_ARRAY_ARB:
        case GL_SAMPLER_CUBE_MAP_ARRAY_SHADOW:
            variableType = Uniform::VariableTypes::CUBEMAP_ARRAY;
            break;
        case GL_SAMPLER_2D:
        case GL_SAMPLER_2D_SHADOW:
            variableType = Uniform::VariableTypes::TEXTURE_2D;
            break;
        case GL_SAMPLER_2D_ARRAY:
        case GL_SAMPLER_2D_ARRAY_SHADOW:
            variableType = Uniform::VariableTypes::TEXTURE_2D_ARRAY;
            break;
        case GL_INT:
        case GL_FLOAT:
        case GL_FLOAT_VEC2:
        case GL_FLOAT_VEC3:
        case GL_FLOAT_VEC4:
            variableType = Uniform::VariableTypes::TEXTURE_2D;
            break;
        default:
            variableType = Uniform::VariableTypes::UNDEFINED;
    }
    return variableType;
}

void OpenGLESGraphics::attachModelTexture(const uint32_t program) {
    GLint allModelsAttachPoint = glGetUniformLocation(program, "allModelTransformsTexture");
    this->setUniform(program, allModelsAttachPoint, GraphicsInterface::MODEL_BONE_TRANSFORM_TEXTURE_UNIT_START);
    checkErrors("attachModelTexture");
}

void OpenGLESGraphics::attachRigTexture(const uint32_t program) {
    GLint allBonesAttachPoint = glGetUniformLocation(program, "allBoneTransformsTexture");
    this->setUniform(program, allBonesAttachPoint, GraphicsInterface::MODEL_BONE_TRANSFORM_TEXTURE_UNIT_START + 1);
    checkErrors("attachRigTexture");
}

void OpenGLESGraphics::attachModelIndicesUBO(const uint32_t programID) {
    GLuint allModelIndexesAttachPoint = 8;

    int uniformIndex = glGetUniformBlockIndex(programID, "ModelIndexBlock");
    if (uniformIndex >= 0) {
        glBindBuffer(GL_UNIFORM_BUFFER, allModelIndexesUBOLocation);
        glUniformBlockBinding(programID, uniformIndex, allModelIndexesAttachPoint);
        glBindBufferRange(GL_UNIFORM_BUFFER, allModelIndexesAttachPoint, allModelIndexesUBOLocation, 0,
                          sizeof(glm::uvec4) * modelIndexBatchCapacity);
        glBindBuffer(GL_UNIFORM_BUFFER, 0);
    }
    checkErrors("attachModelIndicesUBO");
}

void OpenGLESGraphics::attachMaterialUBO(const uint32_t program){

    GLuint allMaterialsAttachPoint = 9;

    int uniformIndex = glGetUniformBlockIndex(program, "MaterialInformationBlock");
    if (uniformIndex >= 0) {
        glBindBuffer(GL_UNIFORM_BUFFER, allMaterialsUBOLocation);
        glUniformBlockBinding(program, uniformIndex, allMaterialsAttachPoint);
        glBindBufferBase(GL_UNIFORM_BUFFER, allMaterialsAttachPoint, allMaterialsUBOLocation);
        glBindBuffer(GL_UNIFORM_BUFFER, 0);
    }

    checkErrors("attachMaterialUBO");
}

void OpenGLESGraphics::attachGeneralUBOs(const GLuint program){
    //only the block to binding point link, which buffer sits on the point is bindUniformBuffer's job
    int uniformIndex = glGetUniformBlockIndex(program, "LightSourceBlock");
    if (uniformIndex >= 0) {
        glUniformBlockBinding(program, uniformIndex, GraphicsInterface::LIGHT_BLOCK_BINDING);
    }

    int uniformIndex2 = glGetUniformBlockIndex(program, "PlayerTransformBlock");
    if (uniformIndex2 >= 0) {
        glUniformBlockBinding(program, uniformIndex2, GraphicsInterface::PLAYER_BLOCK_BINDING);
    }
}


OpenGLESGraphics::OpenGLESGraphics(OptionsUtil::Options *options): GraphicsInterface(options), options(options) {
    //read once: the shader header is built from these, a later change would mix stored and expected colors
    std::string screenFormatName = options->getOption<std::string>(HASH("render_screenColorFormat")).getOrDefault("UNORM");
    if (screenFormatName != "UNORM" && screenFormatName != "sRGB") {
        std::cerr << "render_screenColorFormat \"" << screenFormatName << "\" is unknown, using UNORM." << std::endl;
    }
    screenColorFormat = screenFormatName == "sRGB" ? ScreenColorFormat::sRGB : ScreenColorFormat::UNORM;
    std::string textureFormatName = options->getOption<std::string>(HASH("render_colorTextureFormat")).getOrDefault("UNORM");
    if (textureFormatName != "UNORM" && textureFormatName != "sRGB") {
        std::cerr << "render_colorTextureFormat \"" << textureFormatName << "\" is unknown, using UNORM." << std::endl;
    }
    colorTextureFormat = textureFormatName == "sRGB" ? ColorTextureFormat::sRGB : ColorTextureFormat::UNORM;
    linearColor = options->getOption<bool>(HASH("render_linearColor")).getOrDefault(false);
    if (!linearColor && (screenColorFormat == ScreenColorFormat::sRGB || colorTextureFormat == ColorTextureFormat::sRGB)) {
        std::cerr << "render_linearColor False needs render_screenColorFormat and render_colorTextureFormat UNORM, an sRGB one hands the shaders linear values. Exiting.. " << std::endl;
        exit(-1);
    }
    std::cout << "Color options: screen " << (screenColorFormat == ScreenColorFormat::sRGB ? "sRGB" : "UNORM")
              << ", textures " << (colorTextureFormat == ColorTextureFormat::sRGB ? "sRGB" : "UNORM")
              << ", linear " << (linearColor ? "True" : "False") << std::endl;
}

//on an sRGB screen the pipeline writes linear colors and the surface encodes them, so one that doesn't (EGL_KHR_gl_colorspace missing) shows everything too dark.
//Asking the driver is unreliable, so write a mid gray and read back what got stored: 0.5 reads back near 188 when it encodes
void OpenGLESGraphics::verifyDefaultFramebufferSRGB() {
    GLfloat previousClearColor[4];
    glGetFloatv(GL_COLOR_CLEAR_VALUE, previousClearColor);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glEnable(GL_FRAMEBUFFER_SRGB_EXT);
    glClearColor(0.5f, 0.5f, 0.5f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    GLubyte probePixel[4] = {0, 0, 0, 0};
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, probePixel);
    glDisable(GL_FRAMEBUFFER_SRGB_EXT);
    glClearColor(previousClearColor[0], previousClearColor[1], previousClearColor[2], previousClearColor[3]);
    if(probePixel[0] < 160) {
        std::cerr << "The default framebuffer doesn't encode sRGB, the window surface didn't get an sRGB color space (linear 0.5 read back as "
                  << static_cast<int>(probePixel[0]) << "). Set render_screenColorFormat to UNORM. Exiting.. " << std::endl;
        exit(-1);
    }
}

OpenGLESGraphics::ContextInformation OpenGLESGraphics::getContextInformation() {
    GraphicsInterface::ContextInformation contextInformation;
    contextInformation.SDL_GL_ACCELERATED_VISUAL = 1;
    contextInformation.SDL_GL_CONTEXT_MAJOR_VERSION = 3;
    contextInformation.SDL_GL_CONTEXT_MINOR_VERSION = 1;
    contextInformation.SDL_GL_CONTEXT_PROFILE_MASK = 4;
    contextInformation.SDL_GL_CONTEXT_FLAGS = 1;
    contextInformation.SDL_GL_FRAMEBUFFER_SRGB_CAPABLE = screenColorFormat == ScreenColorFormat::sRGB ? 1 : 0;//a UNORM screen stores what is written, only the sRGB one encodes
    return contextInformation;
}

std::string OpenGLESGraphics::getShaderHeader() const {
    return "#version 310 es\n"
           "#extension GL_EXT_shader_io_blocks : enable\n"
           "#extension GL_EXT_geometry_shader : enable\n"
           "#extension GL_EXT_texture_cube_map_array : enable\n"
           + std::string(linearColor ? "#define LIMON_LINEAR_COLOR\n" : "")
           + std::string(screenColorFormat == ScreenColorFormat::UNORM ? "#define LIMON_SCREEN_UNORM\n" : "")
           + std::string(colorTextureFormat == ColorTextureFormat::UNORM ? "#define LIMON_TEXTURES_UNORM\n" : "") +
           "precision highp float;\n"
           "precision highp sampler2D;\n"
           "precision highp sampler2DArray;\n"
           "precision highp samplerCubeArray;\n"
           "precision highp sampler2DArrayShadow;\n"
           "precision highp samplerCubeArrayShadow;\n"
           "precision highp int;\n"
           "#define NR_MODEL_INDEX_BATCH " + std::to_string(modelIndexBatchCapacity) + "\n"
           "#define MODEL_TRANSFORM_TEXTURE_WIDTH " + std::to_string(MODEL_TRANSFORM_TEXTURE_WIDTH);
}

bool OpenGLESGraphics::createGraphicsBackend() {

    this->screenHeight = options->getScreenHeight();
    this->screenWidth = options->getScreenWidth();
    GLenum rev;
    error = GL_NO_ERROR;
    glewExperimental = GL_TRUE;
    rev = glewInit();

    if (GLEW_OK != rev) {
        std::cerr << "GLEW init Error: " << glewGetErrorString(rev) << std::endl;
        if (glDispatchCompute != nullptr)
        {
            std::cerr << "but compute is here, so ignore" << std::endl;
        } else {
            exit(1);
        }
    } else {
        std::cout << "GLEW Init: Success!" << std::endl;
    }
    checkErrors("after Context creation");

    glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &maxTextureImageUnits);

    std::cout << "Maximum number of texture image units is " << maxTextureImageUnits << std::endl;
    state = new OpenglState(maxTextureImageUnits, frameStats);

    state->setClearColor(0.2f, 0.2f, 0.2f, 1.0f);
    // Setup
    //glDisable(GL_CULL_FACE);

    glFrontFace(GL_CCW);
    state->setCullMode(CullModes::BACK);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDepthRangef(0.0f, 1.0f);

    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    std::cout << "Rendererer: " << glGetString(GL_RENDERER) << std::endl  // e.g. Intel HD Graphics 3000 OpenGL Engine
              << "GL version: " << glGetString(GL_VERSION) << std::endl;    // e.g. 3.2 INTEL-8.0.61

    std::cout << "Supported GLSL version is "<< (char *) glGetString(GL_SHADING_LANGUAGE_VERSION) << std::endl;

    GLint n, i;
    glGetIntegerv(GL_NUM_EXTENSIONS, &n);
    std::cout << "found " << n << " extensions." << std::endl;
    bool isCubeMapArraySupported = false;
    char extensionNameBuffer[100];
    int foundExtensionCount = 0;
    for (i = 0; i < n; i++) {
        sprintf(extensionNameBuffer, "%s", glGetStringi(GL_EXTENSIONS, i));
        if(std::strcmp(extensionNameBuffer, "GL_EXT_texture_cube_map_array") == 0) {
            isCubeMapArraySupported = true;
            ++foundExtensionCount;
        }
        if(std::strcmp(extensionNameBuffer, "GL_EXT_sRGB_write_control") == 0) {
            isSRGBWriteControlSupported = true;
            ++foundExtensionCount;
        }
        if(std::strcmp(extensionNameBuffer, "GL_KHR_debug") == 0) {
            isDebugOutputSupported = true;
            ++foundExtensionCount;
        }
        if(std::strcmp(extensionNameBuffer, "GL_EXT_disjoint_timer_query") == 0) {
            isTimerQuerySupported = true;
            ++foundExtensionCount;
        }
        if(std::strcmp(extensionNameBuffer, "GL_EXT_draw_buffers_indexed") == 0) {
            isIndexedBlendSupported = true;
            ++foundExtensionCount;
        }

        if (foundExtensionCount == 5) {
            break;
        }
    }
    pushDebugGroup("Start-up");
    //program interface query and framebuffer parameters are core in ES 3.1, and verifyContext refuses anything lower.
    //They used to be tested against ARB names, which an ES driver never reports, so both stayed off on every ES device
    isProgramInterfaceQuerySupported = true;
    isFrameBufferParameterSupported = true;
    GLint contextMajor = 0, contextMinor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &contextMajor);
    glGetIntegerv(GL_MINOR_VERSION, &contextMinor);
    if (contextMajor > 3 || (contextMajor == 3 && contextMinor >= 2)) {
        isIndexedBlendSupported = true;//core since ES 3.2
    }

    if(!isCubeMapArraySupported) {
        std::cerr << "Cubemap array support is mandatory, exiting.. " << std::endl;
        exit(-1);
    }

    if(!isProgramInterfaceQuerySupported) {
        std::cerr << "Program Interface Query support is missing, auto discovery of shaders will not work... " << std::endl;
    }

    std::cout << "Cubemap array support is present. " << std::endl;

    if (screenColorFormat == ScreenColorFormat::sRGB) {
        //ES always encodes writes to an sRGB surface, only this extension lets a stage switch that off, and the GUI stages need it off
        if(!isSRGBWriteControlSupported) {
            std::cerr << "GL_EXT_sRGB_write_control is mandatory for render_screenColorFormat sRGB, use UNORM. Exiting.. " << std::endl;
            exit(-1);
        }
        verifyDefaultFramebufferSRGB();
    }

    GLint uniformBufferAlignSize = 0;
    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &uniformBufferAlignSize);

    /**
     * When you are using the buffer to keep multiple items, but bind single item, that item has to be aligned to this value
     * If actually put all of them in an array and use the array for binding, it will be aligned to the definition you have (std140 aligns to 16)
     * Don't need this after the material changes, but keeping it here incase I need it again.
     *
    if(uniformBufferAlignSize > materialUniformSize) {
        materialUniformSize = uniformBufferAlignSize;
    } else {
        //it is possible that they are not aligning, align
        if(materialUniformSize % uniformBufferAlignSize == 0 ) {
            //aligned
        } else {
            //MU size 18, alignment 16 -> we need 32
            materialUniformSize = ((materialUniformSize / uniformBufferAlignSize)+1) * uniformBufferAlignSize;
        }
    }
    */


    std::cout << "Uniform alignment size is " << uniformBufferAlignSize << std::endl;

    GLint maxVertexUniformBlockCount = 0;
    glGetIntegerv(GL_MAX_VERTEX_UNIFORM_BLOCKS, &maxVertexUniformBlockCount);

    std::cout << "Uniform maxVertexUniformBlockCount size is " << maxVertexUniformBlockCount << std::endl;

    GLint maxTextureSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);

    std::cout << "Uniform maxTextureSize size is " << maxTextureSize << std::endl;

    if (maxTextureSize < MODEL_TRANSFORM_TEXTURE_WIDTH || maxTextureSize < MODEL_TRANSFORM_TEXTURE_HEIGHT || maxTextureSize < 4 * NR_BONE || maxTextureSize < NR_MAX_RIGS) {
        std::cerr << "Model or bone transform texture is larger than the supported texture size. This will cause errors, black screens or crashing." << std::endl;
    }

    GLint maxUniformBlockSize = 0;
    glGetIntegerv(GL_MAX_UNIFORM_BLOCK_SIZE, &maxUniformBlockSize);
    // this variable is the max mesh information we would push before running a render loop and clear it up.
    // Between batches, we need to update the UBO, so there is a write, which force flushes the reads(Previous render) and block
    modelIndexBatchCapacity = std::min((uint32_t)NR_MAX_MODEL_INDEX_BATCH, (uint32_t)(maxUniformBlockSize / sizeof(glm::uvec4)));
    std::cout << "Uniform maxUniformBlockSize is " << maxUniformBlockSize << ", model index batch capacity is " << modelIndexBatchCapacity << std::endl;

    //create material uniform buffer object
    glGenBuffers(1, &allMaterialsUBOLocation);
    glBindBuffer(GL_UNIFORM_BUFFER, allMaterialsUBOLocation);
    glBufferData(GL_UNIFORM_BUFFER, materialUniformSize * NR_MAX_MATERIALS, nullptr, GL_STATIC_DRAW);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);

    //create model index uniform buffer object
    glGenBuffers(1, &allModelIndexesUBOLocation);
    glBindBuffer(GL_UNIFORM_BUFFER, allModelIndexesUBOLocation);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(glm::uvec4) * modelIndexBatchCapacity, nullptr, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);

    frustumPlanes.resize(6);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);//clear everything before we start

    checkErrors("Constructor");
    return true;
}

GLuint OpenGLESGraphics::generateBuffer(const GLuint number) {
    GLuint bufferID;
    glGenBuffers(number, &bufferID);
    bufferObjects.push_back(bufferID);

    checkErrors("generateBuffer");
    return bufferID;
}

bool OpenGLESGraphics::deleteBuffer(const GLuint number, const GLuint bufferID) {
    if (glIsBuffer(bufferID)) {
        glDeleteBuffers(number, &bufferID);
        checkErrors("deleteBuffer");
        return true;
    }
    checkErrors("deleteBuffer");
    return false;
}

bool OpenGLESGraphics::freeBuffer(const GLuint bufferID) {
    for (unsigned int i = 0; i < bufferObjects.size(); ++i) {
        if (bufferObjects[i] == bufferID) {
            deleteBuffer(1, bufferObjects[i]);
            bufferObjects[i] = bufferObjects[bufferObjects.size() - 1];
            bufferObjects.pop_back();
            checkErrors("freeBuffer");
            return true;
        }
    }
    checkErrors("freeBuffer");
    return false;
}

GLuint OpenGLESGraphics::generateVAO(const GLuint number) {
    GLuint bufferID;
    glGenVertexArrays(number, &bufferID);
    vertexArrays.push_back(bufferID);
    checkErrors("generateVAO");
    return bufferID;
}

bool OpenGLESGraphics::deleteVAO(const GLuint number, const GLuint bufferID) {
    if (glIsBuffer(bufferID)) {
        glDeleteVertexArrays(number, &bufferID);
        checkErrors("deleteVAO");
        return true;
    }
    checkErrors("deleteVAO");
    return false;
}

bool OpenGLESGraphics::freeVAO(const GLuint bufferID) {
    for (unsigned int i = 0; i < vertexArrays.size(); ++i) {
        if (vertexArrays[i] == bufferID) {
            deleteBuffer(1, vertexArrays[i]);
            vertexArrays[i] = vertexArrays[vertexArrays.size() - 1];
            vertexArrays.pop_back();
            checkErrors("freeVAO");
            return true;
        }
    }
    checkErrors("freeVAO");
    return false;
}

void OpenGLESGraphics::bufferVertexData(const std::vector<glm::vec3> &vertices,
                                      const std::vector<glm::u16vec3> &faces,
                                      uint32_t &vao, uint32_t &vbo, const uint32_t attachPointer,
                                      uint32_t &ebo) {

    //FIXME this temp should not be needed, but uint_fast32_t requires a cast. re evaluate using uint32_t
    uint32_t temp;
    glGenVertexArrays(1, &temp);
    glBindVertexArray(temp);
    vao = temp;

    // Set up the element array buffer
    ebo = generateBuffer(1);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, faces.size() * sizeof(glm::u16vec3), faces.data(), GL_STATIC_DRAW);

    // Set up the vertex attributes
    vbo = generateBuffer(1);
    bufferObjects.push_back(vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(glm::vec3), vertices.data(), GL_STATIC_DRAW);

    glVertexAttribPointer(attachPointer, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(attachPointer);
    glBindVertexArray(0);
    checkErrors("bufferVertexData");
}

void OpenGLESGraphics::bufferNormalData(const std::vector<glm::vec3> &normals,
                                      uint32_t &vao, uint32_t &vbo, const uint32_t attachPointer) {
    glBindVertexArray(vao);
    vbo = generateBuffer(1);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, normals.size() * sizeof(glm::vec3), normals.data(), GL_STATIC_DRAW);

    glVertexAttribPointer(attachPointer, 3, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(attachPointer);
    glBindVertexArray(0);
    checkErrors("bufferNormalData");
}

void OpenGLESGraphics::bufferExtraVertexData(const std::vector<glm::vec4> &extraData,
                                           uint32_t &vao, uint32_t &vbo, const uint32_t attachPointer) {
    bufferExtraVertexData(4, GL_FLOAT, extraData.size() * sizeof(glm::vec4), extraData.data(), vao, vbo, attachPointer);
    checkErrors("bufferVertexDataVec4");
}

void OpenGLESGraphics::bufferExtraVertexData(const std::vector<glm::lowp_uvec4> &extraData,
                                           uint32_t &vao, uint32_t &vbo, const uint32_t attachPointer) {
    bufferExtraVertexData(4, GL_UNSIGNED_INT, extraData.size() * sizeof(glm::lowp_uvec4), extraData.data(), vao, vbo,
                          attachPointer);
    checkErrors("bufferVertexDataIVec4");
}

void OpenGLESGraphics::bufferExtraVertexData(uint32_t elementPerVertexCount, GLenum elementType, uint32_t dataSize,
                                              const void *extraData, uint32_t &vao, uint32_t &vbo,
                                              const uint32_t attachPointer) {
    glBindVertexArray(vao);
    vbo = generateBuffer(1);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, dataSize, extraData, GL_STATIC_DRAW);

    switch (elementType) {
        case GL_UNSIGNED_INT:
        case GL_INT:
            glVertexAttribIPointer(attachPointer, elementPerVertexCount, elementType, 0, 0);
            break;
        default:
            glVertexAttribPointer(attachPointer, elementPerVertexCount, elementType, GL_FALSE, 0, 0);
    }

    glEnableVertexAttribArray(attachPointer);
    glBindVertexArray(0);
    checkErrors("bufferExtraVertexDataInternal");
}

void OpenGLESGraphics::bufferVertexTextureCoordinates(const std::vector<glm::vec2> &textureCoordinates,
                                                    uint32_t &vao, uint32_t &vbo, const uint32_t attachPointer) {
    glBindVertexArray(vao);
    vbo = generateBuffer(1);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);

    glBufferData(GL_ARRAY_BUFFER, textureCoordinates.size() * sizeof(glm::vec2), textureCoordinates.data(),
                 GL_STATIC_DRAW);

    glVertexAttribPointer(attachPointer, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(attachPointer);
    glBindVertexArray(0);
    checkErrors("bufferVertexTextureCoordinates");
}

void
OpenGLESGraphics::updateVertexData(const std::vector<glm::vec3> &vertices, const std::vector<glm::u16vec3> &faces,
                                 uint32_t &vbo, uint32_t &ebo) {
    // Set up the element array buffer
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, faces.size() * sizeof(glm::u16vec3), faces.data(), GL_STATIC_DRAW);

    // Set up the vertex attributes
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(glm::vec3), vertices.data(), GL_STATIC_DRAW);

    checkErrors("updateVertexData");
}
void OpenGLESGraphics::updateNormalData(const std::vector<glm::vec3> &normals, uint32_t &vbo) {
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, normals.size() * sizeof(glm::vec3), normals.data(), GL_STATIC_DRAW);

    glBindVertexArray(0);
    checkErrors("updateNormalData");
}
void OpenGLESGraphics::updateExtraVertexData(const std::vector<glm::vec4> &extraData, uint32_t &vbo) {
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, extraData.size() * sizeof(glm::vec4), extraData.data(), GL_STATIC_DRAW);
    checkErrors("updateExtraVertexDataV4");
}
void OpenGLESGraphics::updateExtraVertexData(const std::vector<glm::lowp_uvec4> &extraData, uint32_t &vbo) {
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, extraData.size() * sizeof(glm::lowp_uvec4), extraData.data(), GL_STATIC_DRAW);
    checkErrors("updateExtraVertexDataIV4");
}
void OpenGLESGraphics::updateVertexTextureCoordinates(const std::vector<glm::vec2> &textureCoordinates, uint32_t &vbo) {
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, textureCoordinates.size() * sizeof(glm::vec2), textureCoordinates.data(),
                 GL_STATIC_DRAW);
    checkErrors("updateVertexTextureCoordinates");
}

void
OpenGLESGraphics::switchRenderStage(uint32_t width, uint32_t height, uint32_t frameBufferID, bool blendEnabled, bool depthTestEnabled, bool depthWriteEnabled, bool scissorEnabled, bool framebufferSRGBEnabled,
                                  bool clearColor, bool clearDepth, CullModes cullMode, std::map<uint32_t, std::shared_ptr<Texture>> &inputs, const std::string &name) {
    popDebugGroup();
    pushDebugGroup(name);
    glViewport(0, 0, width, height);
    glBindFramebuffer(GL_FRAMEBUFFER, frameBufferID);

    if(depthTestEnabled) {
        glEnable(GL_DEPTH_TEST);
    } else {
        glDisable(GL_DEPTH_TEST);
    }
    state->setDepthWriteEnabled(depthWriteEnabled);

    state->setScissorEnabled(scissorEnabled);

    if(clearColor && clearDepth) {
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    } else if(clearColor) {
        glClear(GL_COLOR_BUFFER_BIT);
    } else if(clearDepth) {
        glClear(GL_DEPTH_BUFFER_BIT);
    }

    for (auto inputIt = inputs.begin(); inputIt != inputs.end(); ++inputIt) {
        switch (inputIt->second->getType()) {
            case OpenGLESGraphics::TextureTypes::T2D: state->attachTexture(inputIt->second->getTextureID(), inputIt->first); break;
            case OpenGLESGraphics::TextureTypes::T2D_ARRAY: state->attach2DTextureArray(inputIt->second->getTextureID(), inputIt->first); break;
            case OpenGLESGraphics::TextureTypes::TCUBE_MAP: state->attachCubemap(inputIt->second->getTextureID(), inputIt->first); break;
            case OpenGLESGraphics::TextureTypes::TCUBE_MAP_ARRAY: state->attachCubemapArray(inputIt->second->getTextureID(), inputIt->first); break;
        }
    }
    state->setCullMode(cullMode);
    if(blendEnabled) {
        if (isIndexedBlendSupported) { glEnablei(GL_BLEND, 0); } else { glEnable(GL_BLEND); }
    } else {
        if (isIndexedBlendSupported) { glDisablei(GL_BLEND, 0); } else { glDisable(GL_BLEND); }
    }
    applyFramebufferSRGB(framebufferSRGBEnabled);
    checkErrors("switchRenderStage");
}

void OpenGLESGraphics::applyFramebufferSRGB(bool framebufferSRGBEnabled) {
    if (screenColorFormat == ScreenColorFormat::UNORM) {
        return;//the surface doesn't encode, and sRGB render targets must keep encoding like they do without the extension
    }
    if(framebufferSRGBEnabled) {
        glEnable(GL_FRAMEBUFFER_SRGB_EXT);
    } else {
        glDisable(GL_FRAMEBUFFER_SRGB_EXT);
    }
}


void
OpenGLESGraphics::switchRenderStage(uint32_t width, uint32_t height, uint32_t frameBufferID, bool blendEnabled, bool depthTestEnabled, bool depthWriteEnabled, bool scissorEnabled, bool framebufferSRGBEnabled,
                                  bool clearColor, bool clearDepth, CullModes cullMode, const std::map<uint32_t, std::shared_ptr<Texture>> &inputs,
                                  const std::map<std::shared_ptr<Texture>,
                                          std::pair<FrameBufferAttachPoints, int>> &attachmentLayerMap, const std::string &name) {
    popDebugGroup();
    pushDebugGroup(name);
    //now we should change attachments based on the layer information we got
    for (auto attachmentLayerIt = attachmentLayerMap.begin(); attachmentLayerIt != attachmentLayerMap.end(); ++attachmentLayerIt) {
        attachDrawTextureToFrameBuffer(frameBufferID, attachmentLayerIt->first->getType(),
                                       attachmentLayerIt->first->getTextureID(), attachmentLayerIt->second.first,
                                       attachmentLayerIt->second.second, false);//no clear because clear will run afterwards
    }
    glViewport(0, 0, width, height);
    glBindFramebuffer(GL_FRAMEBUFFER, frameBufferID);
    if(clearColor && clearDepth) {
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    } else if(clearColor) {
        glClear(GL_COLOR_BUFFER_BIT);
    } else if(clearDepth) {
        glClear(GL_DEPTH_BUFFER_BIT);
    }

    if(depthTestEnabled) {
        glEnable(GL_DEPTH_TEST);
    } else {
        glDisable(GL_DEPTH_TEST);
    }
    state->setDepthWriteEnabled(depthWriteEnabled);
    state->setScissorEnabled(scissorEnabled);

    //we combine diffuse+specular lighted with ambient / SSAO
    for (auto inputIt = inputs.begin(); inputIt != inputs.end(); ++inputIt) {
        switch (inputIt->second->getType()) {
            case OpenGLESGraphics::TextureTypes::T2D: state->attachTexture(inputIt->second->getTextureID(), inputIt->first); break;
            case OpenGLESGraphics::TextureTypes::T2D_ARRAY: state->attach2DTextureArray(inputIt->second->getTextureID(), inputIt->first); break;
            case OpenGLESGraphics::TextureTypes::TCUBE_MAP: state->attachCubemap(inputIt->second->getTextureID(), inputIt->first); break;
            case OpenGLESGraphics::TextureTypes::TCUBE_MAP_ARRAY: state->attachCubemapArray(inputIt->second->getTextureID(), inputIt->first); break;
        }
    }
    state->setCullMode(cullMode);
    if(blendEnabled) {
        if (isIndexedBlendSupported) { glEnablei(GL_BLEND, 0); } else { glEnable(GL_BLEND); }
    } else {
        if (isIndexedBlendSupported) { glDisablei(GL_BLEND, 0); } else { glDisable(GL_BLEND); }
    }
    applyFramebufferSRGB(framebufferSRGBEnabled);
    checkErrors("switchRenderStageLayer");
}

void OpenGLESGraphics::render(const uint32_t program, const uint32_t vao, const uint32_t ebo, const uint32_t elementCount, const uint16_t* startIndex) {
    if (program == 0) {
        std::cerr << "No program render requested." << std::endl;
        return;
    }
    state->setProgram(program);

    // Set up for a glDrawElements call
    glBindVertexArray(vao);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);

    frameStats.triangleCount += elementCount / 3;
    ++frameStats.drawCallCount;
    glDrawElements(GL_TRIANGLES, elementCount, GL_UNSIGNED_SHORT, startIndex);
    glBindVertexArray(0);

    checkErrors("render");
}

void OpenGLESGraphics::renderInstanced(uint32_t program, uint32_t VAO, uint32_t EBO, uint32_t elementCount,
                                        uint32_t instanceCount) {
    if (program == 0) {
        std::cerr << "No program render requested." << std::endl;
        return;
    }
    state->setProgram(program);

    // Set up for a glDrawElements call
    glBindVertexArray(VAO);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBO);

    frameStats.triangleCount += (elementCount / 3) * instanceCount;
    frameStats.instanceCount += instanceCount;
    ++frameStats.drawCallCount;
    glDrawElementsInstanced(GL_TRIANGLES, elementCount, GL_UNSIGNED_SHORT, nullptr, instanceCount);
    glBindVertexArray(0);
    //state->setProgram(0);
    checkErrors("renderInstanced");
}

void OpenGLESGraphics::renderInstanced(uint32_t program, uint32_t VAO, uint32_t EBO, uint32_t elementCount, uint32_t startOffset,
                                     uint32_t instanceCount) {
    if (program == 0) {
        std::cerr << "No program render requested." << std::endl;
        return;
    }
    state->setProgram(program);

    // Set up for a glDrawElements call
    glBindVertexArray(VAO);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBO);

    frameStats.triangleCount += (elementCount / 3) * instanceCount;
    frameStats.instanceCount += instanceCount;
    ++frameStats.drawCallCount;
    glDrawElementsInstanced(GL_TRIANGLES, elementCount, GL_UNSIGNED_SHORT, (void*)(startOffset*sizeof(GLushort)), instanceCount);//indices are u16, GLuint here walked off the end of the LOD range
    glBindVertexArray(0);
    //state->setProgram(0);
    checkErrors("renderInstancedOffset");
}

bool OpenGLESGraphics::setUniform(const uint32_t programID, const uint32_t uniformID, const glm::mat4 &matrix) {
    if (!glIsProgram(programID)) {
        std::cerr << "invalid program for setting uniform." << std::endl;
        return false;
    } else {
        state->setProgram(programID);
        glUniformMatrix4fv(uniformID, 1, GL_FALSE, glm::value_ptr(matrix));
        //state->setProgram(0);
        frameStats.uniformSetCount++;
        checkErrors("setUniformMatrix");
        return true;
    }
}


bool
OpenGLESGraphics::setUniformArray(const uint32_t programID, const uint32_t uniformID, const std::vector<glm::mat4> &matrixArray) {
    if (!glIsProgram(programID)) {
        std::cerr << "invalid program for setting uniform." << std::endl;
        return false;
    } else {
        state->setProgram(programID);
        int elementCount = matrixArray.size();
        glUniformMatrix4fv(uniformID, elementCount, GL_FALSE, glm::value_ptr(matrixArray.at(0)));
        //state->setProgram(0);
        frameStats.uniformSetCount++;
        checkErrors("setUniformMatrixArray");
        return true;
    }
}

bool OpenGLESGraphics::setUniform(const uint32_t programID, const uint32_t uniformID, const glm::vec3 &vector) {
    if (!glIsProgram(programID)) {
        std::cerr << "invalid program for setting uniform." << std::endl;
        return false;
    } else {
        state->setProgram(programID);
        glUniform3fv(uniformID, 1, glm::value_ptr(vector));
        //state->setProgram(0);
        frameStats.uniformSetCount++;
        checkErrors("setUniformVector");
        return true;
    }
}

bool OpenGLESGraphics::setUniform(const uint32_t programID, const uint32_t uniformID, const std::vector<glm::vec3> &vectorArray) {
    if (!glIsProgram(programID)) {
        std::cerr << "invalid program for setting uniform." << std::endl;
        return false;
    } else {
        state->setProgram(programID);
        glUniform3fv(uniformID, vectorArray.size(), glm::value_ptr(*vectorArray.data()));
        //state->setProgram(0);
        frameStats.uniformSetCount++;
        checkErrors("setUniformVector");
        return true;
    }
}

bool OpenGLESGraphics::setUniform(const uint32_t programID, const uint32_t uniformID, const float value) {
    if (!glIsProgram(programID)) {
        std::cerr << "invalid program for setting uniform." << std::endl;
        return false;
    } else {
        state->setProgram(programID);
        glUniform1f(uniformID, value);
        //state->setProgram(0);
        frameStats.uniformSetCount++;
        checkErrors("setUniformFloat");
        return true;
    }
}

bool OpenGLESGraphics::setUniform(const uint32_t programID, const uint32_t uniformID, const int value) {
    if (!glIsProgram(programID)) {
        std::cerr << "invalid program for setting uniform." << std::endl;
        return false;
    } else {
        state->setProgram(programID);
        glUniform1i(uniformID, value);
        //state->setProgram(0);
        frameStats.uniformSetCount++;
        checkErrors("setUniformInt");
        return true;
    }
}


OpenGLESGraphics::~OpenGLESGraphics() {
    for (unsigned int i = 0; i < bufferObjects.size(); ++i) {
        deleteBuffer(1, bufferObjects[i]);
    }

    deleteBuffer(1, allMaterialsUBOLocation);
    deleteBuffer(1, allModelIndexesUBOLocation);
    glDeleteFramebuffers(1, &combineFrameBuffer);
}

void OpenGLESGraphics::reshape() {
    //reshape actually checks for changes on options->
    this->screenHeight = options->getScreenHeight();
    this->screenWidth = options->getScreenWidth();
    glViewport(0, 0, options->getScreenWidth(), options->getScreenHeight());
    aspect = float(options->getScreenHeight()) / float(options->getScreenWidth());
    orthogonalProjectionMatrix = glm::ortho(0.0f, (float) options->getScreenWidth(), 0.0f, (float) options->getScreenHeight());
    checkErrors("reshape");
}

void OpenGLESGraphics::setWrapMode(uint32_t textureID, TextureTypes textureType, TextureWrapModes wrapModeS,
                                 TextureWrapModes wrapModeT, TextureWrapModes wrapModeR) {
    GLenum glTextureType = 0;
    switch (textureType) {
        case TextureTypes::T2D: {
            glTextureType = GL_TEXTURE_2D;
        }
            break;
        case TextureTypes::T2D_ARRAY: {
            glTextureType = GL_TEXTURE_2D_ARRAY;

        }
            break;
        case TextureTypes::TCUBE_MAP: {
            glTextureType = GL_TEXTURE_CUBE_MAP;

        }
            break;
        case TextureTypes::TCUBE_MAP_ARRAY: {
            glTextureType = GL_TEXTURE_CUBE_MAP_ARRAY_ARB;

        }
            break;
    }

    glBindTexture(glTextureType, textureID);
    switch(wrapModeS) {
        case TextureWrapModes::NONE: std::cerr << "Wrap mode S not set, this is unexpected" << std::endl; break;
        case TextureWrapModes::BORDER: glTexParameteri(glTextureType, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER); break;
        case TextureWrapModes::REPEAT: glTexParameteri(glTextureType, GL_TEXTURE_WRAP_S, GL_REPEAT); break;
        case TextureWrapModes::EDGE: glTexParameteri(glTextureType, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); break;
    }

    switch(wrapModeT) {
        case TextureWrapModes::NONE: std::cerr << "Wrap mode T not set, this is unexpected" << std::endl; break;
        case TextureWrapModes::BORDER: glTexParameteri(glTextureType, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER); break;
        case TextureWrapModes::REPEAT: glTexParameteri(glTextureType, GL_TEXTURE_WRAP_T, GL_REPEAT); break;
        case TextureWrapModes::EDGE: glTexParameteri(glTextureType, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); break;
    }

    switch(wrapModeR) {
        case TextureWrapModes::NONE: break;
        case TextureWrapModes::BORDER: glTexParameteri(glTextureType, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER); break;
        case TextureWrapModes::REPEAT: glTexParameteri(glTextureType, GL_TEXTURE_WRAP_T, GL_REPEAT); break;
        case TextureWrapModes::EDGE: glTexParameteri(glTextureType, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); break;
    }

    checkErrors("setWrapMode");
}

void OpenGLESGraphics::setFilterMode(uint32_t textureID, TextureTypes textureType, FilterModes filterMode) {
    GLenum glTextureType = 0;
    switch (textureType) {
        case TextureTypes::T2D: {
            glTextureType = GL_TEXTURE_2D;
        }
            break;
        case TextureTypes::T2D_ARRAY: {
            glTextureType = GL_TEXTURE_2D_ARRAY;

        }
            break;
        case TextureTypes::TCUBE_MAP: {
            glTextureType = GL_TEXTURE_CUBE_MAP;

        }
            break;
        case TextureTypes::TCUBE_MAP_ARRAY: {
            glTextureType = GL_TEXTURE_CUBE_MAP_ARRAY_ARB;

        }
            break;
    }

    glBindTexture(glTextureType, textureID);

    switch (filterMode) {
        case FilterModes::NEAREST:
            glTexParameteri(glTextureType, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(glTextureType, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            break;
        case FilterModes::LINEAR:
            glTexParameteri(glTextureType, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(glTextureType, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            break;
        case FilterModes::TRILINEAR:
            glTexParameteri(glTextureType, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(glTextureType, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            break;
        default:
            std::cerr << "Unknown filter mode set, this should never happen. " << std::endl;
    }
    checkErrors("setFilterMode");
}


void OpenGLESGraphics::setTextureBorder(uint32_t textureID, TextureTypes textureType, bool isBorderColorSet,
                                      const std::vector<float> &borderColors) {
    GLenum glTextureType;
    switch (textureType) {
        case TextureTypes::T2D: {
            glTextureType = GL_TEXTURE_2D;
        }
            break;
        case TextureTypes::T2D_ARRAY: {
            glTextureType = GL_TEXTURE_2D_ARRAY;

        }
            break;
        case TextureTypes::TCUBE_MAP: {
            glTextureType = GL_TEXTURE_CUBE_MAP;

        }
            break;
        case TextureTypes::TCUBE_MAP_ARRAY: {
            glTextureType = GL_TEXTURE_CUBE_MAP_ARRAY_ARB;

        }
            break;
        default:
            std::cerr << "Unknown texture type set, this should never happen. " << std::endl;
            exit(-1);
    }

    glBindTexture(glTextureType, textureID);

    if(isBorderColorSet) {

        glTexParameteri(glTextureType, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(glTextureType, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        if(borderColors.size() < 4) {
            std::cerr << "Border color don't have 4 elements, this should never happen!" << std::endl;
            std::exit(-1);
        }
        GLfloat borderColor[] = {borderColors[0], borderColors[1], borderColors[2], borderColors[3]};
        glTexParameterfv(glTextureType, GL_TEXTURE_BORDER_COLOR, borderColor);
    } else {
        glTexParameteri(glTextureType, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(glTextureType, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    checkErrors("setTextureBorder");
}

uint32_t OpenGLESGraphics::createFrameBuffer(uint32_t width, uint32_t height) {
    GLuint newFrameBufferLocation;
    glGenFramebuffers(1, &newFrameBufferLocation);
    glBindFramebuffer(GL_FRAMEBUFFER, newFrameBufferLocation);
    if(getFrameBufferParameterSupported()) {
        glFramebufferParameteri(GL_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_WIDTH, width);
        glFramebufferParameteri(GL_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_HEIGHT, height);
    }

    unsigned int tempAttachmentBuffer[1] = {GL_NONE};
    glDrawBuffers(1,tempAttachmentBuffer);
    checkErrors("createFrameBuffer");

    glReadBuffer(GL_NONE);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    state->addFrameBuffer(newFrameBufferLocation);
    checkErrors("createFrameBuffer");
    return newFrameBufferLocation;
}

void OpenGLESGraphics::deleteFrameBuffer(uint32_t frameBufferID) {
    state->removeFrameBuffer(frameBufferID);
    glDeleteFramebuffers(1, &frameBufferID);
    checkErrors("deleteFrameBuffer");
}

void OpenGLESGraphics::attachDrawTextureToFrameBuffer(uint32_t frameBufferID, TextureTypes textureType, uint32_t textureID,
                                                       FrameBufferAttachPoints attachPoint, int32_t layer, bool clear) {

    glBindFramebuffer(GL_FRAMEBUFFER, frameBufferID);

    GLenum glAttachment = 0;
    uint32_t index = 0;
    if (attachPoint == FrameBufferAttachPoints::DEPTH) {
        glAttachment = GL_DEPTH_ATTACHMENT;
    } else if (attachPoint != FrameBufferAttachPoints::NONE) {
        index = (static_cast<int>(attachPoint) - static_cast<int>(FrameBufferAttachPoints::COLOR0));
        glAttachment = GL_COLOR_ATTACHMENT0 + index;
    } else {
        glAttachment = GL_NONE;
    }

    if(attachPoint != OpenGLESGraphics::FrameBufferAttachPoints::DEPTH) {
        if (index >= (uint32_t)state->getMaxDrawBuffers()) {
             std::cerr << "Trying to attach to a color attachment index (" << index << ") that is higher than supported (" << state->getMaxDrawBuffers() << ")" << std::endl;
        } else {
            std::vector<GLenum>& drawBufferAttachments = state->getDrawBuffers(frameBufferID);
            if (drawBufferAttachments[index] != glAttachment) {
                drawBufferAttachments[index] = glAttachment;
                glDrawBuffers(state->getMaxDrawBuffers(), drawBufferAttachments.data());
            }
        }
    }

    switch (textureType) {
        case TextureTypes::T2D: {
            glFramebufferTexture2D(GL_FRAMEBUFFER, glAttachment, GL_TEXTURE_2D, textureID, 0);
        }
            break;
        case TextureTypes::T2D_ARRAY: {
            if(layer == -1 ) {
                glFramebufferTexture(GL_FRAMEBUFFER, glAttachment, textureID, 0);
            } else {
                glFramebufferTextureLayer(GL_FRAMEBUFFER, glAttachment, textureID, 0, layer);
            }
        }
            break;
        case TextureTypes::TCUBE_MAP: {
            glFramebufferTexture(GL_FRAMEBUFFER, glAttachment, textureID, 0);
        }
            break;
        case TextureTypes::TCUBE_MAP_ARRAY: {
            if(layer == -1 ) {
                glFramebufferTexture(GL_FRAMEBUFFER, glAttachment, textureID, 0);
            } else {
                glFramebufferTextureLayer(GL_FRAMEBUFFER, glAttachment, textureID, 0, layer);//layer is cube * 6 + face, needs EXT_texture_cube_map_array
            }
        }
            break;
    }

#ifndef NDEBUG
    if(glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {//a driver round trip, point lights attach 7 times each per frame
        std::cerr << "frame buffer texture to attach is not complete" << std::endl;
    }
#endif
    if(clear) {
        if(attachPoint == OpenGLESGraphics::FrameBufferAttachPoints::DEPTH) {
            glClear(GL_DEPTH_BUFFER_BIT);
        } else {
            glClear(GL_COLOR_BUFFER_BIT);
        }
    }
    checkErrors("attachDrawTextureToFrameBuffer");
}

void OpenGLESGraphics::clearFrameBufferAttachment(uint32_t frameBufferID, FrameBufferAttachPoints attachPoint) {
    if(attachPoint == FrameBufferAttachPoints::NONE) {
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, frameBufferID);
    const bool scissorWasEnabled = state->isScissorEnabled();
    state->setScissorEnabled(false);
    if(attachPoint == FrameBufferAttachPoints::DEPTH) {
        const GLfloat depthClearValue = 1.0f;//glClearDepthf is never changed
        const bool depthWriteWasEnabled = state->isDepthWriteEnabled();
        state->setDepthWriteEnabled(true);
        glClearBufferfv(GL_DEPTH, 0, &depthClearValue);
        state->setDepthWriteEnabled(depthWriteWasEnabled);
    } else {
        //color write mask is never changed. draw buffer n is COLORn, attachDrawTextureToFrameBuffer keeps them that way
        glClearBufferfv(GL_COLOR, (GLint)attachPoint - (GLint)FrameBufferAttachPoints::COLOR0, state->getClearColor());
    }
    state->setScissorEnabled(scissorWasEnabled);
    checkErrors("clearFrameBufferAttachment");

}

uint32_t OpenGLESGraphics::createTexture(int height, int width, TextureTypes type, InternalFormatTypes internalFormat, FormatTypes format, DataTypes dataType, uint32_t textureLayers) {
    GLuint texture;
    glGenTextures(1, &texture);
    state->activateTextureUnit(0);//this is the default working texture

    GLenum glFormat = 0;
    switch (format) {
        case FormatTypes::RED: glFormat = GL_RED; break;
        case FormatTypes::RG: glFormat = GL_RG; break;
        case FormatTypes::RGB: glFormat = GL_RGB; break;
        case FormatTypes::RGBA: glFormat = GL_RGBA; break;
        case FormatTypes::DEPTH: glFormat = GL_DEPTH_COMPONENT; break;
    }

    GLenum glDataType = 0;
    switch (dataType) {
        case DataTypes::FLOAT: glDataType = GL_FLOAT; break;
        case DataTypes::HALF_FLOAT: glDataType = GL_HALF_FLOAT; break;
        case DataTypes::UNSIGNED_BYTE: glDataType = GL_UNSIGNED_BYTE; break;
        case DataTypes::UNSIGNED_SHORT: glDataType = GL_UNSIGNED_SHORT; break;
        case DataTypes::UNSIGNED_INT: glDataType = GL_UNSIGNED_INT; break;
    }

    // Force OpenGLES 3.1 strict type compatibility
    GLint glInternalDataFormat = 0;
    switch (internalFormat) {
        case InternalFormatTypes::RED:
            glInternalDataFormat = (glDataType == GL_FLOAT) ? GL_R32F : GL_R8;
            glFormat = GL_RED;
            if (glInternalDataFormat == GL_R8) glDataType = GL_UNSIGNED_BYTE;
            break;
        case InternalFormatTypes::RG8:
            glInternalDataFormat = GL_RG8;
            glFormat = GL_RG;
            glDataType = GL_UNSIGNED_BYTE;
            break;
        case InternalFormatTypes::R32F:
            glInternalDataFormat = GL_R32F;
            glFormat = GL_RED;
            glDataType = GL_FLOAT;
            break;
        case InternalFormatTypes::RGB:
            glInternalDataFormat = (glDataType == GL_FLOAT) ? GL_RGB32F : GL_RGB8;
            glFormat = GL_RGB;
            if (glInternalDataFormat == GL_RGB8) glDataType = GL_UNSIGNED_BYTE;
            break;
        case InternalFormatTypes::RGBA:
            glInternalDataFormat = (glDataType == GL_FLOAT) ? GL_RGBA32F : GL_RGBA8;
            glFormat = GL_RGBA;
            if (glInternalDataFormat == GL_RGBA8) glDataType = GL_UNSIGNED_BYTE;
            break;
        case InternalFormatTypes::SRGB8_ALPHA8:
            glInternalDataFormat = GL_SRGB8_ALPHA8;
            glFormat = GL_RGBA;
            glDataType = GL_UNSIGNED_BYTE;
            break;
        case InternalFormatTypes::RGB16F:
            glInternalDataFormat = GL_RGB16F;
            glFormat = GL_RGB;
            if (glDataType != GL_HALF_FLOAT && glDataType != GL_FLOAT) glDataType = GL_FLOAT;
            break;
        case InternalFormatTypes::RGBA16F:
            glInternalDataFormat = GL_RGBA16F;
            glFormat = GL_RGBA;
            if (glDataType != GL_HALF_FLOAT && glDataType != GL_FLOAT) glDataType = GL_FLOAT;
            break;
        case InternalFormatTypes::RGB32F:
            glInternalDataFormat = GL_RGB32F;
            glFormat = GL_RGB;
            glDataType = GL_FLOAT;
            break;
        case InternalFormatTypes::RGBA32F:
            glInternalDataFormat = GL_RGBA32F;
            glFormat = GL_RGBA;
            glDataType = GL_FLOAT;
            break;
        case InternalFormatTypes::DEPTH:
            if (glDataType == GL_FLOAT) {
                glInternalDataFormat = GL_DEPTH_COMPONENT32F;
            } else if (glDataType == GL_UNSIGNED_SHORT) {
                glInternalDataFormat = GL_DEPTH_COMPONENT16;
            } else {
                glInternalDataFormat = GL_DEPTH_COMPONENT24;
                glDataType = GL_UNSIGNED_INT;
            }
            glFormat = GL_DEPTH_COMPONENT;
            break;
        case InternalFormatTypes::COMPRESSED_RGB: glInternalDataFormat = GL_COMPRESSED_RGB; break;
        case InternalFormatTypes::COMPRESSED_RGBA: glInternalDataFormat = GL_COMPRESSED_RGBA; break;
    }

    GLenum glTextureType = 0;
    switch (type) {
        case TextureTypes::T2D: {
            glTextureType = GL_TEXTURE_2D;
            glBindTexture(glTextureType, texture);
            glTexImage2D(GL_TEXTURE_2D,       0, glInternalDataFormat, width, height,       0, glFormat, glDataType, nullptr);
        }
            break;
        case TextureTypes::T2D_ARRAY: {
            glTextureType = GL_TEXTURE_2D_ARRAY;
            glBindTexture(glTextureType, texture);
            glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, glInternalDataFormat, width,height, textureLayers, 0, glFormat, glDataType, nullptr);
        }
            break;
        case TextureTypes::TCUBE_MAP: {
            glTextureType = GL_TEXTURE_CUBE_MAP;
            glBindTexture(glTextureType, texture);
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X, 0, glInternalDataFormat, width, height, 0, glFormat, glDataType, nullptr);
            glTexImage2D(GL_TEXTURE_CUBE_MAP_NEGATIVE_X, 0, glInternalDataFormat, width, height, 0, glFormat, glDataType, nullptr);
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_Y, 0, glInternalDataFormat, width, height, 0, glFormat, glDataType, nullptr);
            glTexImage2D(GL_TEXTURE_CUBE_MAP_NEGATIVE_Y, 0, glInternalDataFormat, width, height, 0, glFormat, glDataType, nullptr);
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_Z, 0, glInternalDataFormat, width, height, 0, glFormat, glDataType, nullptr);
            glTexImage2D(GL_TEXTURE_CUBE_MAP_NEGATIVE_Z, 0, glInternalDataFormat, width, height, 0, glFormat, glDataType, nullptr);
        }
            break;
        case TextureTypes::TCUBE_MAP_ARRAY: {
            glTextureType = GL_TEXTURE_CUBE_MAP_ARRAY_ARB;
            glBindTexture(glTextureType, texture);
            glTexImage3D(GL_TEXTURE_CUBE_MAP_ARRAY_ARB, 0, glInternalDataFormat, width,height, textureLayers * 6, 0,glFormat, glDataType, nullptr);//depth counts cubes for cube arrays, GL wants layer-faces
            if(height != width) {
                std::cerr << "Cubemaps require square textures, this will fail!" << std::endl;
            }
        }
            break;
    }

    glTexParameteri(glTextureType, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(glTextureType, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    std::string temp;
    OptionsUtil::Options::Option<std::string> textureFilteringOption = options->getOption<std::string>(HASH("render_textureFiltering"));
    temp = textureFilteringOption.getOrDefault("Nearest");
    if (temp == "Nearest") {
        glTexParameteri(glTextureType, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(glTextureType, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    } else if(temp == "Bilinear") {
        glTexParameteri(glTextureType, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(glTextureType, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    } else if(temp == "Trilinear") {
        glTexParameteri(glTextureType, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(glTextureType, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }

    if (format == FormatTypes::DEPTH) {
        if (type == TextureTypes::T2D_ARRAY || type == TextureTypes::TCUBE_MAP_ARRAY) {
            glTexParameteri(glTextureType, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
            glTexParameteri(glTextureType, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        }
    }

    glBindTexture(glTextureType, 0);

    checkErrors("Texture Constructor");
    return texture;
}

bool
OpenGLESGraphics::loadTextureData(uint32_t textureID, int height, int width, TextureTypes type, InternalFormatTypes internalFormat, FormatTypes format, DataTypes dataType, uint32_t depth,
                                   void *data, void *data2, void *data3, void *data4, void *data5, void *data6) {
    state->activateTextureUnit(0);//this is the default working texture
    //only image pixels can stay encoded, render targets hold what the pipeline writes and keep the sRGB format.
    //the sky shader writes its cube map out without decoding, so cube maps stay encoded exactly when the screen doesn't encode (TODO: per texture flag)
    bool isCubeMap = type == TextureTypes::TCUBE_MAP;
    bool storeEncoded = internalFormat == InternalFormatTypes::SRGB8_ALPHA8 && data != nullptr &&
                        (isCubeMap ? screenColorFormat == ScreenColorFormat::UNORM : colorTextureFormat == ColorTextureFormat::UNORM);

    GLenum glFormat = 0;
    switch (format) {
        case FormatTypes::RED: glFormat = GL_RED; break;
        case FormatTypes::RG: glFormat = GL_RG; break;
        case FormatTypes::RGB: glFormat = GL_RGB; break;
        case FormatTypes::RGBA: glFormat = GL_RGBA; break;
        case FormatTypes::DEPTH: glFormat = GL_DEPTH_COMPONENT; break;
    }

    GLenum glDataType = 0;
    switch (dataType) {
        case DataTypes::FLOAT: glDataType = GL_FLOAT; break;
        case DataTypes::HALF_FLOAT: glDataType = GL_HALF_FLOAT; break;
        case DataTypes::UNSIGNED_BYTE: glDataType = GL_UNSIGNED_BYTE; break;
        case DataTypes::UNSIGNED_SHORT: glDataType = GL_UNSIGNED_SHORT; break;
        case DataTypes::UNSIGNED_INT: glDataType = GL_UNSIGNED_INT; break;
    }

    // Force OpenGLES 3.1 strict type compatibility
    GLint glInternalDataFormat = 0;
    switch (internalFormat) {
        case InternalFormatTypes::RED:
            glInternalDataFormat = (glDataType == GL_FLOAT) ? GL_R32F : GL_R8;
            glFormat = GL_RED;
            if (glInternalDataFormat == GL_R8) glDataType = GL_UNSIGNED_BYTE;
            break;
        case InternalFormatTypes::RG8:
            glInternalDataFormat = GL_RG8;
            glFormat = GL_RG;
            glDataType = GL_UNSIGNED_BYTE;
            break;
        case InternalFormatTypes::R32F:
            glInternalDataFormat = GL_R32F;
            glFormat = GL_RED;
            glDataType = GL_FLOAT;
            break;
        case InternalFormatTypes::RGB:
            glInternalDataFormat = (glDataType == GL_FLOAT) ? GL_RGB32F : GL_RGB8;
            glFormat = GL_RGB;
            if (glInternalDataFormat == GL_RGB8) glDataType = GL_UNSIGNED_BYTE;
            break;
        case InternalFormatTypes::RGBA:
            glInternalDataFormat = (glDataType == GL_FLOAT) ? GL_RGBA32F : GL_RGBA8;
            glFormat = GL_RGBA;
            if (glInternalDataFormat == GL_RGBA8) glDataType = GL_UNSIGNED_BYTE;
            break;
        case InternalFormatTypes::SRGB8_ALPHA8:
            glInternalDataFormat = storeEncoded ? GL_RGBA8 : GL_SRGB8_ALPHA8;
            glFormat = GL_RGBA;
            glDataType = GL_UNSIGNED_BYTE;
            break;
        case InternalFormatTypes::RGB16F:
            glInternalDataFormat = GL_RGB16F;
            glFormat = GL_RGB;
            if (glDataType != GL_HALF_FLOAT && glDataType != GL_FLOAT) glDataType = GL_FLOAT;
            break;
        case InternalFormatTypes::RGBA16F:
            glInternalDataFormat = GL_RGBA16F;
            glFormat = GL_RGBA;
            if (glDataType != GL_HALF_FLOAT && glDataType != GL_FLOAT) glDataType = GL_FLOAT;
            break;
        case InternalFormatTypes::RGB32F:
            glInternalDataFormat = GL_RGB32F;
            glFormat = GL_RGB;
            glDataType = GL_FLOAT;
            break;
        case InternalFormatTypes::RGBA32F:
            glInternalDataFormat = GL_RGBA32F;
            glFormat = GL_RGBA;
            glDataType = GL_FLOAT;
            break;
        case InternalFormatTypes::DEPTH:
            if (glDataType == GL_FLOAT) {
                glInternalDataFormat = GL_DEPTH_COMPONENT32F;
            } else if (glDataType == GL_UNSIGNED_SHORT) {
                glInternalDataFormat = GL_DEPTH_COMPONENT16;
            } else {
                glInternalDataFormat = GL_DEPTH_COMPONENT24;
                glDataType = GL_UNSIGNED_INT;
            }
            glFormat = GL_DEPTH_COMPONENT;
            break;
        case InternalFormatTypes::COMPRESSED_RGB: glInternalDataFormat = GL_COMPRESSED_RGB; break;
        case InternalFormatTypes::COMPRESSED_RGBA: glInternalDataFormat = GL_COMPRESSED_RGBA; break;
    }

    GLenum glTextureType = 0;
    switch (type) {
        case TextureTypes::T2D: {
            glTextureType = GL_TEXTURE_2D;
            glBindTexture(glTextureType, textureID);
            glTexImage2D(GL_TEXTURE_2D, 0, glInternalDataFormat, width, height, 0, glFormat, glDataType, data);
        }
            break;
        case TextureTypes::T2D_ARRAY: {
            glTextureType = GL_TEXTURE_2D_ARRAY;
            glBindTexture(glTextureType, textureID);
            glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, glInternalDataFormat, width,height, depth, 0, glFormat, glDataType, data);
            std::cerr << "This method of loading texture data is not tested." << std::endl;
        }
            break;
        case TextureTypes::TCUBE_MAP: {
            glTextureType = GL_TEXTURE_CUBE_MAP;
            glBindTexture(glTextureType, textureID);
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X, 0, glInternalDataFormat, width, height, 0, glFormat, glDataType, data);
            glTexImage2D(GL_TEXTURE_CUBE_MAP_NEGATIVE_X, 0, glInternalDataFormat, width, height, 0, glFormat, glDataType, data2);
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_Y, 0, glInternalDataFormat, width, height, 0, glFormat, glDataType, data3);
            glTexImage2D(GL_TEXTURE_CUBE_MAP_NEGATIVE_Y, 0, glInternalDataFormat, width, height, 0, glFormat, glDataType, data4);
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_Z, 0, glInternalDataFormat, width, height, 0, glFormat, glDataType, data5);
            glTexImage2D(GL_TEXTURE_CUBE_MAP_NEGATIVE_Z, 0, glInternalDataFormat, width, height, 0, glFormat, glDataType, data6);

        }
            break;
        case TextureTypes::TCUBE_MAP_ARRAY: {
            glTextureType = GL_TEXTURE_CUBE_MAP_ARRAY_ARB;
            glBindTexture(glTextureType, textureID);
            glTexImage3D(GL_TEXTURE_CUBE_MAP_ARRAY_ARB, 0, glInternalDataFormat, width,height, depth * 6, 0,glFormat, glDataType, data);//depth counts cubes for cube arrays, GL wants layer-faces
            std::cerr << "This method of loading texture data is not tested." << std::endl;
        }
            break;
    }

    if (dataType != DataTypes::FLOAT && internalFormat != InternalFormatTypes::DEPTH) {
        glGenerateMipmap(glTextureType);
    } else {
        glTexParameteri(glTextureType, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(glTextureType, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        if (format == FormatTypes::DEPTH) {
            if (type == TextureTypes::T2D_ARRAY || type == TextureTypes::TCUBE_MAP_ARRAY) {
                glTexParameteri(glTextureType, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
                glTexParameteri(glTextureType, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
            }
        }
    }
    glBindTexture(glTextureType, 0);
checkErrors("loadTextureData");
    return storeEncoded;
}

void OpenGLESGraphics::updateTextureRegion(uint32_t textureID, int x, int y, int width, int height, FormatTypes format, DataTypes dataType, const void *data) {
    state->activateTextureUnit(0);//this is the default working texture
    GLenum glFormat = 0;
    switch (format) {
        case FormatTypes::RED: glFormat = GL_RED; break;
        case FormatTypes::RG: glFormat = GL_RG; break;
        case FormatTypes::RGB: glFormat = GL_RGB; break;
        case FormatTypes::RGBA: glFormat = GL_RGBA; break;
        case FormatTypes::DEPTH: glFormat = GL_DEPTH_COMPONENT; break;
    }
    GLenum glDataType = 0;
    switch (dataType) {
        case DataTypes::FLOAT: glDataType = GL_FLOAT; break;
        case DataTypes::HALF_FLOAT: glDataType = GL_HALF_FLOAT; break;
        case DataTypes::UNSIGNED_BYTE: glDataType = GL_UNSIGNED_BYTE; break;
        case DataTypes::UNSIGNED_SHORT: glDataType = GL_UNSIGNED_SHORT; break;
        case DataTypes::UNSIGNED_INT: glDataType = GL_UNSIGNED_INT; break;
    }
    glBindTexture(GL_TEXTURE_2D, textureID);
    glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, width, height, glFormat, glDataType, data);
    glBindTexture(GL_TEXTURE_2D, 0);
    checkErrors("updateTextureRegion");
}

void OpenGLESGraphics::attachTexture(unsigned int textureID, unsigned int attachPoint) {
    std::unordered_map<uint32_t, FrameResources::TextureCopies>::iterator frameBufferedTexture = frameResources.textures.find(textureID);
    if (frameBufferedTexture != frameResources.textures.end()) {
        frameResources.textureUnits[attachPoint] = textureID;//swapFrameResources moves the unit along to the next copy
        textureID = frameBufferedTexture->second.copies[frameResources.index];
    } else {
        frameResources.textureUnits.erase(attachPoint);
    }
    state->attachTexture(textureID, attachPoint);
    checkErrors("attachTexture");
}

void OpenGLESGraphics::attach2DArrayTexture(unsigned int textureID, unsigned int attachPoint) {
    state->attach2DTextureArray(textureID, attachPoint);
    checkErrors("attachTexture");
}

void OpenGLESGraphics::attachCubeMap(unsigned int cubeMapID, unsigned int attachPoint) {
    state->attachCubemap(cubeMapID, attachPoint);
    checkErrors("attachCubeMap");
}

void OpenGLESGraphics::attachCubeMapArrayTexture(unsigned int cubeMapID, unsigned int attachPoint) {
    state->attachCubemapArray(cubeMapID, attachPoint);
    checkErrors("attachCubeMap");
}



bool OpenGLESGraphics::deleteTexture(GLuint textureID) {
    bool result = state->deleteTexture(textureID);
    checkErrors("deleteTexture");
    return result;
}

bool OpenGLESGraphics::getUniformLocation(const uint32_t programID, const std::string &uniformName, uint32_t &location) {
    GLint rawLocation = glGetUniformLocation(programID, uniformName.c_str());
    if (!checkErrors("getUniformLocation")) {
        if (rawLocation >= 0) {
            location = rawLocation;
            return true;
        } else {
            std::cerr << "No error found, but uniform[" << uniformName << "] can not be located " << std::endl;
        }
    }
    return false;
}

void OpenGLESGraphics::createDebugVAOVBO(uint32_t &vao, uint32_t &vbo, uint32_t bufferSize) {
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    vbo = generateBuffer(1);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, bufferSize * sizeof(Line), nullptr, GL_DYNAMIC_DRAW);
    //glBufferSubData(GL_ARRAY_BUFFER, 0, vertexSize, vertexData);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 28, nullptr); //position
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 28, (void*)12); //color
    glVertexAttribIPointer(2, 1, GL_INT, 28, (void*)24); //needsCameraTransform
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    checkErrors("createDebugVAOVBO");
}

/**
 * This method draws lines, but is refreshes whole buffer. In a better world, these values should be
 * loaded with other values, and rendered without the heavy load. but for now, it is faster then the older version.
 *
 * PLEASE NOTE, IF LINE SIZE IS BIGGER THEN ASSIGNED, UNDEFINED BEHAVIOUR
 *
 * @param program - glsl program used to render
 * @param vao     - vao
 * @param vbo     - vbo that the lines will be buffered. It should be
 * @param lines   - line vector
 */
void OpenGLESGraphics::drawLines(GraphicsProgram &program, uint32_t vao, uint32_t vbo, const std::vector<Line> &lines) {
    state->setProgram(program.getID());
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);//FIXME something is broking the vao so we need to attach again
    glBufferSubData(GL_ARRAY_BUFFER, 0, lines.size() * sizeof(Line), lines.data());

    frameStats.lineCount += lines.size();
    ++frameStats.drawCallCount;
    glDrawArrays(GL_LINES, 0, lines.size()*2);

    glBindVertexArray(0);
    checkErrors("drawLines");
}

uint32_t OpenGLESGraphics::createUniformBuffer() {
    FrameResources::UniformBufferCopies uniformBuffer;
    glGenBuffers(FrameResources::COPY_COUNT, uniformBuffer.copies);
    for (uint32_t copyIndex = 0; copyIndex < FrameResources::COPY_COUNT; ++copyIndex) {
        glBindBuffer(GL_UNIFORM_BUFFER, uniformBuffer.copies[copyIndex]);//a generated name is only a buffer after its first bind
        uniformBuffer.copySizes[copyIndex] = 0;
    }
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    frameResources.uniformBuffers[uniformBuffer.copies[0]] = uniformBuffer;
    checkErrors("createUniformBuffer");
    return uniformBuffer.copies[0];
}

void OpenGLESGraphics::deleteUniformBuffer(uint32_t bufferID) {
    std::unordered_map<uint32_t, FrameResources::UniformBufferCopies>::iterator uniformBuffer = frameResources.uniformBuffers.find(bufferID);
    if (uniformBuffer == frameResources.uniformBuffers.end()) {
        std::cerr << "Uniform buffer " << bufferID << " was not created by createUniformBuffer, not deleting." << std::endl;
        return;
    }
    for (std::unordered_map<uint32_t, uint32_t>::iterator binding = frameResources.uniformBindings.begin(); binding != frameResources.uniformBindings.end();) {
        if (binding->second == bufferID) {
            binding = frameResources.uniformBindings.erase(binding);
        } else {
            ++binding;
        }
    }
    glDeleteBuffers(FrameResources::COPY_COUNT, uniformBuffer->second.copies);
    frameResources.uniformBuffers.erase(uniformBuffer);
    checkErrors("deleteUniformBuffer");
}

void OpenGLESGraphics::writeUniformBuffer(uint32_t bufferID, const UniformBlockData &data) {
    std::unordered_map<uint32_t, FrameResources::UniformBufferCopies>::iterator uniformBuffer = frameResources.uniformBuffers.find(bufferID);
    if (uniformBuffer == frameResources.uniformBuffers.end()) {
        std::cerr << "Uniform buffer " << bufferID << " was not created by createUniformBuffer, not writing." << std::endl;
        return;
    }
    Std140Layout::layout(data, frameResources.blockBytes);
    size_t &copySize = uniformBuffer->second.copySizes[frameResources.index];
    glBindBuffer(GL_UNIFORM_BUFFER, uniformBuffer->second.copies[frameResources.index]);
    if (copySize != frameResources.blockBytes.size()) {
        glBufferData(GL_UNIFORM_BUFFER, frameResources.blockBytes.size(), frameResources.blockBytes.data(), GL_DYNAMIC_DRAW);
        copySize = frameResources.blockBytes.size();
    } else {
        //no full size glBufferData/glBufferSubData here, v3d swaps in a new buffer for those and its cache check sleeps up to a scheduler tick
        void* mappedBuffer = glMapBufferRange(GL_UNIFORM_BUFFER, 0, frameResources.blockBytes.size(), GL_MAP_WRITE_BIT);
        if (mappedBuffer == nullptr) {
            std::cerr << "Uniform buffer " << bufferID << " could not be mapped, not writing." << std::endl;
        } else {
            memcpy(mappedBuffer, frameResources.blockBytes.data(), frameResources.blockBytes.size());
            glUnmapBuffer(GL_UNIFORM_BUFFER);
        }
    }
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    checkErrors("writeUniformBuffer");
}

void OpenGLESGraphics::bindUniformBuffer(uint32_t bufferID, uint32_t bindingPoint) {
    std::unordered_map<uint32_t, FrameResources::UniformBufferCopies>::iterator uniformBuffer = frameResources.uniformBuffers.find(bufferID);
    if (uniformBuffer == frameResources.uniformBuffers.end()) {
        std::cerr << "Uniform buffer " << bufferID << " was not created by createUniformBuffer, not binding." << std::endl;
        return;
    }
    frameResources.uniformBindings[bindingPoint] = bufferID;//swapFrameResources moves the point along to the next copy
    glBindBufferBase(GL_UNIFORM_BUFFER, bindingPoint, uniformBuffer->second.copies[frameResources.index]);//whole buffer, so a resize in writeUniformBuffer stays covered
    checkErrors("bindUniformBuffer");
}

uint32_t OpenGLESGraphics::createFrameBufferedTexture(int height, int width, InternalFormatTypes internalFormat, FormatTypes format, DataTypes dataType) {
    FrameResources::TextureCopies texture;
    for (uint32_t copyIndex = 0; copyIndex < FrameResources::COPY_COUNT; ++copyIndex) {
        texture.copies[copyIndex] = createTexture(height, width, TextureTypes::T2D, internalFormat, format, dataType, 0);
        setFilterMode(texture.copies[copyIndex], TextureTypes::T2D, FilterModes::NEAREST);//float textures can't filter on ES, and shaders texelFetch anyway
    }
    frameResources.textures[texture.copies[0]] = texture;
    return texture.copies[0];
}

void OpenGLESGraphics::writeFrameBufferedTexture(uint32_t textureID, int x, int y, int width, int height, FormatTypes format, DataTypes dataType, const void *data) {
    std::unordered_map<uint32_t, FrameResources::TextureCopies>::iterator texture = frameResources.textures.find(textureID);
    if (texture == frameResources.textures.end()) {
        std::cerr << "Texture " << textureID << " was not created by createFrameBufferedTexture, not writing." << std::endl;
        return;
    }
    updateTextureRegion(texture->second.copies[frameResources.index], x, y, width, height, format, dataType, data);
}

void OpenGLESGraphics::deleteFrameBufferedTexture(uint32_t textureID) {
    std::unordered_map<uint32_t, FrameResources::TextureCopies>::iterator texture = frameResources.textures.find(textureID);
    if (texture == frameResources.textures.end()) {
        std::cerr << "Texture " << textureID << " was not created by createFrameBufferedTexture, not deleting." << std::endl;
        return;
    }
    for (std::unordered_map<uint32_t, uint32_t>::iterator unit = frameResources.textureUnits.begin(); unit != frameResources.textureUnits.end();) {
        if (unit->second == textureID) {
            unit = frameResources.textureUnits.erase(unit);
        } else {
            ++unit;
        }
    }
    for (uint32_t copyIndex = 0; copyIndex < FrameResources::COPY_COUNT; ++copyIndex) {
        deleteTexture(texture->second.copies[copyIndex]);
    }
    frameResources.textures.erase(texture);
}

void OpenGLESGraphics::swapFrameResources() {
    frameResources.index = (frameResources.index + 1) % FrameResources::COPY_COUNT;
    for (const std::pair<const uint32_t, uint32_t> &binding : frameResources.uniformBindings) {
        glBindBufferBase(GL_UNIFORM_BUFFER, binding.first, frameResources.uniformBuffers[binding.second].copies[frameResources.index]);
    }
    for (const std::pair<const uint32_t, uint32_t> &unit : frameResources.textureUnits) {
        state->attachTexture(frameResources.textures[unit.second].copies[frameResources.index], unit.first);
    }
    checkErrors("swapFrameResources");
}

void OpenGLESGraphics::setMaterial(const Material& material) {
    /*
     * this buffer has 2 objects, model has mat4 and then the material below:
     *
    layout (std140) uniform MaterialInformationBlock {
            vec3 ambient;
            float shininess;
            vec3 diffuse;
            uint specularAndMaps;//rgb specular color, a map bits, see Material::getSpecularAndMaps
    };
    */
    float shininess = material.getSpecularExponent();
    glm::u8vec4 specularAndMaps = material.getSpecularAndMaps(linearColor);
    //authored in sRGB like the textures
    glm::vec3 ambientColor = linearColor ? material.getLinearAmbientColor() : material.getRawAmbientColor();
    glm::vec3 diffuseColor = linearColor ? material.getLinearDiffuseColor() : material.getRawDiffuseColor();

    if (material.getMaterialIndex() >= NR_MAX_MATERIALS) {
        //writing past the UBO would silently corrupt whatever material sits at the wrapped offset
        std::cerr << "Material " << material.getName() << " has index " << material.getMaterialIndex()
                  << ", which does not fit in the " << NR_MAX_MATERIALS << " slot material buffer. Not uploading." << std::endl;
        return;
    }

    glBindBuffer(GL_UNIFORM_BUFFER, allMaterialsUBOLocation);
    glBufferSubData(GL_UNIFORM_BUFFER, material.getMaterialIndex() * materialUniformSize,
                    sizeof(glm::vec3), glm::value_ptr(ambientColor));
    glBufferSubData(GL_UNIFORM_BUFFER, material.getMaterialIndex() * materialUniformSize + sizeof(glm::vec3),
                    sizeof(GLfloat), &shininess);
    glBufferSubData(GL_UNIFORM_BUFFER, material.getMaterialIndex() * materialUniformSize + sizeof(glm::vec3) + sizeof(GLfloat),
                    sizeof(glm::vec3), glm::value_ptr(diffuseColor));
    glBufferSubData(GL_UNIFORM_BUFFER, material.getMaterialIndex() * materialUniformSize + 2 *sizeof(glm::vec3) + sizeof(GLfloat),
                    sizeof(glm::u8vec4), glm::value_ptr(specularAndMaps));
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    checkErrors("setMaterial");
}

void OpenGLESGraphics::setModelIndexesUBO(const std::vector<glm::uvec4> &modelIndicesList) {
    /**
     * POSSIBLE FIXME
     * std140 layout requires arrays to be padded to 16 bytes. std430 is not supported for uniform buffers.
     * we can upload the array as is and calculate the vector component in shader, but since we are GPU bound I am
     * choosing to pad it in CPU instead.
     */
    if (modelIndicesList.size() > modelIndexBatchCapacity) {
        // We expect the RenderList to obey this limit. If it doesn't it means there is a bug.
        std::cerr << "Model index batch of " << modelIndicesList.size() << " does not fit in the "
                  << modelIndexBatchCapacity << " slot index buffer. Not uploading." << std::endl;
        return;
    }

    glBindBuffer(GL_UNIFORM_BUFFER, allModelIndexesUBOLocation);
    //orphan first, a partial write into storage that pending draws still read makes the driver flush and wait
    glBufferData(GL_UNIFORM_BUFFER, sizeof(glm::uvec4) * modelIndexBatchCapacity, nullptr, GL_DYNAMIC_DRAW);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(glm::uvec4) * modelIndicesList.size(), modelIndicesList.data());
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    checkErrors("setModelIndexesUBO");
}

void OpenGLESGraphics::backupCurrentState() {
    this->state->backupState();
}

void OpenGLESGraphics::restoreLastState() {
    this->state->restoreState();
}

bool OpenGLESGraphics::getFallbackContextInformation(GraphicsInterface::ContextInformation& fallbackContext) {
    fallbackContext = getContextInformation();
    //some drivers refuse an explicit 3.1 request but hand back 3.2 when asked for 3.0, verifyContext checks what we actually got
    fallbackContext.SDL_GL_CONTEXT_MAJOR_VERSION = 3;
    fallbackContext.SDL_GL_CONTEXT_MINOR_VERSION = 0;
    return true;
}

bool OpenGLESGraphics::verifyContext() {
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);

    if (major == 0) {
        const char* versionStr = (const char*)glGetString(GL_VERSION);
        if (versionStr) {
            // OpenGL ES version strings usually start with "OpenGL ES "
            if (sscanf(versionStr, "OpenGL ES %d.%d", &major, &minor) != 2) {
                sscanf(versionStr, "%d.%d", &major, &minor);
            }
        }
    }

    std::cout << "Created OpenGLES context version: " << major << "." << minor << std::endl;
    if (major > 3 || (major == 3 && minor >= 1)) {
        return true;
    }
    std::cerr << "OpenGLES context version is too low. Required: 3.1, Got: " << major << "." << minor << std::endl;
    return false;
}

void OpenGLESGraphics::initGpuContext() {
#ifdef TRACY_ENABLE
    if (isTimerQuerySupported) {
        TracyGpuContext;
    }
#endif
}

void OpenGLESGraphics::beginGpuProfileZone(const char* name, bool active) {
#ifdef TRACY_ENABLE
    if (!active || !isTimerQuerySupported) {
        gpuZoneStack.push_back(nullptr);
        return;
    }
    gpuZoneStack.push_back(new tracy::GpuCtxScope(TracyLine,
                                                  TracyFile, strlen(TracyFile),
                                                  TracyFunction, strlen(TracyFunction),
                                                  name, strlen(name),
                                                  active));
#endif
}

void OpenGLESGraphics::endGpuProfileZone() {
#ifdef TRACY_ENABLE
    if (gpuZoneStack.empty()) {
        std::cerr << "GPU profile zone ended without a matching begin." << std::endl;
        return;
    }
    delete gpuZoneStack.back();
    gpuZoneStack.pop_back();
#endif
}

void OpenGLESGraphics::collectGpuProfilingData() {
#ifdef TRACY_ENABLE
    if (!gpuZoneStack.empty()) {
        std::cerr << gpuZoneStack.size() << " GPU profile zones still open at frame end, a begin has no matching end." << std::endl;
    }
    if (isTimerQuerySupported) {
        TracyGpuCollect;
    }
#endif
}
