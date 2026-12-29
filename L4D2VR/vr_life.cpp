#include "vr_life.h"
#include "vr.h"
#include <Windows.h>
#include "sdk.h"
#include "trace.h"
#include "game.h"
#include "hooks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
	constexpr unsigned int SolidMask = 0x4600400B;
	constexpr uintptr_t OriginOffset = 0x124;

	constexpr float DryTime = 45.0f; // seconds
	constexpr float WearTime = 260.0f;

	constexpr float HurtHealth = 40.0f;
	constexpr float DropDistance = 46.0f; // game units

	constexpr float ShieldCosine = 0.64f; // 50 degrees to each side

	constexpr float CutSpeed = 1.9f;  // meters per second
	constexpr float BladeLength = 0.62f;
	constexpr int StuckChance = 32;   // percent
	constexpr float PullOut = 0.17f;  // meters
	constexpr auto StuckTime = std::chrono::milliseconds(900);

	constexpr auto ReachDelay = std::chrono::milliseconds(260);
	constexpr auto MoveInterval = std::chrono::milliseconds(15);

	constexpr int MaxPuddles = 44;    // of one can
	constexpr float PuddleStep = 15.0f;
	constexpr float FlameReach = 13.0f;
	constexpr float SoakTime = 0.35f; // seconds
	constexpr auto PuddleTime = std::chrono::seconds(180);

	constexpr float CordReach = 0.24f;
	constexpr float CordLength = 0.30f;
	constexpr float CordSpeed = 0.8f;

	constexpr auto SignTime = std::chrono::milliseconds(550);
	constexpr auto SignPause = std::chrono::milliseconds(4500);

	constexpr float SmallRoom = 190.0f;
	constexpr float PileReach = 34.0f;

	float Length(const float v[3])
	{
		return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	}

	float Distance(const float a[3], const float b[3])
	{
		const float offset[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
		return Length(offset);
	}

	float Random()
	{
		return static_cast<float>(rand()) / RAND_MAX * 2.0f - 1.0f;
	}

	void ToWorld(VR &vr, const float tracking[3], float world[3], bool isPoint = true)
	{
		for (int row = 0; row < 3; ++row)
		{
			const float *m = vr.m_TrackingToWorld.m[row];
			world[row] = m[0] * tracking[0] + m[1] * tracking[1] + m[2] * tracking[2] + (isPoint ? m[3] : 0.0f);
		}
	}

	// Where a gun, a blade or a finger points, and the side of the thumb. Without scale.
	void GetDirections(const HandMatrix &held, float forward[3], float up[3])
	{
		float length = 0.0f;
		for (int row = 0; row < 3; ++row)
		{
			forward[row] = -held.m[row][1] - held.m[row][2];
			up[row] = held.m[row][1] - held.m[row][2];
			length += forward[row] * forward[row];
		}
		length = std::max(std::sqrt(length), 1e-6f);
		for (int row = 0; row < 3; ++row)
		{
			forward[row] /= length;
			up[row] /= length;
		}
	}

	// From meters along z to the world
	HandMatrix GetStick(const float from[3], const float to[3], float unitsPerMeter)
	{
		const float z[3] = { to[0] - from[0], to[1] - from[1], to[2] - from[2] };
		const float length = std::max(Length(z), 1e-4f);
		float x[3] = { -z[1], z[0], 0.0f };
		if (Length(x) < length * 0.05f)
		{
			x[0] = 0.0f;
			x[1] = -z[2];
			x[2] = z[1];
		}
		const float width = Length(x);
		HandMatrix frame;
		for (int row = 0; row < 3; ++row)
		{
			const int next = (row + 1) % 3, last = (row + 2) % 3;
			frame.m[row][0] = x[row] / width * unitsPerMeter;
			frame.m[row][1] = (z[next] * x[last] - z[last] * x[next]) / (length * width) * unitsPerMeter;
			frame.m[row][2] = z[row];
			frame.m[row][3] = from[row];
		}
		return frame;
	}

	bool TraceDown(Game &game, const void *localPlayer, const float from[3], float distance, float hit[3])
	{
		CTraceFilterSkipNPCsAndPlayers filter(static_cast<IHandleEntity *>(const_cast<void *>(localPlayer)), 0);
		CGameTrace trace;
		Ray_t ray;
		ray.Init(Vector(from[0], from[1], from[2]), Vector(from[0], from[1], from[2] - distance), Vector(-0.2f, -0.2f, -0.1f), Vector(0.2f, 0.2f, 0.1f));
		game.m_EngineTrace->TraceRay(ray, SolidMask, &filter, &trace);
		if (trace.startsolid || trace.fraction >= 1.0f || trace.plane.normal.z < 0.7f)
			return false;
		hit[0] = trace.endpos.x;
		hit[1] = trace.endpos.y;
		hit[2] = trace.endpos.z;
		return true;
	}

	float GetLoudness(int weaponID)
	{
		switch (weaponID)
		{
		case C_WeaponCSBase::MAC10: // it has a silencer
			return 0.0f;
		case C_WeaponCSBase::PISTOL:
		case C_WeaponCSBase::UZI:
		case C_WeaponCSBase::MP5:
			return 0.10f;
		case C_WeaponCSBase::MAGNUM:
		case C_WeaponCSBase::HUNTING_RIFLE:
		case C_WeaponCSBase::SNIPER_MILITARY:
		case C_WeaponCSBase::SCOUT:
			return 0.36f;
		case C_WeaponCSBase::AWP:
		case C_WeaponCSBase::PUMPSHOTGUN:
		case C_WeaponCSBase::SHOTGUN_CHROME:
		case C_WeaponCSBase::AUTOSHOTGUN:
		case C_WeaponCSBase::SPAS:
			return 0.42f;
		default:
			return 0.15f;
		}
	}
}

void VrLife::Reset()
{
	for (HandState &hand : m_Hands)
		hand = HandState();
	m_Mist.clear();
	m_Puddles.clear();
	m_Soaked.clear();
	m_Piles.clear();
	m_Face.clear();
	m_VomitSeen = -1.0f;
	m_HasBile = false;
	m_Burns = 0;
	m_Heat = m_Fire = 0.0f;
	m_Stride = 1.0f;
	m_ShieldHits = 0;
	m_RunningSaw = 0;
	m_Noise = 0.0f;
	m_IsCold = m_WasPouring = false;
	m_Poured = 0;
	m_FireAt = m_NextPiles = m_NextRoom = Clock::time_point();
}

