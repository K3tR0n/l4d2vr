#pragma once
#include "openvr.h"
#include "vector.h"
#include "vr_hands.h"
#include "vr_grab.h"
#include "vr_player.h"
#include "vr_reload.h"
#include "vr_sights.h"
#include "vr_fit.h"
#include "vr_feel.h"
#include "vr_touch.h"
#include "vr_life.h"
#include "vr_fun.h"
#include "vr_radio.h"
#include "vr_climb.h"
#include "vr_solid.h"
#include "vr_action.h"
#include <chrono>

#define MAX_STR_LEN 256

class Game;
class IDirect3DTexture9;
class IDirect3DSurface9;
class ITexture;
class CViewSetup;


struct TrackedDevicePoseData 
{
	std::string TrackedDeviceName;
	Vector TrackedDevicePos;
	Vector TrackedDeviceVel;
	QAngle TrackedDeviceAng;
	QAngle TrackedDeviceAngVel;
};

struct SharedTextureHolder 
{
	vr::VRVulkanTextureData_t m_VulkanData;
	vr::Texture_t m_VRTexture;
};


class VR
{
public:
	Game *m_Game = nullptr;

	vr::IVRSystem *m_System = nullptr;
	vr::IVRInput *m_Input = nullptr;
	vr::IVROverlay *m_Overlay = nullptr;

	vr::VROverlayHandle_t m_MainMenuHandle;
	vr::VROverlayHandle_t m_HUDHandle;

	float m_HorizontalOffsetLeft;
	float m_VerticalOffsetLeft;
	float m_HorizontalOffsetRight;
	float m_VerticalOffsetRight;

	uint32_t m_RenderWidth;
	uint32_t m_RenderHeight;
	float m_Aspect;
	float m_Fov;

	vr::VRTextureBounds_t m_TextureBounds[2];
	vr::TrackedDevicePose_t m_Poses[vr::k_unMaxTrackedDeviceCount];

	Vector m_EyeToHeadTransformPosLeft = { 0,0,0 };
	Vector m_EyeToHeadTransformPosRight = { 0,0,0 };

	Vector m_HmdForward;
	Vector m_HmdRight;
	Vector m_HmdUp;

	Vector m_HmdPosLocalInWorld = { 0,0,0 };

	Vector m_LeftControllerForward;
	Vector m_LeftControllerRight;
	Vector m_LeftControllerUp;

	Vector m_RightControllerForward;
	Vector m_RightControllerRight;
	Vector m_RightControllerUp;

	Vector m_ViewmodelForward;
	Vector m_ViewmodelRight;
	Vector m_ViewmodelUp;

	Vector m_HmdPosAbs = { 0,0,0 };
	Vector m_HmdPosAbsPrev = { 0,0,0 };
	QAngle m_HmdAngAbs;

	Vector m_HmdPosCorrectedPrev = { 0,0,0 };
	Vector m_HmdPosLocalPrev = { 0,0,0 };

	Vector m_SetupOrigin = { 0,0,0 };
	Vector m_SetupOriginPrev = { 0,0,0 };
	Vector m_CameraAnchor = { 0,0,0 };
	Vector m_SetupOriginToHMD = { 0,0,0 };

	float m_HeightOffset = 0.0;
	bool m_RoomscaleActive = false;

	Vector m_LeftControllerPosAbs;											
	QAngle m_LeftControllerAngAbs;
	Vector m_RightControllerPosAbs;											
	QAngle m_RightControllerAngAbs;

	Vector m_ViewmodelPosOffset;
	QAngle m_ViewmodelAngOffset;

	float m_Ipd;																	
	float m_EyeZ;

	Vector m_IntendedPositionOffset = { 0,0,0 };

	enum TextureID
	{
		Texture_None = -1,
		Texture_LeftEye,
		Texture_RightEye,
		Texture_HUD,
		Texture_Blank,
		Texture_Scope
	};

	ITexture *m_LeftEyeTexture;
	ITexture *m_RightEyeTexture;
	ITexture *m_HUDTexture;
	ITexture *m_BlankTexture = nullptr;
	ITexture *m_ScopeTexture = nullptr;

	IDirect3DSurface9 *m_D9LeftEyeSurface = nullptr;
	IDirect3DSurface9 *m_D9RightEyeSurface = nullptr;
	IDirect3DSurface9 *m_D9HUDSurface;
	IDirect3DSurface9 *m_D9BlankSurface;
	IDirect3DSurface9 *m_D9ScopeSurface = nullptr;
	IDirect3DTexture9 *m_D9ScopeTexture = nullptr;

