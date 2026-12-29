#include "vr_feel.h"
#include "vr.h"
#include <Windows.h>
#include "sdk.h"
#include "game.h"
#include "hooks.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace
{
	// Of a gun, in the controller's raw pose space
	constexpr float BarrelDirection[3] = { 0.0f, -0.70711f, -0.70711f };
	constexpr float UpDirection[3] = { 0.0f, 0.70711f, -0.70711f };

	constexpr float OneHandRecoil = 1.9f;  // for guns that need two
	constexpr float OneHandWeight = 2.2f;
	constexpr float RiseTime = 0.018f;
	constexpr float ReturnTime = 0.085f;
	constexpr float OneHandReturnTime = 0.14f;
	constexpr float MaxPitch = 0.42f;
	constexpr float MaxBack = 0.09f;
	// With the stock at the shoulder
	constexpr float ShoulderRecoil = 0.55f;
	constexpr float OneHandShoulderRecoil = 1.15f;
	constexpr float ShoulderWeight = 0.7f;
	constexpr float OneHandShoulderWeight = 1.2f;
	constexpr float StockLength = 0.25f; // meters behind the grip
	constexpr float ShoulderPlace[3] = { 0.16f, -0.09f, -0.01f }; // from the neck
	constexpr float ShoulderDistance = 0.18f;
	constexpr float ShoulderLeaveDistance = 0.24f;

	constexpr float TremblePitch = 0.016f; // radians
	constexpr float TrembleMove = 0.0035f; // meters
	constexpr float ShoulderTremble = 0.35f;
	constexpr float OneHandTremble = 1.5f;

	constexpr float CoolingTime = 22.0f; // seconds
	constexpr float MaxHeat = 1.15f;
	constexpr float SmokeHeat = 0.30f;

	constexpr auto ShotInterval = std::chrono::milliseconds(35);

	struct Handling
	{
		float kick;   // degrees
		float back;   // meters
		float weight; // seconds that it is behind the hand, held with both
	};

	Handling GetHandling(int weaponID)
	{
		switch (weaponID)
		{
		case C_WeaponCSBase::PISTOL: return { 3.2f, 0.012f, 0.0f };
		case C_WeaponCSBase::MAGNUM: return { 8.5f, 0.030f, 0.004f };
		case C_WeaponCSBase::UZI: return { 1.0f, 0.006f, 0.007f };
		case C_WeaponCSBase::MAC10: return { 0.8f, 0.005f, 0.007f };
		case C_WeaponCSBase::MP5: return { 0.9f, 0.006f, 0.008f };
		case C_WeaponCSBase::M16A1: return { 1.2f, 0.009f, 0.012f };
		case C_WeaponCSBase::AK47: return { 1.9f, 0.013f, 0.014f };
		case C_WeaponCSBase::SCAR: return { 1.4f, 0.010f, 0.014f };
		case C_WeaponCSBase::SG552: return { 1.2f, 0.009f, 0.013f };
		case C_WeaponCSBase::M60: return { 1.7f, 0.014f, 0.026f };
		case C_WeaponCSBase::HUNTING_RIFLE: return { 4.5f, 0.025f, 0.016f };
		case C_WeaponCSBase::SNIPER_MILITARY: return { 3.8f, 0.022f, 0.018f };
		case C_WeaponCSBase::AWP: return { 8.0f, 0.045f, 0.022f };
		case C_WeaponCSBase::SCOUT: return { 5.5f, 0.030f, 0.015f };
		case C_WeaponCSBase::PUMPSHOTGUN:
		case C_WeaponCSBase::SHOTGUN_CHROME: return { 8.0f, 0.045f, 0.015f };
		case C_WeaponCSBase::AUTOSHOTGUN:
		case C_WeaponCSBase::SPAS: return { 6.5f, 0.040f, 0.017f };
		case C_WeaponCSBase::GRENADE_LAUNCHER: return { 7.0f, 0.040f, 0.018f };
		default: return { 0.0f, 0.0f, 0.0f };
		}
	}

	// Measured on the weapon models
	const VrSights::Barrel PistolBarrel = { 0.00f, { 0.40f, 0.40f, 0.40f, 0.40f, 0.40f, 0.40f, 0.40f, 0.40f, 0.40f }, 2.6f };
	const VrSights::Barrel MagnumBarrel = { 0.20f, { 1.00f, 1.08f, 1.10f, 1.08f, 1.08f, 1.08f, 1.09f, 1.13f, 1.20f }, 5.0f };
	const VrSights::Barrel UziBarrel = { 0.20f, { 0.36f, 0.36f, 0.36f, 0.37f, 0.60f, 0.70f, 1.44f, 1.45f, 1.48f }, 7.0f };
	const VrSights::Barrel SilencedUziBarrel = { 0.15f, { 0.94f, 0.94f, 0.94f, 0.94f, 0.94f, 0.94f, 0.95f, 1.16f, 1.33f }, 8.0f };
	const VrSights::Barrel Mp5Barrel = { 0.00f, { 0.27f, 0.27f, 0.31f, 0.50f, 0.69f, 0.80f, 0.96f, 1.10f, 0.86f }, 6.5f };
	const VrSights::Barrel M16Barrel = { 0.80f, { 0.47f, 0.47f, 0.46f, 0.44f, 0.42f, 0.42f, 0.42f, 0.43f, 1.00f }, 10.0f };
	const VrSights::Barrel AkBarrel = { 0.00f, { 0.42f, 0.40f, 0.58f, 0.57f, 0.42f, 0.40f, 0.50f, 0.43f, 1.00f }, 10.0f };
	const VrSights::Barrel ScarBarrel = { 0.10f, { 0.50f, 0.50f, 0.50f, 0.53f, 0.44f, 0.46f, 0.46f, 0.57f, 1.10f }, 9.0f };
	const VrSights::Barrel M60Barrel = { 0.00f, { 0.40f, 0.60f, 0.64f, 0.63f, 0.63f, 0.72f, 0.78f, 1.26f, 1.23f }, 12.0f };
	const VrSights::Barrel PumpBarrel = { 0.75f, { 0.49f, 0.49f, 0.49f, 0.49f, 0.49f, 0.49f, 0.49f, 0.49f, 0.49f }, 11.0f };
	const VrSights::Barrel ChromeBarrel = { 0.30f, { 0.49f, 0.49f, 0.49f, 0.52f, 0.70f, 0.50f, 0.49f, 0.49f, 0.58f }, 11.0f };
	const VrSights::Barrel AutoBarrel = { 0.35f, { 0.54f, 0.55f, 0.66f, 0.71f, 0.65f, 0.60f, 0.59f, 0.62f, 0.61f }, 10.0f };
	const VrSights::Barrel SpasBarrel = { 0.00f, { 0.82f, 0.82f, 0.85f, 0.83f, 0.81f, 0.68f, 0.68f, 0.76f, 1.20f }, 10.0f };
	const VrSights::Barrel RifleBarrel = { 0.00f, { 0.48f, 0.48f, 0.48f, 0.48f, 0.48f, 0.48f, 0.48f, 0.48f, 0.48f }, 9.0f };

	struct BarrelInfo
	{
		float heat; // of one shot
		const VrSights::Barrel *barrel;
	};

	BarrelInfo GetBarrelInfo(int weaponID)
	{
		switch (weaponID)
		{
		case C_WeaponCSBase::PISTOL: return { 0.0130f, &PistolBarrel };
		case C_WeaponCSBase::MAGNUM: return { 0.0350f, &MagnumBarrel };
		case C_WeaponCSBase::UZI: return { 0.0130f, &UziBarrel };
		case C_WeaponCSBase::MAC10: return { 0.0120f, &SilencedUziBarrel };
		case C_WeaponCSBase::MP5: return { 0.0120f, &Mp5Barrel };
		case C_WeaponCSBase::M16A1: return { 0.0115f, &M16Barrel };
		case C_WeaponCSBase::AK47: return { 0.0150f, &AkBarrel };
		case C_WeaponCSBase::SCAR: return { 0.0110f, &ScarBarrel };
		case C_WeaponCSBase::SG552: return { 0.0115f, &RifleBarrel };
		case C_WeaponCSBase::M60: return { 0.0100f, &M60Barrel };
		case C_WeaponCSBase::PUMPSHOTGUN: return { 0.0450f, &PumpBarrel };
		case C_WeaponCSBase::SHOTGUN_CHROME: return { 0.0450f, &ChromeBarrel };
		case C_WeaponCSBase::AUTOSHOTGUN: return { 0.0400f, &AutoBarrel };
		case C_WeaponCSBase::SPAS: return { 0.0400f, &SpasBarrel };
		case C_WeaponCSBase::HUNTING_RIFLE: return { 0.0280f, &RifleBarrel };
		case C_WeaponCSBase::SNIPER_MILITARY: return { 0.0280f, &RifleBarrel };
		case C_WeaponCSBase::AWP: return { 0.0500f, &RifleBarrel };
		case C_WeaponCSBase::SCOUT: return { 0.0500f, &RifleBarrel };
		default: return { 0.0f, nullptr };
		}
	}

	bool IsOneHanded(int weaponID)
	{
		return weaponID == C_WeaponCSBase::PISTOL || weaponID == C_WeaponCSBase::MAGNUM;
	}

	// Around a unit vector
	void AxisRotation(const float axis[3], float angle, float out[3][3])
	{
		const float c = std::cos(angle), s = std::sin(angle);
		const float cross[3][3] = { { 0.0f, -axis[2], axis[1] }, { axis[2], 0.0f, -axis[0] }, { -axis[1], axis[0], 0.0f } };
		for (int row = 0; row < 3; ++row)
		{
			for (int column = 0; column < 3; ++column)
				out[row][column] = (row == column ? c : 0.0f) + axis[row] * axis[column] * (1.0f - c) + cross[row][column] * s;
		}
	}

	void Multiply(const float a[3][3], const float b[3][3], float out[3][3])
	{
		float result[3][3];
		for (int row = 0; row < 3; ++row)
		{
			for (int column = 0; column < 3; ++column)
				result[row][column] = a[row][0] * b[0][column] + a[row][1] * b[1][column] + a[row][2] * b[2][column];
		}
		memcpy(out, result, sizeof(result));
	}

	// Makes the columns perpendicular unit vectors again
	void Orthonormalize(float m[3][3])
	{
		for (int column = 0; column < 2; ++column)
		{
			if (column == 1)
			{
				const float dot = m[0][0] * m[0][1] + m[1][0] * m[1][1] + m[2][0] * m[2][1];
				for (int row = 0; row < 3; ++row)
					m[row][1] -= m[row][0] * dot;
			}
			const float length = std::max(std::sqrt(m[0][column] * m[0][column] + m[1][column] * m[1][column] + m[2][column] * m[2][column]), 1e-6f);
			for (int row = 0; row < 3; ++row)
				m[row][column] /= length;
		}
		m[0][2] = m[1][0] * m[2][1] - m[2][0] * m[1][1];
		m[1][2] = m[2][0] * m[0][1] - m[0][0] * m[2][1];
		m[2][2] = m[0][0] * m[1][1] - m[1][0] * m[0][1];
	}

	int GetWeaponID(const VrGrab::HandState &hand)
	{
		if (hand.hasSecondPistol)
			return C_WeaponCSBase::PISTOL;
		return hand.item != Holster::None && hand.isGun ? hand.weaponID : C_WeaponCSBase::NONE;
	}
}