bool VrLife::IsFree(VR &vr, int hand) const
{
	const VrGrab::HandState &grab = vr.m_Grab.GetHand(hand);
	return vr.m_IsControllerTracked[hand] && !(m_HasCan && hand == VrHands::Hand_Right) && grab.GetSlot() == Holster::None && !grab.isSupporting && !vr.m_Sights.IsHolding(hand)
		&& !vr.m_Reload.IsHandBusy(hand) && !vr.m_Climb.IsHolding(hand) && !vr.m_Action.IsHolding(hand) && !vr.m_Touch.IsHandBusy(hand) && !vr.m_Fun.IsHolding(hand) && !vr.m_Radio.IsHolding(hand);
}

void VrLife::AddBlood(int hand, float amount)
{
	if (!m_HasBlood)
		return;
	HandState &state = m_Hands[hand];
	state.blood = std::min(state.blood + amount * (0.7f + 0.3f * Random()), 1.0f);
	state.dryness *= 0.35f;
	// It gets on the other one too
	HandState &other = m_Hands[1 - hand];
	other.blood = std::min(other.blood + amount * (0.45f + 0.25f * Random()), 1.0f);
	other.dryness *= 0.5f;
}

void VrLife::SplashFace(float chance)
{
	if (!m_HasFaceBlood || rand() % 1000 >= static_cast<int>(chance * 1000.0f))
		return;
	const int count = 1 + rand() % 3;
	for (int i = 0; i < count && m_Face.size() < 9; ++i)
	{
		// Mostly around what the player looks at
		const float angle = Random() * 3.14159265f, radius = 0.32f + 0.28f * std::fabs(Random());
		m_Face.push_back({ std::cos(angle) * radius, std::sin(angle) * radius * 0.85f, 0.11f + 0.07f * (Random() + 1.0f), 0.86f, 0.0f, Random() * 40.0f });
	}
}

// What a boomer leaves on the face. The game shows its own too, until the time is over or it was
// wiped off. The zombies still smell it.
void VrLife::UpdateBile(const void *localPlayer)
{
	// DT_TerrorPlayer
	constexpr uintptr_t vomitStartOffset = 0x27F0;
	constexpr uintptr_t timerEndOffset = 0x1FD4; // m_itTimer.m_timestamp
	char *player = const_cast<char *>(static_cast<const char *>(localPlayer));
	const float start = *reinterpret_cast<const float *>(player + vomitStartOffset);
	if (!m_CanWipeBile || m_VomitSeen < 0.0f || start < m_VomitSeen)
	{
		m_VomitSeen = std::max(start, 0.0f);
	}
	else if (start > m_VomitSeen)
	{
		m_VomitSeen = start;
		if (!m_HasBile)
			Game::logMsg("[Life] bile on the face");
		m_HasBile = true;
		int count = 0;
		for (const Splash &splash : m_Face)
			count += splash.isBile;
		for (; count < 13; ++count)
		{
			const float angle = count * 2.4f + Random() * 0.5f, radius = 0.17f * std::sqrt(static_cast<float>(count));
			m_Face.push_back({ std::cos(angle) * radius, std::sin(angle) * radius * 0.85f, 0.19f + 0.06f * Random(), 0.93f, 0.0f, Random() * 40.0f, true });
		}
	}
	if (m_HasBile && std::none_of(m_Face.begin(), m_Face.end(), [](const Splash &splash) { return splash.isBile; }))
	{
		m_HasBile = false;
		*reinterpret_cast<float *>(player + timerEndOffset) = 0.0f;
		Game::logMsg("[Life] the face is clean again");
	}
}

// The blood on the face goes off with a hand, or slowly by itself
void VrLife::UpdateFace(VR &vr, float seconds)
{
	const vr::TrackedDevicePose_t &pose = vr.m_Poses[vr::k_unTrackedDeviceIndex_Hmd];
	static std::vector<VrSights::Splat> splats;
	splats.clear();
	HandMatrix head = {};
	if (m_Face.empty() || !pose.bPoseIsValid)
	{
		vr.m_Sights.SetSplats(head, splats);
		return;
	}
	const auto &m = pose.mDeviceToAbsoluteTracking.m;
	for (int i = 0; i < 2; ++i)
	{
		if (!vr.m_IsControllerTracked[i])
			continue;
		const VrGrab::HandState &grab = vr.m_Grab.GetHand(i);
		// In front of the face: right, up, back
		float offset[3], local[3];
		for (int row = 0; row < 3; ++row)
			offset[row] = grab.palm[row] - m[row][3];
		for (int axis = 0; axis < 3; ++axis)
			local[axis] = m[0][axis] * offset[0] + m[1][axis] * offset[1] + m[2][axis] * offset[2];
		if (std::fabs(local[0]) > 0.17f || std::fabs(local[1]) > 0.16f || local[2] < -0.24f || local[2] > 0.06f || Length(grab.velocity) < 0.22f)
			continue;
		float wiped = 0.0f;
		for (Splash &splash : m_Face)
		{
			// Bile is thick
			const float part = std::min(splash.alpha, seconds * (splash.isBile ? 0.95f : 2.6f));
			splash.alpha -= part;
			if (splash.isBile)
			{
				if (Clock::now() > m_NextSquish)
				{
					m_NextSquish = Clock::now() + std::chrono::milliseconds(380);
					Hooks::PlayGunSound(rand() % 2 ? "physics/flesh/flesh_squishy_impact_hard3.wav" : "physics/flesh/flesh_squishy_impact_hard4.wav", 0.3f);
					vr.m_Grab.Vibrate(i, 0.05f, 0.5f);
				}
				splash.y -= seconds * 0.12f;
				continue;
			}
			splash.y -= seconds * 0.05f;
			wiped += part;
		}
		if (wiped > 0.0f)
		{
			vr.m_Grab.Vibrate(i, 0.02f, 0.25f);
			m_Hands[i].blood = std::min(m_Hands[i].blood + wiped * 0.05f, 1.0f);
			m_Hands[i].dryness *= 0.97f;
		}
	}
	for (Splash &splash : m_Face)
	{
		splash.alpha -= seconds / (splash.isBile ? 19.0f : m_IsCold ? 14.0f : 45.0f);
		splash.dryness = std::min(splash.dryness + seconds / 25.0f, 1.0f);
		// Runs down as long as it's wet
		splash.y -= seconds * (splash.isBile ? 0.016f : 0.006f) * (1.0f - splash.dryness);
	}
	m_Face.erase(std::remove_if(m_Face.begin(), m_Face.end(), [](const Splash &splash) { return splash.alpha <= 0.02f; }), m_Face.end());
	for (const Splash &splash : m_Face)
		splats.push_back({ splash.x, splash.y, splash.size, splash.alpha, splash.dryness, splash.seed, splash.isBile ? 1.0f : 0.0f });

	float position[3];
	const float place[3] = { m[0][3], m[1][3], m[2][3] };
	ToWorld(vr, place, position);
	for (int column = 0; column < 3; ++column)
	{
		const float axis[3] = { m[0][column], m[1][column], m[2][column] };
		float world[3];
		ToWorld(vr, axis, world, false);
		for (int row = 0; row < 3; ++row)
			head.m[row][column] = world[row];
	}
	for (int row = 0; row < 3; ++row)
		head.m[row][3] = position[row];
	vr.m_Sights.SetSplats(head, splats);
}

