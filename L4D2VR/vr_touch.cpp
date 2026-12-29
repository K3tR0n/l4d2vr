#include "vr_touch.h"
#include "vr.h"
#include <Windows.h>
#include "sdk.h"
#include "game.h"
#include "hooks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace
{
	// In meters
	constexpr float Mouth[3] = { 0.0f, -0.09f, -0.03f }; // from the headset
	constexpr float MouthDistance = 0.13f;
	constexpr float MouthLeaveDistance = 0.20f;

	// Relative to the neck, in body orientation: x right, y up, z back
	constexpr float LegTop = -0.52f;
	constexpr float LegBottom = -1.02f;
	constexpr float LegWidth = 0.27f;
	constexpr float LegFront = -0.55f; // sitting works too
	constexpr float LegBack = 0.12f;
	constexpr float StabSpeed = 0.8f; // meters per second

	constexpr float ChestTop = -0.03f;
	constexpr float ChestBottom = -0.32f;
	constexpr float ChestWidth = 0.20f;
	constexpr float ChestFront = -0.27f;
	constexpr float ChestBack = 0.02f;

	constexpr auto SwitchTime = std::chrono::milliseconds(1200);
	constexpr auto UseTime = std::chrono::milliseconds(450);
	constexpr auto LightInterval = std::chrono::milliseconds(300);

	// The bandage. Positions are relative to the wrist: z to the elbow.
	constexpr float TakeDistance = 0.30f; // from the kit
	constexpr float WrapTurns = 3.0f;
	constexpr float WindStep = 1.6f; // game units, around a teammate
	constexpr float WrapNear = 0.035f;
	constexpr float WrapFar = 0.38f;
	constexpr float WrapFrom = -0.16f;
	constexpr float WrapTo = 0.42f;
	constexpr float WrapBegin = 0.074f;
	constexpr float WrapStep = 0.024f; // for one turn
	constexpr float ArmRadius[2] = { 0.0395f, 0.0360f };
	constexpr auto WrapTime = std::chrono::seconds(90);

	constexpr float LightDistance = 0.10f;
	constexpr auto LightTime = std::chrono::milliseconds(250);
	constexpr float EmberDistance = 0.06f; // of a cigarette
	constexpr float MouthEmberDistance = 0.10f; // nobody sees it there
	constexpr auto EmberTime = std::chrono::milliseconds(450);

	constexpr float Pi = 3.14159265f;

	float Length(const float v[3])
	{
		return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	}

	void TransformPoint(const HandMatrix &matrix, const float in[3], float out[3])
	{
		for (int row = 0; row < 3; ++row)
			out[row] = matrix.m[row][0] * in[0] + matrix.m[row][1] * in[1] + matrix.m[row][2] * in[2] + matrix.m[row][3];
	}

	void GetPalm(VR &vr, int hand, float palm[3])
	{
		const float grip[3] = { hand == VrHands::Hand_Left ? -GloveGrip[0] : GloveGrip[0], GloveGrip[1], GloveGrip[2] };
		TransformPoint(vr.m_Hands.GetTransform(static_cast<VrHands::Hand>(hand)), grip, palm);
	}

	// From meters. y is the thumb side of the fist, z forward.
	HandMatrix GetFist(VR &vr, int hand)
	{
		const HandMatrix &m = vr.m_Hands.GetTransform(static_cast<VrHands::Hand>(hand));
		float palm[3];
		GetPalm(vr, hand, palm);
		HandMatrix out;
		for (int row = 0; row < 3; ++row)
		{
			out.m[row][0] = -m.m[row][0];
			out.m[row][1] = (m.m[row][1] - m.m[row][2]) * 0.70711f;
			out.m[row][2] = -(m.m[row][1] + m.m[row][2]) * 0.70711f;
			out.m[row][3] = palm[row];
		}
		return out;
	}

	HandMatrix GetWrist(VR &vr, int hand)
	{
		if (vr.m_Hands.HasWrist(static_cast<VrHands::Hand>(hand)))
			return vr.m_Hands.GetWrist(static_cast<VrHands::Hand>(hand));
		// Behind the fist
		const HandMatrix fist = GetFist(vr, hand);
		HandMatrix out;
		for (int row = 0; row < 3; ++row)
		{
			out.m[row][0] = fist.m[row][1];
			out.m[row][1] = -fist.m[row][0];
			out.m[row][2] = -fist.m[row][2];
			out.m[row][3] = fist.m[row][3] - fist.m[row][2] * 0.08f;
		}
		return out;
	}

	// On the arm, where the bandage is after this angle
	void GetWrapPoint(float start, float wrapped, float point[3])
	{
		const float angle = start + wrapped;
		const float turns = std::fabs(wrapped) / (2.0f * Pi);
		point[0] = std::cos(angle) * ArmRadius[0];
		point[1] = std::sin(angle) * ArmRadius[1] + 0.0015f;
		point[2] = WrapBegin + WrapStep * turns;
	}

	bool IsFree(VR &vr, int hand)
	{
		const VrGrab::HandState &grab = vr.m_Grab.GetHand(hand);
		return grab.GetSlot() == Holster::None && !grab.isSupporting && !vr.m_Sights.IsHolding(hand)
			&& !vr.m_Reload.IsHandBusy(hand) && !vr.m_Climb.IsHolding(hand) && !vr.m_Action.IsHolding(hand)
			&& !vr.m_Touch.m_Smoke.IsHolding(hand) && !vr.m_Fun.IsHolding(hand) && !vr.m_Radio.IsHolding(hand);
	}
}

