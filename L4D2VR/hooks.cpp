#include "hooks.h"
#include "game.h"
#include "texture.h"
#include "sdk.h"
#include "sdk_server.h"
#include "vr.h"
#include "offsets.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

Hooks::Hooks(Game *game)
{
	if (MH_Initialize() != MH_OK)
	{
		Game::errorMsg("Failed to init MinHook");
	}

	m_Game = game;
	m_VR = m_Game->m_VR;

	m_PushHUDStep = -999;
	m_PushedHud = false;

	initSourceHooks();

	hkGetRenderTarget.enableHook();
	hkCalcViewModelView.enableHook();
	hkServerFireTerrorBullets.enableHook();
	hkClientFireTerrorBullets.enableHook();
	hkProcessUsercmds.enableHook();
	hkReadUsercmd.enableHook();
	hkWriteUsercmdDeltaToBuffer.enableHook();
	hkWriteUsercmd.enableHook();
	hkAdjustEngineViewport.enableHook();
	hkViewport.enableHook();
	hkGetViewport.enableHook();
	hkCreateMove.enableHook();
	hkTestMeleeSwingCollisionClient.enableHook();
	hkTestMeleeSwingCollisionServer.enableHook();
	hkDoMeleeSwingServer.enableHook();
	hkStartMeleeSwingServer.enableHook();
	hkPrimaryAttackServer.enableHook();
	hkItemPostFrameServer.enableHook();
	hkPlayerItemPostFrameServer.enableHook();
	hkCreateTracer.enableHook();
	hkStartLagCompensation.enableHook();
	hkCreateParticle.enableHook();
	hkCreateParticleByIndex.enableHook();
	hkGetPrimaryAttackActivity.enableHook();
	hkEyePosition.enableHook();
	hkFindUseEntity.enableHook();
	hkDrawModelExecute.enableHook();
	hkRenderView.enableHook();
	hkPushRenderTargetAndViewport.enableHook();
	hkPopRenderTargetAndViewport.enableHook();
	hkVgui_Paint.enableHook();
	hkIsSplitScreen.enableHook();
	hkPrePushRenderTarget.enableHook();
	hkLadderMoveClient.enableHook();
	hkLadderMoveServer.enableHook();
	hkDispatchParticleAttached.enableHook();
	hkUpdateFlashlight.enableHook();
	hkTakeDamage.enableHook();
	hkShadowDepth.enableHook();
	hkMountLadder.enableHook();
	hkLeaveLadder.enableHook();
	hkShowsWeapon.enableHook();
	hkShowsWeaponServer.enableHook();
	hkReloadServer.enableHook();
	hkReloadShotgunServer.enableHook();
	hkReloadClient.enableHook();
	hkReloadShotgunClient.enableHook();
	WatchZombies();
}

Hooks::~Hooks()
{
	if (MH_Uninitialize() != MH_OK)
	{
		Game::errorMsg("Failed to uninitialize MinHook");
	}
}


int Hooks::initSourceHooks()
{
	LPVOID pGetRenderTargetVFunc = (LPVOID)(m_Game->m_Offsets->GetRenderTarget.address);
	hkGetRenderTarget.createHook(pGetRenderTargetVFunc, &dGetRenderTarget);

	LPVOID pRenderViewVFunc = (LPVOID)(m_Game->m_Offsets->RenderView.address);
	hkRenderView.createHook(pRenderViewVFunc, &dRenderView);

	LPVOID calcViewModelViewAddr = (LPVOID)(m_Game->m_Offsets->CalcViewModelView.address);
	hkCalcViewModelView.createHook(calcViewModelViewAddr, &dCalcViewModelView);

	LPVOID serverFireTerrorBulletsAddr = (LPVOID)(m_Game->m_Offsets->ServerFireTerrorBullets.address);
	hkServerFireTerrorBullets.createHook(serverFireTerrorBulletsAddr, &dServerFireTerrorBullets);

	LPVOID clientFireTerrorBulletsAddr = (LPVOID)(m_Game->m_Offsets->ClientFireTerrorBullets.address);
	hkClientFireTerrorBullets.createHook(clientFireTerrorBulletsAddr, &dClientFireTerrorBullets);

	LPVOID ProcessUsercmdsAddr = (LPVOID)(m_Game->m_Offsets->ProcessUsercmds.address);
	hkProcessUsercmds.createHook(ProcessUsercmdsAddr, &dProcessUsercmds);

	LPVOID ReadUserCmdAddr = (LPVOID)(m_Game->m_Offsets->ReadUserCmd.address);
	hkReadUsercmd.createHook(ReadUserCmdAddr, &dReadUsercmd);

	LPVOID WriteUsercmdDeltaToBufferAddr = (LPVOID)(m_Game->m_Offsets->WriteUsercmdDeltaToBuffer.address);
	hkWriteUsercmdDeltaToBuffer.createHook(WriteUsercmdDeltaToBufferAddr, &dWriteUsercmdDeltaToBuffer);

	LPVOID WriteUsercmdAddr = (LPVOID)(m_Game->m_Offsets->WriteUsercmd.address);
	hkWriteUsercmd.createHook(WriteUsercmdAddr, &dWriteUsercmd);

	LPVOID AdjustEngineViewportAddr = (LPVOID)(m_Game->m_Offsets->AdjustEngineViewport.address);
	hkAdjustEngineViewport.createHook(AdjustEngineViewportAddr, &dAdjustEngineViewport);

	LPVOID ViewportAddr = (LPVOID)(m_Game->m_Offsets->Viewport.address);
	hkViewport.createHook(ViewportAddr, &dViewport);

	LPVOID GetViewportAddr = (LPVOID)(m_Game->m_Offsets->GetViewport.address);
	hkGetViewport.createHook(GetViewportAddr, &dGetViewport);

	LPVOID MeleeSwingClientAddr = (LPVOID)(m_Game->m_Offsets->TestMeleeSwingClient.address);
	hkTestMeleeSwingCollisionClient.createHook(MeleeSwingClientAddr, &dTestMeleeSwingCollisionClient);

	LPVOID MeleeSwingServerAddr = (LPVOID)(m_Game->m_Offsets->TestMeleeSwingServer.address);
	hkTestMeleeSwingCollisionServer.createHook(MeleeSwingServerAddr, &dTestMeleeSwingCollisionServer);

	LPVOID DoMeleeSwingServerAddr = (LPVOID)(m_Game->m_Offsets->DoMeleeSwingServer.address);
	hkDoMeleeSwingServer.createHook(DoMeleeSwingServerAddr, &dDoMeleeSwingServer);

	LPVOID StartMeleeSwingServerAddr = (LPVOID)(m_Game->m_Offsets->StartMeleeSwingServer.address);
	hkStartMeleeSwingServer.createHook(StartMeleeSwingServerAddr, &dStartMeleeSwingServer);

	LPVOID PrimaryAttackServerAddr = (LPVOID)(m_Game->m_Offsets->PrimaryAttackServer.address);
	hkPrimaryAttackServer.createHook(PrimaryAttackServerAddr, &dPrimaryAttackServer);

	LPVOID ItemPostFrameServerAddr = (LPVOID)(m_Game->m_Offsets->ItemPostFrameServer.address);
	hkItemPostFrameServer.createHook(ItemPostFrameServerAddr, &dItemPostFrameServer);

	LPVOID StartLagCompensationAddr = (LPVOID)(m_Game->m_Offsets->StartLagCompensation.address);
	hkStartLagCompensation.createHook(StartLagCompensationAddr, &dStartLagCompensation);

	LPVOID CreateTracerAddr = (LPVOID)(m_Game->m_Offsets->CreateTracer.address);
	hkCreateTracer.createHook(CreateTracerAddr, &dCreateTracer);

	LPVOID CreateParticleAddr = (LPVOID)(m_Game->m_Offsets->CreateParticle.address);
	hkCreateParticle.createHook(CreateParticleAddr, &dCreateParticle);

	LPVOID CreateParticleByIndexAddr = (LPVOID)(m_Game->m_Offsets->CreateParticleByIndex.address);
	hkCreateParticleByIndex.createHook(CreateParticleByIndexAddr, &dCreateParticleByIndex);

	LPVOID PlayerItemPostFrameServerAddr = (LPVOID)(m_Game->m_Offsets->PlayerItemPostFrameServer.address);
	hkPlayerItemPostFrameServer.createHook(PlayerItemPostFrameServerAddr, &dPlayerItemPostFrameServer);

	LPVOID GetPrimaryAttackActivityAddr = (LPVOID)(m_Game->m_Offsets->GetPrimaryAttackActivity.address);
	hkGetPrimaryAttackActivity.createHook(GetPrimaryAttackActivityAddr, &dGetPrimaryAttackActivity);

	LPVOID EyePositionAddr = (LPVOID)(m_Game->m_Offsets->EyePosition.address);
	hkEyePosition.createHook(EyePositionAddr, &dEyePosition);

	LPVOID FindUseEntityAddr = (LPVOID)(m_Game->m_Offsets->FindUseEntity.address);
	hkFindUseEntity.createHook(FindUseEntityAddr, &dFindUseEntity);

	LPVOID DrawModelExecuteAddr = (LPVOID)(m_Game->m_Offsets->DrawModelExecute.address);
	hkDrawModelExecute.createHook(DrawModelExecuteAddr, &dDrawModelExecute);

	LPVOID PushRenderTargetAddr = (LPVOID)(m_Game->m_Offsets->PushRenderTargetAndViewport.address);
	hkPushRenderTargetAndViewport.createHook(PushRenderTargetAddr, &dPushRenderTargetAndViewport);

	LPVOID PopRenderTargetAddr = (LPVOID)(m_Game->m_Offsets->PopRenderTargetAndViewport.address);
	hkPopRenderTargetAndViewport.createHook(PopRenderTargetAddr, &dPopRenderTargetAndViewport);

	LPVOID VGui_PaintAddr = (LPVOID)(m_Game->m_Offsets->VGui_Paint.address);
	hkVgui_Paint.createHook(VGui_PaintAddr, &dVGui_Paint);

	LPVOID IsSplitScreenAddr = (LPVOID)(m_Game->m_Offsets->IsSplitScreen.address);
	hkIsSplitScreen.createHook(IsSplitScreenAddr, &dIsSplitScreen);

	LPVOID PrePushRenderTargetAddr = (LPVOID)(m_Game->m_Offsets->PrePushRenderTarget.address);
	hkPrePushRenderTarget.createHook(PrePushRenderTargetAddr, &dPrePushRenderTarget);

	hkLadderMoveClient.createHook((LPVOID)(m_Game->m_Offsets->LadderMoveClient.address), &dLadderMoveClient);
	hkLadderMoveServer.createHook((LPVOID)(m_Game->m_Offsets->LadderMoveServer.address), &dLadderMoveServer);
	hkDispatchParticleAttached.createHook((LPVOID)(m_Game->m_Offsets->DispatchParticleAttached.address), &dDispatchParticleAttached);
	hkMountLadder.createHook((LPVOID)(m_Game->m_Offsets->MountLadder.address), &dMountLadder);
	hkLeaveLadder.createHook((LPVOID)(m_Game->m_Offsets->LeaveLadder.address), &dLeaveLadder);
	hkShowsWeapon.createHook((LPVOID)(m_Game->m_Offsets->ShowsWeapon.address), &dShowsWeapon);
	hkShowsWeaponServer.createHook((LPVOID)(m_Game->m_Offsets->ShowsWeaponServer.address), &dShowsWeaponServer);
	hkTakeDamage.createHook((LPVOID)(m_Game->m_Offsets->TakeDamage.address), &dTakeDamage);
	hkShadowDepth.createHook((LPVOID)(m_Game->m_Offsets->ShadowDepth.address), &dShadowDepth);
	hkUpdateFlashlight.createHook((LPVOID)(m_Game->m_Offsets->UpdateFlashlight.address), &dUpdateFlashlight);
	hkReloadServer.createHook((LPVOID)(m_Game->m_Offsets->ReloadServer.address), &dReloadServer);
	hkReloadShotgunServer.createHook((LPVOID)(m_Game->m_Offsets->ReloadShotgunServer.address), &dReloadShotgunServer);
	hkReloadClient.createHook((LPVOID)(m_Game->m_Offsets->ReloadClient.address), &dReloadClient);
	hkReloadShotgunClient.createHook((LPVOID)(m_Game->m_Offsets->ReloadShotgunClient.address), &dReloadShotgunClient);

	void *clientMode = nullptr;
	while (!clientMode)
	{
		Sleep(10);
		clientMode = **(void ***)(m_Game->m_Offsets->g_pClientMode.address);
	}
	hkCreateMove.createHook( (*(void ***)clientMode)[27], dCreateMove );

	return 1;
}