// Survivors of the game don't burn after they left a fire. These do, until it's patted out.
void VrLife::UpdateFire(VR &vr, Game &game, int health, float seconds, Clock::time_point now)
{
	const int burns = m_Burns.exchange(0);
	m_Heat = std::max(m_Heat - seconds * 0.35f, 0.0f) + burns * 0.22f;
	if (!m_CanBurn || health <= 0)
	{
		m_Fire = m_Heat = 0.0f;
		return;
	}
	if (m_Heat > 0.75f && m_Fire < 0.6f)
	{
		if (m_Fire <= 0.0f)
		{
			Game::logMsg("[Life] the clothes burn");
			Hooks::PlayGunSound("ambient/fire/gascan_ignite1.wav", 0.5f);
			m_NextBurn = now + std::chrono::milliseconds(1200);
		}
		m_Fire = 1.0f;
		m_Heat = 0.4f;
	}
	if (m_Fire <= 0.0f)
		return;
	m_Fire = std::max(m_Fire - seconds / (m_IsCold ? 5.0f : 11.0f), 0.0f);

	const VrBody &body = vr.m_Grab.GetBody();
	for (int i = 0; i < 2; ++i)
	{
		const VrGrab::HandState &grab = vr.m_Grab.GetHand(i), &other = vr.m_Grab.GetHand(1 - i);
		if (!vr.m_IsControllerTracked[i] || now < m_Hands[i].nextPat || Length(grab.velocity) < 0.75f)
			continue;
		float local[3];
		body.ToLocal(grab.palm, local);
		const bool isAtChest = std::fabs(local[0]) < 0.27f && local[1] < -0.02f && local[1] > -0.70f && local[2] > -0.36f && local[2] < 0.15f;
		const bool isAtArm = vr.m_IsControllerTracked[1 - i] && Distance(grab.palm, other.palm) < 0.24f;
		if (!isAtChest && !isAtArm)
			continue;
		m_Hands[i].nextPat = now + std::chrono::milliseconds(230);
		m_Fire = std::max(m_Fire - 0.24f, 0.0f);
		vr.m_Grab.Vibrate(i, 0.05f, 0.9f);
		Hooks::PlayGunSound("physics/body/body_medium_impact_soft5.wav", 0.7f);
		if (m_Fire <= 0.0f)
			Game::logMsg("[Life] patted out");
	}
	if (now > m_NextBurn)
	{
		m_NextBurn = now + std::chrono::milliseconds(900);
		vr.m_Grab.CallScript(game, "script ::L4D2VR.Run(::L4D2VR.BurnClothes)");
	}

	// On the arms, the chest and the shoulders
	static constexpr float places[][3] = { { -0.12f, -0.26f, -0.13f }, { 0.10f, -0.36f, -0.14f }, { 0.02f, -0.50f, -0.13f }, { -0.19f, -0.10f, -0.03f }, { 0.19f, -0.10f, -0.03f } };
	const float time = std::fmod(std::chrono::duration<float>(now.time_since_epoch()).count(), 1000.0f);
	const auto addFlame = [&](const float position[3], int n, float size)
	{
		const float tall = size * (0.35f + 0.65f * m_Fire) * (0.8f + 0.2f * std::sin(time * (9.0f + n * 1.9f) + n * 2.0f)) * vr.m_VRScale;
		const HandMatrix frame = { { { tall, 0.0f, 0.0f, position[0] }, { 0.0f, 0.0f, -tall, position[1] }, { 0.0f, tall, 0.0f, position[2] } } };
		vr.m_Sights.AddProp(PropType::Flame, frame);
	};
	int n = 0;
	for (const auto &place : places)
	{
		if (m_Fire < 0.15f * n)
			break;
		float tracking[3], position[3];
		body.FromLocal(place, tracking);
		ToWorld(vr, tracking, position);
		addFlame(position, n++, 0.16f);
	}
	for (int i = 0; i < 2; ++i)
	{
		if (!vr.m_IsControllerTracked[i] || m_Fire < 0.3f * i)
			continue;
		// Behind the wrist
		const HandMatrix held = vr.GetHeldTransform(i);
		float palm[3];
		ToWorld(vr, vr.m_Grab.GetHand(i).palm, palm);
		for (int row = 0; row < 3; ++row)
			palm[row] += held.m[row][2] * 0.13f;
		addFlame(palm, 5 + i, 0.13f);
	}
}

// The script knows whether a smoker has the player, and where he is.
void VrLife::UpdateTongue(VR &vr, Game &game, int handIndex, Clock::time_point now)
{
	HandState &hand = m_Hands[handIndex];
	const VrGrab::HandState &grab = vr.m_Grab.GetHand(handIndex);
	if (!m_CanCutTongue || !vr.m_IsControllerTracked[handIndex])
		return;
	float palm[3];
	ToWorld(vr, grab.palm, palm);
	char call[160];
	if (grab.isMelee)
	{
		if (Length(grab.velocity) < 1.6f || now < hand.nextTongue)
			return;
		hand.nextTongue = now + std::chrono::milliseconds(160);
		const HandMatrix held = vr.GetHeldTransform(handIndex);
		float tip[3];
		for (int row = 0; row < 3; ++row)
			tip[row] = palm[row] + (held.m[row][1] * 0.598f - held.m[row][2] * 0.801f) * BladeLength;
		snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.CutTongue,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f)", palm[0], palm[1], palm[2], tip[0], tip[1], tip[2]);
		vr.m_Grab.CallScript(game, call);
		return;
	}
	// Taken with an empty hand, and pulled
	const bool isHeld = grab.GetSlot() == Holster::None && !grab.released && grab.pressed;
	if (!isHeld)
	{
		hand.isAtTongue = false;
		return;
	}
	if (!hand.isAtTongue)
	{
		hand.isAtTongue = true;
		memcpy(hand.tongue, grab.palm, sizeof(hand.tongue));
		return;
	}
	if (now < hand.nextTongue || Distance(grab.palm, hand.tongue) < 0.22f || Length(grab.velocity) < 0.7f)
		return;
	float start[3];
	ToWorld(vr, hand.tongue, start);
	memcpy(hand.tongue, grab.palm, sizeof(hand.tongue));
	hand.nextTongue = now + std::chrono::milliseconds(220);
	snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.PullTongue,%.1f,%.1f,%.1f)", start[0], start[1], start[2]);
	vr.m_Grab.CallScript(game, call);
}

