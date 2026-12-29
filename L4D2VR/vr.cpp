#include "vr.h"
#include <Windows.h>
#include "sdk.h"
#include "game.h"
#include "hooks.h"
#include "trace.h"
#include <iostream>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <string>
#include <filesystem>
#include <thread>
#include <algorithm>
#include <d3d9_vr.h>

VR::VR(Game *game) 
{
    m_Game = game;

    char errorString[MAX_STR_LEN];

    vr::HmdError error = vr::VRInitError_None;
    m_System = vr::VR_Init(&error, vr::VRApplication_Scene);

    if (error != vr::VRInitError_None) 
    {
        snprintf(errorString, MAX_STR_LEN, "VR_Init failed: %s", vr::VR_GetVRInitErrorAsEnglishDescription(error));
        Game::errorMsg(errorString);
        return;
    }

    vr::EVRInitError peError = vr::VRInitError_None;

    if (!vr::VRCompositor())
    {
        Game::errorMsg("Compositor initialization failed.");
        return;
    }

    m_Input = vr::VRInput();
    m_System = vr::OpenVRInternal_ModuleContext().VRSystem();

    m_System->GetRecommendedRenderTargetSize(&m_RenderWidth, &m_RenderHeight);

    UpdateProjection();

    InstallApplicationManifest("manifest.vrmanifest");
    SetActionManifest("action_manifest.json");
    m_Hands.Init(m_Input, "VR\\hands\\");
    m_Grab.Init(m_Input);
    m_Sights.Init("VR\\sights.txt");

    std::thread configParser(&VR::WaitForConfigUpdate, this);
    configParser.detach();

    while (!g_D3DVR9) 
        Sleep(10);

    g_D3DVR9->GetBackBufferData(&m_VKBackBuffer);
    m_Overlay = vr::VROverlay();
    m_Overlay->CreateOverlay("MenuOverlayKey", "MenuOverlay", &m_MainMenuHandle);
    m_Overlay->CreateOverlay("HUDOverlayKey", "HUDOverlay", &m_HUDHandle);
    m_Overlay->SetOverlayInputMethod(m_MainMenuHandle, vr::VROverlayInputMethod_Mouse);
    m_Overlay->SetOverlayInputMethod(m_HUDHandle, vr::VROverlayInputMethod_Mouse);
    m_Overlay->SetOverlayFlag(m_MainMenuHandle, vr::VROverlayFlags_SendVRDiscreteScrollEvents, true);
    m_Overlay->SetOverlayFlag(m_HUDHandle, vr::VROverlayFlags_SendVRDiscreteScrollEvents, true);

    int windowWidth, windowHeight;
    m_Game->m_MaterialSystem->GetRenderContext()->GetWindowSize(windowWidth, windowHeight);

    const vr::HmdVector2_t mouseScaleHUD = {windowWidth, windowHeight};
    m_Overlay->SetOverlayMouseScale(m_HUDHandle, &mouseScaleHUD);

    const vr::HmdVector2_t mouseScaleMenu = {m_RenderWidth, m_RenderHeight};
    m_Overlay->SetOverlayMouseScale(m_MainMenuHandle, &mouseScaleMenu);

    UpdatePosesAndActions();

    m_IsInitialized = true;
    m_IsVREnabled = true;
}

// The headset can report its real projection after the game has started (ALVR sends it
// once the headset connects), so this has to be re-read while running. Using a stale
// projection makes both eyes show images that can't be fused.
void VR::UpdateProjection()
{
    float l_left = 0.0f, l_right = 0.0f, l_top = 0.0f, l_bottom = 0.0f;
    m_System->GetProjectionRaw(vr::EVREye::Eye_Left, &l_left, &l_right, &l_top, &l_bottom);

    float r_left = 0.0f, r_right = 0.0f, r_top = 0.0f, r_bottom = 0.0f;
    m_System->GetProjectionRaw(vr::EVREye::Eye_Right, &r_left, &r_right, &r_top, &r_bottom);

    float tanHalfFov[2];

    tanHalfFov[0] = std::max({ -l_left, l_right, -r_left, r_right });
    tanHalfFov[1] = std::max({ -l_top, l_bottom, -r_top, r_bottom });

    m_TextureBounds[0].uMin = 0.5f + 0.5f * l_left / tanHalfFov[0];
    m_TextureBounds[0].uMax = 0.5f + 0.5f * l_right / tanHalfFov[0];
    m_TextureBounds[0].vMin = 0.5f - 0.5f * l_bottom / tanHalfFov[1];
    m_TextureBounds[0].vMax = 0.5f - 0.5f * l_top / tanHalfFov[1];

    m_TextureBounds[1].uMin = 0.5f + 0.5f * r_left / tanHalfFov[0];
    m_TextureBounds[1].uMax = 0.5f + 0.5f * r_right / tanHalfFov[0];
    m_TextureBounds[1].vMin = 0.5f - 0.5f * r_bottom / tanHalfFov[1];
    m_TextureBounds[1].vMax = 0.5f - 0.5f * r_top / tanHalfFov[1];

    m_Aspect = tanHalfFov[0] / tanHalfFov[1];
    m_Fov = 2.0f * atan(tanHalfFov[0]) * 360 / (3.14159265358979323846 * 2);
}

int VR::SetActionManifest(const char *fileName) 
{
    char currentDir[MAX_STR_LEN];
    GetCurrentDirectory(MAX_STR_LEN, currentDir);
    char path[MAX_STR_LEN];
    sprintf_s(path, MAX_STR_LEN, "%s\\VR\\SteamVRActionManifest\\%s", currentDir, fileName);

    if (m_Input->SetActionManifestPath(path) != vr::VRInputError_None) 
    {
        Game::errorMsg("SetActionManifestPath failed");
    }

    m_Input->GetActionHandle("/actions/main/in/ActivateVR", &m_ActionActivateVR);
    m_Input->GetActionHandle("/actions/main/in/Jump", &m_ActionJump);
    m_Input->GetActionHandle("/actions/main/in/PrimaryAttack", &m_ActionPrimaryAttack);
    m_Input->GetActionHandle("/actions/main/in/Reload", &m_ActionReload);
    m_Input->GetActionHandle("/actions/main/in/Use", &m_ActionUse);
    m_Input->GetActionHandle("/actions/main/in/Walk", &m_ActionWalk);
    m_Input->GetActionHandle("/actions/main/in/Turn", &m_ActionTurn);
    m_Input->GetActionHandle("/actions/main/in/SecondaryAttack", &m_ActionSecondaryAttack);
    m_Input->GetActionHandle("/actions/main/in/NextItem", &m_ActionNextItem);
    m_Input->GetActionHandle("/actions/main/in/PrevItem", &m_ActionPrevItem);
    m_Input->GetActionHandle("/actions/main/in/ResetPosition", &m_ActionResetPosition);
    m_Input->GetActionHandle("/actions/main/in/Crouch", &m_ActionCrouch);
    m_Input->GetActionHandle("/actions/main/in/Flashlight", &m_ActionFlashlight);
    m_Input->GetActionHandle("/actions/main/in/MenuSelect", &m_MenuSelect);
    m_Input->GetActionHandle("/actions/main/in/MenuBack", &m_MenuBack);
    m_Input->GetActionHandle("/actions/main/in/MenuUp", &m_MenuUp);
    m_Input->GetActionHandle("/actions/main/in/MenuDown", &m_MenuDown);
    m_Input->GetActionHandle("/actions/main/in/MenuLeft", &m_MenuLeft);
    m_Input->GetActionHandle("/actions/main/in/MenuRight", &m_MenuRight);
    m_Input->GetActionHandle("/actions/main/in/Spray", &m_Spray);
    m_Input->GetActionHandle("/actions/main/in/Scoreboard", &m_Scoreboard);
    m_Input->GetActionHandle("/actions/main/in/ShowHUD", &m_ShowHUD);
    m_Input->GetActionHandle("/actions/main/in/Pause", &m_Pause);

    m_Input->GetActionSetHandle("/actions/main", &m_ActionSet);
    m_ActiveActionSets[0].ulActionSet = m_ActionSet;
    if (m_Input->GetActionSetHandle("/actions/base", &m_BaseActionSet) == vr::VRInputError_None)
    {
        m_ActiveActionSets[1].ulActionSet = m_BaseActionSet;
        m_NumActiveActionSets = 2;
    }

    return 0;
}

void VR::InstallApplicationManifest(const char *fileName)
{
    char currentDir[MAX_STR_LEN];
    GetCurrentDirectory(MAX_STR_LEN, currentDir);
    char path[MAX_STR_LEN];
    sprintf_s(path, MAX_STR_LEN, "%s\\VR\\%s", currentDir, fileName);

    vr::VRApplications()->AddApplicationManifest(path);
}

void VR::Update()
{
    if (!m_IsInitialized || !m_Game->m_Initialized)
        return;

    if (m_IsVREnabled && g_D3DVR9)
    {
        // Prevents crashing at menu
        if (!m_Game->m_EngineClient->IsInGame())
        {
            IMatRenderContext *rndrContext = m_Game->m_MaterialSystem->GetRenderContext();
            rndrContext->SetRenderTarget(NULL);
            m_Game->m_CachedArmsModel = false;
            m_CreatedVRTextures = false; // Have to recreate textures otherwise some workshop maps won't render
        }
    }

    const auto begin = std::chrono::steady_clock::now();
    m_WaitTime = 0.0;
    Step("submit");
    SubmitVRTextures();
    Step("poses");
    UpdatePosesAndActions();
    UpdateProjection();
    Step("triggers");
    m_Grab.UpdateTriggers(*this);
    Step("tracking");
    UpdateTracking();
    Step("input");

    if (m_Game->m_VguiSurface->IsCursorVisible())
        ProcessMenuInput();
    else
        ProcessInput();
    m_OwnTime = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count() - m_WaitTime;
}

void VR::CreateVRTextures()
{
    int windowWidth, windowHeight;
    m_Game->m_MaterialSystem->GetRenderContext()->GetWindowSize(windowWidth, windowHeight);

    m_Game->m_MaterialSystem->isGameRunning = false;
    m_Game->m_MaterialSystem->BeginRenderTargetAllocation();
    m_Game->m_MaterialSystem->isGameRunning = true;

    m_CreatingTextureID = Texture_LeftEye;
    m_LeftEyeTexture = m_Game->m_MaterialSystem->CreateNamedRenderTargetTextureEx("leftEye0", m_RenderWidth, m_RenderHeight, RT_SIZE_NO_CHANGE, m_Game->m_MaterialSystem->GetBackBufferFormat(), MATERIAL_RT_DEPTH_SHARED, TEXTUREFLAGS_NOMIP);
    
    m_CreatingTextureID = Texture_RightEye;
    m_RightEyeTexture = m_Game->m_MaterialSystem->CreateNamedRenderTargetTextureEx("rightEye0", m_RenderWidth, m_RenderHeight, RT_SIZE_NO_CHANGE, m_Game->m_MaterialSystem->GetBackBufferFormat(), MATERIAL_RT_DEPTH_SHARED, TEXTUREFLAGS_NOMIP);
    
    m_CreatingTextureID = Texture_HUD;
    m_HUDTexture = m_Game->m_MaterialSystem->CreateNamedRenderTargetTextureEx("vrHUD", windowWidth, windowHeight, RT_SIZE_NO_CHANGE, m_Game->m_MaterialSystem->GetBackBufferFormat(), MATERIAL_RT_DEPTH_SHARED, TEXTUREFLAGS_NOMIP);
    
    m_CreatingTextureID = Texture_Blank;
    m_BlankTexture = m_Game->m_MaterialSystem->CreateNamedRenderTargetTextureEx("blankTexture", 512, 512, RT_SIZE_NO_CHANGE, m_Game->m_MaterialSystem->GetBackBufferFormat(), MATERIAL_RT_DEPTH_SHARED, TEXTUREFLAGS_NOMIP);
    
    m_CreatingTextureID = Texture_Scope;
    m_ScopeTexture = m_Game->m_MaterialSystem->CreateNamedRenderTargetTextureEx("vrScope", ScopeTextureSize, ScopeTextureSize, RT_SIZE_NO_CHANGE, m_Game->m_MaterialSystem->GetBackBufferFormat(), MATERIAL_RT_DEPTH_SHARED, TEXTUREFLAGS_NOMIP);

    m_CreatingTextureID = Texture_None;

    m_Game->m_MaterialSystem->EndRenderTargetAllocation();

    m_CreatedVRTextures = true;
}