void VrTouch::Reset()
{
	m_Hands[0] = m_Hands[1] = HandState();
	m_LitItem = 0;
	m_Smoke.Reset();
}

bool VrTouch::IsUsedByTouch(VR &vr, int hand) const
{
	if (!m_AreItemsEnabled || !vr.m_Grab.IsManaged())
		return false;
	const VrGrab::HandState &grab = vr.m_Grab.GetHand(hand);
	switch (grab.item)
	{
	case Holster::Pills:
		return true;
	case Holster::Medkit:
		return grab.weaponID == C_WeaponCSBase::FIRST_AID_KIT;
	case Holster::Throwable:
		return grab.weaponID == C_WeaponCSBase::MOLOTOV || grab.weaponID == C_WeaponCSBase::PIPE_BOMB;
	default:
		return false;
	}
}

bool VrTouch::IsLit(VR &vr, int hand) const
{
	return m_LitItem != 0 && vr.m_Grab.GetHand(hand).item == Holster::Throwable && vr.m_Grab.GetItemId(hand) == m_LitItem;
}

bool VrTouch::IsUsing(VR &vr, int hand) const
{
	const Clock::time_point now = Clock::now();
	return (now >= m_Hands[hand].usedFrom && now < m_Hands[hand].usedUntil && vr.m_Grab.GetItemId(hand) == m_Hands[hand].usedItem) || IsLit(vr, hand);
}

void VrTouch::Use(int hand, std::chrono::milliseconds delay, std::chrono::milliseconds time)
{
	m_Hands[hand].wantedUntil = Clock::now() + SwitchTime;
	m_Hands[hand].useDelay = delay;
	m_Hands[hand].useTime = time;
}

