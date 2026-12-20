// ImGui SDL2 binding with OpenGL3
// In this binding, ImTextureID is used to store an OpenGL 'GLuint' texture identifier. Read the FAQ about ImTextureID in imgui.cpp.
// (SDL is a cross-platform general purpose library for handling windows, inputs, OpenGL/Vulkan graphics context creation, etc.)
// (GL3W is a helper library to access OpenGL functions since there is no standard header to access modern OpenGL functions easily. Alternatives are GLEW, Glad, etc.)

// You can copy and use unmodified imgui_impl_* files in your project. See main.cpp for an example of using this.
// If you use this binding you'll need to call 4 functions: ImGui_ImplXXXX_Init(), ImGui_ImplXXXX_NewFrame(), ImGui::Render() and ImGui_ImplXXXX_Shutdown().
// If you are new to ImGui, see examples/README.txt and documentation at the top of imgui.cpp.
// https://github.com/ocornut/imgui

#include "../libs/ImGui/imgui.h"
#include "Assets/AssetTreeManager.h"
#include "ImGuiHelper.h"

#include "limonAPI/Graphics/GraphicsProgram.h"
#include "Graphics/Texture.h"
#include "InputHandler.h"
#include "limonAPI/Options.h"
#include "LimonFileSystem.h"
#include "Package/EngineDataFiles.h"