void VR::SubmitVRTextures()
{
    if (!m_RenderedNewFrame)
    {
        if (!m_BlankTexture)
            CreateVRTextures();

        if (!vr::VROverlay()->IsOverlayVisible(m_MainMenuHandle))
            RepositionOverlays();

        vr::VROverlay()->SetOverlayTexture(m_MainMenuHandle, &m_VKBackBuffer.m_VRTexture);
        vr::VROverlay()->ShowOverlay(m_MainMenuHandle);
        vr::VROverlay()->HideOverlay(m_HUDHandle);

        if (!m_Game->m_EngineClient->IsInGame())
        {
            vr::VRCompositor()->Submit(vr::Eye_Left, &m_VKBlankTexture.m_VRTexture, NULL, vr::Submit_Default);
            vr::VRCompositor()->Submit(vr::Eye_Right, &m_VKBlankTexture.m_VRTexture, NULL, vr::Submit_Default);
        }

        return;
    }
    vr::VROverlay()->HideOverlay(m_MainMenuHandle);

    vr::VROverlay()->SetOverlayTexture(m_HUDHandle, &m_VKHUD.m_VRTexture);

    if (m_Game->m_VguiSurface->IsCursorVisible())
    {
        // We're in the pause menu
        vr::VROverlay()->ShowOverlay(m_HUDHandle);
    }

    vr::VRCompositor()->Submit(vr::Eye_Left, &m_VKLeftEye.m_VRTexture, &(m_TextureBounds)[0], vr::Submit_Default);
    vr::VRCompositor()->Submit(vr::Eye_Right, &m_VKRightEye.m_VRTexture, &(m_TextureBounds)[1], vr::Submit_Default);

    m_RenderedNewFrame = false;
}

void VR::GetPoseData(vr::TrackedDevicePose_t &poseRaw, TrackedDevicePoseData &poseOut)
{
    if (poseRaw.bPoseIsValid) 
    {
        vr::HmdMatrix34_t mat = poseRaw.mDeviceToAbsoluteTracking;
        Vector pos;
        Vector vel;
        QAngle ang;
        QAngle angvel;
        pos.x = -mat.m[2][3];
        pos.y = -mat.m[0][3];
        pos.z = mat.m[1][3];
        ang.x = asin(mat.m[1][2]) * (180.0 / 3.141592654);
        ang.y = atan2f(mat.m[0][2], mat.m[2][2]) * (180.0 / 3.141592654);
        ang.z = atan2f(-mat.m[1][0], mat.m[1][1]) * (180.0 / 3.141592654);
        vel.x = -poseRaw.vVelocity.v[2];
        vel.y = -poseRaw.vVelocity.v[0];
        vel.z = poseRaw.vVelocity.v[1];
        angvel.x = -poseRaw.vAngularVelocity.v[2] * (180.0 / 3.141592654);
        angvel.y = -poseRaw.vAngularVelocity.v[0] * (180.0 / 3.141592654);
        angvel.z = poseRaw.vAngularVelocity.v[1] * (180.0 / 3.141592654);

        poseOut.TrackedDevicePos = pos;
        poseOut.TrackedDeviceVel = vel;
        poseOut.TrackedDeviceAng = ang;
        poseOut.TrackedDeviceAngVel = angvel;
    }
}

void VR::RepositionOverlays()
{
    vr::TrackedDevicePose_t hmdPose = m_Poses[vr::k_unTrackedDeviceIndex_Hmd];
    vr::HmdMatrix34_t hmdMat = hmdPose.mDeviceToAbsoluteTracking;
    Vector hmdPosition = { hmdMat.m[0][3], hmdMat.m[1][3], hmdMat.m[2][3] };
    Vector hmdForward = { -hmdMat.m[0][2], 0, -hmdMat.m[2][2] };

    int windowWidth, windowHeight;
    m_Game->m_MaterialSystem->GetRenderContext()->GetWindowSize(windowWidth, windowHeight);

    vr::HmdMatrix34_t menuTransform = 
    {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 1.0f,
        0.0f, 0.0f, 1.0f, 1.0f
    };

    vr::ETrackingUniverseOrigin trackingOrigin = vr::VRCompositor()->GetTrackingSpace();

    // Reposition main menu overlay
    float renderWidth = m_VKBackBuffer.m_VulkanData.m_nWidth;
    float renderHeight = m_VKBackBuffer.m_VulkanData.m_nHeight;

    float widthRatio = windowWidth / renderWidth;
    float heightRatio = windowHeight / renderHeight;
    menuTransform.m[0][0] *= widthRatio;
    menuTransform.m[1][1] *= heightRatio;

    hmdForward[1] = 0;
    VectorNormalize(hmdForward);

    Vector menuDistance = hmdForward * 3;
    Vector menuNewPos = menuDistance + hmdPosition;

    menuTransform.m[0][3] = menuNewPos.x;
    menuTransform.m[1][3] = menuNewPos.y - 0.25;
    menuTransform.m[2][3] = menuNewPos.z;

    float xScale = menuTransform.m[0][0];
    float hmdRotationDegrees = atan2f(hmdMat.m[0][2], hmdMat.m[2][2]);

    menuTransform.m[0][0] *= cos(hmdRotationDegrees);
    menuTransform.m[0][2] = sin(hmdRotationDegrees);
    menuTransform.m[2][0] = -sin(hmdRotationDegrees) * xScale;
    menuTransform.m[2][2] *= cos(hmdRotationDegrees);

    vr::VROverlay()->SetOverlayTransformAbsolute(m_MainMenuHandle, trackingOrigin, &menuTransform);
    vr::VROverlay()->SetOverlayWidthInMeters(m_MainMenuHandle, 1.5 * (1.0 / heightRatio));

    // Reposition HUD overlay
    vr::HmdMatrix34_t hudTransform =
    {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f
    };

    Vector hudDistance = hmdForward * m_HudDistance;
    Vector hudNewPos = hudDistance + hmdPosition;

    hudTransform.m[0][3] = hudNewPos.x;
    hudTransform.m[1][3] = hudNewPos.y - 0.25;
    hudTransform.m[2][3] = hudNewPos.z;

    hudTransform.m[0][0] *= cos(hmdRotationDegrees);
    hudTransform.m[0][2] = sin(hmdRotationDegrees);
    hudTransform.m[2][0] = -sin(hmdRotationDegrees);
    hudTransform.m[2][2] *= cos(hmdRotationDegrees);

    vr::VROverlay()->SetOverlayTransformAbsolute(m_HUDHandle, trackingOrigin, &hudTransform);
    vr::VROverlay()->SetOverlayWidthInMeters(m_HUDHandle, m_HudSize);
}

void VR::GetPoses() 
{
    vr::TrackedDevicePose_t hmdPose = m_Poses[vr::k_unTrackedDeviceIndex_Hmd];

    int leftHand = VrHands::Hand_Left;
    int rightHand = VrHands::Hand_Right;

    // "Right" is the hand with the weapon from here on
    if (m_Grab.IsManaged() ? m_Grab.GetWeaponHand() == VrHands::Hand_Left : m_LeftHanded)
        std::swap(leftHand, rightHand);

    vr::TrackedDevicePose_t leftControllerPose = m_ControllerPoses[leftHand];
    vr::TrackedDevicePose_t rightControllerPose = m_ControllerPoses[rightHand];

    GetPoseData(hmdPose, m_HmdPose);
    GetPoseData(leftControllerPose, m_LeftControllerPose);
    GetPoseData(rightControllerPose, m_RightControllerPose);
}

void VR::UpdateControllers()
{
    const vr::ETrackedControllerRole roles[2] = { vr::TrackedControllerRole_LeftHand, vr::TrackedControllerRole_RightHand };
    static_assert(VrHands::Hand_Left == 0 && VrHands::Hand_Right == 1, "roles are in this order");

    for (int hand = 0; hand < 2; ++hand)
    {
        const vr::TrackedDeviceIndex_t index = m_System->GetTrackedDeviceIndexForControllerRole(roles[hand]);
        bool isTracked = index < vr::k_unMaxTrackedDeviceCount && m_Poses[index].bPoseIsValid;
        if (isTracked)
        {
            // Hand tracking shows up as another device with the same role
            char type[vr::k_unMaxPropertyStringSize] = {};
            m_System->GetStringTrackedDeviceProperty(index, vr::Prop_ControllerType_String, type, sizeof(type));
            isTracked = !strstr(type, "hand_interaction");
        }

        if (isTracked != m_IsControllerTracked[hand])
            Game::logMsg("[Input] %s controller %s", hand == VrHands::Hand_Left ? "left" : "right", isTracked ? "tracked" : "lost");
        m_IsControllerTracked[hand] = isTracked;
        if (isTracked)
            m_ControllerPoses[hand] = m_Poses[index];
        else
            m_ControllerPoses[hand].vVelocity = {};
    }
}

void VR::FilterStick(int hand, vr::InputAnalogActionData_t &data)
{
    // ALVR only sends changes, and drops them while the controller isn't tracked. A stick that
    // was released during that time would otherwise keep turning or walking until it's touched.
    StickState &stick = m_Sticks[hand];
    const auto now = std::chrono::steady_clock::now();
    if (!m_IsControllerTracked[hand])
    {
        stick.wasLost = true;
        data.x = data.y = 0.0f;
        return;
    }
    if (stick.wasLost)
    {
        stick.wasLost = false;
        stick.isStuck = data.x != 0.0f || data.y != 0.0f;
        stick.x = data.x;
        stick.y = data.y;
        stick.lastChange = now;
    }

    if (stick.isStuck)
    {
        if (std::abs(data.x - stick.x) < 0.03f && std::abs(data.y - stick.y) < 0.03f)
        {
            data.x = data.y = 0.0f;
            return;
        }
        stick.isStuck = false;
    }

    // A thumb is never perfectly still
    if (data.x != stick.x || data.y != stick.y)
    {
        stick.x = data.x;
        stick.y = data.y;
        stick.lastChange = now;
    }
    else if (data.x != 0.0f || data.y != 0.0f)
    {
        // Pushed all the way it really can stay the same, but nobody turns around that long
        const bool isFull = data.x * data.x + data.y * data.y >= 0.95f;
        const auto limit = std::chrono::milliseconds(hand == VrHands::Hand_Right ? (isFull ? 1800 : 500) : isFull ? 1000000 : 800);
        if (now - stick.lastChange > limit)
        {
            stick.isStuck = true;
            Game::logMsg("[Input] %s stick is stuck at %.2f %.2f", hand == VrHands::Hand_Left ? "left" : "right", data.x, data.y);
            data.x = data.y = 0.0f;
            return;
        }
    }

    // The thumb of a hand that takes something from the back. It has to come back to the middle.
    if (hand == VrHands::Hand_Right && m_Grab.IsDrawing(hand))
    {
        stick.mustCenter = true;
        stick.centerUntil = now + std::chrono::milliseconds(700);
    }
    if (stick.mustCenter)
    {
        if (std::hypot(data.x, data.y) < 0.2f || now > stick.centerUntil)
            stick.mustCenter = false;
        data.x = data.y = 0.0f;
    }
}

void VR::UpdatePosesAndActions() 
{
    const auto begin = std::chrono::steady_clock::now();
    vr::VRCompositor()->WaitGetPoses(m_Poses, vr::k_unMaxTrackedDeviceCount, NULL, 0);
    m_WaitTime = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    UpdateControllers();
    m_Input->UpdateActionState(m_ActiveActionSets, sizeof(vr::VRActiveActionSet_t), m_NumActiveActionSets);
    m_Hands.UpdateFingers();
}

void VR::GetViewParameters() 
{
    vr::HmdMatrix34_t eyeToHeadLeft = m_System->GetEyeToHeadTransform(vr::Eye_Left);
    vr::HmdMatrix34_t eyeToHeadRight = m_System->GetEyeToHeadTransform(vr::Eye_Right);
    m_EyeToHeadTransformPosLeft.x = eyeToHeadLeft.m[0][3];
    m_EyeToHeadTransformPosLeft.y = eyeToHeadLeft.m[1][3];
    m_EyeToHeadTransformPosLeft.z = eyeToHeadLeft.m[2][3];

    m_EyeToHeadTransformPosRight.x = eyeToHeadRight.m[0][3];
    m_EyeToHeadTransformPosRight.y = eyeToHeadRight.m[1][3];
    m_EyeToHeadTransformPosRight.z = eyeToHeadRight.m[2][3];
}