// The cloth from start to the roll, as wide as the axis that it's wound around
void VrTouch::ShowStrip(VR &vr, const float start[3], const float axis[3], const float middle[3], HandMatrix &roll)
{
	float along[3] = { middle[0] - start[0], middle[1] - start[1], middle[2] - start[2] };
	const float length = Length(along);
	if (length > 0.5f && length < 0.6f * vr.m_VRScale)
	{
		// As wide as the arm's axis, flat to it
		float across[3], dot = 0.0f;
		for (int row = 0; row < 3; ++row)
		{
			across[row] = axis[row];
			dot += across[row] * along[row];
		}
		for (int row = 0; row < 3; ++row)
			across[row] -= along[row] * dot / (length * length);
		const float width = std::max(Length(across), 1e-6f);
		HandMatrix strip;
		const float flat[3] = { along[1] * across[2] - along[2] * across[1], along[2] * across[0] - along[0] * across[2], along[0] * across[1] - along[1] * across[0] };
		for (int row = 0; row < 3; ++row)
		{
			strip.m[row][0] = across[row] / width * vr.m_VRScale;
			strip.m[row][1] = flat[row] / (length * width) * vr.m_VRScale;
			strip.m[row][2] = along[row];
			strip.m[row][3] = start[row];
		}
		vr.m_Sights.AddProp(PropType::Strip, strip);
		// It rolls off around the same axis
		for (int row = 0; row < 3; ++row)
		{
			roll.m[row][0] = strip.m[row][0];
			roll.m[row][1] = strip.m[row][1];
			roll.m[row][2] = along[row] / length * vr.m_VRScale;
		}
	}
}

// The bandage goes around a teammate's arm or body. True while the hand is close to one.
bool VrTouch::WrapTeammate(VR &vr, Game &game, int freeHand, const float palm[3])
{
	HandState &hand = m_Hands[freeHand];
	const VrAction::Target *patient = vr.m_Action.FindPatient(palm);
	if (!patient)
		return false;
	if (patient->index != hand.patient)
	{
		hand.patient = patient->index;
		hand.wound = 0.0f;
		memcpy(hand.last, palm, sizeof(hand.last));
		memcpy(hand.center, palm, sizeof(hand.center));
		memset(hand.step, 0, sizeof(hand.step));
		memset(hand.axis, 0, sizeof(hand.axis));
	}

	// How far the way of the hand turns, always around the same axis
	const float step[3] = { palm[0] - hand.last[0], palm[1] - hand.last[1], palm[2] - hand.last[2] };
	const float length = Length(step);
	if (length > WindStep)
	{
		const float before = Length(hand.step);
		if (before > 0.0f)
		{
			const float *a = hand.step;
			const float cross[3] = { a[1] * step[2] - a[2] * step[1], a[2] * step[0] - a[0] * step[2], a[0] * step[1] - a[1] * step[0] };
			const float sine = Length(cross) / (before * length);
			const float cosine = (a[0] * step[0] + a[1] * step[1] + a[2] * step[2]) / (before * length);
			const float angle = std::atan2(sine, cosine);
			if (angle < 1.6f && sine > 1e-3f)
			{
				const float direction = cross[0] * hand.axis[0] + cross[1] * hand.axis[1] + cross[2] * hand.axis[2] < 0.0f ? -1.0f : 1.0f;
				const int ticks = static_cast<int>(hand.wound / (Pi * 0.25f));
				hand.wound = std::max(hand.wound + angle * direction, 0.0f);
				if (static_cast<int>(hand.wound / (Pi * 0.25f)) > ticks)
					vr.m_Grab.Vibrate(freeHand, 0.02f, 0.35f);
				for (int i = 0; i < 3; ++i)
					hand.axis[i] = hand.axis[i] * 0.85f + cross[i] / (before * length) * 0.15f;
				if (hand.wound < 0.01f)
					memset(hand.axis, 0, sizeof(hand.axis));
			}
		}
		memcpy(hand.step, step, sizeof(hand.step));
		memcpy(hand.last, palm, sizeof(hand.last));
		for (int i = 0; i < 3; ++i)
			hand.center[i] += (palm[i] - hand.center[i]) * 0.08f;
	}
	if (hand.wound < WrapTurns * 2.0f * Pi)
		return true;

	hand.tool = Tool::None;
	hand.patient = 0;
	hand.wound = 0.0f;
	vr.m_Grab.Vibrate(freeHand, 0.15f, 1.0f);
	vr.m_Grab.Vibrate(1 - freeHand, 0.12f, 1.0f);
	char call[64];
	snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.HealMate,%d)", patient->index);
	vr.m_Grab.CallScript(game, call);
	Game::logMsg("[Touch] bandaged %d", patient->index);
	return true;
}