ITexture *__fastcall Hooks::dGetRenderTarget(void *ecx, void *edx)
{
	ITexture *result = hkGetRenderTarget.fOriginal(ecx);
	return result;
}

static void KeepWeaponVisible(Game *game, C_BasePlayer *player);

void __fastcall Hooks::dRenderView(void *ecx, void *edx, CViewSetup &setup, CViewSetup &hudViewSetup, int nClearFlags, int whatToDraw)
{
	if (!m_VR->m_CreatedVRTextures)
		m_VR->CreateVRTextures();

	ShowQueuedEffects();
	KeepWeaponVisible(m_Game, (C_BasePlayer *)m_Game->GetClientEntity(m_Game->m_EngineClient->GetLocalPlayer()));

	IMatRenderContext *rndrContext = m_Game->m_MaterialSystem->GetRenderContext();

	CViewSetup leftEyeView = setup;
	CViewSetup rightEyeView = setup;

	// Left eye CViewSetup
	leftEyeView.x = 0;
	leftEyeView.width = m_VR->m_RenderWidth;
	leftEyeView.height = m_VR->m_RenderHeight;
	leftEyeView.fov = m_VR->m_Fov;
	leftEyeView.fovViewmodel = m_VR->m_Fov;
	leftEyeView.m_flAspectRatio = m_VR->m_Aspect;
	leftEyeView.zNear = 6;
	leftEyeView.zNearViewmodel = 1; // the scope is held right in front of the eye
	leftEyeView.origin = m_VR->GetViewOriginLeft();
	leftEyeView.angles = m_VR->GetViewAngle();

	m_VR->m_SetupOrigin = setup.origin;

	Vector hmdAngle = m_VR->GetViewAngle();
	QAngle inGameAngle(hmdAngle.x, hmdAngle.y, hmdAngle.z);
	m_Game->m_EngineClient->SetViewAngles(inGameAngle);

	// The picture inside the scope, seen along the path of the bullets
	if (m_VR->UpdateScope())
	{
		constexpr int renderViewmodelAndHud = (1 << 0) | (1 << 1);
		const int size = VR::ScopeTextureSize;
		const QAngle aim = m_VR->m_ScopeAngles;

		CViewSetup scopeView = setup;
		scopeView.x = scopeView.m_nUnscaledX = 0;
		scopeView.y = scopeView.m_nUnscaledY = 0;
		scopeView.width = scopeView.m_nUnscaledWidth = size;
		scopeView.height = scopeView.m_nUnscaledHeight = size;
		scopeView.fov = scopeView.fovViewmodel = m_VR->m_Scope.GetFov();
		scopeView.m_flAspectRatio = 1.0f;
		scopeView.zNear = 6;
		scopeView.zNearViewmodel = 99999.0f; // never show the weapon itself
		scopeView.origin = m_VR->m_ScopeOrigin;
		scopeView.angles = Vector(aim.x, aim.y, aim.z);
		CViewSetup scopeHudView = hudViewSetup;

		m_VR->m_RenderingScope = true;
		rndrContext->SetRenderTarget(m_VR->m_ScopeTexture);
		hkRenderView.fOriginal(ecx, scopeView, scopeHudView, nClearFlags, whatToDraw & ~renderViewmodelAndHud);
		m_VR->m_RenderingScope = false;
		m_PushedHud = false;
	}

	const auto leftEye = std::chrono::steady_clock::now();
	rndrContext->SetRenderTarget(m_VR->m_LeftEyeTexture);
	m_VR->BeginHandsEye(leftEyeView, false);
	m_VR->Step("left eye");
	// Both eyes share one picture of the HUD, and the last one stays
	m_SkipHudPaint = true;
	hkRenderView.fOriginal(ecx, leftEyeView, hudViewSetup, nClearFlags, whatToDraw);
	m_SkipHudPaint = false;
	m_VR->DrawHands();
	m_PushedHud = false;

	// Right eye CViewSetup
	rightEyeView.x = 0;
	rightEyeView.width = m_VR->m_RenderWidth;
	rightEyeView.height = m_VR->m_RenderHeight;
	rightEyeView.fov = m_VR->m_Fov;
	rightEyeView.fovViewmodel = m_VR->m_Fov;
	rightEyeView.m_flAspectRatio = m_VR->m_Aspect;
	rightEyeView.zNear = 6;
	rightEyeView.zNearViewmodel = 1; // the scope is held right in front of the eye
	rightEyeView.origin = m_VR->GetViewOriginRight();
	rightEyeView.angles = m_VR->GetViewAngle();

	m_VR->Step("right eye");
	rndrContext->SetRenderTarget(m_VR->m_RightEyeTexture);
	m_VR->BeginHandsEye(rightEyeView, true);
	m_SkipHudPaint = !m_VR->m_IsHudWanted && !m_Game->m_VguiSurface->IsCursorVisible();
	const auto rightEye = std::chrono::steady_clock::now();
	m_IsSecondEye = true;
	hkRenderView.fOriginal(ecx, rightEyeView, hudViewSetup, nClearFlags, whatToDraw);
	m_IsSecondEye = false;
	m_SkipHudPaint = false;
	m_VR->DrawHands();
	m_VR->m_Action.CollectBodies();
	m_VR->NoteFrame(leftEye, rightEye);
	m_VR->Step("game");

	m_VR->m_RenderedNewFrame = true;
}

bool __fastcall Hooks::dCreateMove(void *ecx, void *edx, float flInputSampleTime, CUserCmd *cmd)
{
	if (!cmd->command_number)
		return hkCreateMove.fOriginal(ecx, flInputSampleTime, cmd);

	if (m_VR->m_IsVREnabled && m_VR->m_RoomscaleActive)
	{
		Vector setupOriginToHMD = m_VR->m_SetupOriginToHMD;
		setupOriginToHMD.z = 0;
		float distance = VectorLength(setupOriginToHMD);
		if (distance > 1)
		{
			float forwardSpeed = DotProduct2D(setupOriginToHMD, m_VR->m_HmdForward);
			float sideSpeed = DotProduct2D(setupOriginToHMD, m_VR->m_HmdRight);
			cmd->forwardmove += distance * forwardSpeed;
			cmd->sidemove += distance * sideSpeed;
		}
	}

	// Hurt legs
	if (m_VR->m_IsVREnabled && m_VR->m_Life.GetStride() < 1.0f)
	{
		cmd->forwardmove *= m_VR->m_Life.GetStride();
		cmd->sidemove *= m_VR->m_Life.GetStride();
	}

	// To the ladder that a hand holds, or off it at the top. The game wants to see that the
	// player looks at it.
	float direction[2];
	if (m_VR->m_IsVREnabled && m_VR->m_Climb.GetWalk(direction))
	{
		constexpr int buttonForward = 1 << 3;
		constexpr float walkSpeed = 220.0f;
		cmd->viewangles.x = 0.0f;
		cmd->viewangles.y = atan2f(direction[1], direction[0]) * 180.0f / 3.14159265f;
		cmd->forwardmove = walkSpeed;
		cmd->sidemove = 0.0f;
		cmd->buttons |= buttonForward;
	}

	return false;
}

void __fastcall Hooks::dEndFrame(void *ecx, void *edx)
{
	return hkEndFrame.fOriginal(ecx);
}

namespace
{
	const void *viewmodels[2] = {};
	const Vector *tracerStart = nullptr; // while the game shows bullets of another gun than its own