bool VR::PressedDigitalAction(vr::VRActionHandle_t &actionHandle, bool checkIfActionChanged)
{
    vr::InputDigitalActionData_t digitalActionData;
    vr::EVRInputError result = m_Input->GetDigitalActionData(actionHandle, &digitalActionData, sizeof(digitalActionData), vr::k_ulInvalidInputValueHandle);
    
    if (result == vr::VRInputError_None)
    {
        if (checkIfActionChanged)
            return digitalActionData.bState && digitalActionData.bChanged;
        else
            return digitalActionData.bState;
    }

    return false;
}

bool VR::GetAnalogActionData(vr::VRActionHandle_t &actionHandle, vr::InputAnalogActionData_t &analogDataOut)
{
    vr::EVRInputError result = m_Input->GetAnalogActionData(actionHandle, &analogDataOut, sizeof(analogDataOut), vr::k_ulInvalidInputValueHandle);

    if (result == vr::VRInputError_None)
        return true;

    return false;
}

void VR::ProcessMenuInput()
{
    vr::VROverlayHandle_t currentOverlay = m_Game->m_EngineClient->IsInGame() ? m_HUDHandle : m_MainMenuHandle;
    
    // Check if left or right hand controller is pointing at the overlay
    const bool isHoveringOverlay = CheckOverlayIntersectionForController(currentOverlay, vr::TrackedControllerRole_LeftHand) ||
                                   CheckOverlayIntersectionForController(currentOverlay, vr::TrackedControllerRole_RightHand);

    // Overlays can't process action inputs if the laser is active, so
    // only activate laser if a controller is pointing at the overlay
    if (isHoveringOverlay)
    {
        vr::VROverlay()->SetOverlayFlag(currentOverlay, vr::VROverlayFlags_MakeOverlaysInteractiveIfVisible, true);

        int windowWidth, windowHeight;
        m_Game->m_MaterialSystem->GetRenderContext()->GetWindowSize(windowWidth, windowHeight);

        vr::VREvent_t vrEvent;
        while (vr::VROverlay()->PollNextOverlayEvent(currentOverlay, &vrEvent, sizeof(vrEvent)))
        {
            switch (vrEvent.eventType)
            {
            case vr::VREvent_MouseMove:
            {
                float laserX = vrEvent.data.mouse.x;
                float laserY = vrEvent.data.mouse.y;

                if (currentOverlay == m_HUDHandle)
                {
                    laserY = -laserY + windowHeight;
                }
                else // main menu (uses render sized texture)
                {
                    laserX = (laserX / m_RenderWidth) * windowWidth;
                    laserY = ((-laserY + m_RenderHeight) / m_RenderHeight) * windowHeight;
                }

                m_Game->m_VguiInput->SetCursorPos(laserX, laserY);
                break;
            }

            case vr::VREvent_MouseButtonDown:
                // Don't allow holding down the mouse down in the pause menu. The resume button can be clicked before
                // the MouseButtonUp event is polled, which causes issues with the overlay.
                if (currentOverlay == m_MainMenuHandle)
                    m_Game->m_VguiInput->InternalMousePressed(ButtonCode_t::MOUSE_LEFT);
                break;

            case vr::VREvent_MouseButtonUp:
                if (currentOverlay == m_HUDHandle)
                    m_Game->m_VguiInput->InternalMousePressed(ButtonCode_t::MOUSE_LEFT);
                m_Game->m_VguiInput->InternalMouseReleased(ButtonCode_t::MOUSE_LEFT);
                break;

            case vr::VREvent_ScrollDiscrete:
                m_Game->m_VguiInput->InternalMouseWheeled((int)vrEvent.data.scroll.ydelta);
                break;
            }
        }
    }
    else
    {
        vr::VROverlay()->SetOverlayFlag(currentOverlay, vr::VROverlayFlags_MakeOverlaysInteractiveIfVisible, false);
        
        if (PressedDigitalAction(m_MenuSelect, true))
        {
            m_Game->m_VguiInput->InternalKeyCodeTyped(ButtonCode_t::KEY_SPACE);
            m_Game->m_VguiInput->InternalKeyCodePressed(ButtonCode_t::KEY_SPACE);
            m_Game->m_VguiInput->InternalKeyCodeReleased(ButtonCode_t::KEY_SPACE);
        }
        if (PressedDigitalAction(m_MenuBack, true) || PressedDigitalAction(m_Pause, true))
        {
            m_Game->m_VguiInput->InternalKeyCodeTyped(ButtonCode_t::KEY_ESCAPE);
            m_Game->m_VguiInput->InternalKeyCodePressed(ButtonCode_t::KEY_ESCAPE);
            m_Game->m_VguiInput->InternalKeyCodeReleased(ButtonCode_t::KEY_ESCAPE);
        }
        if (PressedDigitalAction(m_MenuUp, true))
        {
            m_Game->m_VguiInput->InternalKeyCodeTyped(ButtonCode_t::KEY_UP);
            m_Game->m_VguiInput->InternalKeyCodePressed(ButtonCode_t::KEY_UP);
            m_Game->m_VguiInput->InternalKeyCodeReleased(ButtonCode_t::KEY_UP);
        }
        if (PressedDigitalAction(m_MenuDown, true))
        {
            m_Game->m_VguiInput->InternalKeyCodeTyped(ButtonCode_t::KEY_DOWN);
            m_Game->m_VguiInput->InternalKeyCodePressed(ButtonCode_t::KEY_DOWN);
            m_Game->m_VguiInput->InternalKeyCodeReleased(ButtonCode_t::KEY_DOWN);
        }
        if (PressedDigitalAction(m_MenuLeft, true))
        {
            m_Game->m_VguiInput->InternalKeyCodeTyped(ButtonCode_t::KEY_LEFT);
            m_Game->m_VguiInput->InternalKeyCodePressed(ButtonCode_t::KEY_LEFT);
            m_Game->m_VguiInput->InternalKeyCodeReleased(ButtonCode_t::KEY_LEFT);
        }
        if (PressedDigitalAction(m_MenuRight, true))
        {
            m_Game->m_VguiInput->InternalKeyCodeTyped(ButtonCode_t::KEY_RIGHT);
            m_Game->m_VguiInput->InternalKeyCodePressed(ButtonCode_t::KEY_RIGHT);
            m_Game->m_VguiInput->InternalKeyCodeReleased(ButtonCode_t::KEY_RIGHT);
        }
    }
}

void VR::ProcessInput()
{
    if (!m_IsVREnabled)
        return;

    vr::VROverlay()->SetOverlayFlag(m_HUDHandle, vr::VROverlayFlags_MakeOverlaysInteractiveIfVisible, false);

    typedef std::chrono::duration<float, std::milli> duration;
    auto currentTime = std::chrono::steady_clock::now();
    duration elapsed = currentTime - m_PrevFrameTime;
    float deltaTime = elapsed.count();
    m_PrevFrameTime = currentTime;

    vr::InputAnalogActionData_t analogActionData;

    if (GetAnalogActionData(m_ActionTurn, analogActionData))
    {
        FilterStick(VrHands::Hand_Right, analogActionData);
        if (m_SnapTurning)
        {
            if (!m_PressedTurn && analogActionData.x > 0.5)
            {
                m_RotationOffset -= m_SnapTurnAngle;
                m_PressedTurn = true;
            }
            else if (!m_PressedTurn && analogActionData.x < -0.5)
            {
                m_RotationOffset += m_SnapTurnAngle;
                m_PressedTurn = true;
            }
            else if (analogActionData.x < 0.3 && analogActionData.x > -0.3)
                m_PressedTurn = false;
        }
        // Smooth turning
        else
        {
            float deadzone = 0.2;
            // smoother turning
            float xNormalized = (abs(analogActionData.x) - deadzone) / (1 - deadzone);
            if (analogActionData.x > deadzone)
            {
                m_RotationOffset -= m_TurnSpeed * deltaTime * xNormalized;
            }
            if (analogActionData.x < -deadzone)
            {
                m_RotationOffset += m_TurnSpeed * deltaTime * xNormalized;
            }
        }

        // Wrap from 0 to 360
        m_RotationOffset -= 360 * std::floor(m_RotationOffset / 360);
    }

    // TODO: Instead of ClientCmding, override Usercmd in CreateMove
    if (GetAnalogActionData(m_ActionWalk, analogActionData))		
    {
        FilterStick(VrHands::Hand_Left, analogActionData);
        bool pushingStickX = true;
        bool pushingStickY = true;
        if (analogActionData.y > 0.5)	
        {
            m_Game->ClientCmd_Unrestricted("-back");
            m_Game->ClientCmd_Unrestricted("+forward");
        }
        else if (analogActionData.y < -0.5)		
        {
            m_Game->ClientCmd_Unrestricted("-forward");
            m_Game->ClientCmd_Unrestricted("+back");
        }
        else
        {
            m_Game->ClientCmd_Unrestricted("-back");
            m_Game->ClientCmd_Unrestricted("-forward");
            pushingStickY = false;
        }

        if (analogActionData.x > 0.5)		
        {
            m_Game->ClientCmd_Unrestricted("-moveleft");
            m_Game->ClientCmd_Unrestricted("+moveright");
        }
        else if (analogActionData.x < -0.5)		
        {
            m_Game->ClientCmd_Unrestricted("-moveright");
            m_Game->ClientCmd_Unrestricted("+moveleft");
        }
        else
        {
            m_Game->ClientCmd_Unrestricted("-moveright");
            m_Game->ClientCmd_Unrestricted("-moveleft");
            pushingStickX = false;
        }

        m_PushingThumbstick = pushingStickX || pushingStickY;
    }
    else
    {
        m_Game->ClientCmd_Unrestricted("-forward");
        m_Game->ClientCmd_Unrestricted("-back");
        m_Game->ClientCmd_Unrestricted("-moveleft");
        m_Game->ClientCmd_Unrestricted("-moveright");
    }

    // The game still has an active weapon while it is holstered
    if (m_Grab.IsAttacking() && !m_Grab.IsHandEmpty())
    {
        m_Game->ClientCmd_Unrestricted("+attack");
    }
    else
    {
        m_Game->ClientCmd_Unrestricted("-attack");
    }

    if (PressedDigitalAction(m_ActionJump))
    {
        m_Game->ClientCmd_Unrestricted("+jump");
    }
    else
    {
        m_Game->ClientCmd_Unrestricted("-jump");
    }

    // Medical items use the same button
    const Holster usedItem = m_Grab.GetActiveItem();
    const bool isGivingItem = (usedItem == Holster::Medkit || usedItem == Holster::Pills) && !m_Grab.IsHandEmpty();
    static bool wasUsePressed = false, isUseTaken = false;
    const bool isUsePressed = PressedDigitalAction(m_ActionUse);
    if (isUsePressed && !wasUsePressed)
        isUseTaken = !isGivingItem && m_Reload.ReleaseSlide(*this, *m_Game);
    wasUsePressed = isUsePressed;
    if (isUsePressed && !isUseTaken)
    {
        m_Game->ClientCmd_Unrestricted("+use");
    }
    else
    {
        m_Game->ClientCmd_Unrestricted("-use");
    }

    // By hand if possible: the button only lets the magazine fall out
    static bool wasReloadPressed = false;
    const bool isReloadPressed = PressedDigitalAction(m_ActionReload);
    const bool isEjected = isReloadPressed && !wasReloadPressed && m_Reload.Eject(*this, *m_Game);
    wasReloadPressed = isReloadPressed;
    if (isReloadPressed && !isEjected && !m_Reload.IsBlocking() && !m_Grab.IsHandEmpty())
    {
        m_Game->ClientCmd_Unrestricted("+reload");
    }
    else
    {
        m_Game->ClientCmd_Unrestricted("-reload");
    }

    // Shoving is done by swinging a hand. With medical items the same command gives or applies
    // them to a teammate, which has to be held, so the use button does that.
    const Holster activeItem = m_Grab.GetActiveItem();
    const bool isMedical = (activeItem == Holster::Medkit || activeItem == Holster::Pills) && !m_Grab.IsHandEmpty();
    if (m_Grab.IsShoving() || (isMedical && PressedDigitalAction(m_ActionUse)))
    {
        m_Game->ClientCmd_Unrestricted("+attack2");
    }
    else
    {
        m_Game->ClientCmd_Unrestricted("-attack2");
    }

    // Items are only switched by hand (holsters / ground), never with the thumbstick.
    // The freed directions are reused: stick up (PrevItem) shows the scoreboard,
    // holding stick down (NextItem) recenters the camera height.
    const bool scoreboardPressed = PressedDigitalAction(m_Scoreboard) || PressedDigitalAction(m_ActionPrevItem);

    constexpr float resetHoldMs = 600.0f;
    static float resetHeldMs = 0.0f;
    bool resetHoldCompleted = false;
    if (PressedDigitalAction(m_ActionNextItem))
    {
        const bool wasCompleted = resetHeldMs >= resetHoldMs;
        resetHeldMs += deltaTime;
        resetHoldCompleted = !wasCompleted && resetHeldMs >= resetHoldMs;
    }
    else
    {
        resetHeldMs = 0.0f;
    }

    if (PressedDigitalAction(m_ActionResetPosition, true) || resetHoldCompleted)
    {
        ResetPosition();
    }

    // Clicking the thumbstick is hard to hold while walking, so it toggles
    if (PressedDigitalAction(m_ActionCrouch, true))
        m_IsCrouchToggled = !m_IsCrouchToggled;

    if (m_IsCrouchToggled || m_IsCrouching)
    {
        m_Game->ClientCmd_Unrestricted("+duck");
    }
    else
    {
        m_Game->ClientCmd_Unrestricted("-duck");
    }

    if (PressedDigitalAction(m_ActionFlashlight, true))
    {
        m_Game->ClientCmd_Unrestricted("impulse 100");
    }

    if (PressedDigitalAction(m_Spray, true))
    {
        m_Game->ClientCmd_Unrestricted("impulse 201");
    }
    
    bool isControllerVertical = m_RightControllerAngAbs.x > 60 || m_RightControllerAngAbs.x < -45;
    // With a watch it only comes when asked for
    m_IsHudWanted = PressedDigitalAction(m_ShowHUD) || scoreboardPressed || (isControllerVertical && !HasWatch()) || m_HudAlwaysVisible;
    if (m_IsHudWanted && m_RenderedHud)
    {
        if (!vr::VROverlay()->IsOverlayVisible(m_HUDHandle) || m_HudAlwaysVisible)
            RepositionOverlays();

        if (scoreboardPressed)
            m_Game->ClientCmd_Unrestricted("+showscores");
        else
            m_Game->ClientCmd_Unrestricted("-showscores");

        vr::VROverlay()->ShowOverlay(m_HUDHandle);
    }
    else
    {
        vr::VROverlay()->HideOverlay(m_HUDHandle);
    }
    m_RenderedHud = false;

    if (PressedDigitalAction(m_Pause, true))
    {
        m_Game->ClientCmd_Unrestricted("gameui_activate");
        RepositionOverlays();
    }
}