// This is the main rendering function that you have to implement and provide to ImGui (via setting up 'RenderDrawListsFn' in the ImGuiIO structure)
// Note that this implementation is little overcomplicated because we are saving/setting up/restoring every OpenGL state explicitly, in order to be able to run within any OpenGL engine that doesn't do so. 
// If text or lines are blurry when integrating ImGui in your engine: in your Render function, try translating your projection matrix by (0.5f,0.5f) or (0.375f,0.375f)
void ImGuiHelper::RenderDrawLists(std::shared_ptr<GraphicsProgram> graphicsProgram)
{
    ImGui::Render();
    ImDrawData* draw_data = ImGui::GetDrawData();
    // Avoid rendering when minimized, scale coordinates for retina displays (screen coordinates != framebuffer coordinates)
    ImGuiIO& io = ImGui::GetIO();
    int fb_width = (int)(io.DisplaySize.x * io.DisplayFramebufferScale.x);
    int fb_height = (int)(io.DisplaySize.y * io.DisplayFramebufferScale.y);
    if (fb_width == 0 || fb_height == 0) {
        return;
    }
    draw_data->ScaleClipRects(io.DisplayFramebufferScale);

    glm::mat4 ortho_projection =
    {
        { 2.0f/io.DisplaySize.x, 0.0f,                   0.0f, 0.0f },
        { 0.0f,                  2.0f/-io.DisplaySize.y, 0.0f, 0.0f },
        { 0.0f,                  0.0f,                  -1.0f, 0.0f },
        {-1.0f,                  1.0f,                   0.0f, 1.0f },
    };

    int32_t textureUnit = graphicsProgram->getTextureUnit("Texture");
    int32_t textureArrayUnit = graphicsProgram->getTextureUnit("TextureArray");
    int32_t textureCubeArrayUnit = graphicsProgram->getTextureUnit("TextureCubeArray");
    if (textureUnit < 0 || textureArrayUnit < 0 || textureCubeArrayUnit < 0) {
        return;
    }
    graphicsProgram->setUniform("ProjMtx",ortho_projection);
    for (int n = 0; n < draw_data->CmdListsCount; n++) {
        const ImDrawList* cmd_list = draw_data->CmdLists[n];
        const uint16_t * idx_buffer_offset = nullptr;

        std::vector<glm::vec3> positions;
        std::vector<glm::vec4> colors;
        std::vector<glm::vec2> textureCoordinates;
        for (int i = 0; i < cmd_list->VtxBuffer.Size; ++i) {
            ImU32 colorValue = cmd_list->VtxBuffer[i].col;
            glm::vec4 colorVec = glm::vec4((uint8_t)colorValue, (uint8_t)(colorValue>>8), (uint8_t)(colorValue>>16), (uint8_t)(colorValue>>24));
            colorVec = colorVec / 256.0f;
            colors.emplace_back(colorVec);

            glm::vec2 coordinate = glm::vec2(cmd_list->VtxBuffer[i].uv.x, cmd_list->VtxBuffer[i].uv.y);
            textureCoordinates.emplace_back(coordinate);

            glm::vec3 position = glm::vec3(cmd_list->VtxBuffer[i].pos.x, cmd_list->VtxBuffer[i].pos.y, 0);
            positions.emplace_back(position);
        }
        std::vector<glm::u16vec3> faces;
        for (int i = 0; i*3+2 < cmd_list->IdxBuffer.Size; i++) {
            faces.emplace_back(cmd_list->IdxBuffer[i*3], cmd_list->IdxBuffer[i*3+1], cmd_list->IdxBuffer[i*3+2]);
        }

        graphicsWrapper->updateVertexData(positions, faces, g_VboHandle, g_ElementsHandle);
        graphicsWrapper->updateExtraVertexData(colors, g_colorHandle);
        graphicsWrapper->updateVertexTextureCoordinates(textureCoordinates, g_UVHandle);

        for (int cmd_i = 0; cmd_i < cmd_list->CmdBuffer.Size; cmd_i++) {
            const ImDrawCmd* pcmd = &cmd_list->CmdBuffer[cmd_i];
            if (pcmd->UserCallback) {
                pcmd->UserCallback(cmd_list, pcmd);
            } else {
                //ImVec4 clip_rect = ImVec4(pcmd->ClipRect.x, pcmd->ClipRect.y, pcmd->ClipRect.z, pcmd->ClipRect.w);
                if (pcmd->ClipRect.x < fb_width && pcmd->ClipRect.y < fb_height && pcmd->ClipRect.z >= 0.0f && pcmd->ClipRect.w >= 0.0f) {
                    graphicsWrapper->setScissorRect(pcmd->ClipRect.x,
                                                    (fb_height - pcmd->ClipRect.w),
                                                    (pcmd->ClipRect.z - pcmd->ClipRect.x),
                                                    (pcmd->ClipRect.w - pcmd->ClipRect.y));

                    ImGuiImageWrapper* imGuiImageWrapper = reinterpret_cast<ImGuiImageWrapper*>((pcmd->TextureId));
                    switch (imGuiImageWrapper->texture->getType()) {
                        case GraphicsInterface::TextureTypes::T2D:
                            graphicsWrapper->attachTexture(imGuiImageWrapper->texture->getTextureID(), textureUnit);
                            graphicsProgram->setUniform("isArray", 0);
                            break;
                        case GraphicsInterface::TextureTypes::T2D_ARRAY:
                            graphicsWrapper->attach2DArrayTexture(imGuiImageWrapper->texture->getTextureID(), textureArrayUnit);
                            graphicsProgram->setUniform("isArray", 1);
                            graphicsProgram->setUniform("layer", (float)imGuiImageWrapper->layer);
                            break;
                        case GraphicsInterface::TextureTypes::TCUBE_MAP_ARRAY:
                            graphicsWrapper->attachCubeMapArrayTexture(imGuiImageWrapper->texture->getTextureID(), textureCubeArrayUnit);
                            graphicsProgram->setUniform("isArray", 2);
                            graphicsProgram->setUniform("layer", (float)imGuiImageWrapper->layer);
                            break;
                        default:
                            std::cerr << "Unsupported texture type for IMGUI" << std::endl;
                    }
                    graphicsProgram->setUniform("remapRange", imGuiImageWrapper->remapRange ? 1 : 0);
                    graphicsProgram->setUniform("rangeMin", imGuiImageWrapper->rangeMin);
                    graphicsProgram->setUniform("rangeMax", imGuiImageWrapper->rangeMax);
                    graphicsProgram->setUniform("channel", imGuiImageWrapper->channel);
                    graphicsProgram->setUniform("encodeToSRGB", imGuiImageWrapper->texture->isSampledAsLinearColor() ? 1 : 0);
                    graphicsWrapper->render(graphicsProgram->getID(), g_VaoHandle, g_ElementsHandle, pcmd->ElemCount, idx_buffer_offset);
                }
            }
            idx_buffer_offset += pcmd->ElemCount;
        }
    }

    graphicsWrapper->setScissorRect(0,
                                    0,
                                    fb_width,
                                    fb_height);
    /************* This part should be done by pipelineSetup **************/
    //graphicsWrapper->restoreLastState();
    /************* This part should be done by pipelineSetup **************/
}

const char* ImGuiHelper::GetClipboardText(void*)
{
    return SDL_GetClipboardText();
}

void ImGuiHelper::SetClipboardText(void*, const char* text)
{
    SDL_SetClipboardText(text);
}

// You can read the io.WantCaptureMouse, io.WantCaptureKeyboard flags to tell if dear imgui wants to use your inputs.
// - When io.WantCaptureMouse is true, do not dispatch mouse input data to your main application.
// - When io.WantCaptureKeyboard is true, do not dispatch keyboard input data to your main application.
// Generally you may always pass all inputs to dear imgui, and hide them from your application based on those two flags.
/**
 * Returns if we processed the input. False means we didn't so game should work as no ImGui
 * @param inputHandler
 * @return
 */