	// The game alternates between the two pistols, and it doesn't know where they are drawn.
	// The mod shows these effects at the right one instead.
	bool IsWrongPistolEffect(const void *particleProperty)
	{
		constexpr uintptr_t particlePropertyOffset = 0x2A8; // C_BaseEntity::m_Particles
		const void *entity = reinterpret_cast<const void *>(reinterpret_cast<uintptr_t>(particleProperty) - particlePropertyOffset);
		return entity && (entity == viewmodels[0] || entity == viewmodels[1]) && g_Game->m_VR->m_IsVREnabled && g_Game->m_VR->m_Grab.HasPair(*g_Game->m_VR);
	}

	// The callers want to have the effect, so put it where nobody sees it
	constexpr int AttachWorldOrigin = 8;
	constexpr float FarAway = 16000.0f;
}

void *__fastcall Hooks::dCreateParticle(void *ecx, void *edx, const char *name, int attachType, int attachment, float x, float y, float z, int unknown)
{
	if (name && (strncmp(name, "weapon_muzzle_", 14) == 0 || strncmp(name, "weapon_shell_", 13) == 0) && IsWrongPistolEffect(ecx))
		return hkCreateParticle.fOriginal(ecx, name, AttachWorldOrigin, attachment, FarAway, FarAway, -FarAway, unknown);
	return hkCreateParticle.fOriginal(ecx, name, attachType, attachment, x, y, z, unknown);
}

void *__fastcall Hooks::dCreateParticleByIndex(void *ecx, void *edx, int index, int attachType, int attachment, float x, float y, float z, int unknown)
{
	if (IsWrongPistolEffect(ecx))
		return hkCreateParticleByIndex.fOriginal(ecx, index, AttachWorldOrigin, attachment, FarAway, FarAway, -FarAway, unknown);
	return hkCreateParticleByIndex.fOriginal(ecx, index, attachType, attachment, x, y, z, unknown);
}

void __fastcall Hooks::dCalcViewModelView(void *ecx, void *edx, void *owner, const Vector &eyePosition, const QAngle &eyeAngles)
{
	// The weapon and the arms
	if (ecx != viewmodels[0] && ecx != viewmodels[1])
	{
		viewmodels[1] = viewmodels[0];
		viewmodels[0] = ecx;
	}

	Vector vecNewOrigin = eyePosition;
	QAngle vecNewAngles = eyeAngles;

	if (m_VR->m_IsVREnabled)
	{
		vecNewOrigin = m_VR->GetRecommendedViewmodelAbsPos();
		vecNewAngles = m_VR->GetRecommendedViewmodelAbsAngle();

		if (m_VR->AreHandsVisible())
		{
			C_BasePlayer *player = (C_BasePlayer *)m_Game->GetClientEntity(m_Game->m_EngineClient->GetLocalPlayer());
			C_WeaponCSBase *weapon = player ? (C_WeaponCSBase *)player->GetActiveWeapon() : nullptr;
			const int hand = m_VR->m_Grab.GetWeaponHand();
			m_VR->m_Fit.Apply(m_VR->GetHeldTransform(hand), hand == VrHands::Hand_Left,
				!weapon || VrGrab::IsGun(weapon->GetWeaponID()), vecNewOrigin, vecNewAngles);
		}

		// The active weapon is holstered, move it out of sight
		if (m_VR->m_Grab.IsHandEmpty())
			vecNewOrigin.z -= 4096.0f;
	}

	return hkCalcViewModelView.fOriginal(ecx, owner, vecNewOrigin, vecNewAngles);
}

int Hooks::dServerFireTerrorBullets(int playerId, const Vector &vecOrigin, const QAngle &vecAngles, int a4, int a5, int a6, float a7)
{
	Vector vecNewOrigin = vecOrigin;
	QAngle vecNewAngles = vecAngles;

	// Server host
	if (m_VR->m_IsVREnabled && playerId == m_Game->m_EngineClient->GetLocalPlayer())
	{
		vecNewOrigin = m_VR->GetShotOrigin();
		vecNewAngles = m_VR->GetRightControllerAbsAngle();
		float unused[3];
		m_VR->m_Grab.OnPairShot(*m_VR, true, unused);
		const int hand = m_VR->m_Grab.GetWeaponHand();
		const int result = hkServerFireTerrorBullets.fOriginal(playerId, vecNewOrigin, vecNewAngles, a4, a5, a6, a7);
		// The client has shot before, so the gun may move now
		m_VR->m_Reload.OnShot(hand);
		m_VR->m_Feel.OnShot(*m_VR, hand);
		m_VR->m_Life.OnShot(*m_VR, hand);
		return result;
	}
	// Clients
	else if (m_Game->m_PlayersVRInfo[playerId].isUsingVR)
	{
		vecNewOrigin = m_Game->m_PlayersVRInfo[playerId].controllerPos;
		vecNewAngles = m_Game->m_PlayersVRInfo[playerId].controllerAngle;
	}

	return hkServerFireTerrorBullets.fOriginal(playerId, vecNewOrigin, vecNewAngles, a4, a5, a6, a7);
}

int Hooks::dClientFireTerrorBullets(int playerId, const Vector &vecOrigin, const QAngle &vecAngles, int a4, int a5, int a6, float a7)
{
	Vector vecNewOrigin = vecOrigin;
	QAngle vecNewAngles = vecAngles;
	
	if (m_VR->m_IsVREnabled && playerId == m_Game->m_EngineClient->GetLocalPlayer())
	{
		vecNewOrigin = m_VR->GetShotOrigin();
		vecNewAngles = m_VR->GetRightControllerAbsAngle();

		float position[3];
		if (m_VR->m_Grab.OnPairShot(*m_VR, false, position))
		{
			const Vector muzzle(position[0], position[1], position[2]);
			ShowParticle("weapon_muzzle_flash_pistol_FP", muzzle, vecNewAngles);
			tracerStart = &muzzle;
			const int result = hkClientFireTerrorBullets.fOriginal(playerId, vecNewOrigin, vecNewAngles, a4, a5, a6, a7);
			tracerStart = nullptr;
			return result;
		}
	}

	return hkClientFireTerrorBullets.fOriginal(playerId, vecNewOrigin, vecNewAngles, a4, a5, a6, a7);
}


float __fastcall Hooks::dProcessUsercmds(void *ecx, void *edx, edict_t *player, void *buf, int numcmds, int totalcmds, int dropped_packets, bool ignore, bool paused)
{
	// Function pointer for CBaseEntity::entindex
	typedef int(__thiscall *tEntindex)(void *thisptr);
	static tEntindex oEntindex = (tEntindex)(m_Game->m_Offsets->CBaseEntity_entindex.address);

	IServerUnknown * pUnknown = player->m_pUnk;
	Server_BaseEntity *pPlayer = (Server_BaseEntity*)pUnknown->GetBaseEntity();

	int index = oEntindex(pPlayer);
	m_Game->m_CurrentUsercmdID = index;

	if (m_VR->m_IsVREnabled && index == m_Game->m_EngineClient->GetLocalPlayer())
		m_VR->m_Grab.OnServerInput();

	if (index == m_Game->m_EngineClient->GetLocalPlayer() && m_Game->m_LocalServerPlayer != pPlayer)
	{
		m_Game->m_LocalServerPlayer = pPlayer;
		ForgetQueuedBullets();
	}
	float result = hkProcessUsercmds.fOriginal(ecx, player, buf, numcmds, totalcmds, dropped_packets, ignore, paused);

	// check if swinging melee wep
	if (m_Game->m_PlayersVRInfo[index].isUsingVR && m_Game->m_PlayersVRInfo[index].isMeleeing)
	{
		typedef Server_WeaponCSBase *(__thiscall *tGetActiveWep)(void *thisptr);
		static tGetActiveWep oGetActiveWep = (tGetActiveWep)(m_Game->m_Offsets->GetActiveWeapon.address);
		Server_WeaponCSBase *curWep = oGetActiveWep(pPlayer);
		
		if (curWep)
		{
			int wepID = curWep->GetWeaponID();
			if (wepID == 19) // melee weapon
			{
				if (m_Game->m_PlayersVRInfo[index].isNewSwing)
				{
					m_Game->m_PlayersVRInfo[index].isNewSwing = false;
					curWep->entitiesHitThisSwing = 0;
				}

				typedef void *(__thiscall *tGetMeleeWepInfo)(void *thisptr);
				static tGetMeleeWepInfo oGetMeleeWepInfo = (tGetMeleeWepInfo)(m_Game->m_Offsets->GetMeleeWeaponInfo.address);
				void *meleeWepInfo = oGetMeleeWepInfo(curWep);

				Vector initialForward, initialRight, initialUp;
				QAngle::AngleVectors(m_Game->m_PlayersVRInfo[index].prevControllerAngle, &initialForward, &initialRight, &initialUp);
				Vector initialMeleeDirection = VectorRotate(initialForward, initialRight, 50.0);
				VectorNormalize(initialMeleeDirection);

				Vector finalForward, finalRight, finalUp;
				QAngle::AngleVectors(m_Game->m_PlayersVRInfo[index].controllerAngle, &finalForward, &finalRight, &finalUp);
				Vector finalMeleeDirection = VectorRotate(finalForward, finalRight, 50.0);
				VectorNormalize(finalMeleeDirection);

				Vector pivot;
				CrossProduct(initialMeleeDirection, finalMeleeDirection, pivot);
				VectorNormalize(pivot);

				float swingAngle = acos(DotProduct(initialMeleeDirection, finalMeleeDirection)) * 180 / 3.14159265;

				m_Game->m_Hooks->hkGetPrimaryAttackActivity.fOriginal(curWep, meleeWepInfo); // Needed to call TestMeleeSwingCollision

				m_Game->m_PerformingMelee = true;

				Vector traceDirection = initialMeleeDirection;
				int numTraces = 10;
				float traceAngle = swingAngle / numTraces;
				for (int i = 0; i < numTraces; ++i)
				{
					traceDirection = VectorRotate(traceDirection, pivot, traceAngle);
					m_Game->m_Hooks->hkTestMeleeSwingCollisionServer.fOriginal(curWep, traceDirection);
				}

				m_Game->m_PerformingMelee = false;
			}
		}
	}
	else
	{
		m_Game->m_PlayersVRInfo[index].isNewSwing = true;
	}

	m_Game->m_PlayersVRInfo[index].prevControllerAngle = m_Game->m_PlayersVRInfo[index].controllerAngle;

	return result;
}