VMatrix VR::VMatrixFromHmdMatrix(const vr::HmdMatrix34_t &hmdMat)
{
    // VMatrix has a different implicit coordinate system than HmdMatrix34_t, but this function does not convert between them
    VMatrix vMat(
        hmdMat.m[0][0], hmdMat.m[1][0], hmdMat.m[2][0], 0.0f,
        hmdMat.m[0][1], hmdMat.m[1][1], hmdMat.m[2][1], 0.0f,
        hmdMat.m[0][2], hmdMat.m[1][2], hmdMat.m[2][2], 0.0f,
        hmdMat.m[0][3], hmdMat.m[1][3], hmdMat.m[2][3], 1.0f
    );

    return vMat;
}

vr::HmdMatrix34_t VR::VMatrixToHmdMatrix(const VMatrix &vMat)
{
    vr::HmdMatrix34_t hmdMat = {0};

    hmdMat.m[0][0] = vMat.m[0][0];
    hmdMat.m[1][0] = vMat.m[0][1];
    hmdMat.m[2][0] = vMat.m[0][2];

    hmdMat.m[0][1] = vMat.m[1][0];
    hmdMat.m[1][1] = vMat.m[1][1];
    hmdMat.m[2][1] = vMat.m[1][2];

    hmdMat.m[0][2] = vMat.m[2][0];
    hmdMat.m[1][2] = vMat.m[2][1];
    hmdMat.m[2][2] = vMat.m[2][2];

    hmdMat.m[0][3] = vMat.m[3][0];
    hmdMat.m[1][3] = vMat.m[3][1];
    hmdMat.m[2][3] = vMat.m[3][2];

    return hmdMat;
}

vr::HmdMatrix34_t VR::GetControllerTipMatrix(vr::ETrackedControllerRole controllerRole)
{
    vr::VRInputValueHandle_t inputValue = vr::k_ulInvalidInputValueHandle;

    if (controllerRole == vr::TrackedControllerRole_RightHand)
    {
        m_Input->GetInputSourceHandle("/user/hand/right", &inputValue);
    }
    else if (controllerRole == vr::TrackedControllerRole_LeftHand)
    {
        m_Input->GetInputSourceHandle("/user/hand/left", &inputValue);
    }

    if (inputValue != vr::k_ulInvalidInputValueHandle)
    {
        char buffer[vr::k_unMaxPropertyStringSize];

        m_System->GetStringTrackedDeviceProperty(vr::VRSystem()->GetTrackedDeviceIndexForControllerRole(controllerRole), vr::Prop_RenderModelName_String, 
                                                 buffer, vr::k_unMaxPropertyStringSize);

        vr::RenderModel_ControllerMode_State_t controllerState = {0};
        vr::RenderModel_ComponentState_t componentState = {0};

        if (vr::VRRenderModels()->GetComponentStateForDevicePath(buffer, vr::k_pch_Controller_Component_Tip, inputValue, &controllerState, &componentState))
        {
            return componentState.mTrackingToComponentLocal;
        }
    }

    // Not a hand controller role or tip lookup failed, return identity
    const vr::HmdMatrix34_t identity = 
    {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f
    };

    return identity;
}

bool VR::CheckOverlayIntersectionForController(vr::VROverlayHandle_t overlayHandle, vr::ETrackedControllerRole controllerRole)
{
    vr::TrackedDeviceIndex_t deviceIndex = m_System->GetTrackedDeviceIndexForControllerRole(controllerRole);

    if (deviceIndex == vr::k_unTrackedDeviceIndexInvalid)
        return false;

    vr::TrackedDevicePose_t &controllerPose = m_Poses[deviceIndex];

    if (!controllerPose.bPoseIsValid)
        return false;

    VMatrix controllerVMatrix = VMatrixFromHmdMatrix(controllerPose.mDeviceToAbsoluteTracking);
    VMatrix tipVMatrix        = VMatrixFromHmdMatrix(GetControllerTipMatrix(controllerRole));
    tipVMatrix.MatrixMul(controllerVMatrix, controllerVMatrix);

    vr::VROverlayIntersectionParams_t  params  = {0};
    vr::VROverlayIntersectionResults_t results = {0};

    params.eOrigin    = vr::VRCompositor()->GetTrackingSpace();
    params.vSource    = { controllerVMatrix.m[3][0],  controllerVMatrix.m[3][1],  controllerVMatrix.m[3][2]};
    params.vDirection = {-controllerVMatrix.m[2][0], -controllerVMatrix.m[2][1], -controllerVMatrix.m[2][2]};

    return m_Overlay->ComputeOverlayIntersection(overlayHandle, &params, &results);
}

QAngle VR::GetRightControllerAbsAngle()
{
    return m_RightControllerAngAbs;
}

Vector VR::GetShotOrigin()
{
    float origin[3];
    const int hand = m_Grab.GetWeaponHand();
    if (m_Grab.IsManaged() && m_Sights.GetShotOrigin(hand, GetHeldTransform(hand), origin))
        return Vector(origin[0], origin[1], origin[2]);
    return m_RightControllerPosAbs;
}

Vector VR::GetRightControllerAbsPos()
{
    return m_RightControllerPosAbs;
}

Vector VR::GetRecommendedViewmodelAbsPos()
{
    Vector viewmodelPos = GetRightControllerAbsPos();
    viewmodelPos -= m_ViewmodelForward * m_ViewmodelPosOffset.x;
    viewmodelPos -= m_ViewmodelRight * m_ViewmodelPosOffset.y;
    viewmodelPos -= m_ViewmodelUp * m_ViewmodelPosOffset.z;

    return viewmodelPos;
}

QAngle VR::GetRecommendedViewmodelAbsAngle()
{
    QAngle result{};

    QAngle::VectorAngles(m_ViewmodelForward, m_ViewmodelUp, result);

    return result;
}

namespace
{
    // Converts a rotation from tracking space to the game world
    void ToWorldRotation(const HandMatrix &trackingToWorld, float rotation[3][3])
    {
        const auto &m = trackingToWorld.m;
        const float scale = m[0][0] * m[0][0] + m[1][0] * m[1][0] + m[2][0] * m[2][0];
        float result[3][3] = {};
        for (int row = 0; row < 3; ++row)
            for (int column = 0; column < 3; ++column)
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j)
                        result[row][column] += m[row][i] * rotation[i][j] * m[column][j] / scale;
        memcpy(rotation, result, sizeof(result));
    }
}

namespace
{
    // The entity handle, or the address if that doesn't work. Unlike an address, a handle isn't
    // used again for the next entity.
    void *WeaponIdentity(Game &game, void *weapon)
    {
        if (!weapon)
            return nullptr;
        typedef const int *(__thiscall *tGetRefEHandle)(void *thisptr);
        const int *handle = (*reinterpret_cast<tGetRefEHandle **>(weapon))[2](weapon);
        const bool isValid = handle && game.m_ClientEntityList->GetClientUnknownFromHandle(*handle) == weapon;

        static bool wasLogged = false;
        if (!wasLogged)
        {
            wasLogged = true;
            Game::logMsg("[Grab] entity handles %s", isValid ? "available" : "not available");
        }
        return isValid ? reinterpret_cast<void *>(static_cast<uintptr_t>(*handle)) : weapon;
    }
}

// Tilts a gun that is being reloaded, around the grip
static HandMatrix TiltForReload(const HandMatrix &world, bool isLeftHand, float progress)
{
    const float in = std::min(std::max(progress / 0.12f, 0.0f), 1.0f);
    const float out = std::min(std::max((1.0f - progress) / 0.15f, 0.0f), 1.0f);
    const float amount = std::min(in, out);
    const float blend = amount * amount * (3.0f - 2.0f * amount);

    // Muzzle up, and the magazine well turned to the middle. In the controller's raw pose the
    // barrel points to (0, -h, -h).
    const float pitch = 0.50f * blend;
    const float roll = (isLeftHand ? -0.45f : 0.45f) * blend;
    const float cp = cosf(pitch), sp = sinf(pitch), cr = cosf(roll), sr = sinf(roll);
    constexpr float h = 0.70710678f;
    const float pitchMatrix[3][3] = { { 1.0f, 0.0f, 0.0f }, { 0.0f, cp, -sp }, { 0.0f, sp, cp } };
    const float axis[3] = { 0.0f, -h, -h };
    float rollMatrix[3][3];
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
        {
            const int other = 3 - row - column;
            const float cross = row == column ? 0.0f : ((column - row + 3) % 3 == 1 ? -axis[other] : axis[other]);
            rollMatrix[row][column] = axis[row] * axis[column] * (1.0f - cr) + (row == column ? cr : 0.0f) + cross * sr;
        }
    }

    const float grip[3] = { isLeftHand ? -GloveGrip[0] : GloveGrip[0], GloveGrip[1], GloveGrip[2] };
    HandMatrix result = world;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
        {
            result.m[row][column] = 0.0f;
            for (int i = 0; i < 3; ++i)
            {
                for (int j = 0; j < 3; ++j)
                    result.m[row][column] += world.m[row][i] * pitchMatrix[i][j] * rollMatrix[j][column];
            }
        }
        for (int column = 0; column < 3; ++column)
            result.m[row][3] += (world.m[row][column] - result.m[row][column]) * grip[column];
    }
    return result;
}

HandMatrix VR::GetHeldTransform(int hand) const
{
    return m_Feel.Apply(hand, GetSteadyTransform(hand));
}