void VrLife::ShowMagazine(VR &vr, int handIndex)
{
	HandMatrix frames[2];
	PropType type = PropType::Cartridge;
	const int count = vr.m_Reload.GetHeldBullets(handIndex, type, frames);
	for (int i = 0; i < count; ++i)
		vr.m_Sights.AddProp(type, frames[i]);
}

void VrLife::UpdateBlood(VR &vr, Clock::time_point now, float seconds)
{
	for (HandState &hand : m_Hands)
	{
		hand.dryness = std::min(hand.dryness + seconds / DryTime, 1.0f);
		// The rain washes it off
		hand.blood = m_HasBlood ? std::max(hand.blood - seconds / (m_IsCold ? WearTime * 0.25f : WearTime), 0.0f) : 0.0f;
	}
}

void VrLife::UpdateBreath(VR &vr, Clock::time_point now, float seconds)
{
	const vr::TrackedDevicePose_t &pose = vr.m_Poses[vr::k_unTrackedDeviceIndex_Hmd];
	if (m_HasBreath && (m_IsCold || m_IsBreathForced) && pose.bPoseIsValid)
	{
		// Out for a second, in for the rest. Faster when hurt.
		const float period = m_Stride < 1.0f ? 2.3f : 3.6f;
		float time = std::chrono::duration<float>(now - m_BreathSince).count();
		if (time > period)
		{
			m_BreathSince = now;
			time = 0.0f;
		}
		static float wait = 0.0f;
		wait += seconds;
		if (time < 0.9f && wait > 0.11f)
		{
			wait = 0.0f;
			const auto &m = pose.mDeviceToAbsoluteTracking.m;
			float mouth[3], out[3], position[3], direction[3];
			for (int row = 0; row < 3; ++row)
			{
				mouth[row] = m[row][1] * -0.13f + m[row][2] * -0.17f + m[row][3];
				out[row] = m[row][1] * -0.35f - m[row][2] * 0.94f;
			}
			ToWorld(vr, mouth, position);
			ToWorld(vr, out, direction, false);
			Mist mist;
			for (int row = 0; row < 3; ++row)
			{
				mist.position[row] = position[row];
				mist.velocity[row] = direction[row] * (0.80f - time * 0.4f) + Random() * 0.8f;
			}
			mist.age = 0.0f;
			mist.life = 1.7f + 0.3f * Random();
			mist.seed = Random() * 40.0f;
			m_Mist.push_back(mist);
		}
	}
	for (Mist &mist : m_Mist)
	{
		mist.age += seconds;
		const float drag = std::exp(-seconds * 2.6f);
		for (int row = 0; row < 3; ++row)
		{
			mist.velocity[row] *= drag;
			mist.position[row] += mist.velocity[row] * seconds;
		}
		mist.position[2] += 3.0f * seconds;
		const float part = std::min(mist.age / mist.life, 1.0f);
		// Comes and goes slowly, and not while the head is in it
		const float in = std::min(part / 0.35f, 1.0f), out = 1.0f - part;
		const float offset[3] = { mist.position[0] - vr.m_HmdPosAbs.x, mist.position[1] - vr.m_HmdPosAbs.y, mist.position[2] - vr.m_HmdPosAbs.z };
		const float closeness = std::clamp((Length(offset) / vr.m_VRScale - 0.14f) / 0.16f, 0.0f, 1.0f);
		const float color[3] = { 0.20f, 0.21f, 0.23f };
		vr.m_Sights.AddPuff(mist.position, (0.035f + 0.075f * std::sqrt(part)) * vr.m_VRScale, color, 0.055f * in * in * (3.0f - 2.0f * in) * out * out * closeness, mist.seed);
	}
	m_Mist.erase(std::remove_if(m_Mist.begin(), m_Mist.end(), [](const Mist &mist) { return mist.age >= mist.life; }), m_Mist.end());
}

void VrLife::UpdateLimp(VR &vr, Game &game, const void *localPlayer, int health, float floor, Clock::time_point now)
{
	m_Stride = 1.0f;
	if (!m_HasLimp || health <= 0 || health >= HurtHealth || vr.m_Climb.IsHolding())
		return;
	// One leg is slower than the other
	const float hurt = 1.0f - health / HurtHealth;
	const float time = std::fmod(std::chrono::duration<float>(now.time_since_epoch()).count(), 1000.0f);
	m_Stride = 1.0f - (0.18f + 0.30f * hurt) * (0.5f + 0.5f * std::sin(time * 7.2f));

	const float here[3] = { vr.m_HmdPosAbs.x, vr.m_HmdPosAbs.y, 0.0f };
	if (Distance(here, m_LastDrop) < DropDistance * (1.6f - hurt))
		return;
	const bool isNew = m_LastDrop[0] == 0.0f && m_LastDrop[1] == 0.0f;
	memcpy(m_LastDrop, here, sizeof(m_LastDrop));
	if (isNew)
		return;
	m_LeftFoot = !m_LeftFoot;
	char call[128];
	snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.BloodDrop,%.1f,%.1f,%.1f)", here[0] + Random() * 6.0f, here[1] + Random() * 6.0f, floor + 4.0f);
	vr.m_Grab.CallScript(game, call);
}

bool VrLife::IsShielded(VR &vr, Game &game, int attacker)
{
	const int held = m_HasShield ? vr.m_Action.GetHeldZombie() : 0;
	if (held == 0 || attacker == held)
		return false;
	const char *zombie = reinterpret_cast<const char *>(game.GetClientEntity(attacker));
	const char *shield = reinterpret_cast<const char *>(game.GetClientEntity(held));
	if (!zombie || !shield || strcmp(Hooks::GetNetworkClass(attacker) ? Hooks::GetNetworkClass(attacker) : "", "Infected") != 0)
		return false;
	const float *from = reinterpret_cast<const float *>(zombie + OriginOffset);
	const float *middle = reinterpret_cast<const float *>(shield + OriginOffset);
	const float a[2] = { from[0] - vr.m_HmdPosAbs.x, from[1] - vr.m_HmdPosAbs.y };
	const float b[2] = { middle[0] - vr.m_HmdPosAbs.x, middle[1] - vr.m_HmdPosAbs.y };
	const float size = std::hypot(a[0], a[1]) * std::hypot(b[0], b[1]);
	if (size < 1.0f || (a[0] * b[0] + a[1] * b[1]) / size < ShieldCosine)
		return false;
	++m_ShieldHits;
	return true;
}