bool ImGuiHelper::ProcessEvent(InputHandler& inputHandler) {
    const InputStates& inputStates = inputHandler.getInputStates();

    ImGuiIO& io = ImGui::GetIO();

    // SDL3 disables text input by default. Toggle it based on whether ImGui
    // has an active text widget (WantTextInput reflects the previous frame's state,
    // which is exactly when we need to arm the SDL text input pipeline for this frame).
    inputHandler.setTextInputMode(io.WantTextInput);

    // Always route keyboard events to ImGui when it has a focused widget (e.g. active InputText).
    // This is kept independent of mouse capture so that keyboard-only focus does not block
    // mouse clicks from reaching the world.
    if(io.WantCaptureKeyboard) {
        if(inputStates.getInputEvents(InputActions::TEXT_INPUT)) {
            io.AddInputCharactersUTF8(inputStates.getText());
        }
        // ImGui 1.91.5+ removed the legacy io.KeyCtrl propagation path. io.KeyMods is now
        // derived from ImGuiKey_ModCtrl etc. (ImGuiKey_ReservedForModCtrl), NOT from
        // ImGuiKey_LeftCtrl, so we must deliver the virtual modifier keys explicitly.
        SDL_Keymod sdlMods = SDL_GetModState();
        io.AddKeyEvent(ImGuiMod_Ctrl,  (sdlMods & SDL_KMOD_CTRL)  != 0);
        io.AddKeyEvent(ImGuiMod_Shift, (sdlMods & SDL_KMOD_SHIFT) != 0);
        io.AddKeyEvent(ImGuiMod_Alt,   (sdlMods & SDL_KMOD_ALT)   != 0);
        io.AddKeyEvent(ImGuiMod_Super, (sdlMods & SDL_KMOD_GUI)   != 0);
        int numKeys;
        const bool* sdlKeyStates = SDL_GetKeyboardState(&numKeys);
        for (int i = 0; i < numKeys; i++) {
            // SDL3 keycodes for "legacy" keys (Backspace=0x08, Delete=0x7F, letters='a'-'z', etc.)
            // are plain ASCII values — NOT scancode-masked. SDL_SCANCODE_TO_KEYCODE() always sets
            // bit 30, so it produces wrong values for those keys. SDL_GetKeyFromScancode() returns
            // the correct keycode in both cases.
            SDL_Keycode sdlKeycode = SDL_GetKeyFromScancode(static_cast<SDL_Scancode>(i), SDL_KMOD_NONE, false);
            ImGuiKey key = SDL2KeyEventToImGuiKey(static_cast<uint32_t>(sdlKeycode));
            if (key != ImGuiKey_None) {
                io.AddKeyEvent(key, sdlKeyStates[i] != 0);
            }
        }
    }

    // Mouse events are only owned by ImGui when the mouse is actually over an ImGui window.
    // WantCaptureKeyboard alone (focused text field, etc.) must not swallow mouse clicks.
    if(io.WantCaptureMouse) {
        if(inputStates.getInputEvents(InputActions::MOUSE_WHEEL_UP)) {
            g_MouseWheel = 1;
        }
        if(inputStates.getInputEvents(InputActions::MOUSE_WHEEL_DOWN)) {
            g_MouseWheel = -1;
        }
        if(inputStates.getInputStatus(InputActions::MOUSE_BUTTON_LEFT)) {
            g_MousePressed[0] = true;
        } else {
            g_MousePressed[0] = false;
        }
        if(inputStates.getInputStatus(InputActions::MOUSE_BUTTON_RIGHT)) {
            g_MousePressed[1] = true;
        } else {
            g_MousePressed[1] = false;
        }
        if(inputStates.getInputStatus(InputActions::MOUSE_BUTTON_MIDDLE)) {
            g_MousePressed[2] = true;
        } else {
            g_MousePressed[2] = false;
        }
        return true;
    }

    return false;
}