int Hooks::dReadUsercmd(void *buf, CUserCmd *move, CUserCmd *from)
{
	hkReadUsercmd.fOriginal(buf, move, from);

	int i = m_Game->m_CurrentUsercmdID;
	if (move->tick_count < 0) // Signal for VR CUserCmd
	{
		move->tick_count *= -1;

		if (move->command_number < 0)
		{
			move->command_number *= -1;
			m_Game->m_PlayersVRInfo[i].isMeleeing = true;
		}
		else
		{
			m_Game->m_PlayersVRInfo[i].isMeleeing = false;
		}

		m_Game->m_PlayersVRInfo[i].isUsingVR = true;
		m_Game->m_PlayersVRInfo[i].controllerAngle.x = (float)move->mousedx / 10;
		m_Game->m_PlayersVRInfo[i].controllerAngle.y = (float)move->mousedy / 10;
		m_Game->m_PlayersVRInfo[i].controllerPos.x = move->viewangles.z;
		m_Game->m_PlayersVRInfo[i].controllerPos.y = move->upmove;

		// Decode controllerAngle.z
		int rollEncoding = move->command_number / 10000000;
		move->command_number -= rollEncoding * 10000000;
		m_Game->m_PlayersVRInfo[i].controllerAngle.z = (rollEncoding * 2) - 180;

		// Decode viewangles.x
		int decodedZInt = (move->viewangles.x / 10000);
		float decodedAngle = abs((float)(move->viewangles.x - (decodedZInt * 10000)) / 10);
		decodedAngle -= 360;
		float decodedZ = (float)decodedZInt / 10;

		m_Game->m_PlayersVRInfo[i].controllerPos.z = decodedZ;

		move->viewangles.x = decodedAngle;
		move->viewangles.z = 0;
		move->upmove = 0;
	}
	else
	{
		m_Game->m_PlayersVRInfo[i].isUsingVR = false;
	}
	return 1;
}

void __fastcall Hooks::dWriteUsercmdDeltaToBuffer(void *ecx, void *edx, int a1, void *buf, int from, int to, bool isnewcommand) 
{
	return hkWriteUsercmdDeltaToBuffer.fOriginal(ecx, a1, buf, from, to, isnewcommand);
}

int Hooks::dWriteUsercmd(void *buf, CUserCmd *to, CUserCmd *from)
{
	if (m_VR->m_IsVREnabled)
	{
		CInput *m_Input = **(CInput ***)(m_Game->m_Offsets->g_pppInput.address);
		CVerifiedUserCmd *pVerifiedCommands = *(CVerifiedUserCmd **)((uintptr_t)m_Input + 0xF0);
		CVerifiedUserCmd *pVerified = &pVerifiedCommands[(to->command_number) % 150];

		// Signal to the server that this CUserCmd has VR info
		to->tick_count *= -1;

		int originalCommandNum = to->command_number;

		QAngle controllerAngles = m_VR->GetRightControllerAbsAngle();
		to->mousedx = controllerAngles.x * 10; // Strip off 2nd decimal to save bits.
		to->mousedy = controllerAngles.y * 10;
		int rollEncoding = (((int)controllerAngles.z + 180) / 2 * 10000000);
		to->command_number += rollEncoding;

		if (VectorLength(m_VR->m_RightControllerPose.TrackedDeviceVel) > 1.1 && !m_VR->m_Grab.IsHandEmpty())
		{
			to->command_number *= -1; // Signal to server that melee swing in motion
		}

		Vector controllerPos = m_VR->GetRightControllerAbsPos();
		to->viewangles.z = controllerPos.x;
		to->upmove = controllerPos.y;

		// Space in CUserCmd is tight, so encode viewangle.x and controllerPos.z together.
		// Encoding will overflow if controllerPos.z goes beyond +-21474.8
		float xAngle = to->viewangles.x;
		int encodedAngle = (xAngle + 360) * 10;
		int encoding = (int)(controllerPos.z * 10) * 10000;
		encoding += encoding < 0 ? -encodedAngle : encodedAngle;
		to->viewangles.x = encoding;

		hkWriteUsercmd.fOriginal(buf, to, from);

		to->viewangles.x = xAngle;
		to->tick_count *= -1;
		to->viewangles.z = 0;
		to->upmove = 0;
		to->command_number = originalCommandNum;

		// Must recalculate checksum for the edited CUserCmd or gunshots will sound
		// terrible in multiplayer.
		pVerified->m_cmd = *to;
		pVerified->m_crc = to->GetChecksum();
		return 1;
	}
	return hkWriteUsercmd.fOriginal(buf, to, from);
}

void Hooks::dAdjustEngineViewport(int &x, int &y, int &width, int &height)
{
	hkAdjustEngineViewport.fOriginal(x, y, width, height);
}

void Hooks::dViewport(void *ecx, void *edx, int x, int y, int width, int height)
{
	hkViewport.fOriginal(ecx, x, y, width, height);
}

void Hooks::dGetViewport(void *ecx, void *edx, int &x, int &y, int &width, int &height)
{
	hkGetViewport.fOriginal(ecx, x, y, width, height);
}

int Hooks::dTestMeleeSwingCollisionClient(void *ecx, void *edx, Vector const &vec)
{
	return hkTestMeleeSwingCollisionClient.fOriginal(ecx, vec);
}

int Hooks::dTestMeleeSwingCollisionServer(void *ecx, void *edx, Vector const &vec)
{
	return hkTestMeleeSwingCollisionServer.fOriginal(ecx, vec);
}

void Hooks::dDoMeleeSwingServer(void *ecx, void *edx)
{
	return hkDoMeleeSwingServer.fOriginal(ecx);
}

void Hooks::dStartMeleeSwingServer(void *ecx, void *edx, void *player, bool a3)
{
	return hkStartMeleeSwingServer.fOriginal(ecx, player, a3);
}

int Hooks::dPrimaryAttackServer(void *ecx, void *edx)
{
	return hkPrimaryAttackServer.fOriginal(ecx);
}

void Hooks::dItemPostFrameServer(void *ecx, void *edx)
{
	hkItemPostFrameServer.fOriginal(ecx);
}

namespace
{
	struct FiredBullets
	{
		int weaponID;
		Vector origin;
		QAngle angles;
		int seed;
		Vector muzzle;
	};
	struct QueuedSound
	{
		const char *wave;
		float volume;
	};
	struct QueuedParticle
	{
		const char *name;
		Vector origin;
		QAngle angles;
	};
	// The server part does the damage, the client part everything that can be seen: impacts,
	// blood, tracers. The game itself splits it the same way.
	std::vector<FiredBullets> serverBullets;
	std::vector<FiredBullets> clientBullets;
	std::vector<QueuedParticle> queuedParticles;
	std::vector<QueuedSound> queuedSounds;

	// IRecipientFilter of the engine, for the local player
	class LocalPlayerFilter
	{
	public:
		explicit LocalPlayerFilter(int player) : m_Player(player) {}
		virtual ~LocalPlayerFilter() {}
		virtual bool IsReliable() const { return false; }
		virtual bool IsInitMessage() const { return false; }
		virtual int GetRecipientCount() const { return 1; }
		virtual int GetRecipientIndex(int slot) const { return slot == 0 ? m_Player : -1; }

	private:
		int m_Player;
	};
}

void Hooks::PlayGunSound(const char *wave, float volume)
{
	if (queuedSounds.size() < 8)
		queuedSounds.push_back({ wave, volume });
}

void Hooks::dCreateTracer(const Vector &start, const Vector &end, int entity, int attachment, float velocity, bool whiz, const char *effect, int particle)
{
	// The game always starts them at the active weapon
	if (tracerStart)
		return hkCreateTracer.fOriginal(*tracerStart, end, 0, -1, velocity, whiz, effect, particle);
	hkCreateTracer.fOriginal(start, end, entity, attachment, velocity, whiz, effect, particle);
}

void Hooks::FireBullets(int weaponID, const Vector &origin, const QAngle &angles, int seed, const Vector &muzzle)
{
	const FiredBullets shot = { weaponID, origin, angles, seed, muzzle };
	// Nobody took them, e.g. because of a carried gas can. Don't let them all go off later.
	if (serverBullets.size() >= 4)
		serverBullets.clear();
	if (clientBullets.size() >= 4)
		clientBullets.clear();
	serverBullets.push_back(shot);
	clientBullets.push_back(shot);
}

void Hooks::ForgetQueuedBullets()
{
	serverBullets.clear();
}

void Hooks::ShowParticle(const char *name, const Vector &origin, const QAngle &angles)
{
	if (queuedParticles.size() < 16)
		queuedParticles.push_back({ name, origin, angles });
}

void Hooks::ShowQueuedEffects()
{
	typedef void(__cdecl *tDispatchParticleEffect)(const char *name, const Vector &origin, const QAngle &angles, int attachType, void *entity, int splitScreenSlot);
	static tDispatchParticleEffect oDispatchParticleEffect = (tDispatchParticleEffect)(m_Game->m_Offsets->DispatchParticleEffect.address);

	std::vector<FiredBullets> bullets;
	bullets.swap(clientBullets);
	for (const FiredBullets &shot : bullets)
	{
		tracerStart = &shot.muzzle;
		hkClientFireTerrorBullets.fOriginal(m_Game->m_EngineClient->GetLocalPlayer(), shot.origin, shot.angles, shot.weaponID, 0, shot.seed, 0.0f);
		tracerStart = nullptr;
	}

	// The game's own sound comes from the player on CHAN_WEAPON, where the two guns would cut
	// each other off. Sounds of anything else are quieter than the player's own ones.
	typedef void(__thiscall *tEmitSound)(void *thisptr, const LocalPlayerFilter &filter, int entity, int channel, const char *sample, float volume, int soundLevel,
		int flags, int pitch, const Vector *origin, const Vector *direction, void *origins, bool updatePositions, float soundTime, int speaker);
	static void *engineSound = m_Game->GetInterface("engine.dll", "IEngineSoundClient003");
	if (engineSound && !queuedSounds.empty())
	{
		const tEmitSound emitSound = (*reinterpret_cast<tEmitSound **>(engineSound))[5];
		const int player = m_Game->m_EngineClient->GetLocalPlayer();
		const LocalPlayerFilter filter(player);
		const Vector origin = m_VR->GetViewOriginLeft();
		constexpr int channelAuto = 0;
		constexpr int soundLevel = 80;
		for (const QueuedSound &sound : queuedSounds)
			emitSound(engineSound, filter, player, channelAuto, sound.wave, sound.volume, soundLevel, 0, 97 + rand() % 7, &origin, nullptr, nullptr, true, 0.0f, -1);
	}
	queuedSounds.clear();

	for (const QueuedParticle &particle : queuedParticles)
		oDispatchParticleEffect(particle.name, particle.origin, particle.angles, 0, nullptr, -1);
	queuedParticles.clear();
}