void VrLife::UpdateShield(VR &vr, Game &game)
{
	const int hits = m_ShieldHits.exchange(0);
	const int held = vr.m_Action.GetHeldZombie();
	if (hits == 0 || held == 0)
		return;
	for (int i = 0; i < 2; ++i)
	{
		if (vr.m_Action.IsHolding(i))
		{
			vr.m_Grab.Vibrate(i, 0.09f, 1.0f);
			AddBlood(i, 0.2f);
		}
	}
	char call[96];
	snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.Shield,%d,%d)", held, hits);
	vr.m_Grab.CallScript(game, call);
	Game::logMsg("[Life] the zombie in the hand was hit");
}

// The game decides what a swing does. This is about how it feels.
void VrLife::UpdateBlade(VR &vr, int handIndex, Clock::time_point now)
{
	HandState &hand = m_Hands[handIndex];
	const VrGrab::HandState &grab = vr.m_Grab.GetHand(handIndex);
	if (!grab.isMelee || grab.isChainsaw)
	{
		hand.isStuck = false;
		return;
	}
	float palm[3];
	ToWorld(vr, grab.palm, palm);
	if (hand.isStuck)
	{
		float back[3] = { hand.stuck[0] - palm[0], hand.stuck[1] - palm[1], hand.stuck[2] - palm[2] };
		const float distance = Length(back) / vr.m_VRScale;
		if (now > hand.stuckUntil || distance > PullOut)
		{
			hand.isStuck = false;
			if (distance > PullOut)
			{
				vr.m_Grab.Vibrate(handIndex, 0.10f, 1.0f);
				Hooks::PlayGunSound("physics/flesh/flesh_squishy_impact_hard2.wav", 0.7f);
				AddBlood(handIndex, 0.25f);
			}
			return;
		}
		// It gives way slowly
		const float hold = 1.0f - distance / PullOut * 0.45f;
		for (float &value : back)
			value *= hold;
		vr.m_Feel.AddPush(handIndex, back);
		vr.m_Grab.Vibrate(handIndex, 0.02f, 0.25f + distance / PullOut * 0.5f);
		return;
	}
	if (now < hand.nextCut || Length(grab.velocity) < CutSpeed)
		return;
	// The same way as HandleDirection in vr_grab.cpp
	const HandMatrix held = vr.GetHeldTransform(handIndex);
	float blade[3];
	for (int row = 0; row < 3; ++row)
		blade[row] = held.m[row][1] * 0.598f - held.m[row][2] * 0.801f;
	for (const VrAction::Target &target : vr.m_Action.m_Targets)
	{
		if (target.kind != VrAction::Kind::Common && target.kind != VrAction::Kind::Special)
			continue;
		bool isHit = false;
		for (float along = 0.15f; along <= BladeLength && !isHit; along += 0.12f)
		{
			const float point[3] = { palm[0] + blade[0] * along, palm[1] + blade[1] * along, palm[2] + blade[2] * along };
			const float height = point[2] - target.origin[2];
			isHit = height > 6.0f && height < 74.0f && std::hypot(point[0] - target.origin[0], point[1] - target.origin[1]) < 12.0f;
		}
		if (!isHit)
			continue;
		hand.nextCut = now + std::chrono::milliseconds(450);
		AddBlood(handIndex, 0.16f);
		SplashFace(0.45f);
		const VrFit::Model *model = vr.m_Fit.GetItemModel(vr.m_Grab.GetItemId(handIndex));
		const auto has = [&](const char *name) { return model && model->name.find(name) != std::string::npos; };
		const bool isSharp = has("machete") || has("katana") || has("fireaxe") || has("knife") || has("pitchfork") || has("crowbar");
		if (m_CanStick && isSharp && rand() % 100 < StuckChance)
		{
			hand.isStuck = true;
			hand.stuckUntil = now + StuckTime;
			memcpy(hand.stuck, palm, sizeof(hand.stuck));
			vr.m_Grab.Vibrate(handIndex, 0.12f, 1.0f);
			Hooks::PlayGunSound("physics/flesh/flesh_squishy_impact_hard1.wav", 0.8f);
			Game::logMsg("[Life] the blade is stuck");
		}
		return;
	}
}

// Bottles, bricks and chairs. The script finds them, and only it knows whether there was one.
void VrLife::UpdateThing(VR &vr, Game &game, int handIndex, Clock::time_point now)
{
	HandState &hand = m_Hands[handIndex];
	const VrGrab::HandState &grab = vr.m_Grab.GetHand(handIndex);
	char call[176];
	const bool canReach = m_CanThrow && IsFree(vr, handIndex) && vr.m_Grab.IsManaged() && !grab.released && grab.pressed;
	if (hand.isReaching && !canReach)
	{
		hand.isReaching = false;
		float fastest[3] = {}, thrown[3];
		for (const VrGrab::HandState::Movement &movement : grab.movements)
		{
			if (Length(movement.velocity) > Length(fastest))
				memcpy(fastest, movement.velocity, sizeof(fastest));
		}
		ToWorld(vr, fastest, thrown, false);
		snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.ThrowThing,%d,%.1f,%.1f,%.1f)", handIndex, thrown[0], thrown[1], thrown[2]);
		vr.m_Grab.CallScript(game, call);
		return;
	}
	if (!canReach || now - grab.pressedSince < ReachDelay || grab.holster != Holster::None)
	{
		if (!hand.isReaching)
			return;
	}
	if (now < hand.nextMove)
		return;
	hand.nextMove = now + MoveInterval;
	float palm[3];
	ToWorld(vr, grab.palm, palm);
	snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.%s,%d,%.1f,%.1f,%.1f)", hand.isReaching ? "MoveThing" : "TakeThing", handIndex, palm[0], palm[1], palm[2]);
	vr.m_Grab.CallScript(game, call);
	hand.isReaching = true;
}

bool VrLife::Soak(VR &vr, const float spout[3], float seconds, Clock::time_point now, float splash[3])
{
	for (const VrAction::Target &target : vr.m_Action.m_Targets)
	{
		if (target.kind == VrAction::Kind::Teammate || target.kind == VrAction::Kind::PipeBomb || target.kind == VrAction::Kind::Grenade)
			continue;
		const float height = spout[2] - target.origin[2];
		if (std::hypot(spout[0] - target.origin[0], spout[1] - target.origin[1]) > 21.0f || height < 8.0f || height > 130.0f)
			continue;
		auto soaked = std::find_if(m_Soaked.begin(), m_Soaked.end(), [&](const Soaked &old) { return old.index == target.index; });
		if (soaked == m_Soaked.end())
			soaked = m_Soaked.insert(m_Soaked.end(), Soaked{ target.index });
		const bool wasDry = soaked->amount < SoakTime;
		soaked->amount += seconds;
		soaked->since = now;
		if (wasDry && soaked->amount >= SoakTime)
			Game::logMsg("[Life] %d is soaked with fuel", target.index);
		splash[2] = target.origin[2] + std::min(height - 2.0f, 58.0f);
		return true;
	}
	return false;
}