ImGuiKey ImGuiHelper::SDL2KeyEventToImGuiKey(const uint32_t keycodeInt){
    SDL_Keycode keycode = keycodeInt;
    switch (keycode)
    {
        case SDLK_TAB: return ImGuiKey_Tab;
        case SDLK_LEFT: return ImGuiKey_LeftArrow;
        case SDLK_RIGHT: return ImGuiKey_RightArrow;
        case SDLK_UP: return ImGuiKey_UpArrow;
        case SDLK_DOWN: return ImGuiKey_DownArrow;
        case SDLK_PAGEUP: return ImGuiKey_PageUp;
        case SDLK_PAGEDOWN: return ImGuiKey_PageDown;
        case SDLK_HOME: return ImGuiKey_Home;
        case SDLK_END: return ImGuiKey_End;
        case SDLK_INSERT: return ImGuiKey_Insert;
        case SDLK_DELETE: return ImGuiKey_Delete;
        case SDLK_BACKSPACE: return ImGuiKey_Backspace;
        case SDLK_SPACE: return ImGuiKey_Space;
        case SDLK_RETURN: return ImGuiKey_Enter;
        case SDLK_ESCAPE: return ImGuiKey_Escape;
        case SDLK_APOSTROPHE: return ImGuiKey_Apostrophe;
        case SDLK_COMMA: return ImGuiKey_Comma;
        case SDLK_MINUS: return ImGuiKey_Minus;
        case SDLK_PERIOD: return ImGuiKey_Period;
        case SDLK_SLASH: return ImGuiKey_Slash;
        case SDLK_SEMICOLON: return ImGuiKey_Semicolon;
        case SDLK_EQUALS: return ImGuiKey_Equal;
        case SDLK_LEFTBRACKET: return ImGuiKey_LeftBracket;
        case SDLK_BACKSLASH: return ImGuiKey_Backslash;
        case SDLK_RIGHTBRACKET: return ImGuiKey_RightBracket;
        case SDLK_GRAVE: return ImGuiKey_GraveAccent;
        case SDLK_CAPSLOCK: return ImGuiKey_CapsLock;
        case SDLK_SCROLLLOCK: return ImGuiKey_ScrollLock;
        case SDLK_NUMLOCKCLEAR: return ImGuiKey_NumLock;
        case SDLK_PRINTSCREEN: return ImGuiKey_PrintScreen;
        case SDLK_PAUSE: return ImGuiKey_Pause;
        case SDLK_KP_0: return ImGuiKey_Keypad0;
        case SDLK_KP_1: return ImGuiKey_Keypad1;
        case SDLK_KP_2: return ImGuiKey_Keypad2;
        case SDLK_KP_3: return ImGuiKey_Keypad3;
        case SDLK_KP_4: return ImGuiKey_Keypad4;
        case SDLK_KP_5: return ImGuiKey_Keypad5;
        case SDLK_KP_6: return ImGuiKey_Keypad6;
        case SDLK_KP_7: return ImGuiKey_Keypad7;
        case SDLK_KP_8: return ImGuiKey_Keypad8;
        case SDLK_KP_9: return ImGuiKey_Keypad9;
        case SDLK_KP_PERIOD: return ImGuiKey_KeypadDecimal;
        case SDLK_KP_DIVIDE: return ImGuiKey_KeypadDivide;
        case SDLK_KP_MULTIPLY: return ImGuiKey_KeypadMultiply;
        case SDLK_KP_MINUS: return ImGuiKey_KeypadSubtract;
        case SDLK_KP_PLUS: return ImGuiKey_KeypadAdd;
        case SDLK_KP_ENTER: return ImGuiKey_KeypadEnter;
        case SDLK_KP_EQUALS: return ImGuiKey_KeypadEqual;
        case SDLK_LCTRL: return ImGuiKey_LeftCtrl;
        case SDLK_LSHIFT: return ImGuiKey_LeftShift;
        case SDLK_LALT: return ImGuiKey_LeftAlt;
        case SDLK_LGUI: return ImGuiKey_LeftSuper;
        case SDLK_RCTRL: return ImGuiKey_RightCtrl;
        case SDLK_RSHIFT: return ImGuiKey_RightShift;
        case SDLK_RALT: return ImGuiKey_RightAlt;
        case SDLK_RGUI: return ImGuiKey_RightSuper;
        case SDLK_APPLICATION: return ImGuiKey_Menu;
        case SDLK_0: return ImGuiKey_0;
        case SDLK_1: return ImGuiKey_1;
        case SDLK_2: return ImGuiKey_2;
        case SDLK_3: return ImGuiKey_3;
        case SDLK_4: return ImGuiKey_4;
        case SDLK_5: return ImGuiKey_5;
        case SDLK_6: return ImGuiKey_6;
        case SDLK_7: return ImGuiKey_7;
        case SDLK_8: return ImGuiKey_8;
        case SDLK_9: return ImGuiKey_9;
        case SDLK_A: return ImGuiKey_A;
        case SDLK_B: return ImGuiKey_B;
        case SDLK_C: return ImGuiKey_C;
        case SDLK_D: return ImGuiKey_D;
        case SDLK_E: return ImGuiKey_E;
        case SDLK_F: return ImGuiKey_F;
        case SDLK_G: return ImGuiKey_G;
        case SDLK_H: return ImGuiKey_H;
        case SDLK_I: return ImGuiKey_I;
        case SDLK_J: return ImGuiKey_J;
        case SDLK_K: return ImGuiKey_K;
        case SDLK_L: return ImGuiKey_L;
        case SDLK_M: return ImGuiKey_M;
        case SDLK_N: return ImGuiKey_N;
        case SDLK_O: return ImGuiKey_O;
        case SDLK_P: return ImGuiKey_P;
        case SDLK_Q: return ImGuiKey_Q;
        case SDLK_R: return ImGuiKey_R;
        case SDLK_S: return ImGuiKey_S;
        case SDLK_T: return ImGuiKey_T;
        case SDLK_U: return ImGuiKey_U;
        case SDLK_V: return ImGuiKey_V;
        case SDLK_W: return ImGuiKey_W;
        case SDLK_X: return ImGuiKey_X;
        case SDLK_Y: return ImGuiKey_Y;
        case SDLK_Z: return ImGuiKey_Z;
        case SDLK_F1: return ImGuiKey_F1;
        case SDLK_F2: return ImGuiKey_F2;
        case SDLK_F3: return ImGuiKey_F3;
        case SDLK_F4: return ImGuiKey_F4;
        case SDLK_F5: return ImGuiKey_F5;
        case SDLK_F6: return ImGuiKey_F6;
        case SDLK_F7: return ImGuiKey_F7;
        case SDLK_F8: return ImGuiKey_F8;
        case SDLK_F9: return ImGuiKey_F9;
        case SDLK_F10: return ImGuiKey_F10;
        case SDLK_F11: return ImGuiKey_F11;
        case SDLK_F12: return ImGuiKey_F12;
        case SDLK_F13: return ImGuiKey_F13;
        case SDLK_F14: return ImGuiKey_F14;
        case SDLK_F15: return ImGuiKey_F15;
        case SDLK_F16: return ImGuiKey_F16;
        case SDLK_F17: return ImGuiKey_F17;
        case SDLK_F18: return ImGuiKey_F18;
        case SDLK_F19: return ImGuiKey_F19;
        case SDLK_F20: return ImGuiKey_F20;
        case SDLK_F21: return ImGuiKey_F21;
        case SDLK_F22: return ImGuiKey_F22;
        case SDLK_F23: return ImGuiKey_F23;
        case SDLK_F24: return ImGuiKey_F24;
        case SDLK_AC_BACK: return ImGuiKey_AppBack;
        case SDLK_AC_FORWARD: return ImGuiKey_AppForward;
        default: break;
    }
    return ImGuiKey_None;
}