void __fastcall Hooks::dStartLagCompensation(void *ecx, void *edx, void *player, int type, const Vector *origin, const QAngle *angles, float range)
{
	// The game shuts down if somebody shoots or swings outside of a command. There is nothing
	// to compensate then, and finishing without having started does nothing.
	static const int commandOffset = *(int *)(m_Game->m_Offsets->PlayerCurrentCommand.address);
	if (player && !*reinterpret_cast<void **>(static_cast<char *>(player) + commandOffset))
	{
		static int logged = 0;
		if (logged < 10)
		{
			++logged;
			Game::logMsg("[Hooks] lag compensation without a command, type %d, local player %d", type, player == m_Game->m_LocalServerPlayer ? 1 : 0);
		}
		return;
	}
	hkStartLagCompensation.fOriginal(ecx, player, type, origin, angles, range);
}

void __fastcall Hooks::dPlayerItemPostFrameServer(void *ecx, void *edx)
{
	hkPlayerItemPostFrameServer.fOriginal(ecx);

	// The server only allows shooting while it runs the player's commands, and this is part of
	// that. ProcessUsercmds is too early, it just puts them into a queue.
	if (serverBullets.empty() || ecx != m_Game->m_LocalServerPlayer)
		return;
	std::vector<FiredBullets> bullets;
	bullets.swap(serverBullets);
	for (const FiredBullets &shot : bullets)
		hkServerFireTerrorBullets.fOriginal(m_Game->m_EngineClient->GetLocalPlayer(), shot.origin, shot.angles, shot.weaponID, 0, shot.seed, 0.0f);

	static int logged = 0;
	if (logged < 5)
	{
		++logged;
		Game::logMsg("[Grab] server fired %d shot(s) of the other hand", static_cast<int>(bullets.size()));
	}
}

namespace
{
	// Runs the game's ladder movement for the local player, with the speed of the hands
	bool MoveOnLadder(void *movement, bool isServer)
	{
		const auto original = [&] { return isServer ? Hooks::hkLadderMoveServer.fOriginal(movement) : Hooks::hkLadderMoveClient.fOriginal(movement); };
		Game *game = g_Game;
		if (!game->m_VR->m_IsVREnabled || !game->m_VR->m_Climb.m_IsEnabled || !game->m_VR->m_Grab.IsManaged())
			return original();

		// CGameMovement, CMoveData and the player's m_MoveType
		constexpr uintptr_t playerOffset = 4, dataOffset = 8, velocityOffset = 0x40, originOffset = 0x9C;
		const uintptr_t moveTypeOffset = isServer ? 0x172 : 0x144;
		constexpr char moveTypeLadder = 9;
		char *player = *reinterpret_cast<char **>(static_cast<char *>(movement) + playerOffset);
		char *data = *reinterpret_cast<char **>(static_cast<char *>(movement) + dataOffset);
		const void *local = isServer ? game->m_LocalServerPlayer : static_cast<const void *>(game->GetClientEntity(game->m_EngineClient->GetLocalPlayer()));
		if (!player || !data || player != local)
			return original();

		const VrClimb &climb = game->m_VR->m_Climb;
		const float *origin = reinterpret_cast<const float *>(data + originOffset);
		// The game knows how to move on ladders without gravity, an edge that a hand holds is the same
		float ledge[3];
		if (climb.GetLedgeVelocity(ledge))
		{
			player[moveTypeOffset] = moveTypeLadder;
			memcpy(data + velocityOffset, ledge, sizeof(ledge));
			return true;
		}
		if (player[moveTypeOffset] != moveTypeLadder && !climb.CanMount(origin))
			return false;
		const bool isOnLadder = original();
		if (isOnLadder && player[moveTypeOffset] == moveTypeLadder)
		{
			climb.AdjustVelocity(origin, reinterpret_cast<float *>(data + velocityOffset));
			if (isServer)
			{
				typedef void *(__thiscall *tGetActiveWeapon)(void *thisptr);
				typedef void(__thiscall *tSetWeaponVisible)(void *thisptr, bool isVisible);
				void *weapon = reinterpret_cast<tGetActiveWeapon>(game->m_Offsets->GetActiveWeapon.address)(player);
				if (weapon)
					reinterpret_cast<tSetWeaponVisible>(game->m_Offsets->SetWeaponVisible.address)(weapon, true);
			}
		}
		return isOnLadder;
	}
}

bool Hooks::dLadderMoveClient(void *ecx, void *edx)
{
	return MoveOnLadder(ecx, false);
}

bool Hooks::dLadderMoveServer(void *ecx, void *edx)
{
	return MoveOnLadder(ecx, true);
}

// The game puts the weapon away on ladders. With real hands one holds on and the other can shoot.
static bool isWeaponKept = false;

void Hooks::dMountLadder(void *ecx, void *edx)
{
	if (ecx == m_Game->m_LocalServerPlayer && m_VR->m_IsVREnabled && m_VR->m_Climb.m_IsEnabled && m_VR->m_Grab.IsManaged())
	{
		isWeaponKept = true;
		return;
	}
	hkMountLadder.fOriginal(ecx);
}

void Hooks::dLeaveLadder(void *ecx, void *edx)
{
	if (ecx == m_Game->m_LocalServerPlayer && isWeaponKept)
	{
		isWeaponKept = false;
		return;
	}
	hkLeaveLadder.fOriginal(ecx);
}

namespace
{
	// On a ladder the game thinks that both hands are needed. It is told that the player walks.
	template <typename Original>
	bool ShowsWeapon(void *player, const void *local, uintptr_t moveTypeOffset, const Original &original)
	{
		constexpr char moveTypeWalk = 2, moveTypeLadder = 9;
		const VR *vr = g_Game->m_VR;
		char *moveType = player ? static_cast<char *>(player) + moveTypeOffset : nullptr;
		if (!moveType || *moveType != moveTypeLadder || player != local || !vr->m_IsVREnabled || !vr->m_Climb.m_IsEnabled || !vr->m_Grab.IsManaged())
			return original();
		*moveType = moveTypeWalk;
		const bool isShown = original();
		*moveType = moveTypeLadder;
		return isShown;
	}
}

// Something in the game still hides the weapon on ladders until it is fired
static void KeepWeaponVisible(Game *game, C_BasePlayer *player)
{
	constexpr uintptr_t moveTypeOffset = 0x144, viewmodelOffset = 0x1410, effectsOffset = 0xE0, modelOffset = 0x60;
	constexpr char moveTypeLadder = 9;
	constexpr unsigned int noDraw = 0x20, entryMask = 0xFFF;
	static bool wasOnLadder = false;
	static int logged = 0;
	const VR *vr = game->m_VR;
	const char *bytes = reinterpret_cast<const char *>(player);
	const bool isOnLadder = player && vr->m_IsVREnabled && bytes[moveTypeOffset] == moveTypeLadder && vr->m_Climb.m_IsEnabled && vr->m_Grab.IsManaged();
	if (isOnLadder != wasOnLadder)
		logged = 0;
	wasOnLadder = isOnLadder;
	if (!isOnLadder)
		return;

	const unsigned int handle = *reinterpret_cast<const unsigned int *>(bytes + viewmodelOffset);
	char *viewmodel = handle == 0xFFFFFFFF ? nullptr : reinterpret_cast<char *>(game->GetClientEntity(static_cast<int>(handle & entryMask)));
	if (!viewmodel)
		return;
	unsigned int &effects = *reinterpret_cast<unsigned int *>(viewmodel + effectsOffset);
	const bool isHidden = (effects & noDraw) != 0;
	if (logged == 0 || (isHidden && logged < 4))
	{
		++logged;
		Game::logMsg("[Climb] viewmodel effects %x, model %d, hand empty %d", effects,
			*reinterpret_cast<void *const *>(viewmodel + modelOffset) ? 1 : 0, vr->m_Grab.IsHandEmpty() ? 1 : 0);
	}
	if (!isHidden)
		return;
	effects &= ~noDraw;
	typedef void(__thiscall *tUpdateVisibility)(void *thisptr);
	reinterpret_cast<tUpdateVisibility>(game->m_Offsets->UpdateVisibility.address)(viewmodel);
}

bool Hooks::dShowsWeapon(void *ecx, void *edx, void *player)
{
	return ShowsWeapon(player, m_Game->GetClientEntity(m_Game->m_EngineClient->GetLocalPlayer()), 0x144, [&] { return hkShowsWeapon.fOriginal(ecx, player); });
}

bool Hooks::dShowsWeaponServer(void *ecx, void *edx, void *player)
{
	return ShowsWeapon(player, m_Game->m_LocalServerPlayer, 0x172, [&] { return hkShowsWeaponServer.fOriginal(ecx, player); });
}

// The shadows of the flashlights, the same for both eyes. The game would draw them for each.
void __fastcall Hooks::dShadowDepth(void *ecx, void *edx, const void *view)
{
	if (m_IsSecondEye && m_VR->m_AreShadowsShared)
		return;
	hkShadowDepth.fOriginal(ecx, view);
}