// It drips, and burns as soon as something hot comes close
void VrLife::UpdateSoaked(VR &vr, Game &game, Clock::time_point now)
{
	const float time = std::fmod(std::chrono::duration<float>(now.time_since_epoch()).count(), 1000.0f);
	for (size_t i = 0; i < m_Soaked.size();)
	{
		const Soaked &soaked = m_Soaked[i];
		const auto target = std::find_if(vr.m_Action.m_Targets.begin(), vr.m_Action.m_Targets.end(), [&](const VrAction::Target &other) { return other.index == soaked.index; });
		if (target == vr.m_Action.m_Targets.end() || now - soaked.since > std::chrono::seconds(60))
		{
			m_Soaked.erase(m_Soaked.begin() + i);
			continue;
		}
		++i;
		if (soaked.amount < SoakTime)
			continue;
		bool isHot = false;
		for (const float height : { 12.0f, 34.0f, 56.0f })
		{
			const float place[3] = { target->origin[0], target->origin[1], target->origin[2] + height };
			isHot = isHot || vr.m_Touch.IsFlameNear(vr, place, 17.0f);
		}
		if (isHot)
		{
			char call[96];
			snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.Ignite,%d)", soaked.index);
			vr.m_Grab.CallScript(game, call);
			Hooks::PlayGunSound("ambient/fire/gascan_ignite1.wav", 0.8f);
			Game::logMsg("[Life] %d burns", soaked.index);
			m_Soaked.erase(m_Soaked.begin() + --i);
			continue;
		}
		for (int n = 0; n < 5; ++n)
		{
			const float angle = n * 1.257f + soaked.index, from = 22.0f + n * 8.0f;
			const float fall = std::fmod(time * 1.4f + n * 0.37f, 1.0f);
			const float z = target->origin[2] + from * (1.0f - fall * fall);
			const float x = target->origin[0] + std::cos(angle) * 8.5f, y = target->origin[1] + std::sin(angle) * 8.5f;
			const float top[3] = { x, y, z + 1.6f }, bottom[3] = { x, y, z };
			vr.m_Sights.AddWorldProp(PropType::Stream, GetStick(top, bottom, vr.m_VRScale * 0.5f));
		}
	}
}

void VrLife::UpdateFuel(VR &vr, Game &game, const void *localPlayer, int weaponID, Clock::time_point now)
{
	m_HasCan = weaponID == C_WeaponCSBase::GASCAN;
	const bool hasCan = m_CanPour && m_HasCan;
	if (!hasCan)
	{
		m_WasPouring = false;
		m_Poured = 0;
	}
	else
	{
		constexpr int handIndex = VrHands::Hand_Right;
		const VrGrab::HandState &grab = vr.m_Grab.GetHand(handIndex);
		float forward[3], up[3], palm[3];
		GetDirections(vr.GetHeldTransform(handIndex), forward, up);
		ToWorld(vr, grab.palm, palm);
		// Turned over
		const bool isPouring = vr.m_IsControllerTracked[handIndex] && !grab.isTriggerPressed && m_Poured < MaxPuddles && (up[2] < -0.15f || forward[2] < -0.90f);
		if (isPouring)
		{
			const float spout[3] = { palm[0] + forward[0] * 6.0f, palm[1] + forward[1] * 6.0f, palm[2] - 5.0f };
			float ground[3];
			if (TraceDown(game, localPlayer, spout, 130.0f, ground))
			{
				const bool isOnSomebody = Soak(vr, spout, std::min(std::chrono::duration<float>(now - m_LastPour).count(), 0.1f), now, ground);
				m_LastPour = now;
				const float middle[3] = { spout[0] + forward[0] * 1.5f, spout[1] + forward[1] * 1.5f, (spout[2] + ground[2]) * 0.5f };
				vr.m_Sights.AddProp(PropType::Stream, GetStick(spout, middle, vr.m_VRScale));
				const float end[3] = { ground[0] + forward[0] * 1.5f, ground[1] + forward[1] * 1.5f, ground[2] };
				vr.m_Sights.AddProp(PropType::Stream, GetStick(middle, end, vr.m_VRScale));
				vr.m_Grab.Vibrate(handIndex, 0.02f, 0.12f);
				const bool isFar = std::all_of(m_Puddles.begin(), m_Puddles.end(), [&](const Puddle &puddle) { return Distance(puddle.position, end) > PuddleStep; });
				if (isFar && now > m_NextPour && !isOnSomebody)
				{
					m_NextPour = now + std::chrono::milliseconds(140);
					++m_Poured;
					m_Puddles.push_back({ { end[0], end[1], end[2] + 0.15f }, Random() * 3.0f, now });
				}
			}
			if (!m_WasPouring)
				Game::logMsg("[Life] pours fuel, %d", m_Poured);
		}
		m_WasPouring = isPouring;
	}

	m_Puddles.erase(std::remove_if(m_Puddles.begin(), m_Puddles.end(), [now](const Puddle &puddle) { return now - puddle.since > PuddleTime; }), m_Puddles.end());
	for (size_t i = 0; i < m_Puddles.size(); ++i)
	{
		const Puddle &puddle = m_Puddles[i];
		const float grown = std::min(std::chrono::duration<float>(now - puddle.since).count() / 0.8f, 1.0f);
		const float size = (0.35f + 0.65f * grown) * vr.m_VRScale;
		const float c = std::cos(puddle.yaw) * size, s = std::sin(puddle.yaw) * size;
		const HandMatrix frame = { { { c, -s, 0.0f, puddle.position[0] }, { s, c, 0.0f, puddle.position[1] }, { 0.0f, 0.0f, vr.m_VRScale, puddle.position[2] } } };
		vr.m_Sights.AddWorldProp(PropType::Puddle, frame);
	}
	if (m_Puddles.empty())
		return;

	int start = -1;
	for (size_t i = 0; i < m_Puddles.size() && start < 0; ++i)
	{
		if (vr.m_Touch.IsFlameNear(vr, m_Puddles[i].position, FlameReach))
			start = static_cast<int>(i);
	}
	if (start < 0)
		return;
	// From there on, the closest ones first
	std::sort(m_Puddles.begin(), m_Puddles.end(), [origin = m_Puddles[start]](const Puddle &a, const Puddle &b) { return Distance(a.position, origin.position) < Distance(b.position, origin.position); });
	std::vector<const float *> fires;
	for (const Puddle &puddle : m_Puddles)
	{
		// One fire is much bigger than a puddle
		if (fires.size() < 14 && std::all_of(fires.begin(), fires.end(), [&](const float *fire) { return Distance(fire, puddle.position) > 52.0f; }))
			fires.push_back(puddle.position);
	}
	for (size_t i = 0; i < fires.size(); ++i)
	{
		char call[128];
		snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.Burn,%.1f,%.1f,%.1f,%.2f)", fires[i][0], fires[i][1], fires[i][2] + 6.0f, i * 0.14f);
		vr.m_Grab.CallScript(game, call);
	}
	Game::logMsg("[Life] %d puddles burn, %d fires", static_cast<int>(m_Puddles.size()), static_cast<int>(fires.size()));
	m_Puddles.clear();
}