HandMatrix VR::GetSteadyTransform(int hand) const
{
    const HandMatrix &tracked = m_Hands.GetTransform(static_cast<VrHands::Hand>(hand));
    const float reload = m_Grab.GetHand(hand).reloadProgress;
    const HandMatrix world = reload >= 0.0f ? TiltForReload(tracked, hand == VrHands::Hand_Left, reload) : tracked;
    float support[3][3];
    if (!m_Grab.GetSupportRotation(hand, support))
        return world;
    ToWorldRotation(m_TrackingToWorld, support);

    // The grip stays where it is
    const float grip[3] = { hand == VrHands::Hand_Left ? -GloveGrip[0] : GloveGrip[0], GloveGrip[1], GloveGrip[2] };
    HandMatrix result;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            result.m[row][column] = support[row][0] * world.m[0][column] + support[row][1] * world.m[1][column] + support[row][2] * world.m[2][column];
        result.m[row][3] = world.m[row][3];
        for (int column = 0; column < 3; ++column)
            result.m[row][3] += (world.m[row][column] - result.m[row][column]) * grip[column];
    }
    return result;
}

void VR::UpdateTracking()
{
    GetPoses();

    int playerIndex = m_Game->m_EngineClient->GetLocalPlayer();
    C_BasePlayer *localPlayer = (C_BasePlayer *)m_Game->GetClientEntity(playerIndex);
    if (!localPlayer)
    {
        m_Grab.Reset();
        m_Fit.Reset();
        m_Reload.Reset();
        m_Feel.Reset();
        m_Touch.Reset();
        m_Life.Reset();
        m_Fun.Reset();
        m_Radio.Reset();
        m_Climb.Reset();
        m_Action.Reset(m_Game);
        m_Player.Reset();
        m_Sights.Reset();
        return;
    }

    m_Game->m_IsMeleeWeaponActive = localPlayer->IsMeleeWeaponActive();

    // HMD tracking
    QAngle hmdAngLocal = m_HmdPose.TrackedDeviceAng;	
    Vector hmdPosLocal = m_HmdPose.TrackedDevicePos;	

    Vector deltaPosition = hmdPosLocal - m_HmdPosLocalPrev;
    Vector hmdPosCorrected = m_HmdPosCorrectedPrev + deltaPosition;

    VectorPivotXY(hmdPosCorrected, m_HmdPosCorrectedPrev, m_RotationOffset);

    m_HmdPosCorrectedPrev = hmdPosCorrected;
    m_HmdPosLocalPrev = hmdPosLocal;

    hmdAngLocal.y += m_RotationOffset;
    // Wrap angle from -180 to 180
    hmdAngLocal.y -= 360 * std::floor((hmdAngLocal.y + 180) / 360);

    QAngle::AngleVectors(hmdAngLocal, &m_HmdForward, &m_HmdRight, &m_HmdUp);				

    m_HmdPosLocalInWorld = hmdPosCorrected * m_VRScale;

    // Roomscale setup
    Vector cameraMovingDirection = m_SetupOrigin - m_SetupOriginPrev;
    Vector cameraToPlayer = m_HmdPosAbsPrev - m_SetupOriginPrev;
    cameraMovingDirection.z = 0;
    cameraToPlayer.z = 0;
    float cameraFollowing = DotProduct(cameraMovingDirection, cameraToPlayer);
    float cameraDistance = VectorLength(cameraToPlayer);

    if (localPlayer->m_hGroundEntity != -1 && localPlayer->m_vecVelocity.IsZero())
        m_RoomscaleActive = true;

    // On a ladder the camera goes with the player
    float unused[2];
    float unusedVelocity[3];
    if (m_Climb.IsHolding() || m_Climb.GetWalk(unused) || m_Climb.GetLedgeVelocity(unusedVelocity))
        m_RoomscaleActive = false;

    // TODO: Get roomscale to work while using thumbstick
    if ((cameraFollowing < 0 && cameraDistance > 1) || (m_PushingThumbstick))
        m_RoomscaleActive = false;

    if (!m_RoomscaleActive)
        m_CameraAnchor += m_SetupOrigin - m_SetupOriginPrev;
    
    UpdateCrouch(localPlayer);
    m_CameraAnchor.z = m_SetupOrigin.z + m_HeightOffset + m_CrouchOffset;

    m_HmdPosAbs = m_CameraAnchor - Vector(0, 0, 64) + m_HmdPosLocalInWorld;

    // Check if camera is clipping inside wall
    CGameTrace trace;
    Ray_t ray;
    CTraceFilterSkipNPCsAndPlayers tracefilter((IHandleEntity*)localPlayer, 0);

    Vector extendedHmdPos = m_HmdPosAbs - m_SetupOrigin;
    VectorNormalize(extendedHmdPos);
    extendedHmdPos = m_HmdPosAbs + (extendedHmdPos * 10);
    ray.Init(m_SetupOrigin, extendedHmdPos);

    m_Game->m_EngineTrace->TraceRay(ray, STANDARD_TRACE_MASK, &tracefilter, &trace);
    if (trace.fraction < 1 && trace.fraction > 0)
    {
        Vector distanceInsideWall = trace.endpos - extendedHmdPos;
        m_CameraAnchor += distanceInsideWall;
        m_HmdPosAbs = m_CameraAnchor - Vector(0, 0, 64) + m_HmdPosLocalInWorld;
    }

    // Reset camera if it somehow gets too far
    m_SetupOriginToHMD = m_HmdPosAbs - m_SetupOrigin;
    if (VectorLength(m_SetupOriginToHMD) > 150)
        ResetPosition();

    m_HmdAngAbs = hmdAngLocal;

    m_HmdPosAbsPrev = m_HmdPosAbs;
    m_SetupOriginPrev = m_SetupOrigin;

    GetViewParameters();
    m_Ipd = m_EyeToHeadTransformPosRight.x * 2;
    m_EyeZ = m_EyeToHeadTransformPosRight.z;

    UpdateHands();
    m_Feel.Update(*this);
    m_Solid.Update(*this, *m_Game, localPlayer);

    // DT_TerrorPlayer::m_isInMissionStartArea
    constexpr uintptr_t isInMissionStartArea = 0x1EA8;
    m_Sights.Update(*this, *m_Game, localPlayer, *reinterpret_cast<const bool *>(reinterpret_cast<uintptr_t>(localPlayer) + isInMissionStartArea));

    m_Action.UpdateTargets(*m_Game, playerIndex);
    C_WeaponCSBase *activeWeapon = (C_WeaponCSBase *)localPlayer->GetActiveWeapon();
    void *items[VrGrab::NumItems];
    for (int slot = 0; slot < VrGrab::NumItems; ++slot)
        items[slot] = WeaponIdentity(*m_Game, localPlayer->Weapon_GetSlot(slot));
    m_Grab.Update(*this, *m_Game, WeaponIdentity(*m_Game, activeWeapon), activeWeapon ? activeWeapon->GetWeaponID() : C_WeaponCSBase::NONE, items);

    Step("action");
    m_Action.Update(*this, *m_Game);
    Step("climb");

    const float feet[3] = { m_SetupOrigin.x, m_SetupOrigin.y, m_SetupOrigin.z - m_ViewHeight };
    m_Climb.Update(*this, *m_Game, localPlayer, feet);

    VrReload::Ammo ammo;
    if (activeWeapon)
    {
        // DT_BaseCombatWeapon and DT_BasePlayer
        constexpr uintptr_t clipOffset = 0x984;
        constexpr uintptr_t ammoTypeOffset = 0x97C;
        constexpr uintptr_t ammoOffset = 0xF24;
        const uintptr_t weapon = reinterpret_cast<uintptr_t>(activeWeapon);
        const int type = *reinterpret_cast<const int *>(weapon + ammoTypeOffset);
        ammo.clip = *reinterpret_cast<const int *>(weapon + clipOffset);
        ammo.type = type;
        memcpy(ammo.amounts, reinterpret_cast<const void *>(reinterpret_cast<uintptr_t>(localPlayer) + ammoOffset), sizeof(ammo.amounts));
        ammo.weaponID = activeWeapon->GetWeaponID();
    }
    Step("reload");
    m_Reload.Update(*this, *m_Game, ammo, m_Player.GetFloor(m_SetupOrigin.z - m_ViewHeight));
    Step("touch");
    m_Touch.Update(*this, *m_Game, localPlayer);
    Step("life");
    {
        constexpr uintptr_t healthOffset = 0xEC;
        const int health = *reinterpret_cast<const int *>(reinterpret_cast<uintptr_t>(localPlayer) + healthOffset);
        m_Life.Update(*this, *m_Game, localPlayer, activeWeapon ? static_cast<int>(activeWeapon->GetWeaponID()) : 0, health, m_SetupOrigin.z - m_ViewHeight);
        for (int i = 0; i < 2; ++i)
            m_Hands.SetBlood(static_cast<VrHands::Hand>(i), m_Life.GetBlood(i), m_Life.GetDryness(i));
    }
    Step("fun");
    m_Fun.Update(*this, *m_Game, localPlayer);
    Step("radio");
    m_Radio.Update(*this, *m_Game);
    Step("watch");
    UpdateWatch(localPlayer);
    m_Feel.ShowHeat(*this);

    // Hand tracking
    Vector leftControllerPosLocal = m_LeftControllerPose.TrackedDevicePos;											
    QAngle leftControllerAngLocal = m_LeftControllerPose.TrackedDeviceAng;

    Vector rightControllerPosLocal = m_RightControllerPose.TrackedDevicePos;
    QAngle rightControllerAngLocal = m_RightControllerPose.TrackedDeviceAng;

    Vector hmdToController = rightControllerPosLocal - hmdPosLocal;
    Vector rightControllerPosCorrected = hmdPosCorrected + hmdToController;

    // When using stick turning, pivot the controllers around the HMD
    VectorPivotXY(rightControllerPosCorrected, hmdPosCorrected, m_RotationOffset);

    Vector rightControllerPosLocalInWorld = rightControllerPosCorrected * m_VRScale;

    m_RightControllerPosAbs = m_CameraAnchor - Vector(0, 0, 64) + rightControllerPosLocalInWorld;

    rightControllerAngLocal.y += m_RotationOffset;
    // Wrap angle from -180 to 180
    rightControllerAngLocal.y -= 360 * std::floor((rightControllerAngLocal.y + 180) / 360);

    QAngle::AngleVectors(leftControllerAngLocal, &m_LeftControllerForward, &m_LeftControllerRight, &m_LeftControllerUp);			
    QAngle::AngleVectors(rightControllerAngLocal, &m_RightControllerForward, &m_RightControllerRight, &m_RightControllerUp);	

    // Adjust controller angle 45 degrees downward
    m_LeftControllerForward = VectorRotate(m_LeftControllerForward, m_LeftControllerRight, -45.0);
    m_LeftControllerUp = VectorRotate(m_LeftControllerUp, m_LeftControllerRight, -45.0);

    m_RightControllerForward = VectorRotate(m_RightControllerForward, m_RightControllerRight, -45.0);
    m_RightControllerUp = VectorRotate(m_RightControllerUp, m_RightControllerRight, -45.0);

    // The other hand helps aiming
    float support[3][3];
    if (m_Grab.GetSupportRotation(m_Grab.GetWeaponHand(), support))
    {
        ToWorldRotation(m_TrackingToWorld, support);
        for (Vector *axis : { &m_RightControllerForward, &m_RightControllerRight, &m_RightControllerUp })
        {
            const Vector v = *axis;
            axis->x = support[0][0] * v.x + support[0][1] * v.y + support[0][2] * v.z;
            axis->y = support[1][0] * v.x + support[1][1] * v.y + support[1][2] * v.z;
            axis->z = support[2][0] * v.x + support[2][1] * v.y + support[2][2] * v.z;
        }
    }

    // The recoil and weight of the gun. The viewmodel goes with it.
    float feel[3][3];
    if (m_Feel.GetRotation(m_Grab.GetWeaponHand(), GetSteadyTransform(m_Grab.GetWeaponHand()), feel))
    {
        for (Vector *axis : { &m_RightControllerForward, &m_RightControllerRight, &m_RightControllerUp })
        {
            const Vector v = *axis;
            axis->x = feel[0][0] * v.x + feel[0][1] * v.y + feel[0][2] * v.z;
            axis->y = feel[1][0] * v.x + feel[1][1] * v.y + feel[1][2] * v.z;
            axis->z = feel[2][0] * v.x + feel[2][1] * v.y + feel[2][2] * v.z;
        }
    }

    // controller angles
    QAngle::VectorAngles(m_LeftControllerForward, m_LeftControllerUp, m_LeftControllerAngAbs);
    QAngle::VectorAngles(m_RightControllerForward, m_RightControllerUp, m_RightControllerAngAbs);
    
    PositionAngle viewmodelOffset = localPlayer->GetViewmodelOffset();

    m_ViewmodelPosOffset = viewmodelOffset.position;
    m_ViewmodelAngOffset = viewmodelOffset.angle;

    m_ViewmodelForward = m_RightControllerForward;
    m_ViewmodelUp = m_RightControllerUp;
    m_ViewmodelRight = m_RightControllerRight;

    // Viewmodel yaw offset
    m_ViewmodelForward = VectorRotate(m_ViewmodelForward, m_ViewmodelUp, m_ViewmodelAngOffset.y);
    m_ViewmodelRight = VectorRotate(m_ViewmodelRight, m_ViewmodelUp, m_ViewmodelAngOffset.y);

    // Viewmodel pitch offset
    m_ViewmodelForward = VectorRotate(m_ViewmodelForward, m_ViewmodelRight, m_ViewmodelAngOffset.x);
    m_ViewmodelUp = VectorRotate(m_ViewmodelUp, m_ViewmodelRight, m_ViewmodelAngOffset.x);

    // Viewmodel roll offset
    m_ViewmodelRight = VectorRotate(m_ViewmodelRight, m_ViewmodelForward, m_ViewmodelAngOffset.z);
    m_ViewmodelUp = VectorRotate(m_ViewmodelUp, m_ViewmodelForward, m_ViewmodelAngOffset.z);

}