void ImGuiHelper::CreateFontsTexture()
{
    // Build texture atlas
    ImGuiIO& io = ImGui::GetIO();
    unsigned char* pixels;
    int width, height;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);   // Load as RGBA 32-bits for OpenGL3 demo because it is more likely to be compatible with user's existing shader.

    fontTexture.texture = std::make_unique<Texture>(graphicsWrapper, GraphicsInterface::TextureTypes::T2D,
                                            GraphicsInterface::InternalFormatTypes::RGBA, GraphicsInterface::FormatTypes::RGBA, GraphicsInterface::DataTypes::UNSIGNED_BYTE,
                                            width, height);
    fontTexture.texture->loadData(pixels);

    g_FontTexture = fontTexture.texture->getTextureID();

    io.Fonts->TexID = ((ImTextureID)(intptr_t)&fontTexture);
}

/**
 * creates Program using shaders
 * sets up a vao with ->
 *   glEnableVertexAttribArray(g_AttribLocationPosition);
 *   glEnableVertexAttribArray(g_AttribLocationUV);
 *   glEnableVertexAttribArray(g_AttribLocationColor);
 *
 *   glVertexAttribPointer magic
 * @return
 */
bool ImGuiHelper::CreateDeviceObjects(std::shared_ptr<GraphicsProgram> graphicsProgram)
{
    graphicsWrapper->backupCurrentState();

    g_AttribLocationPosition = graphicsProgram->getAttributeLocation("PositionIMGUI");
    g_AttribLocationUV = graphicsProgram->getAttributeLocation("UV");
    g_AttribLocationColor = graphicsProgram->getAttributeLocation("Color");

    graphicsWrapper->bufferVertexData(std::vector<glm::vec3>(), std::vector<glm::u16vec3>(), g_VaoHandle, g_VboHandle, g_AttribLocationPosition, g_ElementsHandle);
    graphicsWrapper->bufferExtraVertexData(std::vector<glm::vec4>(), g_VaoHandle, g_colorHandle, g_AttribLocationColor);
    graphicsWrapper->bufferVertexTextureCoordinates(std::vector<glm::vec2>(), g_VaoHandle, g_UVHandle, g_AttribLocationUV);
/*
    g_AttribLocationModelPosition = graphicsProgram->getAttributeLocation("position");
    g_AttribLocationModelUV = graphicsProgram->getAttributeLocation("textureCoordinate");
    g_AttribLocationModelNormal = graphicsProgram->getAttributeLocation("normal");

    graphicsWrapper->bufferVertexData(std::vector<glm::vec3>(), std::vector<glm::uvec3>(), g_VaoHandle, g_VboHandle, g_AttribLocationPosition, g_ElementsHandle);
    graphicsWrapper->bufferExtraVertexData(std::vector<glm::vec4>(), g_VaoHandle, g_colorHandle, g_AttribLocationColor);
    graphicsWrapper->bufferVertexTextureCoordinates(std::vector<glm::vec2>(), g_VaoHandle, g_UVHandle, g_AttribLocationUV);
*/
    CreateFontsTexture();

    graphicsWrapper->restoreLastState();
    return true;
}