// The hand without the kit takes the bandage out of it and winds it around the other arm
void VrTouch::UpdateBandage(VR &vr, Game &game, int kitHand)
{
	const int freeHand = 1 - kitHand;
	HandState &arm = m_Hands[kitHand];
	HandState &hand = m_Hands[freeHand];
	const VrGrab::HandState &grab = vr.m_Grab.GetHand(freeHand);
	const Clock::time_point now = Clock::now();
	float palm[3], kit[3];
	GetPalm(vr, freeHand, palm);
	GetPalm(vr, kitHand, kit);

	if (hand.tool == Tool::None)
	{
		const float offset[3] = { palm[0] - kit[0], palm[1] - kit[1], palm[2] - kit[2] };
		if (!grab.isTriggerPressed || hand.wasPressed || !IsFree(vr, freeHand) || now < arm.wantedUntil || now < arm.usedUntil
			|| Length(offset) > TakeDistance * vr.m_VRScale)
			return;
		hand.tool = Tool::Bandage;
		hand.patient = 0;
		arm.hasAngle = false;
		if (now < arm.wrapUntil)
		{
			// The old one comes off
			arm.wrapUntil = Clock::time_point();
			arm.wrapped = 0.0f;
			arm.hasStarted = false;
		}
		vr.m_Grab.Vibrate(freeHand, 0.05f, 0.7f);
		game.ClientCmd_Unrestricted("script ::L4D2VR.BandageSound()");
		Game::logMsg("[Touch] took a bandage");
	}
	if (hand.tool != Tool::Bandage)
		return;
	if (!grab.isTriggerPressed)
	{
		hand.tool = Tool::None;
		return;
	}

	const bool hasPatient = WrapTeammate(vr, game, freeHand, palm);
	if (hand.tool != Tool::Bandage)
		return;

	const HandMatrix wrist = GetWrist(vr, kitHand);
	float local[3];
	for (int axis = 0; axis < 3; ++axis)
	{
		float dot = 0.0f, scale = 0.0f;
		for (int row = 0; row < 3; ++row)
		{
			dot += wrist.m[row][axis] * (palm[row] - wrist.m[row][3]);
			scale += wrist.m[row][axis] * wrist.m[row][axis];
		}
		local[axis] = dot / std::max(scale, 1e-6f);
	}
	const float radius = std::sqrt(local[0] * local[0] + local[1] * local[1]);
	if (!hasPatient && radius > WrapNear && radius < WrapFar && local[2] > WrapFrom && local[2] < WrapTo)
	{
		const float angle = std::atan2(local[1], local[0]);
		if (!arm.hasStarted)
		{
			arm.hasStarted = true;
			arm.wrapStart = angle;
			arm.wrapped = 0.0f;
		}
		else if (arm.hasAngle)
		{
			const float step = std::remainder(angle - arm.lastAngle, 2.0f * Pi);
			const int before = static_cast<int>(std::fabs(arm.wrapped) / (Pi * 0.25f));
			if (std::fabs(step) < 1.3f)
				arm.wrapped += step;
			if (static_cast<int>(std::fabs(arm.wrapped) / (Pi * 0.25f)) > before)
			{
				vr.m_Grab.Vibrate(freeHand, 0.02f, 0.35f);
				vr.m_Grab.Vibrate(kitHand, 0.02f, 0.2f);
			}
		}
		arm.lastAngle = angle;
		arm.hasAngle = true;
	}
	else
	{
		arm.hasAngle = false;
	}

	// The roll, and the cloth from the arm to it
	HandMatrix roll = GetFist(vr, freeHand);
	constexpr float above[3] = { 0.0f, 0.045f, 0.0f };
	float middle[3];
	TransformPoint(roll, above, middle);
	for (int row = 0; row < 3; ++row)
		roll.m[row][3] = middle[row];
	if (hasPatient)
	{
		if (hand.wound > 0.5f)
			ShowStrip(vr, hand.center, hand.axis, middle, roll);
	}
	else if (arm.hasStarted)
	{
		float point[3], start[3];
		GetWrapPoint(arm.wrapStart, arm.wrapped, point);
		TransformPoint(wrist, point, start);
		const float axis[3] = { wrist.m[0][2], wrist.m[1][2], wrist.m[2][2] };
		ShowStrip(vr, start, axis, middle, roll);
	}

	vr.m_Sights.AddProp(PropType::BandageRoll, roll);

	if (std::fabs(arm.wrapped) < WrapTurns * 2.0f * Pi)
		return;
	// Done. The game heals like always, the script only makes it quick.
	hand.tool = Tool::None;
	arm.wrapUntil = now + WrapTime;
	vr.m_Grab.Vibrate(kitHand, 0.12f, 1.0f);
	vr.m_Grab.Vibrate(freeHand, 0.12f, 1.0f);
	game.ClientCmd_Unrestricted("script ::L4D2VR.QuickHeal()");
	Use(kitHand, std::chrono::milliseconds(120), std::chrono::milliseconds(1100));
	Game::logMsg("[Touch] the bandage is on");
}