void VrFeel::Reset()
{
	m_Barrels.clear();
	m_Hands[0] = m_Hands[1] = HandState();
}

void VrFeel::OnShot(VR &vr, int handIndex)
{
	if (handIndex < 0 || handIndex > 1 || !vr.m_Grab.IsManaged())
		return;
	HandState &hand = m_Hands[handIndex];
	const Clock::time_point now = Clock::now();
	const int weaponID = GetWeaponID(vr.m_Grab.GetHand(handIndex));
	const Handling handling = GetHandling(weaponID);
	// Every pellet comes here
	if (now - hand.lastShot < ShotInterval)
		return;
	hand.lastShot = now;
	Barrel &barrel = m_Barrels[GetGun(vr, handIndex)];
	barrel.heat = std::min(Cooled(barrel, now) + GetBarrelInfo(weaponID).heat * m_Heating, MaxHeat);
	barrel.when = now;
	if (handling.kick <= 0.0f || m_Recoil <= 0.0f)
		return;

	const bool isSupported = vr.m_Grab.GetHand(1 - handIndex).isSupporting;
	float strength = m_Recoil * (isSupported || IsOneHanded(weaponID) ? 1.0f : OneHandRecoil);
	if (hand.isShouldered)
		strength = m_Recoil * (isSupported ? ShoulderRecoil : OneHandShoulderRecoil);
	const float random = static_cast<float>(rand()) / RAND_MAX * 2.0f - 1.0f;
	const float kick = handling.kick * 0.0174533f * strength;
	hand.wantedPitch = std::min(hand.wantedPitch + kick * (1.0f + random * 0.12f), MaxPitch);
	// A pistol climbs straight up, or it seems to slip in the hand
	hand.wantedYaw = std::clamp(hand.wantedYaw + kick * (IsOneHanded(weaponID) ? 0.05f : 0.3f) * (static_cast<float>(rand()) / RAND_MAX * 2.0f - 1.0f), -0.12f, 0.12f);
	hand.wantedBack = std::min(hand.wantedBack + handling.back * std::min(strength, 1.5f), MaxBack);
	const float amplitude = std::min(0.35f + handling.kick * 0.09f, 1.0f);
	vr.m_Grab.Vibrate(handIndex, 0.04f, amplitude);
	if (isSupported)
		vr.m_Grab.Vibrate(1 - handIndex, 0.04f, amplitude * 0.7f);
}