	SharedTextureHolder m_VKLeftEye;
	SharedTextureHolder m_VKRightEye;
	SharedTextureHolder m_VKBackBuffer;
	SharedTextureHolder m_VKHUD;
	SharedTextureHolder m_VKBlankTexture;
	SharedTextureHolder m_VKScope;

	bool m_IsVREnabled = false;
	bool m_IsInitialized = false;
	bool m_RenderedNewFrame = false;
	bool m_RenderedHud = false;
	bool m_CreatedVRTextures = false;
	TextureID m_CreatingTextureID = Texture_None;

	bool m_PressedTurn = false;
	bool m_PushingThumbstick = false;

	// action set
	vr::VRActionSetHandle_t m_ActionSet;
	vr::VRActionSetHandle_t m_BaseActionSet = vr::k_ulInvalidActionSetHandle;
	vr::VRActiveActionSet_t m_ActiveActionSets[2] = {}; // main, base (hand skeletons)
	uint32_t m_NumActiveActionSets = 1;

	// actions
	vr::VRActionHandle_t m_ActionJump;
	vr::VRActionHandle_t m_ActionPrimaryAttack;
	vr::VRActionHandle_t m_ActionSecondaryAttack;
	vr::VRActionHandle_t m_ActionReload;
	vr::VRActionHandle_t m_ActionWalk;
	vr::VRActionHandle_t m_ActionTurn;
	vr::VRActionHandle_t m_ActionUse;
	vr::VRActionHandle_t m_ActionNextItem;
	vr::VRActionHandle_t m_ActionPrevItem;
	vr::VRActionHandle_t m_ActionResetPosition;
	vr::VRActionHandle_t m_ActionCrouch;
	vr::VRActionHandle_t m_ActionFlashlight;
	vr::VRActionHandle_t m_ActionActivateVR;
	vr::VRActionHandle_t m_MenuSelect;
	vr::VRActionHandle_t m_MenuBack;
	vr::VRActionHandle_t m_MenuUp;
	vr::VRActionHandle_t m_MenuDown;
	vr::VRActionHandle_t m_MenuLeft;
	vr::VRActionHandle_t m_MenuRight;
	vr::VRActionHandle_t m_Spray; 
	vr::VRActionHandle_t m_Scoreboard;
	vr::VRActionHandle_t m_ShowHUD;
	vr::VRActionHandle_t m_Pause;

	TrackedDevicePoseData m_HmdPose;
	TrackedDevicePoseData m_LeftControllerPose;
	TrackedDevicePoseData m_RightControllerPose;

	float m_RotationOffset = 0;
	std::chrono::steady_clock::time_point m_PrevFrameTime;

	float m_TurnSpeed = 0.3;
	bool m_SnapTurning = false;
	float m_SnapTurnAngle = 45.0;
	bool m_LeftHanded = false;
	float m_VRScale = 43.2;
	float m_IpdScale = 1.0;
	bool m_HideArms = false;
	float m_HudDistance = 1.3;
	float m_HudSize = 1.1;
	bool m_HudAlwaysVisible = false;

	VrHands m_Hands;
	bool m_HandsEnabled = true;
	bool m_ArmsEnabled = true;
	bool m_HandsLogged = false;
	const CViewSetup *m_HandsView = nullptr; // eye that still needs its hands drawn
	bool m_HandsRightEye = false;
	HandMatrix m_TrackingToWorld = {};

	// By VrHands::Hand. The last known pose is kept while a controller isn't tracked, which is
	// also the case when the headset switches to hand tracking.
	vr::TrackedDevicePose_t m_ControllerPoses[2] = {};
	bool m_IsControllerTracked[2] = {};
	struct StickState
	{
		float x = 0.0f;
		float y = 0.0f;
		bool isStuck = false;
		bool wasLost = false;
		std::chrono::steady_clock::time_point lastChange;
		bool mustCenter = false;
		std::chrono::steady_clock::time_point centerUntil;
	};
	StickState m_Sticks[2];
	void UpdateControllers();
	// Ignores a thumbstick that was let go while the controller wasn't tracked.
	void FilterStick(int hand, vr::InputAnalogActionData_t &data);