void VrLife::UpdateCord(VR &vr, int handIndex, Clock::time_point now)
{
	HandState &hand = m_Hands[handIndex];
	const VrGrab::HandState &grab = vr.m_Grab.GetHand(handIndex);
	const int sawHand = 1 - handIndex;
	const VrGrab::HandState &saw = vr.m_Grab.GetHand(sawHand);
	const bool justPressed = grab.isTriggerPressed && !hand.wasTrigger;
	hand.wasTrigger = grab.isTriggerPressed;
	if (!m_HasCord || !saw.isChainsaw || IsSawRunning(vr.m_Grab.GetItemId(sawHand)) || !grab.isTriggerPressed)
	{
		hand.isPulling = false;
		return;
	}
	if (!hand.isPulling)
	{
		if (!justPressed || grab.GetSlot() != Holster::None || Distance(grab.palm, saw.palm) > CordReach + 0.12f)
			return;
		hand.isPulling = true;
		hand.isPulled = false;
		for (int row = 0; row < 3; ++row)
			hand.cord[row] = grab.palm[row] - saw.palm[row];
		vr.m_Grab.Vibrate(handIndex, 0.04f, 0.6f);
	}
	const float start[3] = { saw.palm[0] + hand.cord[0], saw.palm[1] + hand.cord[1], saw.palm[2] + hand.cord[2] };
	const float length = Distance(grab.palm, start);
	float from[3], to[3];
	ToWorld(vr, start, from);
	ToWorld(vr, grab.palm, to);
	if (length > 0.02f)
		vr.m_Sights.AddProp(PropType::Cord, GetStick(from, to, vr.m_VRScale));
	if (length < CordLength * 0.4f)
		hand.isPulled = false;
	if (hand.isPulled || length < CordLength)
		return;
	hand.isPulled = true;
	const bool isFast = Length(grab.velocity) > CordSpeed;
	const bool isStarted = isFast && rand() % 100 < 60;
	vr.m_Grab.Vibrate(handIndex, 0.10f, 1.0f);
	vr.m_Grab.Vibrate(sawHand, isStarted ? 0.5f : 0.15f, isStarted ? 1.0f : 0.5f);
	Hooks::PlayGunSound(isStarted ? "weapons/chainsaw/chainsaw_start_01.wav" : "weapons/chainsaw/chainsaw_die_01.wav", isStarted ? 1.0f : 0.5f);
	if (isStarted)
		m_RunningSaw = vr.m_Grab.GetItemId(sawHand);
	Game::logMsg("[Life] pulled the cord, %s", isStarted ? "it runs" : isFast ? "nothing" : "too slow");
}

void VrLife::UpdateSigns(VR &vr, Game &game, int handIndex, Clock::time_point now)
{
	HandState &hand = m_Hands[handIndex];
	const VrGrab::HandState &grab = vr.m_Grab.GetHand(handIndex);
	const vr::TrackedDevicePose_t &pose = vr.m_Poses[vr::k_unTrackedDeviceIndex_Hmd];
	enum { None, Point, Stop };
	int sign = None;
	if (m_HasSigns && pose.bPoseIsValid && IsFree(vr, handIndex))
	{
		const auto &m = pose.mDeviceToAbsoluteTracking.m;
		const float speed = Length(grab.velocity);
		const float above = grab.palm[1] - m[1][3];
		const float reach = std::hypot(grab.palm[0] - m[0][3], grab.palm[2] - m[2][3]);
		// A fist in the air
		if (above > 0.03f && grab.pressed && grab.isTriggerPressed && speed < 0.35f)
			sign = Stop;
		// The other fingers are closed, and it points where the player looks
		else if (above < 0.0f && above > -0.45f && reach > 0.42f && grab.pressed && !grab.isTriggerPressed && grab.pull < 0.05f && speed < 0.30f)
		{
			float forward[3], up[3], look[3];
			GetDirections(vr.GetHeldTransform(handIndex), forward, up);
			const float ahead[3] = { -m[0][2], -m[1][2], -m[2][2] };
			ToWorld(vr, ahead, look, false);
			const float size = std::max(Length(look), 1e-6f);
			if ((forward[0] * look[0] + forward[1] * look[1] + forward[2] * look[2]) / size > 0.80f)
				sign = Point;
		}

		// An open hand that waves
		if (above > 0.0f && !grab.pressed && !grab.isTriggerPressed && speed > 0.7f)
		{
			const float side = grab.velocity[0] * m[0][0] + grab.velocity[1] * m[1][0] + grab.velocity[2] * m[2][0];
			if (std::fabs(side) > 0.6f && side * hand.waved <= 0.0f)
			{
				hand.waved = side;
				hand.waves.push_back(now);
			}
		}
		hand.waves.erase(std::remove_if(hand.waves.begin(), hand.waves.end(), [now](const Clock::time_point &wave) { return now - wave > std::chrono::milliseconds(1500); }), hand.waves.end());
		if (hand.waves.size() >= 4 && now > hand.nextSign)
		{
			hand.waves.clear();
			hand.nextSign = now + SignPause;
			vr.m_Grab.Vibrate(handIndex, 0.08f, 0.6f);
			game.ClientCmd_Unrestricted("vocalize PlayerFollowMe");
			vr.m_Grab.CallScript(game, "script ::L4D2VR.Run(::L4D2VR.Order,1)");
			Game::logMsg("[Life] waves: come");
			return;
		}
	}
	if (sign != hand.sign)
	{
		hand.sign = sign;
		hand.signSince = now;
	}
	if (sign == None || now < hand.nextSign || now - hand.signSince < SignTime)
		return;
	hand.nextSign = now + SignPause;
	vr.m_Grab.Vibrate(handIndex, 0.08f, 0.6f);
	if (sign == Stop)
	{
		game.ClientCmd_Unrestricted("vocalize PlayerWaitHere");
		vr.m_Grab.CallScript(game, "script ::L4D2VR.Run(::L4D2VR.Order,0)");
	}
	else
	{
		// Names what he looks at
		game.ClientCmd_Unrestricted("vocalize smartlook");
	}
	Game::logMsg("[Life] sign: %s", sign == Stop ? "stop" : "there");
}