int Hooks::dTakeDamage(void *ecx, void *edx, const void *info)
{
	constexpr uintptr_t attackerOffset = 0x34; // CTakeDamageInfo::m_hAttacker
	constexpr uintptr_t typeOffset = 0x48;     // CTakeDamageInfo::m_bitsDamageType
	constexpr int burnType = 1 << 3;
	constexpr unsigned int entryMask = 0xFFF;  // of an entity handle
	if (info && ecx == m_Game->m_LocalServerPlayer)
	{
		const unsigned int attacker = *reinterpret_cast<const unsigned int *>(static_cast<const char *>(info) + attackerOffset);
		if (attacker != 0xFFFFFFFF && m_VR->m_Action.IsHeld(static_cast<int>(attacker & entryMask)))
			return 0;
		if (attacker != 0xFFFFFFFF && m_VR->m_IsVREnabled && m_VR->m_Life.IsShielded(*m_VR, *m_Game, static_cast<int>(attacker & entryMask)))
			return 0;
		if (*reinterpret_cast<const int *>(static_cast<const char *>(info) + typeOffset) & burnType)
			m_VR->m_Life.OnBurnt();
	}
	else if (info && ecx && m_VR->m_IsVREnabled && (m_VR->m_Action.IsHoldingZombie() || m_VR->m_Action.HasBomb()))
	{
		// The bots don't shoot at what the player has in his hand
		constexpr int fireOrBlast = 1 << 3 | 1 << 6;
		typedef const unsigned int *(__thiscall *tGetRefEHandle)(const void *thisptr);
		const unsigned int *handle = (*reinterpret_cast<tGetRefEHandle *const *>(ecx))[2](ecx);
		const unsigned int attacker = *reinterpret_cast<const unsigned int *>(static_cast<const char *>(info) + attackerOffset);
		const int type = *reinterpret_cast<const int *>(static_cast<const char *>(info) + typeOffset);
		// The one with a bomb in his mouth only dies from that. A push is allowed too.
		constexpr int push = 1 << 25;
		const bool isBombBlast = type == 1 << 6 || (type & push) != 0;
		if (handle && !isBombBlast && m_VR->m_Action.IsBomb(static_cast<int>(*handle & entryMask)))
			return 0;
		if (handle && attacker != 0xFFFFFFFF && !(type & fireOrBlast) && m_VR->m_Action.IsHeldNow(static_cast<int>(*handle & entryMask)))
		{
			const unsigned int *player = m_Game->m_LocalServerPlayer ? (*reinterpret_cast<tGetRefEHandle *const *>(m_Game->m_LocalServerPlayer))[2](m_Game->m_LocalServerPlayer) : nullptr;
			if (player && *player != attacker)
				return 0;
		}
	}
	return hkTakeDamage.fOriginal(ecx, info);
}

const char *Hooks::GetNetworkClass(int entity)
{
	void *networkable = m_Game->m_ClientEntityList->GetClientNetworkable(entity);
	if (!networkable)
		return nullptr;
	// IClientNetworkable::GetClientClass, the third thing in there is the name
	typedef const char *const *(__thiscall *tGetClientClass)(void *thisptr);
	const char *const *clientClass = (*reinterpret_cast<tGetClientClass **>(networkable))[1](networkable);
	return clientClass ? clientClass[2] : nullptr;
}

namespace
{
	typedef const Vector &(__thiscall *tGetRenderOrigin)(const void *renderable);
	typedef const QAngle &(__thiscall *tGetRenderAngles)(const void *renderable);
	typedef void(__thiscall *tGetColorModulation)(const void *renderable, float *color);
	// IClientRenderable
	constexpr int renderOriginIndex = 1;
	constexpr int renderAnglesIndex = 2;
	constexpr int colorModulationIndex = 11;
	constexpr int renderableOffset = 4; // of entities

	tGetRenderOrigin oZombieOrigin = nullptr;
	tGetRenderAngles oZombieAngles = nullptr;
	constexpr int numBodyClasses = 3;
	tGetRenderOrigin oBodyOrigin[numBodyClasses] = {};
	tGetColorModulation oBodyColor[numBodyClasses] = {};

	const void *ToEntity(const void *renderable)
	{
		return static_cast<const char *>(renderable) - renderableOffset;
	}

	tGetRenderOrigin oPropOrigin = nullptr;
	tGetRenderAngles oPropAngles = nullptr;

	const Vector &__fastcall dPropOrigin(const void *ecx, void *edx)
	{
		const Vector *held = Hooks::m_VR->m_Action.GetArmOrigin(ToEntity(ecx));
		if (!held)
			held = Hooks::m_VR->m_Radio.GetOrigin(ToEntity(ecx));
		return held ? *held : oPropOrigin(ecx);
	}

	const QAngle &__fastcall dPropAngles(const void *ecx, void *edx)
	{
		const QAngle *held = Hooks::m_VR->m_Action.GetArmAngles(ToEntity(ecx));
		if (!held)
			held = Hooks::m_VR->m_Radio.GetAngles(ToEntity(ecx));
		return held ? *held : oPropAngles(ecx);
	}

	tGetRenderOrigin oThingOrigin = nullptr;
	tGetRenderAngles oThingAngles = nullptr;

	const Vector &__fastcall dThingOrigin(const void *ecx, void *edx)
	{
		const Vector *held = Hooks::m_VR->m_Radio.GetOrigin(ToEntity(ecx));
		return held ? *held : oThingOrigin(ecx);
	}

	const QAngle &__fastcall dThingAngles(const void *ecx, void *edx)
	{
		const QAngle *held = Hooks::m_VR->m_Radio.GetAngles(ToEntity(ecx));
		return held ? *held : oThingAngles(ecx);
	}

	typedef bool(__thiscall *tSetupBones)(const void *renderable, HandMatrix *bones, int maxBones, int mask, float time);
	constexpr int setupBonesIndex = 13;
	tSetupBones oBodyBones[numBodyClasses] = {};

	template <int Class>
	bool __fastcall dBodyBones(const void *ecx, void *edx, HandMatrix *bones, int maxBones, int mask, float time)
	{
		const bool result = oBodyBones[Class](ecx, bones, maxBones, mask, time);
		if (result)
			Hooks::m_VR->m_Action.HideTorn(ToEntity(ecx), bones, maxBones);
		return result;
	}

	const Vector &__fastcall dZombieOrigin(const void *ecx, void *edx)
	{
		const Vector *held = Hooks::m_VR->m_Action.GetZombieOrigin(ToEntity(ecx));
		return held ? *held : oZombieOrigin(ecx);
	}

	const QAngle &__fastcall dZombieAngles(const void *ecx, void *edx)
	{
		const QAngle *held = Hooks::m_VR->m_Action.GetZombieAngles(ToEntity(ecx));
		return held ? *held : oZombieAngles(ecx);
	}

	template <int Class>
	const Vector &__fastcall dBodyOrigin(const void *ecx, void *edx)
	{
		Hooks::m_VR->m_Action.NoteBody(ToEntity(ecx));
		return oBodyOrigin[Class](ecx);
	}

	template <int Class>
	void __fastcall dBodyColor(const void *ecx, void *edx, float *color)
	{
		Hooks::m_VR->m_Action.NoteBody(ToEntity(ecx));
		oBodyColor[Class](ecx, color);
	}

	template <typename T>
	void Replace(const void *table, int index, T &original, const void *replacement)
	{
		void **entry = static_cast<void **>(const_cast<void *>(table)) + index;
		DWORD protection = 0;
		if (!VirtualProtect(entry, sizeof(*entry), PAGE_READWRITE, &protection))
			return;
		original = reinterpret_cast<T>(*entry);
		*entry = const_cast<void *>(replacement);
		VirtualProtect(entry, sizeof(*entry), protection, &protection);
	}

	template <int Class>
	void WatchBody(const char *typeName)
	{
		const void *table = Hooks::FindClientTable(typeName, renderableOffset);
		if (!table)
			return;
		Replace(table, renderOriginIndex, oBodyOrigin[Class], reinterpret_cast<const void *>(&dBodyOrigin<Class>));
		Replace(table, colorModulationIndex, oBodyColor[Class], reinterpret_cast<const void *>(&dBodyColor<Class>));
		Replace(table, setupBonesIndex, oBodyBones[Class], reinterpret_cast<const void *>(&dBodyBones<Class>));
	}
}

void Hooks::WatchZombies()
{
	const void *table = FindClientTable(".?AVC_Infected@@", renderableOffset);
	if (table)
	{
		Replace(table, renderOriginIndex, oZombieOrigin, reinterpret_cast<const void *>(&dZombieOrigin));
		Replace(table, renderAnglesIndex, oZombieAngles, reinterpret_cast<const void *>(&dZombieAngles));
	}
	if (const void *props = FindClientTable(".?AVC_DynamicProp@@", renderableOffset))
	{
		Replace(props, renderOriginIndex, oPropOrigin, reinterpret_cast<const void *>(&dPropOrigin));
		Replace(props, renderAnglesIndex, oPropAngles, reinterpret_cast<const void *>(&dPropAngles));
	}
	if (const void *things = FindClientTable(".?AVC_PhysicsProp@@", renderableOffset))
	{
		Replace(things, renderOriginIndex, oThingOrigin, reinterpret_cast<const void *>(&dThingOrigin));
		Replace(things, renderAnglesIndex, oThingAngles, reinterpret_cast<const void *>(&dThingAngles));
	}
	WatchBody<0>(".?AVC_InfectedRagdoll@@");
	WatchBody<1>(".?AVC_ClientRagdoll2@@");
	WatchBody<2>(".?AVC_ClientRagdoll@@");
}

const Vector &Hooks::GetRenderOrigin(const void *entity)
{
	static const Vector none(0.0f, 0.0f, 0.0f);
	return oZombieOrigin ? oZombieOrigin(static_cast<const char *>(entity) + renderableOffset) : none;
}

const QAngle &Hooks::GetRenderAngles(const void *entity)
{
	static const QAngle none(0.0f, 0.0f, 0.0f);
	return oZombieAngles ? oZombieAngles(static_cast<const char *>(entity) + renderableOffset) : none;
}