void VrTouch::ShowWrap(VR &vr, int armHand)
{
	HandState &arm = m_Hands[armHand];
	if (!arm.hasStarted)
		return;
	const int count = std::min(static_cast<int>(std::fabs(arm.wrapped) / (2.0f * Pi) * BandageArcs), static_cast<int>(WrapTurns) * BandageArcs);
	const float direction = arm.wrapped < 0.0f ? -1.0f : 1.0f;
	for (int i = 0; i < count; ++i)
	{
		// Arcs go to larger angles
		const float step = 2.0f * Pi / BandageArcs;
		const float angle = arm.wrapStart + direction * step * i - (direction < 0.0f ? step : 0.0f);
		const float c = std::cos(angle), s = std::sin(angle);
		const float layer = 1.0f + 0.02f * i / BandageArcs;
		const HandMatrix frame =
		{ {
			{ ArmRadius[0] * layer * c, -ArmRadius[0] * layer * s, 0.0f, -0.001f },
			{ ArmRadius[1] * layer * s, ArmRadius[1] * layer * c, 0.0f, 0.0015f },
			{ 0.0f, 0.0f, 1.0f, WrapBegin + WrapStep * i / BandageArcs }
		} };
		vr.m_Sights.AddProp(PropType::BandageArc, frame, armHand);
	}
}

// The lighter in this hand. flame is where it burns, in the world.
void VrTouch::ShowLighter(VR &vr, int freeHand, float flame[3])
{
	const Clock::time_point now = Clock::now();
	HandMatrix lighter = GetFist(vr, freeHand);
	constexpr float up[3] = { 0.0f, 0.054f, 0.004f };
	float position[3];
	TransformPoint(lighter, up, position);
	for (int row = 0; row < 3; ++row)
		lighter.m[row][3] = position[row];
	vr.m_Sights.AddProp(PropType::Lighter, lighter);

	// Flames go up, whatever the hand does
	constexpr float top[3] = { 0.0f, LighterFlame - 0.012f, 0.0f };
	TransformPoint(lighter, top, flame);
	const float seconds = std::chrono::duration<float>(now.time_since_epoch()).count();
	const float time = std::fmod(seconds, 1000.0f);
	const float flicker = 1.0f + 0.10f * std::sin(time * 23.0f) + 0.07f * std::sin(time * 41.0f);
	const auto addFlame = [&](PropType type, float height)
	{
		const float tall = height * flicker * vr.m_VRScale, wide = height * (2.0f - flicker) * vr.m_VRScale;
		const HandMatrix frame = { { { wide, 0.0f, 0.0f, flame[0] }, { 0.0f, 0.0f, -wide, flame[1] }, { 0.0f, tall, 0.0f, flame[2] } } };
		vr.m_Sights.AddProp(type, frame);
	};
	addFlame(PropType::Flame, 0.034f);
	memcpy(m_Flame, flame, sizeof(m_Flame));
	m_FlameSeen = now;
}