void    ImGuiHelper::InvalidateDeviceObjects() {
    graphicsWrapper->freeBuffer(g_VboHandle);
    graphicsWrapper->freeBuffer(g_UVHandle);
    graphicsWrapper->freeBuffer(g_colorHandle);
    graphicsWrapper->freeVAO(g_VaoHandle);
    g_VaoHandle = g_VboHandle = g_ElementsHandle = 0;

    if (g_FontTexture)
    {
        ImGui::GetIO().Fonts->TexID = 0;
        g_FontTexture = 0;
        this->fontTexture.texture = nullptr;
    }
}

void ImGuiHelper::showTexturePreviewTooltip(const std::string &texturePath) {
    ImGuiImageWrapper* wrapper = previewCache.get(texturePath);
    if (wrapper == nullptr || wrapper->texture == nullptr) return;

    constexpr float maxPreviewSize = 256.0f;
    float w = (float)wrapper->texture->getWidth();
    float h = (float)wrapper->texture->getHeight();
    if (w <= 0 || h <= 0) return;

    float scale = maxPreviewSize / (w > h ? w : h);
    ImGui::BeginTooltip();
    ImGui::Image((ImTextureID)(intptr_t)wrapper, ImVec2(w * scale, h * scale));
    ImGui::EndTooltip();
}

TextureColorSpace ImGuiHelper::showTextureColorSpace(AssetManager *assetManager, const std::vector<std::string> &textureName, const std::string &idSuffix) {
    TextureColorSpace colorSpace = assetManager->getTextureColorSpace(textureName);
    TextureColorSpace chosen;
    bool isChosen = assetManager->getChosenTextureColorSpace(textureName, chosen);
    ImGui::Text("%s for this map%s", colorSpace == TextureColorSpace::COLOR ? "Color" : "Data", isChosen ? "" : " (rule default)");
    ImGui::SameLine();
    if (ImGui::Button(("Change for this map##" + idSuffix).c_str())) {
        colorSpace = colorSpace == TextureColorSpace::COLOR ? TextureColorSpace::DATA : TextureColorSpace::COLOR;
        assetManager->chooseTextureColorSpace(textureName, colorSpace);
    }
    return colorSpace;
}

class ImGuiHelper::AssetTreeDrawer : public AssetTreeVisitor {
    ImGuiHelper* imGuiHelper;
    AssetTreeManager::AssetTypes typeToShow;
    const std::string &customPrefix;
    std::string &selectedPath;
    PreviewMode showPreview;
    SelectOn selectOn;

    ImGuiTreeNodeFlags selectionFlag(const std::string &path) const {
        return (!selectedPath.empty() && path == selectedPath) ? ImGuiTreeNodeFlags_Selected : 0;
    }

public:
    AssetTreeDrawer(ImGuiHelper* imGuiHelper, AssetTreeManager::AssetTypes typeToShow, const std::string &customPrefix, std::string &selectedPath,
                    PreviewMode showPreview, SelectOn selectOn)
            : imGuiHelper(imGuiHelper), typeToShow(typeToShow), customPrefix(customPrefix), selectedPath(selectedPath),
              showPreview(showPreview), selectOn(selectOn) {}

    bool enterFolder(const std::string &name, const std::string &path) override {
        if (typeToShow != AssetTreeManager::Asset_type_DIRECTORY) {
            return ImGui::TreeNode((name + "##" + customPrefix + path).c_str());
        }
        ImGuiTreeNodeFlags nodeFlags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | selectionFlag(path);
        bool open = ImGui::TreeNodeEx((name + "##" + customPrefix + path).c_str(), nodeFlags);
        if (open && ImGui::IsItemClicked()) {
            selectedPath = path;
        }
        return open;
    }

    void leaveFolder() override {
        ImGui::TreePop();
    }

    void visitAsset(const std::string &name, const std::string &path, AssetTreeManager::AssetTypes type) override {
        if (type != typeToShow) {
            return;
        }
        ImGuiTreeNodeFlags nodeFlags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_Leaf
                                       | ImGuiTreeNodeFlags_NoTreePushOnOpen | selectionFlag(path);
        ImGui::TreeNodeEx((name + "## " + path).c_str(), nodeFlags);
        if (ImGui::IsItemClicked() || (selectOn == SelectOn::ClickOrFocus && ImGui::IsItemFocused())) {
            selectedPath = path;
        }
        if (showPreview == PreviewMode::Preview && typeToShow == AssetTreeManager::Asset_type_TEXTURE && ImGui::IsItemHovered()) {
            imGuiHelper->showTexturePreviewTooltip(path);
        }
    }
};