// Places the hands where the physical controllers are. Both follow their own controller,
// independent of the weapon and of the left handed mode.
void VR::UpdateHands()
{
    const vr::TrackedDevicePose_t &hmdPose = m_Poses[vr::k_unTrackedDeviceIndex_Hmd];

    // Tracking space (x right, y up, -z forward) to game world (x forward, -y right, z up)
    const float yaw = m_RotationOffset * 3.14159265f / 180.0f;
    const float c = cosf(yaw) * m_VRScale;
    const float s = sinf(yaw) * m_VRScale;
    HandMatrix trackingToWorld =
    { {
        { s, 0.0f, -c, 0.0f },
        { -c, 0.0f, -s, 0.0f },
        { 0.0f, m_VRScale, 0.0f, 0.0f }
    } };

    const float hmdPosWorld[3] = { m_HmdPosAbs.x, m_HmdPosAbs.y, m_HmdPosAbs.z };
    for (int row = 0; row < 3; ++row)
    {
        trackingToWorld.m[row][3] = hmdPosWorld[row];
        for (int column = 0; column < 3; ++column)
            trackingToWorld.m[row][3] -= trackingToWorld.m[row][column] * hmdPose.mDeviceToAbsoluteTracking.m[column][3];
    }
    m_TrackingToWorld = trackingToWorld;

    for (int i = 0; i < VrHands::Hand_Count; ++i)
    {
        const VrHands::Hand hand = static_cast<VrHands::Hand>(i);
        if (!hmdPose.bPoseIsValid || !m_ControllerPoses[i].bPoseIsValid)
        {
            m_Hands.Hide(hand);
            continue;
        }

        HandMatrix controllerPose;
        memcpy(&controllerPose, &m_ControllerPoses[i].mDeviceToAbsoluteTracking, sizeof(controllerPose));
        m_Hands.SetTransform(hand, HandMatrixMultiply(trackingToWorld, controllerPose));

        // The shoulder, and where the elbow would hang: down, a little outwards and back
        const float side = hand == VrHands::Hand_Left ? -1.0f : 1.0f;
        const float shoulderLocal[3] = { 0.175f * side, -0.18f, 0.06f };
        const float elbowLocal[3] = { shoulderLocal[0] + 0.35f * side, shoulderLocal[1] - 1.0f, shoulderLocal[2] + 0.25f };
        float shoulderTracking[3], elbowTracking[3], shoulder[3], elbow[3];
        m_Grab.GetBody().FromLocal(shoulderLocal, shoulderTracking);
        m_Grab.GetBody().FromLocal(elbowLocal, elbowTracking);
        for (int row = 0; row < 3; ++row)
        {
            shoulder[row] = trackingToWorld.m[row][3];
            elbow[row] = 0.0f;
            for (int column = 0; column < 3; ++column)
            {
                shoulder[row] += trackingToWorld.m[row][column] * shoulderTracking[column];
                elbow[row] += trackingToWorld.m[row][column] * (elbowTracking[column] - shoulderTracking[column]) / m_VRScale;
            }
        }
        m_Hands.SetShoulder(hand, shoulder, elbow);
    }
}

void VR::BeginHandsEye(const CViewSetup &view, bool rightEye)
{
    m_HandsView = m_IsVREnabled && m_HandsEnabled ? &view : nullptr;
    m_HandsRightEye = rightEye;
    if (m_HandsView && AreHandsVisible())
        m_Player.BeginEye();
}

// Draws the hands into the current eye, at most once per BeginHandsEye.
bool VR::UpdateScope()
{
    int weaponID = C_WeaponCSBase::NONE;
    C_BasePlayer *localPlayer = (C_BasePlayer *)m_Game->GetClientEntity(m_Game->m_EngineClient->GetLocalPlayer());
    C_WeaponCSBase *weapon = localPlayer ? (C_WeaponCSBase *)localPlayer->GetActiveWeapon() : nullptr;
    if (weapon && m_IsVREnabled && AreHandsVisible() && !m_Grab.IsHandEmpty())
        weaponID = weapon->GetWeaponID();

    const Vector left = GetViewOriginLeft();
    const Vector right = GetViewOriginRight();
    const float eyes[2][3] = { { left.x, left.y, left.z }, { right.x, right.y, right.z } };
    m_ScopeOrigin = GetShotOrigin();
    m_ScopeAngles = GetRightControllerAbsAngle();
    m_MountedScopeHand = -1;

    // The mounted scope that is closest to an eye
    HandMatrix scopeFrame;
    VrScope::Eyepiece eyepiece = {};
    float zoom = m_ScopeZoom;
    float nearest = 1000000.0f;
    for (int i = 0; i < VrHands::Hand_Count && m_IsVREnabled && AreHandsVisible() && m_Grab.IsManaged(); ++i)
    {
        HandMatrix frame;
        VrScope::Eyepiece candidate = {};
        float candidateZoom;
        if (!m_Sights.GetMagnifier(i, frame, candidate, candidateZoom))
            continue;
        const float dx = frame.m[0][3] - eyes[0][0], dy = frame.m[1][3] - eyes[0][1], dz = frame.m[2][3] - eyes[0][2];
        const float distance = dx * dx + dy * dy + dz * dz;
        if (distance >= nearest)
            continue;
        nearest = distance;
        m_MountedScopeHand = i;
        scopeFrame = frame;
        eyepiece = candidate;
        zoom = candidateZoom;
    }
    if (m_MountedScopeHand >= 0)
    {
        const HandMatrix held = GetHeldTransform(m_MountedScopeHand);
        float origin[3];
        if (m_Sights.GetShotOrigin(m_MountedScopeHand, held, origin))
            m_ScopeOrigin = Vector(origin[0], origin[1], origin[2]);
        // Barrel and thumb side of the controller, see UpdateTracking
        const float length = m_VRScale * 1.41421f;
        const Vector forward((-held.m[0][1] - held.m[0][2]) / length, (-held.m[1][1] - held.m[1][2]) / length, (-held.m[2][1] - held.m[2][2]) / length);
        const Vector up((held.m[0][1] - held.m[0][2]) / length, (held.m[1][1] - held.m[1][2]) / length, (held.m[2][1] - held.m[2][2]) / length);
        QAngle::VectorAngles(forward, up, m_ScopeAngles);
    }

    const bool isMounted = m_MountedScopeHand >= 0;
    m_Scope.Update(weaponID, isMounted ? &eyepiece : nullptr, isMounted ? &scopeFrame : GetDrawnWeaponBone(), eyes, m_VRScale, zoom);
    return m_Scope.IsActive() && m_ScopeTexture && m_D9ScopeTexture;
}

// Of the active weapon, see VrFit::HoldStill
const HandMatrix *VR::GetDrawnWeaponBone()
{
    const HandMatrix *bone = m_Fit.GetWeaponBone();
    const VrFit::Model *model = m_Fit.GetCurrentModel();
    const int hand = m_Grab.GetWeaponHand();
    if (!bone || !m_Grab.IsManaged() || !m_Reload.IsManual(hand) || !m_Grab.IsActive(hand) || model->isPair)
        return bone;
    static std::vector<HandMatrix> bones;
    if (m_Reload.IsPistol(hand) && m_Fit.Pose(*model, true, GetHeldTransform(hand), hand == VrHands::Hand_Left, true, VrFit::Part::All, bones))
        return &bones[model->weaponBones[0]];
    bones = model->bones;
    return m_Fit.HoldStill(*model, GetHeldTransform(hand), hand == VrHands::Hand_Left, VrFit::Part::All, bones) ? &bones[model->weaponBones[0]] : bone;
}

void VR::UpdateGloves()
{
    // Hands that hold a weapon stay on it, wherever the controllers slip to
    for (int i = 0; i < VrHands::Hand_Count; ++i)
    {
        const VrGrab::HandState &hand = m_Grab.GetHand(i);
        const VrGrab::HandState &other = m_Grab.GetHand(1 - i);
        if (hand.GetSlot() == Holster::None)
        {
            // An empty hand stays on the ladder, and out of the walls
            if (!hand.isSupporting)
            {
                HandMatrix glove = GetHeldTransform(i);
                if (m_Climb.IsHolding(i))
                {
                    const float *hold = m_Climb.GetHold(i);
                    for (int row = 0; row < 3; ++row)
                    {
                        const float *m = m_TrackingToWorld.m[row];
                        const float palm = m[0] * hand.palm[0] + m[1] * hand.palm[1] + m[2] * hand.palm[2] + m[3];
                        glove.m[row][3] = m_Hands.GetTransform(static_cast<VrHands::Hand>(i)).m[row][3] + std::clamp(hold[row] - palm, -30.0f, 30.0f);
                    }
                }
                else
                {
                    HandMatrix onBody;
                    if (m_Action.GetGlove(*this, i, glove, onBody))
                        glove = onBody;
                }
                m_Hands.SetGloveTransform(static_cast<VrHands::Hand>(i), glove);
            }
            continue;
        }

        const bool isGun = hand.isGun || hand.hasSecondPistol;
        const bool isLeftHand = i == VrHands::Hand_Left;
        const HandMatrix held = GetHeldTransform(i);
        const VrFit::Model *current = m_Fit.GetCurrentModel();
        const VrFit::Model *known = m_Fit.GetItemModel(m_Grab.GetItemId(i));
        const bool isActive = m_Grab.IsActive(i) && current && (!known || known == current);
        const VrFit::Model *model = isActive ? current : known;

        // The same bones the weapon was drawn with
        static std::vector<HandMatrix> posed;
        const std::vector<HandMatrix> *bones = nullptr;
        VrFit::Part part = VrFit::Part::All;
        if (model && model->isPair)
            part = m_Fit.GetPairPart(hand.hasSecondPistol);
        if (isActive && !model->isPair && !m_Reload.IsManual(i))
            bones = &model->bones;
        else if (model && m_Fit.Pose(*model, !isActive || m_Reload.IsManual(i), held, isLeftHand, isGun, part, posed))
            bones = &posed;

        m_Sights.SetWeapon(i, model, bones, part == VrFit::Part::LeftGun, held, m_VRScale);

        float side[3];
        for (int row = 0; row < 3; ++row)
            side[row] = -held.m[row][0] / m_VRScale;

        // Other items were turned to fit the glove already
        HandMatrix glove = held;
        if (bones && isGun && !m_Fit.GetMainGlove(*model, *bones, part, side, isLeftHand, m_VRScale, glove))
            glove = held;
        m_Hands.SetGloveTransform(static_cast<VrHands::Hand>(i), glove);

        if (bones && other.isSupporting
            && m_Fit.GetSupportGlove(*model, *bones, hand.isMelee, other.supportAlong, side, !isLeftHand, m_VRScale, glove))
        {
            float back[3];
            const float pump = m_Reload.GetPump(i, back);
            for (int row = 0; row < 3 && pump > 0.0f; ++row)
                glove.m[row][3] += back[row] * pump;
            m_Hands.SetGloveTransform(static_cast<VrHands::Hand>(1 - i), glove);
        }
    }
}

namespace
{
    // The class name that the server gave this entity
    const char *GetNetworkClass(Game &game, int entity)
    {
        void *networkable = game.m_ClientEntityList->GetClientNetworkable(entity);
        if (!networkable)
            return "";
        typedef const char *const *(__thiscall *tGetClientClass)(void *thisptr);
        const char *const *clientClass = (*reinterpret_cast<tGetClientClass **>(networkable))[1](networkable);
        return clientClass && clientClass[2] ? clientClass[2] : "";
    }