bool VrTouch::IsFlameNear(VR &vr, const float position[3], float distance) const
{
	const float offset[3] = { m_Flame[0] - position[0], m_Flame[1] - position[1], m_Flame[2] - position[2] };
	return (Clock::now() - m_FlameSeen < std::chrono::milliseconds(100) && Length(offset) < distance) || m_Smoke.IsEmberNear(position, distance);
}

// Lights a cigarette in the mouth or in the other hand
void VrTouch::UpdateCigaretteLighter(VR &vr, int handIndex)
{
	HandState &hand = m_Hands[handIndex];
	const VrGrab::HandState &grab = vr.m_Grab.GetHand(handIndex);
	if (hand.tool == Tool::None)
	{
		float tip[3];
		if (!grab.isTriggerPressed || hand.wasPressed || !IsFree(vr, handIndex))
			return;
		GetPalm(vr, handIndex, tip);
		if (!vr.m_Life.IsNearFuel(tip) && !m_Smoke.FindUnlit(vr, handIndex, tip))
			return;
		hand.tool = Tool::CigaretteLighter;
		vr.m_Grab.Vibrate(handIndex, 0.03f, 0.8f);
		Hooks::PlayGunSound("weapons/ClipEmpty_Pistol.wav", 0.5f);
	}
	if (hand.tool != Tool::CigaretteLighter)
		return;
	if (!grab.isTriggerPressed)
	{
		hand.tool = Tool::None;
		return;
	}
	float flame[3];
	ShowLighter(vr, handIndex, flame);
	m_Smoke.Light(vr, handIndex, flame);
}

// The other hand has a lighter while its trigger is pulled, or a cigarette that burns
void VrTouch::UpdateLighter(VR &vr, int bombHand)
{
	const int freeHand = 1 - bombHand;
	HandState &hand = m_Hands[freeHand];
	const VrGrab::HandState &grab = vr.m_Grab.GetHand(freeHand);
	const Clock::time_point now = Clock::now();
	// Where the rag or the fuse ends
	const bool isMolotov = vr.m_Grab.GetHand(bombHand).weaponID == C_WeaponCSBase::MOLOTOV;
	const VrFit::Model *model = vr.m_Fit.GetItemModel(vr.m_Grab.GetItemId(bombHand));
	float target[3];
	GetPalm(vr, bombHand, target);
	std::vector<HandMatrix> bones;
	float extra = 0.12f; // from the hand, if the model isn't known
	if (model && vr.m_Fit.Pose(*model, true, vr.GetHeldTransform(bombHand), bombHand == VrHands::Hand_Left, false, VrFit::Part::All, bones))
	{
		const int bone = model->FindBone(isMolotov ? "ValveBiped.jiggle_rag_up3" : "ValveBiped.jiggle_fuse2");
		if (bone >= 0 && bone < static_cast<int>(bones.size()))
		{
			for (int row = 0; row < 3; ++row)
				target[row] = bones[bone].m[row][3];
			extra = 0.0f;
		}
	}
	float flame[3];
	// The one between the lips counts once the rag is there
	const auto isMouthNear = [&]()
	{
		if (!m_Smoke.GetMouthEmber(flame))
			return false;
		const float offset[3] = { target[0] - flame[0], target[1] - flame[1], target[2] - flame[2] };
		return Length(offset) < (MouthEmberDistance + extra) * vr.m_VRScale;
	};
	const bool isAtMouth = hand.tool == Tool::None && !IsLit(vr, bombHand) && isMouthNear();
	const bool isEmber = isAtMouth || (hand.tool == Tool::None && !IsLit(vr, bombHand) && m_Smoke.GetEmber(freeHand, flame));
	if (hand.tool == Tool::None && !isEmber)
	{
		if (IsLit(vr, bombHand) || !grab.isTriggerPressed || hand.wasPressed || !IsFree(vr, freeHand))
			return;
		hand.tool = Tool::Lighter;
		m_LightingSince = Clock::time_point();
		vr.m_Grab.Vibrate(freeHand, 0.03f, 0.8f);
		Hooks::PlayGunSound("weapons/ClipEmpty_Pistol.wav", 0.5f);
	}
	if (!isEmber)
	{
		if (hand.tool != Tool::Lighter)
			return;
		if (!grab.isTriggerPressed)
		{
			hand.tool = Tool::None;
			return;
		}
		ShowLighter(vr, freeHand, flame);
	}
	// It has to be held right at it, and takes a little longer
	const float distance = (isAtMouth ? MouthEmberDistance : isEmber ? EmberDistance : LightDistance) + extra;

	const float offset[3] = { target[0] - flame[0], target[1] - flame[1], target[2] - flame[2] };
	if (Length(offset) > distance * vr.m_VRScale)
	{
		m_LightingSince = Clock::time_point();
		return;
	}
	if (m_LightingSince == Clock::time_point())
		m_LightingSince = now;
	if (now - m_LightingSince < (isEmber ? EmberTime : LightTime))
		return;
	m_LitItem = vr.m_Grab.GetItemId(bombHand);
	hand.tool = Tool::None;
	vr.m_Grab.Vibrate(bombHand, 0.10f, 0.9f);
	Hooks::PlayGunSound(isMolotov ? "weapons/molotov/fire_ignite_2.wav" : "weapons/hegrenade/beep.wav", 0.6f);
	Game::logMsg(isEmber ? "[Touch] lit it with a cigarette" : "[Touch] lit it");
}