void VrFeel::Update(VR &vr)
{
	const Clock::time_point now = Clock::now();
	const float seconds = std::min(std::chrono::duration<float>(now - m_LastUpdate).count(), 0.1f);
	m_LastUpdate = now;
	const float clock = std::fmod(std::chrono::duration<float>(now.time_since_epoch()).count(), 1000.0f);

	for (int i = 0; i < 2; ++i)
	{
		HandState &hand = m_Hands[i];
		hand.isMoved = false;
		// Slow waves with some quick ones, different for both hands
		const float phase = clock + i * 37.0f;
		const float waves[2] =
		{
			std::sin(phase * 43.0f) * 0.5f + std::sin(phase * 61.0f + 1.3f) * 0.3f + std::sin(phase * 9.0f) * 0.4f,
			std::sin(phase * 47.0f + 0.7f) * 0.5f + std::sin(phase * 67.0f) * 0.3f + std::sin(phase * 7.0f + 2.0f) * 0.4f
		};
		const float move = m_Tremble * TrembleMove * vr.m_VRScale;
		hand.tremor[0] = waves[0] * move;
		hand.tremor[1] = waves[1] * move;
		hand.tremor[2] = (waves[0] - waves[1]) * 0.6f * move;
		const int weaponID = vr.m_Grab.IsManaged() ? GetWeaponID(vr.m_Grab.GetHand(i)) : C_WeaponCSBase::NONE;
		if (weaponID == C_WeaponCSBase::NONE)
		{
			hand = HandState();
			continue;
		}
		const int itemId = vr.m_Grab.GetItemId(i);
		if (itemId != hand.itemId)
		{
			hand = HandState();
			hand.itemId = itemId;
		}

		const bool isSupported = vr.m_Grab.GetHand(1 - i).isSupporting;
		const bool isHeldWell = isSupported || IsOneHanded(weaponID);

		// The direction that the hands give it
		float wanted[3][3], support[3][3];
		for (int row = 0; row < 3; ++row)
		{
			for (int column = 0; column < 3; ++column)
				wanted[row][column] = vr.m_ControllerPoses[i].mDeviceToAbsoluteTracking.m[row][column];
		}
		if (vr.m_Grab.GetSupportRotation(i, support))
			Multiply(support, wanted, wanted);

		const bool wasShouldered = hand.isShouldered;
		hand.isShouldered = false;
		if (vr.m_Grab.GetHand(i).item == Holster::Primary)
		{
			const float down = 0.785398f + m_GunAngle * 0.0174533f;
			const float barrel[3] = { 0.0f, -std::sin(down), -std::cos(down) };
			float stock[3], place[3];
			for (int row = 0; row < 3; ++row)
				stock[row] = vr.m_Grab.GetHand(i).palm[row] - (wanted[row][1] * barrel[1] + wanted[row][2] * barrel[2]) * StockLength;
			vr.m_Grab.GetBody().ToLocal(stock, place);
			const float side = i == VrHands::Hand_Left ? -1.0f : 1.0f;
			const float offset[3] = { place[0] - ShoulderPlace[0] * side, place[1] - ShoulderPlace[1], place[2] - ShoulderPlace[2] };
			const float distance = std::sqrt(offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2]);
			hand.isShouldered = distance < (wasShouldered ? ShoulderLeaveDistance : ShoulderDistance);
			if (hand.isShouldered && !wasShouldered)
				vr.m_Grab.Vibrate(i, 0.03f, 0.35f);
		}

		const float hold = hand.isShouldered ? (isSupported ? ShoulderWeight : OneHandShoulderWeight) : isHeldWell ? 1.0f : OneHandWeight;
		const float weight = GetHandling(weaponID).weight * m_Weight * hold;
		const float follow = weight > 0.0f && hand.hasSmooth ? 1.0f - std::exp(-seconds / weight) : 1.0f;
		for (int row = 0; row < 3; ++row)
		{
			for (int column = 0; column < 3; ++column)
				hand.smooth[row][column] += (wanted[row][column] - hand.smooth[row][column]) * follow;
		}
		Orthonormalize(hand.smooth);
		hand.hasSmooth = true;

		// The kick comes quickly, but not at once
		const float rise = 1.0f - std::exp(-seconds / RiseTime);
		const float decay = std::exp(-seconds / (isHeldWell || hand.isShouldered ? ReturnTime : OneHandReturnTime));
		hand.pitch += (hand.wantedPitch - hand.pitch) * rise;
		hand.yaw += (hand.wantedYaw - hand.yaw) * rise;
		hand.back += (hand.wantedBack - hand.back) * rise;
		hand.wantedPitch *= decay;
		hand.wantedYaw *= decay;
		hand.wantedBack *= decay;

		// From where the hands point to where the gun points
		float behind[3][3];
		for (int row = 0; row < 3; ++row)
		{
			for (int column = 0; column < 3; ++column)
				behind[row][column] = wanted[0][row] * hand.smooth[0][column] + wanted[1][row] * hand.smooth[1][column] + wanted[2][row] * hand.smooth[2][column];
		}
		constexpr float right[3] = { 1.0f, 0.0f, 0.0f };
		float pitch[3][3], yaw[3][3];
		const float tremble = m_Tremble * TremblePitch * (hand.isShouldered ? ShoulderTremble : isSupported ? 1.0f : OneHandTremble);
		AxisRotation(right, hand.pitch - m_GunAngle * 0.0174533f + waves[0] * tremble, pitch);
		AxisRotation(UpDirection, hand.yaw + waves[1] * tremble, yaw);
		Multiply(behind, yaw, hand.turn);
		Multiply(hand.turn, pitch, hand.turn);
		const float grip[3] = { i == VrHands::Hand_Left ? -GloveGrip[0] : GloveGrip[0], GloveGrip[1], GloveGrip[2] };
		for (int row = 0; row < 3; ++row)
		{
			hand.shift[row] = grip[row] - BarrelDirection[row] * hand.back;
			for (int column = 0; column < 3; ++column)
				hand.shift[row] -= hand.turn[row][column] * grip[column];
		}
		hand.isMoved = true;
	}
}