	VrGrab m_Grab;
	bool m_GrabEnabled = true;
	VrFit m_Fit;
	VrReload m_Reload;
	VrPlayer m_Player;
	VrFeel m_Feel;
	VrTouch m_Touch;
	VrLife m_Life;
	VrFun m_Fun;
	VrRadio m_Radio;
	VrClimb m_Climb;
	VrSolid m_Solid;
	VrAction m_Action;
	bool m_IsGameShoveWanted = false; // swinging a hand also does the game's own shove
	bool m_IsGunLightEnabled = true;
	bool m_AreInjuriesFelt = true;    // trembling and heavy breathing when the health is low
	bool m_IsCrouchEnabled = true;    // the character crouches with the player
	bool m_IsCrouching = false;       // for real
	bool m_IsCrouchToggled = false;   // with the button
	float m_StandingHeight = 0.0f;    // of the headset in meters, 0 if it isn't known
	float m_CrouchOffset = 0.0f;      // puts the camera back where the headset is
	float m_ViewHeight = 62.0f;       // of the game's camera above the feet
	void UpdateCrouch(const void *localPlayer);
	// Where the flashlight shines when a gun is held. False if there is none.
	bool GetGunLight(Vector &origin, Vector &forward, Vector &right, Vector &up);
	bool m_IsWatchEnabled = true;
	bool m_IsPulseEnabled = true; // when the health is low
	bool m_IsHudWanted = true;
	bool m_AreShadowsShared = false;
	void Step(const char *name);
	bool m_IsMemoryChecked = true;
	double m_WaitTime = 0.0, m_OwnTime = 0.0; // of the last frame, in milliseconds
	// How long the last frame took, for the log.
	void NoteFrame(std::chrono::steady_clock::time_point leftEye, std::chrono::steady_clock::time_point rightEye);
	bool HasWatch() const { return m_IsWatchEnabled && m_Grab.IsManaged() && m_Hands.HasWrist(VrHands::Hand_Left); }
	void UpdateWatch(const void *localPlayer);
	float m_ShoveSpeed = 2.2f; // meters per second, 0 disables

	static constexpr int ScopeTextureSize = 768;
	VrScope m_Scope;
	VrSights m_Sights;
	int m_MountedScopeHand = -1; // the hand whose weapon has the scope in use, unless it's built in
	Vector m_ScopeOrigin;
	QAngle m_ScopeAngles;
	float m_ScopeZoom = 4.0f;
	bool m_RenderingScope = false;

	VR() {};
	VR(Game *game);
	int SetActionManifest(const char *fileName);
	void InstallApplicationManifest(const char *fileName);
	void Update();
	void CreateVRTextures();
	void SubmitVRTextures();
	void RepositionOverlays();
	void GetPoses();
	void UpdatePosesAndActions();
	void GetViewParameters();
	void UpdateProjection();
	void ProcessMenuInput();
	void ProcessInput();
	VMatrix VMatrixFromHmdMatrix(const vr::HmdMatrix34_t &hmdMat);
	vr::HmdMatrix34_t VMatrixToHmdMatrix(const VMatrix &vMat);
	vr::HmdMatrix34_t GetControllerTipMatrix(vr::ETrackedControllerRole controllerRole);
	bool CheckOverlayIntersectionForController(vr::VROverlayHandle_t overlayHandle, vr::ETrackedControllerRole controllerRole);
	QAngle GetRightControllerAbsAngle();
	Vector GetRightControllerAbsPos();
	// Where the active weapon's bullets start: on its line of sight.
	Vector GetShotOrigin();
	Vector GetRecommendedViewmodelAbsPos();
	QAngle GetRecommendedViewmodelAbsAngle();
	void UpdateTracking();
	void UpdateHands();
	void BeginHandsEye(const CViewSetup &view, bool rightEye);
	void DrawHands();
	// The controller's transform to the world, turned by the other hand if it helps holding.
	HandMatrix GetHeldTransform(int hand) const;
	// Without recoil and weight.
	HandMatrix GetSteadyTransform(int hand) const;
	// Puts the gloves onto the weapons that were just drawn.
	void UpdateGloves();
	const HandMatrix *GetDrawnWeaponBone();
	// Decides whether the scope is in use. Call before rendering the eyes.
	bool UpdateScope();
	bool AreHandsVisible() const { return m_HandsEnabled && m_Hands.HasDrawn(); }
	Vector GetViewAngle();
	Vector GetViewOriginLeft();
	Vector GetViewOriginRight();
	bool PressedDigitalAction(vr::VRActionHandle_t &actionHandle, bool checkIfActionChanged = false);
	bool GetAnalogActionData(vr::VRActionHandle_t &actionHandle, vr::InputAnalogActionData_t &analogDataOut);
	void ResetPosition();
	void GetPoseData(vr::TrackedDevicePose_t &poseRaw, TrackedDevicePoseData &poseOut);
	void ParseConfigFile();
	void WaitForConfigUpdate();
};