void VrTouch::Update(VR &vr, Game &game, const void *localPlayer)
{
	const Clock::time_point now = Clock::now();
	const VrBody &body = vr.m_Grab.GetBody();
	const vr::TrackedDevicePose_t &head = vr.m_Poses[vr::k_unTrackedDeviceIndex_Hmd];
	vr.m_Sights.ClearProps();
	vr.m_Sights.ClearPuffs();
	if (!vr.m_Grab.IsManaged() || !head.bPoseIsValid || !body.IsValid())
	{
		Reset();
		return;
	}
	float mouth[3];
	for (int row = 0; row < 3; ++row)
	{
		const float *m = head.mDeviceToAbsoluteTracking.m[row];
		mouth[row] = m[0] * Mouth[0] + m[1] * Mouth[1] + m[2] * Mouth[2] + m[3];
	}

	// Cigarettes are taken before everything else, they are small
	for (int i = 0; i < 2; ++i)
	{
		if (vr.m_Grab.GetHand(i).isTriggerPressed && !m_Hands[i].wasPressed && m_Hands[i].tool == Tool::None && IsFree(vr, i))
			m_Smoke.Pinch(vr, i);
	}

	// The tools of the other hand
	bool hasLit = false;
	for (int i = 0; i < 2; ++i)
	{
		const VrGrab::HandState &grab = vr.m_Grab.GetHand(i);
		HandState &other = m_Hands[1 - i];
		const bool isUsed = IsUsedByTouch(vr, i);
		if (isUsed && grab.item == Holster::Medkit)
			UpdateBandage(vr, game, i);
		else if (other.tool == Tool::Bandage)
			other.tool = Tool::None;
		if (isUsed && grab.item == Holster::Throwable)
			UpdateLighter(vr, i);
		else if (other.tool == Tool::Lighter)
			other.tool = Tool::None;

		if (IsLit(vr, i))
		{
			hasLit = true;
			if (!vr.m_Grab.IsActive(i) && now > m_NextSwitch)
			{
				m_NextSwitch = now + std::chrono::seconds(1);
				vr.m_Grab.RequestSwitch(i);
			}
		}

		// Something half done falls off with the kit
		HandState &arm = m_Hands[i];
		const bool isDone = arm.wrapUntil != Clock::time_point();
		if (arm.hasStarted && (isDone ? now > arm.wrapUntil : !(isUsed && grab.item == Holster::Medkit)))
		{
			arm.hasStarted = arm.hasAngle = false;
			arm.wrapped = 0.0f;
			arm.wrapUntil = Clock::time_point();
		}
		ShowWrap(vr, i);
	}
	if (!hasLit)
		m_LitItem = 0;

	for (int i = 0; i < 2; ++i)
		UpdateCigaretteLighter(vr, i);
	m_Smoke.Update(vr, game, localPlayer);

	for (int i = 0; i < 2; ++i)
	{
		HandState &hand = m_Hands[i];
		const VrGrab::HandState &grab = vr.m_Grab.GetHand(i);
		const bool justPressed = grab.isTriggerPressed && !hand.wasPressed;
		hand.wasPressed = grab.isTriggerPressed;
		if (!vr.m_IsControllerTracked[i])
			continue;
		float local[3];
		body.ToLocal(grab.palm, local);

		if (grab.item == Holster::Pills && m_AreItemsEnabled)
		{
			const int itemId = vr.m_Grab.GetItemId(i);
			if (itemId != hand.itemId)
			{
				hand.itemId = itemId;
				hand.isArmed = false;
			}
			const float offset[3] = { grab.palm[0] - mouth[0], grab.palm[1] - mouth[1], grab.palm[2] - mouth[2] };
			const float distance = std::sqrt(offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2]);
			const bool isAtLeg = local[1] < LegTop && local[1] > LegBottom && std::fabs(local[0]) < LegWidth && local[2] > LegFront && local[2] < LegBack;
			const bool isSyringe = grab.weaponID == C_WeaponCSBase::ADRENALINE;

			bool isUsed = false;
			if (isSyringe)
			{
				const float *v = grab.velocity;
				const float speed = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
				if (!isAtLeg)
					hand.isArmed = true;
				isUsed = isAtLeg && hand.isArmed && speed > StabSpeed;
			}
			else
			{
				if (distance > MouthLeaveDistance)
					hand.isArmed = true;
				isUsed = distance < MouthDistance && hand.isArmed;
			}
			if (isUsed)
			{
				hand.isArmed = false;
				Use(i, std::chrono::milliseconds(0), UseTime);
				vr.m_Grab.Vibrate(i, 0.12f, 0.9f);
				Game::logMsg("[Touch] %s", isSyringe ? "adrenaline into the leg" : "took pills");
			}
		}
		else
		{
			hand.itemId = 0;
		}
		if (now < hand.wantedUntil)
		{
			if (!IsUsedByTouch(vr, i))
			{
				hand.wantedUntil = Clock::time_point();
			}
			else if (!vr.m_Grab.IsActive(i))
			{
				vr.m_Grab.RequestSwitch(i);
			}
			else
			{
				hand.wantedUntil = Clock::time_point();
				hand.usedItem = vr.m_Grab.GetItemId(i);
				hand.usedFrom = now + hand.useDelay;
				hand.usedUntil = hand.usedFrom + hand.useTime;
			}
		}

		// The magazine well and the slide of the other hand's gun come first
		const bool isFree = IsFree(vr, i) && hand.tool == Tool::None;
		if (m_IsLightEnabled && isFree && justPressed && now > m_NextLight
			&& local[1] < ChestTop && local[1] > ChestBottom && std::fabs(local[0]) < ChestWidth && local[2] > ChestFront && local[2] < ChestBack)
		{
			m_NextLight = now + LightInterval;
			game.ClientCmd_Unrestricted("impulse 100");
			vr.m_Grab.Vibrate(i, 0.03f, 0.7f);
		}
	}
}