VrFeel::GunKey VrFeel::GetGun(VR &vr, int hand)
{
	const bool isSecond = vr.m_Grab.GetHand(hand).hasSecondPistol;
	const VrGrab::HandState &owner = vr.m_Grab.GetHand(isSecond ? 1 - hand : hand);
	return { owner.weapon ? owner.weapon : reinterpret_cast<const void *>(static_cast<uintptr_t>(owner.id)), isSecond };
}

float VrFeel::Cooled(const Barrel &barrel, Clock::time_point now)
{
	return barrel.heat > 0.0f ? barrel.heat * std::exp(-std::chrono::duration<float>(now - barrel.when).count() / CoolingTime) : 0.0f;
}

float VrFeel::GetHeat(VR &vr, int hand) const
{
	const auto found = m_Barrels.find(GetGun(vr, hand));
	return found == m_Barrels.end() ? 0.0f : Cooled(found->second, Clock::now());
}

void VrFeel::ShowHeat(VR &vr)
{
	vr.m_Sights.ClearGlows();
	const Clock::time_point now = Clock::now();
	for (auto it = m_Barrels.begin(); it != m_Barrels.end();)
		it = Cooled(it->second, now) < 0.01f ? m_Barrels.erase(it) : std::next(it);
	if (m_Barrels.empty() || !vr.m_Grab.IsManaged())
		return;

	for (int i = 0; i < 2; ++i)
	{
		const int weaponID = GetWeaponID(vr.m_Grab.GetHand(i));
		const BarrelInfo info = GetBarrelInfo(weaponID);
		const float heat = GetHeat(vr, i);
		if (!info.barrel || heat < 0.10f)
			continue;
		vr.m_Sights.AddGlow(i, info.barrel, info.barrel->length * (0.5f + 0.5f * std::min(heat, 1.0f)), heat);

		// It smokes once the shooting stops
		HandState &hand = m_Hands[i];
		const float *muzzle = vr.m_Sights.GetDrawnMuzzle(i);
		if (muzzle && heat > SmokeHeat && now - hand.lastShot > std::chrono::milliseconds(180) && now > hand.nextSmoke)
		{
			hand.nextSmoke = now + std::chrono::milliseconds(static_cast<int>(1100.0f - 700.0f * std::min(heat, 1.0f)));
			Hooks::ShowParticle("weapon_muzzle_smoke", Vector(muzzle[0], muzzle[1], muzzle[2]), QAngle(-90.0f, 0.0f, 0.0f));
		}
	}
}