    // Bots have a class of their own
    bool IsSurvivorClass(const char *name)
    {
        return strcmp(name, "CTerrorPlayer") == 0 || strcmp(name, "SurvivorBot") == 0;
    }

    char GetInitial(const char *model)
    {
        const struct
        {
            const char *name;
            char initial;
        } survivors[] =
        {
            { "gambler", 'N' }, { "producer", 'R' }, { "coach", 'C' }, { "mechanic", 'E' },
            { "namvet", 'B' }, { "teen", 'Z' }, { "biker", 'F' }, { "manager", 'L' }
        };
        for (const auto &survivor : survivors)
        {
            if (model && strstr(model, survivor.name))
                return survivor.initial;
        }
        return 0;
    }

    VrSights::Vitals GetVitals(int index, uintptr_t player)
    {
        // DT_BasePlayer and DT_TerrorPlayer
        constexpr uintptr_t healthOffset = 0xEC;
        constexpr uintptr_t lifeStateOffset = 0x147;
        constexpr uintptr_t healthBufferOffset = 0x1FAC;
        constexpr uintptr_t healthBufferTimeOffset = 0x1FB0;
        constexpr uintptr_t isIncapacitatedOffset = 0x1EA9;
        constexpr float decayPerSecond = 0.27f; // pain_pills_decay_rate

        // The health from pills gets less over time. The game only tells when that started.
        struct Buffer
        {
            float amount = 0.0f;
            float time = 0.0f;
            std::chrono::steady_clock::time_point since;
        };
        static std::unordered_map<int, Buffer> buffers;
        Buffer &buffer = buffers[index];
        const float amount = *reinterpret_cast<const float *>(player + healthBufferOffset);
        const float time = *reinterpret_cast<const float *>(player + healthBufferTimeOffset);
        const auto now = std::chrono::steady_clock::now();
        if (amount != buffer.amount || time != buffer.time)
            buffer = { amount, time, now };

        VrSights::Vitals vitals;
        vitals.isDown = *reinterpret_cast<const bool *>(player + isIncapacitatedOffset);
        if (*reinterpret_cast<const char *>(player + lifeStateOffset) != 0)
            return vitals;
        vitals.health = *reinterpret_cast<const int *>(player + healthOffset);
        if (vitals.isDown)
            vitals.health = std::max(vitals.health / 3, 1); // of 300
        else
            vitals.temporary = std::clamp(static_cast<int>(amount - std::chrono::duration<float>(now - buffer.since).count() * decayPerSecond), 0, 100);
        return vitals;
    }
}

// Ducks when the head goes down. Works from wherever it is most of the time, standing or sitting.
void VR::UpdateCrouch(const void *localPlayer)
{
    constexpr float crouchDrop = 0.32f; // meters
    constexpr float standDrop = 0.22f;
    constexpr uintptr_t viewHeightOffset = 0xFC; // DT_LocalPlayerExclusive::m_vecViewOffset[2]
    constexpr uintptr_t isIncapacitatedOffset = 0x1EA9;
    constexpr float standingView = 62.0f;

    const vr::TrackedDevicePose_t &head = m_Poses[vr::k_unTrackedDeviceIndex_Hmd];
    const bool isDown = *reinterpret_cast<const bool *>(reinterpret_cast<uintptr_t>(localPlayer) + isIncapacitatedOffset);
    if (!m_IsCrouchEnabled || isDown)
    {
        m_IsCrouching = false;
    }
    else if (head.bPoseIsValid)
    {
        const float height = head.mDeviceToAbsoluteTracking.m[1][3];
        if (m_StandingHeight == 0.0f)
            m_StandingHeight = height;
        // Jumping or stretching for a moment doesn't count much
        m_StandingHeight += std::max(height - m_StandingHeight, 0.0f) * 0.02f;
        const float drop = m_StandingHeight - height;
        const bool isCrouching = drop > (m_IsCrouching ? standDrop : crouchDrop);
        if (isCrouching != m_IsCrouching)
            Game::logMsg("[Crouch] %s, head %.2f m, standing %.2f m", isCrouching ? "down" : "up", height, m_StandingHeight);
        m_IsCrouching = isCrouching;
    }

    // The game lowers the view too, but the head has done that already
    const float view = *reinterpret_cast<const float *>(reinterpret_cast<uintptr_t>(localPlayer) + viewHeightOffset);
    const float lowered = view > 20.0f && view < standingView ? standingView - view : 0.0f;
    static bool isCompensating = false;
    if (m_IsCrouching)
        isCompensating = true;
    else if (lowered < 0.5f || m_IsCrouchToggled || isDown)
        isCompensating = false;
    m_CrouchOffset = isCompensating ? lowered : 0.0f;
    m_ViewHeight = view > 20.0f && view < 80.0f ? view : standingView;
}

bool VR::GetGunLight(Vector &origin, Vector &forward, Vector &right, Vector &up)
{
    if (!m_IsVREnabled || !m_IsGunLightEnabled || !m_Grab.IsManaged())
        return false;
    const auto hasGun = [&](int i)
    {
        const VrGrab::HandState &hand = m_Grab.GetHand(i);
        return (hand.isGun && !hand.isChainsaw && hand.item != Holster::None) || hand.hasSecondPistol;
    };
    int hand = m_Grab.GetWeaponHand();
    if (!hasGun(hand))
        hand = 1 - hand;
    float muzzle[3];
    if (!hasGun(hand) || !m_Grab.GetMuzzle(*this, hand, muzzle))
        return false;
    const HandMatrix held = GetHeldTransform(hand);
    right = Vector(held.m[0][0], held.m[1][0], held.m[2][0]);
    forward = Vector(-held.m[0][1] - held.m[0][2], -held.m[1][1] - held.m[1][2], -held.m[2][1] - held.m[2][2]);
    up = Vector(held.m[0][1] - held.m[0][2], held.m[1][1] - held.m[1][2], held.m[2][1] - held.m[2][2]);
    VectorNormalize(right);
    VectorNormalize(forward);
    VectorNormalize(up);
    origin = Vector(muzzle[0], muzzle[1], muzzle[2]);
    return true;
}

// Shows the health and bullets on the wrist, and the bullets of a magazine in the hand
void VR::UpdateWatch(const void *localPlayer)
{
    const auto now = std::chrono::steady_clock::now();
    const int localIndex = m_Game->m_EngineClient->GetLocalPlayer();
    const VrSights::Vitals own = GetVitals(localIndex, reinterpret_cast<uintptr_t>(localPlayer));

    static std::vector<VrSights::Vitals> teammates;
    static std::chrono::steady_clock::time_point nextLook;
    if (now > nextLook)
    {
        nextLook = now + std::chrono::milliseconds(200);
        teammates.clear();
        constexpr int maxPlayers = 32;
        constexpr int teamSurvivors = 2;
        constexpr uintptr_t teamOffset = 0xE4;
        constexpr uintptr_t modelIndexOffset = 0x140;
        for (int i = 1; i <= maxPlayers && teammates.size() < 3; ++i)
        {
            if (i == localIndex || !IsSurvivorClass(GetNetworkClass(*m_Game, i)))
                continue;
            const uintptr_t player = reinterpret_cast<uintptr_t>(m_Game->GetClientEntity(i));
            if (!player || *reinterpret_cast<const int *>(player + teamOffset) != teamSurvivors)
                continue;
            VrSights::Vitals vitals = GetVitals(i, player);
            void *model = m_Game->m_ModelInfo->GetModel(*reinterpret_cast<const short *>(player + modelIndexOffset));
            vitals.initial = model ? GetInitial(m_Game->m_ModelInfo->GetModelName(model)) : 0;
            teammates.push_back(vitals);
        }
    }

    // The heart can be felt when it gets serious
    static std::chrono::steady_clock::time_point nextBeat;
    static bool isSecondBeat = false;
    const int health = own.health + own.temporary;
    if (m_IsPulseEnabled && HasWatch() && health > 0 && (health < 25 || own.isDown) && now > nextBeat)
    {
        m_Grab.Vibrate(VrHands::Hand_Left, 0.04f, isSecondBeat ? 0.25f : 0.45f);
        nextBeat = now + std::chrono::milliseconds(isSecondBeat ? 750 : 220);
        isSecondBeat = !isSecondBeat;
    }

    // Weak hands and heavy breathing
    const bool isWeak = m_AreInjuriesFelt && health > 0;
    const float weakness = !isWeak ? 0.0f : own.isDown ? 0.8f : std::clamp((32 - health) / 26.0f, 0.0f, 1.0f);
    m_Feel.m_Tremble = weakness;
    static std::chrono::steady_clock::time_point nextBreath;
    if (weakness > 0.2f && now > nextBreath)
    {
        const struct { const char *wave; int milliseconds; } breaths[] =
        {
            { "player/survivor/voice/coach/heavybreathing01.wav", 4180 }, { "player/survivor/voice/coach/heavybreathing03.wav", 3530 },
            { "player/survivor/voice/coach/heavybreathing04.wav", 3560 }, { "player/survivor/voice/coach/heavybreathing07.wav", 3540 },
            { "player/survivor/voice/coach/heavybreathing09.wav", 4670 }
        };
        static int last = 0;
        last = (last + 1 + rand() % 4) % 5;
        Hooks::PlayGunSound(breaths[last].wave, 0.18f + 0.30f * weakness);
        nextBreath = now + std::chrono::milliseconds(breaths[last].milliseconds + static_cast<int>((1.0f - weakness) * 2500.0f));
    }

    int bullets = -1;
    for (int i = 0; i < 2; ++i)
        bullets = std::max(bullets, m_Reload.GetReserve(i));
    static size_t loggedTeammates = 99;
    if (teammates.size() != loggedTeammates)
    {
        loggedTeammates = teammates.size();
        std::string initials;
        for (const VrSights::Vitals &mate : teammates)
            initials += mate.initial ? mate.initial : '?';
        Game::logMsg("[Watch] %d teammates %s", static_cast<int>(teammates.size()), initials.c_str());
    }
    m_Sights.SetWatch(HasWatch(), own, teammates, bullets);
    for (int i = 0; i < 2; ++i)
    {
        float place[3];
        const int count = m_IsWatchEnabled ? m_Reload.GetHeldMagazine(i, place) : -1;
        m_Sights.SetLabel(i, count, place);
    }
}