void ImGuiHelper::drawAssetTree(AssetTreeManager::AssetTypes treeType, const std::string &filter, const std::string &rootPath,
                                AssetTreeManager::AssetTypes typeToShow, const std::string &customPrefix, std::string &selectedPath,
                                PreviewMode showPreview, SelectOn selectOn) {
    ImGui::Separator();
    ImGui::BeginChild(("Asset Selector##" + customPrefix).c_str(), ImVec2(0, 300), true, ImGuiWindowFlags_HorizontalScrollbar);
    AssetTreeDrawer drawer(this, typeToShow, customPrefix, selectedPath, showPreview, selectOn);
    assetManager->getTree()->walkFiltered(treeType, filter, drawer, rootPath);
    ImGui::EndChild();
    ImGui::Separator();
}

void ImGuiHelper::drawAssetTree(AssetTreeManager::AssetTypes treeType, const std::string &filter, const std::string &rootPath,
                                AssetTreeManager::AssetTypes typeToShow, const std::string &customPrefix, AssetTreeElementHandle &selection,
                                PreviewMode showPreview) {
    std::string selectedPath = selection.getPath();
    drawAssetTree(treeType, filter, rootPath, typeToShow, customPrefix, selectedPath, showPreview, SelectOn::ClickOrFocus);
    if (selectedPath != selection.getPath()) {
        assetManager->getTree()->setHandle(&selection, selectedPath);
    }
}

void ImGuiHelper::buildFilteredTreeFromAssets(const std::string &filterLabel, char *filter, size_t filterSize, AssetTreeManager::AssetTypes treeType,
                                              AssetTreeManager::AssetTypes typeToShow, const std::string &customPrefix, AssetTreeElementHandle &selection,
                                              PreviewMode showPreview) {
    ImGui::InputText(filterLabel.c_str(), filter, filterSize, ImGuiInputTextFlags_CharsNoBlank);
    drawAssetTree(treeType, filter, "", typeToShow, customPrefix, selection, showPreview);
}

void ImGuiHelper::buildFolderTreeFromAssets(const std::string &filter, AssetTreeManager::AssetTypes treeType, const std::string &folderPath,
                                            AssetTreeManager::AssetTypes typeToShow, const std::string &customPrefix, AssetTreeElementHandle &selection,
                                            PreviewMode showPreview) {
    if (folderPath.empty()) {
        return;//walkFiltered would take an empty root as the whole tree
    }
    drawAssetTree(treeType, filter, folderPath, typeToShow, customPrefix, selection, showPreview);
}