const void *Hooks::FindClientTable(const char *typeName, unsigned int offset)
{
	const char *module = reinterpret_cast<const char *>(GetModuleHandleA("client.dll"));
	if (!module)
		return nullptr;
	const IMAGE_NT_HEADERS *headers = reinterpret_cast<const IMAGE_NT_HEADERS *>(module + reinterpret_cast<const IMAGE_DOS_HEADER *>(module)->e_lfanew);
	const IMAGE_SECTION_HEADER *sections = IMAGE_FIRST_SECTION(headers);
	const int numSections = headers->FileHeader.NumberOfSections;
	const size_t nameLength = strlen(typeName) + 1;

	// The name is part of the type descriptor, which the object locator points to, which is in
	// front of the table. All of them are data.
	const auto find = [&](const void *wanted, size_t size, const auto &accept) -> const char *
	{
		for (int i = 0; i < numSections; ++i)
		{
			if (sections[i].Characteristics & IMAGE_SCN_MEM_EXECUTE || !(sections[i].Characteristics & IMAGE_SCN_MEM_READ))
				continue;
			const char *start = module + sections[i].VirtualAddress;
			const char *end = start + std::min<size_t>(sections[i].Misc.VirtualSize, sections[i].SizeOfRawData) - size;
			for (const char *at = start; at <= end; at += 4)
			{
				if (memcmp(at, wanted, size) == 0 && accept(at))
					return at;
			}
		}
		return nullptr;
	};
	const char *name = find(typeName, nameLength, [](const char *) { return true; });
	if (!name)
		return nullptr;
	const char *type = name - 8;
	const char *reference = find(&type, sizeof(type), [offset](const char *at)
	{
		const DWORD *locator = reinterpret_cast<const DWORD *>(at) - 3;
		return locator[0] == 0 && locator[1] == offset;
	});
	const char *locator = reference ? reference - 12 : nullptr;
	const char *entry = locator ? find(&locator, sizeof(locator), [](const char *) { return true; }) : nullptr;
	Game::logMsg("[Hooks] %s table %s", typeName, entry ? "found" : "not found");
	return entry ? entry + 4 : nullptr;
}

// The player's flashlight is on the gun
void Hooks::dUpdateFlashlight(void *ecx, void *edx, int entity, const Vector &origin, const Vector &forward, const Vector &right, const Vector &up, float fov, float farZ, float linearAttenuation, bool castsShadows, const char *texture)
{
	Vector gunOrigin, gunForward, gunRight, gunUp;
	if (entity == m_Game->m_EngineClient->GetLocalPlayer() && m_VR->GetGunLight(gunOrigin, gunForward, gunRight, gunUp))
		return hkUpdateFlashlight.fOriginal(ecx, entity, gunOrigin, gunForward, gunRight, gunUp, fov, farZ, linearAttenuation, castsShadows, texture);
	hkUpdateFlashlight.fOriginal(ecx, entity, origin, forward, right, up, fov, farZ, linearAttenuation, castsShadows, texture);
}

void Hooks::dDispatchParticleAttached(const char *name, int attachType, void *entity, const char *attachment, bool reset, int splitScreenSlot)
{
	// The game shows molotovs burning all the time. They have to be lit first, until then it
	// tries again.
	if (name && m_VR->m_IsVREnabled && (strncmp(name, "weapon_molotov_fp", 17) == 0 || strcmp(name, "weapon_pipebomb_fuse_fp") == 0))
	{
		const int hand = m_VR->m_Grab.GetWeaponHand();
		if (m_VR->m_Touch.m_AreItemsEnabled && m_VR->m_Grab.IsManaged() && !m_VR->m_Touch.IsLit(*m_VR, hand))
			return;
	}
	hkDispatchParticleAttached.fOriginal(name, attachType, entity, attachment, reset, splitScreenSlot);
}

namespace
{
	// The player's own guns are reloaded by hand. The game also wants to do it while a gun is
	// being drawn, when it isn't known yet as the active one, so only the gun itself counts.
	bool IsReloadBlocked(void *weapon, bool isServer)
	{
		constexpr uintptr_t ownerOffset[2] = { 0x958, 0x13E8 }, needsFillOffset = 0x17DE;
		constexpr unsigned int entryMask = 0xFFF;
		constexpr int serverWeaponID = 397; // CWeaponCSBase::GetWeaponID
		Game *game = g_Game;
		if (!weapon || !game->m_VR->m_IsVREnabled || (isServer && !game->m_LocalServerPlayer))
			return false;
		const unsigned int owner = *reinterpret_cast<const unsigned int *>(static_cast<const char *>(weapon) + ownerOffset[isServer]);
		if (owner == 0xFFFFFFFF || static_cast<int>(owner & entryMask) != game->m_EngineClient->GetLocalPlayer())
			return false;
		typedef int(__thiscall *tGetWeaponID)(void *thisptr);
		const int weaponID = isServer ? (*reinterpret_cast<tGetWeaponID *const *>(weapon))[serverWeaponID](weapon)
			: static_cast<int>(static_cast<C_WeaponCSBase *>(weapon)->GetWeaponID());
		if (!game->m_VR->m_Reload.IsBlocking(weaponID))
			return false;
		// Or it gets another magazine's bullets every time it's drawn
		if (isServer)
			static_cast<char *>(weapon)[needsFillOffset] = 0;
		return true;
	}
}

bool Hooks::dReloadServer(void *ecx, void *edx)
{
	return IsReloadBlocked(ecx, true) ? false : hkReloadServer.fOriginal(ecx);
}

bool Hooks::dReloadShotgunServer(void *ecx, void *edx)
{
	return IsReloadBlocked(ecx, true) ? false : hkReloadShotgunServer.fOriginal(ecx);
}

bool Hooks::dReloadClient(void *ecx, void *edx)
{
	return IsReloadBlocked(ecx, false) ? false : hkReloadClient.fOriginal(ecx);
}

bool Hooks::dReloadShotgunClient(void *ecx, void *edx)
{
	return IsReloadBlocked(ecx, false) ? false : hkReloadShotgunClient.fOriginal(ecx);
}

int Hooks::dGetPrimaryAttackActivity(void *ecx, void *edx, void *meleeInfo)
{
	return hkGetPrimaryAttackActivity.fOriginal(ecx, meleeInfo);
}

namespace
{
	// Checks the class of a server entity using its MSVC run-time type information.
	bool IsWeaponOnGround(void *entity)
	{
		struct TypeDescriptor { void *vtable; void *spare; char name[1]; };
		struct BaseClassDescriptor { TypeDescriptor *type; };
		struct ClassHierarchy { DWORD signature; DWORD attributes; DWORD numBases; BaseClassDescriptor **bases; };
		struct ObjectLocator { DWORD signature; DWORD offset; DWORD constructorOffset; TypeDescriptor *type; ClassHierarchy *hierarchy; };

		const ObjectLocator *locator = (*(const ObjectLocator ***)entity)[-1];
		const auto isA = [locator](const char *className)
		{
			for (DWORD i = 0; i < locator->hierarchy->numBases; ++i)
			{
				if (strcmp(locator->hierarchy->bases[i]->type->name, className) == 0)
					return true;
			}
			return false;
		};

		if (isA(".?AVCWeaponSpawn@@"))
			return !isA(".?AVCWeaponAmmoSpawn@@") && !isA(".?AVCWeapongascanSpawn@@") && !isA(".?AVCWeaponScavengeItemSpawn@@");
		return isA(".?AVCBaseCombatWeapon@@") && !isA(".?AVCCarriedProp@@");
	}
}

// Weapons and items are picked up by hand, the use button is only for everything else.
void *Hooks::dFindUseEntity(void *ecx, void *edx, float radius, float dotLimit, float defaultDotLimit, void *traceResult, void *extra)
{
	void *entity = hkFindUseEntity.fOriginal(ecx, radius, dotLimit, defaultDotLimit, traceResult, extra);
	if (!entity || !m_VR->m_Grab.IsManaged())
		return entity;

	typedef int(__thiscall *tEntindex)(void *thisptr);
	static tEntindex oEntindex = (tEntindex)(m_Game->m_Offsets->CBaseEntity_entindex.address);
	if (oEntindex(ecx) != m_Game->m_EngineClient->GetLocalPlayer())
		return entity;

	return IsWeaponOnGround(entity) ? nullptr : entity;
}

Vector *Hooks::dEyePosition(void *ecx, void *edx, Vector *eyePos)
{
	Vector *result = hkEyePosition.fOriginal(ecx, eyePos);

	if (m_Game->m_PerformingMelee)
	{
		int i = m_Game->m_CurrentUsercmdID;
		*result = m_Game->m_PlayersVRInfo[i].controllerPos;
	}

	return result;
}

namespace
{
	// Draws a model that isn't the one that the game is drawing right now
	void DrawItemModel(void *modelRender, void *state, const ModelRenderInfo_t &info, const VrFit::Model &model, const std::vector<HandMatrix> &bones, const Vector &origin)
	{
		// The engine reads the bones as aligned vectors
		alignas(16) static HandMatrix alignedBones[128];
		if (bones.empty() || bones.size() > 128)
			return;
		memcpy(alignedBones, bones.data(), bones.size() * sizeof(HandMatrix));

		// Same as for the active weapon, except for the model: studiohdr_t, studiohwdata_t
		void *itemState[16];
		memcpy(itemState, state, sizeof(itemState));
		itemState[0] = const_cast<char *>(model.header);
		itemState[1] = const_cast<void *>(model.hardwareData);
		ModelRenderInfo_t itemInfo = info;
		itemInfo.pModel = model.model;
		itemInfo.skin = model.skin;
		itemInfo.body = model.body;
		itemInfo.origin = origin;
		Hooks::hkDrawModelExecute.fOriginal(modelRender, itemState, itemInfo, alignedBones);
	}