void VrLife::OnShot(VR &vr, int handIndex)
{
	vr.m_Grab.NoteShot();
	const VrGrab::HandState &grab = vr.m_Grab.GetHand(handIndex);
	const int weaponID = grab.hasSecondPistol ? static_cast<int>(C_WeaponCSBase::PISTOL) : grab.weaponID;
	const float heat = vr.m_Feel.GetHeat(vr, handIndex);
	if (m_CanJam && heat > 0.55f && rand() % 1000 < static_cast<int>(10.0f + (heat - 0.55f) * 55.0f) && vr.m_Reload.Jam(handIndex))
	{
		Hooks::PlayGunSound("weapons/ClipEmpty_Rifle.wav", 1.0f);
		vr.m_Grab.Vibrate(handIndex, 0.08f, 1.0f);
	}
	if (m_IsRoomSmall && m_HasRooms)
		m_Noise += GetLoudness(weaponID);

	// Somebody right in front of the barrel
	float palm[3], forward[3], up[3];
	ToWorld(vr, grab.palm, palm);
	GetDirections(vr.GetHeldTransform(handIndex), forward, up);
	for (const VrAction::Target &target : vr.m_Action.m_Targets)
	{
		if (target.kind != VrAction::Kind::Common && target.kind != VrAction::Kind::Special)
			continue;
		const float to[2] = { target.origin[0] - palm[0], target.origin[1] - palm[1] };
		const float distance = std::hypot(to[0], to[1]);
		if (distance < 62.0f && distance > 1.0f && (to[0] * forward[0] + to[1] * forward[1]) / distance > 0.85f)
		{
			AddBlood(handIndex, 0.10f);
			SplashFace(distance < 45.0f ? 0.22f : 0.08f);
			break;
		}
	}
}

void VrLife::UpdateRoom(VR &vr, Game &game, const void *localPlayer, Clock::time_point now)
{
	if (now > m_NextRoom)
	{
		m_NextRoom = now + std::chrono::milliseconds(900);
		const Vector start(vr.m_HmdPosAbs.x, vr.m_HmdPosAbs.y, vr.m_HmdPosAbs.z);
		const Vector directions[5] = { { 0, 0, 1 }, { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 } };
		CTraceFilterSkipNPCsAndPlayers filter(static_cast<IHandleEntity *>(const_cast<void *>(localPlayer)), 0);
		float sum = 0.0f, above = 0.0f;
		for (int i = 0; i < 5; ++i)
		{
			constexpr float range = 600.0f;
			CGameTrace trace;
			Ray_t ray;
			ray.Init(start, Vector(start.x + directions[i].x * range, start.y + directions[i].y * range, start.z + directions[i].z * range), Vector(-1, -1, -1), Vector(1, 1, 1));
			game.m_EngineTrace->TraceRay(ray, SolidMask, &filter, &trace);
			const float distance = trace.fraction * range;
			if (i == 0)
				above = distance;
			else
				sum += distance;
		}
		m_IsRoomSmall = above < 150.0f && sum / 4.0f < SmallRoom;
	}
	if (m_Noise > 1.0f && now > m_NextRing)
	{
		m_NextRing = now + std::chrono::seconds(14);
		m_Noise = 0.0f;
		vr.m_Action.Deafen();
		Game::logMsg("[Life] too loud in here");
	}
}

void VrLife::UpdatePiles(Game &game, Clock::time_point now)
{
	if (now < m_NextPiles)
		return;
	m_NextPiles = now + std::chrono::milliseconds(2300);
	m_Piles.clear();
	m_IsCold = false;
	const int last = std::min(game.m_ClientEntityList->GetHighestEntityIndex(), 2047);
	for (int i = 1; i <= last; ++i)
	{
		const char *name = Hooks::GetNetworkClass(i);
		if (!name)
			continue;
		if (strcmp(name, "CPrecipitation") == 0)
			m_IsCold = true;
		if (strcmp(name, "CWeaponAmmoSpawn") != 0)
			continue;
		const char *entity = reinterpret_cast<const char *>(game.m_ClientEntityList->GetClientEntity(i));
		if (!entity)
			continue;
		Pile pile;
		memcpy(pile.position, entity + OriginOffset, sizeof(pile.position));
		m_Piles.push_back(pile);
	}
}

bool VrLife::IsNearFuel(const float position[3]) const
{
	return std::any_of(m_Puddles.begin(), m_Puddles.end(), [position](const Puddle &puddle) { return Distance(puddle.position, position) < 75.0f; });
}

bool VrLife::IsAtPile(const float position[3]) const
{
	return std::any_of(m_Piles.begin(), m_Piles.end(), [position](const Pile &pile)
	{
		return std::hypot(position[0] - pile.position[0], position[1] - pile.position[1]) < PileReach && position[2] > pile.position[2] - 12.0f && position[2] < pile.position[2] + 42.0f;
	});
}

void VrLife::UpdatePeek(VR &vr, int handIndex)
{
	HandState &hand = m_Hands[handIndex];
	HandMatrix frame;
	PropType type = PropType::Cartridge;
	const int state = vr.m_Reload.GetPeek(vr, handIndex, type, frame);
	if (state > 0)
		vr.m_Sights.AddProp(type, frame);
	if (state != 0 && !hand.hasPeeked)
	{
		// Two ticks for a bullet, a dull one for nothing
		vr.m_Grab.Vibrate(1 - handIndex, state > 0 ? 0.03f : 0.10f, state > 0 ? 1.0f : 0.25f);
	}
	hand.hasPeeked = state != 0;
}

void VrLife::Update(VR &vr, Game &game, const void *localPlayer, int weaponID, int health, float floor)
{
	const Clock::time_point now = Clock::now();
	const float seconds = std::min(std::chrono::duration<float>(now - m_LastUpdate).count(), 0.1f);
	m_LastUpdate = now;
	m_Noise = std::max(m_Noise - seconds * 0.22f, 0.0f);
	UpdatePiles(game, now);
	UpdateBlood(vr, now, seconds);
	UpdateLimp(vr, game, localPlayer, health, floor, now);
	UpdateBreath(vr, now, seconds);
	UpdateRoom(vr, game, localPlayer, now);
	UpdateFuel(vr, game, localPlayer, weaponID, now);
	UpdateSoaked(vr, game, now);
	UpdateBile(localPlayer);
	UpdateFace(vr, seconds);
	if (!vr.m_Grab.IsManaged())
		return;
	UpdateShield(vr, game);
	UpdateFire(vr, game, health, seconds, now);
	for (int i = 0; i < 2; ++i)
	{
		UpdateTongue(vr, game, i, now);
		ShowMagazine(vr, i);
		UpdatePeek(vr, i);
		UpdateCord(vr, i, now);
		UpdateBlade(vr, i, now);
		UpdateThing(vr, game, i, now);
		UpdateSigns(vr, game, i, now);
	}
}