// Where the mod is, in a file that is still there after a crash. Right after a map was loaded it also
// looks whether the memory is in order.
void VR::Step(const char *name)
{
    static HANDLE file = CreateFileA("VR\\son_adim.txt", GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    static const char *last = "";
    static bool wasInGame = false, isBroken = false;
    static std::chrono::steady_clock::time_point started;
    static unsigned int count = 0;
    const bool isInGame = m_Game->m_EngineClient->IsInGame();
    const auto now = std::chrono::steady_clock::now();
    if (isInGame && !wasInGame)
    {
        started = now;
        MEMORYSTATUSEX memory = {};
        memory.dwLength = sizeof(memory);
        GlobalMemoryStatusEx(&memory);
        Game::logMsg("[Check] map loaded, %d MB of %d MB of addresses are free", static_cast<int>(memory.ullAvailVirtual >> 20), static_cast<int>(memory.ullTotalVirtual >> 20));
    }
    wasInGame = isInGame;
    if (file != INVALID_HANDLE_VALUE)
    {
        char text[80];
        const int length = snprintf(text, sizeof(text), "%-24s %-24s %10u\r\n", name, last, ++count);
        DWORD written;
        SetFilePointer(file, 0, nullptr, FILE_BEGIN);
        WriteFile(file, text, static_cast<DWORD>(length), &written, nullptr);
    }
    if (isInGame && !isBroken && m_IsMemoryChecked && now - started < std::chrono::seconds(8))
    {
        HANDLE heaps[64];
        const DWORD numHeaps = std::min<DWORD>(GetProcessHeaps(64, heaps), 64);
        for (DWORD i = 0; i < numHeaps && !isBroken; ++i)
        {
            if (HeapValidate(heaps[i], 0, nullptr))
                continue;
            isBroken = true;
            Game::logMsg("[Check] memory %d is broken, after \"%s\" and before \"%s\"", static_cast<int>(i), last, name);
        }
    }
    last = name;
}

void VR::NoteFrame(std::chrono::steady_clock::time_point leftEye, std::chrono::steady_clock::time_point rightEye)
{
    typedef std::chrono::duration<double, std::milli> Milliseconds;
    static std::chrono::steady_clock::time_point last, since;
    static double left = 0.0, right = 0.0, total = 0.0, longest = 0.0, wait = 0.0, own = 0.0;
    static int count = 0;
    const auto now = std::chrono::steady_clock::now();
    const double frame = Milliseconds(now - last).count();
    last = now;
    // Loading, or the game was paused
    if (frame > 400.0)
        return;
    if (count++ == 0)
        since = now;
    left += Milliseconds(rightEye - leftEye).count();
    right += Milliseconds(now - rightEye).count();
    total += frame;
    wait += m_WaitTime;
    own += m_OwnTime;
    longest = std::max(longest, frame);
    if (now - since < std::chrono::seconds(20))
        return;
    Game::logMsg("[Speed] %.0f fps, frame %.1f ms, left eye %.1f, right eye %.1f, headset wait %.1f, mod %.1f, game %.1f, longest %.0f", 1000.0 * count / total, total / count, left / count, right / count,
        wait / count, own / count, (total - left - right - wait - own) / count, longest);
    left = right = total = longest = wait = own = 0.0;
    count = 0;
}

void VR::DrawHands()
{
    if (!m_HandsView)
        return;
    const CViewSetup &view = *m_HandsView;
    m_HandsView = nullptr;

    if (!m_CreatedVRTextures)
        return;

    Vector forward, right, up;
    QAngle::AngleVectors(QAngle(view.angles.x, view.angles.y, view.angles.z), &forward, &right, &up);

    const HandView handView =
    {
        { view.origin.x, view.origin.y, view.origin.z },
        { forward.x, forward.y, forward.z },
        { right.x, right.y, right.z },
        { up.x, up.y, up.z },
        view.fov,
        view.m_flAspectRatio,
        view.zNearViewmodel,
        view.zFarViewmodel > view.zNearViewmodel ? view.zFarViewmodel : view.zFar,
        view.zNear,
        view.zFar
    };
    if (m_Grab.IsManaged())
        UpdateGloves();

    ScopeLens lens;
    const HandMatrix *weaponBone = GetDrawnWeaponBone();
    HandMatrix scopeFrame;
    VrScope::Eyepiece eyepiece;
    float zoom;
    if (m_MountedScopeHand >= 0)
        weaponBone = m_Sights.GetMagnifier(m_MountedScopeHand, scopeFrame, eyepiece, zoom) ? &scopeFrame : nullptr;
    const bool hasLens = weaponBone && m_Scope.GetLens(*weaponBone, handView.origin, lens);
    if (hasLens)
        lens.picture = m_D9ScopeTexture;

    const bool drawn = m_Hands.Draw(m_HandsRightEye ? m_D9RightEyeSurface : m_D9LeftEyeSurface, handView, m_Sights, hasLens ? &lens : nullptr);

    if (!m_HandsLogged && (drawn || !m_Hands.GetError().empty()))
    {
        m_HandsLogged = true;
        if (drawn)
            Game::logMsg("[Hands] drawing (viewmodel near %.2f far %.2f)", handView.zNear, handView.zFar);
        else
            Game::logMsg("[Hands] disabled: %s", m_Hands.GetError().c_str());
    }
}

Vector VR::GetViewAngle()
{
    return Vector( m_HmdAngAbs.x, m_HmdAngAbs.y, m_HmdAngAbs.z );
}

Vector VR::GetViewOriginLeft()
{
    Vector viewOriginLeft;

    viewOriginLeft = m_HmdPosAbs + (m_HmdForward * (-(m_EyeZ * m_VRScale)));
    viewOriginLeft = viewOriginLeft + (m_HmdRight * (-((m_Ipd * m_IpdScale * m_VRScale) / 2)));

    return viewOriginLeft;
}

Vector VR::GetViewOriginRight()
{
    Vector viewOriginRight;

    viewOriginRight = m_HmdPosAbs + (m_HmdForward * (-(m_EyeZ * m_VRScale)));
    viewOriginRight = viewOriginRight + (m_HmdRight * (m_Ipd * m_IpdScale * m_VRScale) / 2);

    return viewOriginRight;
}


void VR::ResetPosition()
{
    m_CameraAnchor += m_SetupOrigin - m_HmdPosAbs;
    m_HeightOffset += m_SetupOrigin.z - m_HmdPosAbs.z + m_CrouchOffset;
    // This is how the player stands or sits now
    m_StandingHeight = 0.0f;
    m_IsCrouching = false;
    m_CrouchOffset = 0.0f;
}

void VR::ParseConfigFile()
{
    std::ifstream configStream("VR\\config.txt");
    std::unordered_map<std::string, std::string> userConfig;

    std::string line;
    while (std::getline(configStream, line))
    {
        std::istringstream sLine(line);
        std::string key;
        if (std::getline(sLine, key, '='))
        {
            std::string value;
            if (std::getline(sLine, value))
                userConfig[key] = value;
        }
    }

    if (userConfig.empty())
        return;

    m_SnapTurning = userConfig["SnapTurning"] == "true";
    m_SnapTurnAngle = std::stof(userConfig["SnapTurnAngle"]);
    m_TurnSpeed = std::stof(userConfig["TurnSpeed"]);
    m_LeftHanded = userConfig["LeftHanded"] == "true";
    m_VRScale = std::stof(userConfig["VRScale"]);
    m_IpdScale = std::stof(userConfig["IPDScale"]);
    m_HideArms = userConfig["HideArms"] == "true";
    m_HudDistance = std::stof(userConfig["HudDistance"]);
    m_HudSize = std::stof(userConfig["HudSize"]);
    m_HudAlwaysVisible = userConfig["HudAlwaysVisible"] == "true";
    m_HandsEnabled = userConfig["VRHands"] != "false";
    m_ArmsEnabled = userConfig["VRArms"] != "false";
    m_Reload.m_IsEnabled = userConfig["ManualReload"] != "false";
    m_Player.m_IsEnabled = userConfig["VRBody"] != "false";
    m_GrabEnabled = userConfig["PhysicalGrab"] != "false";
    m_Reload.m_IsPumpEnabled = userConfig["PumpAction"] != "false";
    m_Reload.m_LosesBullets = userConfig["LoseMagazineAmmo"] != "false";
    m_Touch.m_AreItemsEnabled = userConfig["PhysicalItems"] != "false";
    m_Touch.m_IsLightEnabled = userConfig["ChestLight"] != "false";
    m_IsWatchEnabled = userConfig["WristWatch"] != "false";
    m_IsPulseEnabled = userConfig["WatchPulse"] != "false";
    m_Climb.m_IsEnabled = userConfig["HandClimbing"] != "false";
    m_Solid.m_IsEnabled = userConfig["SolidHands"] != "false";
    m_Touch.m_Smoke.m_IsEnabled = userConfig["Cigarettes"] != "false";
    m_Radio.m_IsEnabled = userConfig["Radio"] != "false";
    m_Radio.m_Volume = userConfig["RadioVolume"].empty() ? 1.0f : std::clamp(std::stof(userConfig["RadioVolume"]), 0.0f, 1.6f);
    m_Radio.m_CanDrink = userConfig["Drinks"] != "false";
    m_Reload.m_CanUseBelt = userConfig["BeltReload"] != "false";
    m_Fun.m_HasRopes = userConfig["Ropes"] != "false";
    m_Fun.m_CanPaint = userConfig["BloodPrints"] != "false";
    m_Fun.m_HasHats = userConfig["Hats"] != "false";
    m_Action.m_CanSmash = userConfig["SmashHeads"] != "false";
    m_Action.m_CanTear = userConfig["TearArms"] != "false";
    m_Action.m_CanStuff = userConfig["LivingBombs"] != "false";
    m_Action.m_CanSlap = userConfig["Slap"] != "false";
    m_Life.m_CanWipeBile = userConfig["WipeBile"] != "false";
    m_Touch.m_Smoke.m_CanBurn = userConfig["CigaretteBurns"] != "false";
    m_IsGameShoveWanted = userConfig["GameShove"] == "true";
    m_IsGunLightEnabled = userConfig["GunLight"] != "false";
    m_AreInjuriesFelt = userConfig["LowHealthEffects"] != "false";
    m_IsCrouchEnabled = userConfig["RealCrouch"] != "false";
    m_Action.m_CanHelp = userConfig["HelpByHand"] != "false";
    m_Action.m_CanChoke = userConfig["ZombieGrab"] != "false";
    m_Action.m_CanStruggle = userConfig["Struggle"] != "false";
    m_Action.m_IsRingingEnabled = userConfig["EarRinging"] != "false";
    m_Life.m_CanJam = userConfig["GunJams"] != "false";
    m_Life.m_HasBlood = userConfig["BloodyHands"] != "false";
    m_Life.m_HasBreath = userConfig["ColdBreath"] != "false";
    m_Life.m_IsBreathForced = userConfig["ColdBreath"] == "always";
    m_Life.m_HasLimp = userConfig["Limping"] != "false";
    m_Life.m_HasShield = userConfig["ZombieShield"] != "false";
    m_Life.m_CanStick = userConfig["StuckBlades"] != "false";
    m_Life.m_CanThrow = userConfig["ThrowThings"] != "false";
    m_Life.m_CanPour = userConfig["PourFuel"] != "false";
    m_Life.m_HasSigns = userConfig["HandSigns"] != "false";
    m_Life.m_HasCord = userConfig["ChainsawCord"] != "false";
    m_Life.m_HasRooms = userConfig["LoudRooms"] != "false";
    m_Life.m_HasFaceBlood = userConfig["FaceBlood"] != "false";
    m_Life.m_CanBurn = userConfig["BurningClothes"] != "false";
    m_Life.m_CanCutTongue = userConfig["CutTongue"] != "false";
    m_IsMemoryChecked = userConfig["MemoryCheck"] != "false";
    m_AreShadowsShared = userConfig["SharedShadows"] == "true";
    m_Grab.m_HasSling = userConfig["GunSling"] != "false";
    m_Climb.m_HasLedges = userConfig["ClimbLedges"] != "false";
    m_Feel.m_Heating = userConfig["BarrelHeat"].empty() ? 1.0f : std::clamp(std::stof(userConfig["BarrelHeat"]), 0.0f, 5.0f);
    m_Feel.m_GunAngle = userConfig["GunAngle"].empty() ? 10.0f : std::clamp(std::stof(userConfig["GunAngle"]), -30.0f, 45.0f);
    m_Feel.m_Recoil = userConfig["Recoil"].empty() ? 1.0f : std::clamp(std::stof(userConfig["Recoil"]), 0.0f, 3.0f);
    m_Feel.m_Weight = userConfig["WeaponWeight"].empty() ? 1.0f : std::clamp(std::stof(userConfig["WeaponWeight"]), 0.0f, 5.0f);
    if (!userConfig["ShoveSpeed"].empty())
        m_ShoveSpeed = std::stof(userConfig["ShoveSpeed"]);
    if (!userConfig["ScopeZoom"].empty())
        m_ScopeZoom = std::max(1.0f, std::stof(userConfig["ScopeZoom"]));
}

void VR::WaitForConfigUpdate()
{
    char currentDir[MAX_STR_LEN];
    GetCurrentDirectory(MAX_STR_LEN, currentDir);
    char configDir[MAX_STR_LEN];
    sprintf_s(configDir, MAX_STR_LEN, "%s\\VR\\", currentDir);
    HANDLE fileChangeHandle = FindFirstChangeNotificationA(configDir, false, FILE_NOTIFY_CHANGE_LAST_WRITE);

    std::filesystem::file_time_type configLastModified;
    while (1)
    {
        try 
        {
            // Windows only notifies of change within a directory, so extra check here for just config.txt
            auto configModifiedTime = std::filesystem::last_write_time("VR\\config.txt");
            if (configModifiedTime != configLastModified)
            {
                configLastModified = configModifiedTime;
                ParseConfigFile();
            }
        }
        catch (const std::invalid_argument &e)
        {
            m_Game->errorMsg("Failed to parse config.txt");
        }
        catch (const std::filesystem::filesystem_error &e)
        {
            m_Game->errorMsg("config.txt not found.");
            return;
        }
        
        FindNextChangeNotification(fileChangeHandle);
        WaitForSingleObject(fileChangeHandle, INFINITE);
        Sleep(100); // Sometimes the thread tries to read config.txt before it's finished writing
    }
}