std::string ImGuiHelper::pickTexture(const std::string &idSuffix) {
    std::string popupName = "Select Texture##" + idSuffix;
    if (ImGui::Button(("Change##" + idSuffix).c_str())) {
        pickedTexturePath.clear();
        ImGui::OpenPopup(popupName.c_str());
    }
    std::string pickedPath;
    ImGui::SetNextWindowSize(ImVec2(400.0f, 400.0f));
    if (ImGui::BeginPopup(popupName.c_str(), ImGuiWindowFlags_AlwaysAutoResize)) {
        drawAssetTree(AssetTreeManager::Asset_type_TEXTURE, "", "", AssetTreeManager::Asset_type_TEXTURE, "TexturePicker" + idSuffix,
                      pickedTexturePath, PreviewMode::Preview, SelectOn::Click);
        if (!pickedTexturePath.empty()) {
            pickedPath = pickedTexturePath;
            pickedTexturePath.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    return pickedPath;
}

ImGuiHelper::ImGuiHelper(std::shared_ptr<AssetManager> assetManager, OptionsUtil::Options* options)
        : assetManager(assetManager), previewCache(assetManager.get()), graphicsWrapper(assetManager->getGraphicsWrapper()), options(options) {

    context = ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    
    ImFontConfig config;
    config.OversampleH = 1;
    config.OversampleV = 1;
    
    io.Fonts->Clear();
    std::vector<uint8_t> fontData;
    if (LimonFileSystem::readFile(EngineDataFiles::DEFAULT_FONT, fontData)) {
        void *atlasFontData = IM_ALLOC(fontData.size());//the atlas owns this and frees it with IM_FREE, so it can't be the vector's buffer
        memcpy(atlasFontData, fontData.data(), fontData.size());
        //the default range stops at 0xFF, these are the LOD panel's markers. The atlas reads the list when it builds, so it has to outlive this
        static const ImWchar EDITOR_GLYPH_RANGES[] = {0x0020, 0x00FF, 0x25B2, 0x25B2, 0x25CB, 0x25CB, 0x2666, 0x2666, 0};
        io.Fonts->AddFontFromMemoryTTF(atlasFontData, static_cast<int>(fontData.size()), 12.f, &config, EDITOR_GLYPH_RANGES);
    } else {
        std::cerr << "Could not read " << EngineDataFiles::DEFAULT_FONT << ", editor uses the ImGui default font." << std::endl;
    }

    //io.RenderDrawListsFn = RenderDrawLists;   // Alternatively you can set this to NULL and call ImGui::GetDrawData() after ImGui::Render() to get the same ImDrawData pointer.
    io.SetClipboardTextFn = SetClipboardText;
    io.GetClipboardTextFn = GetClipboardText;
    io.ClipboardUserData = nullptr;

#ifdef _WIN32
    ImGui::GetMainViewport()->PlatformHandleRaw = options->getImeWindowHandle();
#endif

    // Setup style
    ImGui::StyleColorsClassic();

    displayHeight = options->getOption<long>(HASH("display_height"));
    displayWidth = options->getOption<long>(HASH("display_width"));
}

static const char *getIconPath(ImGuiHelper::Icon icon) {
    return icon == ImGuiHelper::Icon::ERROR_SIGN ? "./Engine/Textures/editorIconError.png" : "./Engine/Textures/editorIconWarning.png";
}

ImGuiImageWrapper *ImGuiHelper::getIcon(Icon icon) {
    size_t iconIndex = static_cast<size_t>(icon);
    if (!iconLoadTried[iconIndex]) {
        iconLoadTried[iconIndex] = true;
        std::shared_ptr<TextureAsset> iconAsset = assetManager->loadAsset<TextureAsset>({getIconPath(icon)});
        if (iconAsset != nullptr && iconAsset->getTexture() != nullptr && !iconAsset->hasLoadFailed()) {
            iconWrappers[iconIndex].texture = iconAsset->getTexture();
        } else {
            assetManager->freeAsset({getIconPath(icon)});//the fallback texture is no icon, the row just goes without
        }
    }
    return iconWrappers[iconIndex].texture != nullptr ? &iconWrappers[iconIndex] : nullptr;
}

ImGuiHelper::~ImGuiHelper()
{
    for (size_t iconIndex = 0; iconIndex < static_cast<size_t>(Icon::COUNT); ++iconIndex) {
        if (iconWrappers[iconIndex].texture != nullptr) {
            iconWrappers[iconIndex].texture = nullptr;
            assetManager->freeAsset({getIconPath(static_cast<Icon>(iconIndex))});
        }
    }
    InvalidateDeviceObjects();
    ImGui::DestroyContext(context);
}

void ImGuiHelper::NewFrame(std::shared_ptr<GraphicsProgram> graphicsProgram) {
    if (!g_FontTexture) {
        CreateDeviceObjects(graphicsProgram);
    }

    ImGuiIO& io = ImGui::GetIO();

    // Setup display size (every frame to accommodate for window resizing)
    io.DisplaySize = ImVec2((float)options->getWindowWidth(), (float)options->getWindowHeight());
    io.DisplayFramebufferScale = ImVec2(static_cast<float>(displayWidth.getOrDefault<long>(options->getWindowWidth())) / static_cast<float>(options->getWindowWidth()),
                                        static_cast<float>(displayHeight.getOrDefault<long>(options->getWindowHeight())) / static_cast<float>(options->getWindowHeight()));
    // Setup time step
    static Uint64 frequency = SDL_GetPerformanceFrequency();
    Uint64 current_time =  SDL_GetPerformanceCounter();
    io.DeltaTime = (float)g_Time > 0.0 ? (float)(current_time - g_Time) / (float)frequency: (float)(1.0f / TICK_PER_SECOND);
    assert(io.DeltaTime > 0.0);
    g_Time = current_time;

    // Setup inputs
    // (we already got mouse wheel, keyboard keys & characters from SDL_PollEvent())
    float mx, my;
    SDL_MouseButtonFlags mouseMask = SDL_GetMouseState(&mx, &my);
    if (options->isIsWindowInFocus())
        io.MousePos = ImVec2(mx, my);   // Mouse position, in pixels (set to -1,-1 if no mouse / on another screen, etc.)
    else
        io.MousePos = ImVec2(-FLT_MAX, -FLT_MAX);

    io.MouseDown[0] = g_MousePressed[0] || (mouseMask & SDL_BUTTON_MASK(SDL_BUTTON_LEFT)) != 0;   // If a mouse press event came, always pass it as "mouse held this frame", so we don't miss click-release events that are shorter than 1 frame.
    io.MouseDown[1] = g_MousePressed[1] || (mouseMask & SDL_BUTTON_MASK(SDL_BUTTON_RIGHT)) != 0;
    io.MouseDown[2] = g_MousePressed[2] || (mouseMask & SDL_BUTTON_MASK(SDL_BUTTON_MIDDLE)) != 0;
    g_MousePressed[0] = g_MousePressed[1] = g_MousePressed[2] = false;

    io.MouseWheel = g_MouseWheel;
    g_MouseWheel = 0.0f;

    // Hide OS mouse cursor if ImGui is drawing it
    if (io.MouseDrawCursor) { SDL_HideCursor(); } else { SDL_ShowCursor(); }

    // Start the frame. This call will update the io.WantCaptureMouse, io.WantCaptureKeyboard flag that you can use to dispatch inputs (or not) to your application.
    ImGui::NewFrame();
}