void VrFeel::SetPush(int hand, const float push[3])
{
	memcpy(m_Hands[hand].push, push, sizeof(m_Hands[hand].push));
}

void VrFeel::AddPush(int hand, const float push[3])
{
	for (int row = 0; row < 3; ++row)
		m_Hands[hand].push[row] += push[row];
}

void VrFeel::SetDeflection(int hand, const float turn[3])
{
	const float angle = std::sqrt(turn[0] * turn[0] + turn[1] * turn[1] + turn[2] * turn[2]);
	m_Hands[hand].isDeflected = angle > 1e-4f;
	if (!m_Hands[hand].isDeflected)
		return;
	const float axis[3] = { turn[0] / angle, turn[1] / angle, turn[2] / angle };
	AxisRotation(axis, angle, m_Hands[hand].deflection);
}

HandMatrix VrFeel::Apply(int handIndex, const HandMatrix &held) const
{
	const HandState &hand = m_Hands[handIndex];
	HandMatrix result = held;
	if (hand.isMoved)
	{
		HandMatrix local;
		for (int row = 0; row < 3; ++row)
		{
			memcpy(local.m[row], hand.turn[row], sizeof(hand.turn[row]));
			local.m[row][3] = hand.shift[row];
		}
		result = HandMatrixMultiply(held, local);
	}
	if (hand.isDeflected)
	{
		const float grip[3] = { handIndex == VrHands::Hand_Left ? -GloveGrip[0] : GloveGrip[0], GloveGrip[1], GloveGrip[2] };
		const HandMatrix before = result;
		for (int row = 0; row < 3; ++row)
		{
			for (int column = 0; column < 3; ++column)
				result.m[row][column] = hand.deflection[row][0] * before.m[0][column] + hand.deflection[row][1] * before.m[1][column] + hand.deflection[row][2] * before.m[2][column];
			for (int column = 0; column < 3; ++column)
				result.m[row][3] += (before.m[row][column] - result.m[row][column]) * grip[column];
		}
	}
	for (int row = 0; row < 3; ++row)
		result.m[row][3] += hand.push[row] + hand.tremor[row];
	return result;
}

bool VrFeel::GetRotation(int handIndex, const HandMatrix &held, float rotation[3][3]) const
{
	const HandState &hand = m_Hands[handIndex];
	if (!hand.isMoved)
	{
		if (hand.isDeflected)
			memcpy(rotation, hand.deflection, sizeof(hand.deflection));
		return hand.isDeflected;
	}
	const float scale = held.m[0][0] * held.m[0][0] + held.m[1][0] * held.m[1][0] + held.m[2][0] * held.m[2][0];
	float turned[3][3];
	for (int row = 0; row < 3; ++row)
	{
		for (int column = 0; column < 3; ++column)
			turned[row][column] = held.m[row][0] * hand.turn[0][column] + held.m[row][1] * hand.turn[1][column] + held.m[row][2] * hand.turn[2][column];
	}
	for (int row = 0; row < 3; ++row)
	{
		for (int column = 0; column < 3; ++column)
			rotation[row][column] = (turned[row][0] * held.m[column][0] + turned[row][1] * held.m[column][1] + turned[row][2] * held.m[column][2]) / scale;
	}
	if (hand.isDeflected)
		Multiply(hand.deflection, rotation, rotation);
	return true;
}