	// The game only draws the active weapon, everything else in the hands is drawn along
	// with it. Returns true if that included the active weapon itself.
	bool DrawHeldItems(void *modelRender, void *state, const ModelRenderInfo_t &info, const VrFit::Model &active)
	{
		VR *vr = g_Game->m_VR;
		bool hasDrawnActive = false;

		for (int hand = 0; hand < VrHands::Hand_Count; ++hand)
		{
			const VrGrab::HandState &held = vr->m_Grab.GetHand(hand);
			if (held.GetSlot() == Holster::None)
				continue;

			// The active one is already in the right place, unless it's a pair of pistols
			const bool isActive = vr->m_Grab.IsActive(hand);
			const VrFit::Model *model = vr->m_Fit.GetItemModel(vr->m_Grab.GetItemId(hand));
			if (isActive && (!model || model == &active))
			{
				if (!active.isPair)
					continue;
				model = &active;
			}
			if (!model)
				continue;

			VrFit::Part part = VrFit::Part::All;
			if (model->isPair)
				part = vr->m_Fit.GetPairPart(held.hasSecondPistol);

			static std::vector<HandMatrix> bones;
			const bool isGun = held.isGun || held.hasSecondPistol;
			// Pistols never move in the hand, their slides are moved by the mod
			const bool isStill = model != &active || vr->m_Reload.IsPistol(hand);
			if (!vr->m_Fit.Pose(*model, isStill, vr->GetHeldTransform(hand), hand == VrHands::Hand_Left, isGun, part, bones) || bones.size() > 128)
				continue;
			if (!isStill && vr->m_Reload.IsManual(hand))
				vr->m_Fit.HoldStill(*model, vr->GetHeldTransform(hand), hand == VrHands::Hand_Left, part, bones);
			if (held.reloadProgress >= 0.0f && model != &active)
			{
				// Down from the barrel, see VrFit::Pose
				const HandMatrix transform = vr->GetHeldTransform(hand);
				float down[3];
				for (int row = 0; row < 3; ++row)
					down[row] = (transform.m[row][2] - transform.m[row][1]) * 0.70711f / vr->m_VRScale;
				VrFit::MoveMagazine(*model, held.reloadProgress, down, bones);
			}
			vr->m_Reload.ApplyParts(hand, bones);
			const HandMatrix &world = vr->m_Hands.GetTransform(static_cast<VrHands::Hand>(hand));
			DrawItemModel(modelRender, state, info, *model, bones, Vector(world.m[0][3], world.m[1][3], world.m[2][3]));
			hasDrawnActive |= isActive;
		}

		// Magazines in the hand and on the ground
		for (const VrReload::Loose &loose : vr->m_Reload.GetLoose())
		{
			const VrFit::Model *model = vr->m_Fit.GetItemModel(loose.itemId);
			if (model && model->parents.size() == loose.bones.size())
				DrawItemModel(modelRender, state, info, *model, loose.bones, vr->m_HmdPosAbs);
		}

		// Everything that the player carries
		static std::vector<VrPlayer::Item> carried;
		vr->m_Player.CollectItems(*vr, carried);
		for (const VrPlayer::Item &item : carried)
			DrawItemModel(modelRender, state, info, *item.model, item.bones, vr->m_HmdPosAbs);
		return hasDrawnActive;
	}
}

// The arms change with the character, so they are looked for all the time. Asking for the name
// of every drawn model would be too slow.
static bool IsArmsModel(const model_t *model)
{
	static std::unordered_map<const model_t *, bool> known;
	static std::chrono::steady_clock::time_point knownSince;
	const auto now = std::chrono::steady_clock::now();
	if (now - knownSince > std::chrono::seconds(2))
	{
		// Another map may load other models to the same address
		known.clear();
		knownSince = now;
	}

	const auto found = known.find(model);
	if (found != known.end())
		return found->second;
	const char *name = Hooks::m_Game->m_ModelInfo->GetModelName(const_cast<model_t *>(model));
	return known[model] = name && strstr(name, "/arms/") != nullptr;
}

void Hooks::dDrawModelExecute(void *ecx, void *edx, void *state, const ModelRenderInfo_t &info, void *pCustomBoneToWorld)
{
	if (m_VR->m_Player.IsDrawing())
	{
		const HandMatrix *bones = m_VR->m_Player.PoseBones(*m_VR, state, info, pCustomBoneToWorld);
		if (bones)
			hkDrawModelExecute.fOriginal(ecx, state, info, const_cast<HandMatrix *>(bones));
		return;
	}

	if (m_VR->m_IsVREnabled && !m_VR->m_RenderingScope)
	{
		const VrFit::Model *active = m_VR->m_Fit.Capture(state, info, pCustomBoneToWorld, m_VR->m_Grab.GetSettledSlot(), m_VR->m_Grab.GetSettledItemId());
		if (active && m_VR->AreHandsVisible() && m_VR->m_Grab.IsManaged())
		{
			m_VR->m_Fit.NoteWeapon(m_VR->m_Grab.GetSettledWeapon());
			if (!DrawHeldItems(ecx, state, info, *active))
			{
				const int hand = m_VR->m_Grab.GetWeaponHand();
				if (m_VR->m_Reload.IsManual(hand) && m_VR->m_Grab.IsActive(hand) && active->bones.size() <= 128)
				{
					static std::vector<HandMatrix> bones;
					bones = active->bones;
					if (!m_VR->m_Reload.IsPistol(hand) || !m_VR->m_Fit.Pose(*active, true, m_VR->GetHeldTransform(hand), hand == VrHands::Hand_Left, true, VrFit::Part::All, bones))
						m_VR->m_Fit.HoldStill(*active, m_VR->GetHeldTransform(hand), hand == VrHands::Hand_Left, VrFit::Part::All, bones);
					m_VR->m_Reload.ApplyParts(hand, bones);
					alignas(16) static HandMatrix alignedBones[128];
					memcpy(alignedBones, bones.data(), bones.size() * sizeof(HandMatrix));
					hkDrawModelExecute.fOriginal(ecx, state, info, alignedBones);
				}
				else
				{
					hkDrawModelExecute.fOriginal(ecx, state, info, pCustomBoneToWorld);
				}
			}
			m_VR->m_Player.Draw(*m_VR, m_Game->GetClientEntity(m_Game->m_EngineClient->GetLocalPlayer()));
			return;
		}
	}

	bool hideArms = m_Game->m_IsMeleeWeaponActive || m_VR->m_HideArms || m_VR->AreHandsVisible();
	
	if (info.pModel && hideArms && (info.pModel != m_Game->m_ArmsModel || !m_Game->m_CachedArmsModel) && IsArmsModel(info.pModel))
	{
		const std::string modelName = m_Game->m_ModelInfo->GetModelName(info.pModel);
		m_Game->m_ArmsMaterial = m_Game->m_MaterialSystem->FindMaterial(modelName.c_str(), "Model textures");
		m_Game->m_ArmsModel = info.pModel;
		m_Game->m_CachedArmsModel = true;

		// The hands become this survivor's
		const std::string prefix = "v_arms_";
		const size_t start = modelName.rfind(prefix);
		const size_t end = modelName.rfind('.');
		if (m_VR->m_ArmsEnabled && start != std::string::npos && end != std::string::npos && end > start + prefix.size())
			m_VR->m_Hands.SetCharacter(modelName.substr(start + prefix.size(), end - start - prefix.size()));
	}

	if (info.pModel && info.pModel == m_Game->m_ArmsModel && hideArms)
	{
		m_Game->m_ArmsMaterial->SetMaterialVarFlag(MATERIAL_VAR_NO_DRAW, true);
		m_Game->m_ModelRender->ForcedMaterialOverride(m_Game->m_ArmsMaterial);
		hkDrawModelExecute.fOriginal(ecx, state, info, pCustomBoneToWorld);
		m_Game->m_ModelRender->ForcedMaterialOverride(NULL);
		return;
	}

	hkDrawModelExecute.fOriginal(ecx, state, info, pCustomBoneToWorld);
}

void Hooks::dPushRenderTargetAndViewport(void *ecx, void *edx, ITexture *pTexture, ITexture *pDepthTexture, int nViewX, int nViewY, int nViewW, int nViewH)
{
	if (!m_VR->m_CreatedVRTextures || m_VR->m_RenderingScope)
		return hkPushRenderTargetAndViewport.fOriginal(ecx, pTexture, pDepthTexture, nViewX, nViewY, nViewW, nViewH);

	if (m_PushHUDStep == 2)
		++m_PushHUDStep;
	else
		m_PushHUDStep = -999;

	// RenderView calls PushRenderTargetAndViewport multiple times with different textures. 
	// When the call order goes PopRenderTargetAndViewport -> IsSplitScreen -> PrePushRenderTarget -> PushRenderTargetAndViewport,
	// then it pushed the HUD/GUI render target to the RT stack.
	if (m_PushHUDStep == 3)
	{
		// The 3D scene is complete. Draw the hands before the depth buffer is cleared for the HUD.
		m_VR->DrawHands();

		pTexture = m_VR->m_HUDTexture;

		IMatRenderContext *renderContext = m_Game->m_MaterialSystem->GetRenderContext();
		renderContext->ClearBuffers(false, true, true);

		hkPushRenderTargetAndViewport.fOriginal(ecx, pTexture, pDepthTexture, nViewX, nViewY, nViewW, nViewH);

		renderContext->OverrideAlphaWriteEnable(true, true);
		renderContext->ClearColor4ub(0, 0, 0, 0);
		renderContext->ClearBuffers(true, false);

		m_VR->m_RenderedHud = true;
		m_PushedHud = true;
	}
	else
	{
		hkPushRenderTargetAndViewport.fOriginal(ecx, pTexture, pDepthTexture, nViewX, nViewY, nViewW, nViewH);
	}
}

void Hooks::dPopRenderTargetAndViewport(void *ecx, void *edx)
{
	if (!m_VR->m_CreatedVRTextures || m_VR->m_RenderingScope)
		return hkPopRenderTargetAndViewport.fOriginal(ecx);

	m_PushHUDStep = 0;

	if (m_PushedHud)
	{
		m_Game->m_MaterialSystem->GetRenderContext()->OverrideAlphaWriteEnable(false, true);
		m_Game->m_MaterialSystem->GetRenderContext()->ClearColor4ub(0, 0, 0, 255);
	}

	hkPopRenderTargetAndViewport.fOriginal(ecx);
}

void Hooks::dVGui_Paint(void *ecx, void *edx, int mode)
{
	if (!m_VR->m_CreatedVRTextures)
		return hkVgui_Paint.fOriginal(ecx, mode);

	if (m_PushedHud && m_SkipHudPaint)
		return;
	if (m_PushedHud)
		mode = PAINT_UIPANELS | PAINT_INGAMEPANELS;

	hkVgui_Paint.fOriginal(ecx, mode);
}

int Hooks::dIsSplitScreen()
{
	if (m_PushHUDStep == 0)
		++m_PushHUDStep;
	else
		m_PushHUDStep = -999;

	return hkIsSplitScreen.fOriginal();
}

DWORD *Hooks::dPrePushRenderTarget(void *ecx, void *edx, int a2)
{
	if (m_PushHUDStep == 1)
		++m_PushHUDStep;
	else
		m_PushHUDStep = -999;

	return hkPrePushRenderTarget.fOriginal(ecx, a2);
}