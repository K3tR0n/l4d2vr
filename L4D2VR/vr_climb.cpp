#include "vr_climb.h"
#include "vr.h"
#include <Windows.h>
#include "sdk.h"
#include "trace.h"
#include "game.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
	// In game units
	constexpr float GrabDistance = 10.0f;
	constexpr float NearDistance = 40.0f; // of the player to the ladder
	constexpr float WalkDistance = 85.0f;
	constexpr float TopZone = 50.0f;      // the feet are this close to the top
	constexpr float BottomZone = 10.0f;
	constexpr float LastHold = 36.0f;     // below the top, there is nothing left to reach for
	constexpr float MaxSpeed = 230.0f;
	constexpr float FinishSpeed = 130.0f;
	constexpr float FollowTime = 0.11f;   // seconds, the game moves in steps of 0.033
	constexpr float PulledDown = -0.22f;  // of the hand, meters from the neck
	constexpr auto FinishTime = std::chrono::milliseconds(900);
	constexpr float LowestLedge = 40.0f;  // above the feet
	constexpr float HighestLedge = 125.0f;
	constexpr float LedgeFinish = 52.0f;
	constexpr auto LedgeTime = std::chrono::milliseconds(1300);
	constexpr auto StepOffTime = std::chrono::milliseconds(700);
	constexpr auto SearchInterval = std::chrono::milliseconds(1500);

	// Client offsets
	constexpr uintptr_t MoveTypeOffset = 0x144;
	constexpr uintptr_t TeamOffset = 0xE4;
	constexpr uintptr_t OriginOffset = 0x124;
	constexpr uintptr_t MinsOffset = 0x21C + 0x08;
	constexpr uintptr_t MaxsOffset = 0x21C + 0x14;
	constexpr uintptr_t ClimbableNormalOffset = 0x638;
	constexpr char MoveTypeLadder = 9;
	constexpr int TeamInfected = 3;

	// How far a point is from a box
	float DistanceToBox(const VrClimb::Ladder &ladder, const float point[3], bool isFlat)
	{
		float sum = 0.0f;
		for (int axis = 0; axis < (isFlat ? 2 : 3); ++axis)
		{
			const float outside = std::max({ ladder.mins[axis] - point[axis], point[axis] - ladder.maxs[axis], 0.0f });
			sum += outside * outside;
		}
		return std::sqrt(sum);
	}
}

void VrClimb::Reset()
{
	m_Hands[0] = m_Hands[1] = HandState();
	m_Ladders.clear();
	m_Speed = 0.0f;
	m_IsWalking = m_WasOnLadder = m_WasFinishing = false;
	m_StepOffUntil = m_FinishUntil = m_NextSearch = m_LedgeUntil = Clock::time_point();
	m_IsOnLedge = false;
}

void VrClimb::FindLadders(Game &game)
{
	m_Ladders.clear();
	const int last = std::min(game.m_ClientEntityList->GetHighestEntityIndex(), 4095);
	for (int i = 1; i <= last; ++i)
	{
		void *networkable = game.m_ClientEntityList->GetClientNetworkable(i);
		if (!networkable)
			continue;
		// IClientNetworkable::GetClientClass, the third thing in there is the name
		typedef const char *const *(__thiscall *tGetClientClass)(void *thisptr);
		const char *const *clientClass = (*reinterpret_cast<tGetClientClass **>(networkable))[1](networkable);
		if (!clientClass || !clientClass[2] || strcmp(clientClass[2], "CFuncSimpleLadder") != 0)
			continue;
		const char *entity = static_cast<const char *>(game.m_ClientEntityList->GetClientEntity(i));
		if (!entity || *reinterpret_cast<const int *>(entity + TeamOffset) == TeamInfected)
			continue;

		Ladder ladder;
		const float *origin = reinterpret_cast<const float *>(entity + OriginOffset);
		for (int axis = 0; axis < 3; ++axis)
		{
			ladder.mins[axis] = origin[axis] + reinterpret_cast<const float *>(entity + MinsOffset)[axis];
			ladder.maxs[axis] = origin[axis] + reinterpret_cast<const float *>(entity + MaxsOffset)[axis];
			ladder.normal[axis] = reinterpret_cast<const float *>(entity + ClimbableNormalOffset)[axis];
		}
		const float length = std::sqrt(ladder.normal[0] * ladder.normal[0] + ladder.normal[1] * ladder.normal[1]);
		if (length < 0.3f || ladder.maxs[2] - ladder.mins[2] < 16.0f)
			continue;
		ladder.normal[0] /= length;
		ladder.normal[1] /= length;
		ladder.normal[2] = 0.0f;
		m_Ladders.push_back(ladder);
	}

	static size_t logged = 0;
	if (m_Ladders.size() != logged)
	{
		logged = m_Ladders.size();
		Game::logMsg("[Climb] %d ladders", static_cast<int>(logged));
	}
}

const VrClimb::Ladder *VrClimb::FindNear(const float origin[3]) const
{
	const Ladder *best = nullptr;
	float bestDistance = NearDistance;
	for (const Ladder &ladder : m_Ladders)
	{
		if (origin[2] > ladder.maxs[2] + 20.0f || origin[2] + 72.0f < ladder.mins[2])
			continue;
		const float distance = DistanceToBox(ladder, origin, true);
		if (distance < bestDistance)
		{
			best = &ladder;
			bestDistance = distance;
		}
	}
	return best;
}

bool VrClimb::Grab(VR &vr, int handIndex)
{
	if (!m_IsEnabled)
		return false;
	float palm[3];
	for (int row = 0; row < 3; ++row)
	{
		const float *m = vr.m_TrackingToWorld.m[row];
		const float *p = vr.m_Grab.GetHand(handIndex).palm;
		palm[row] = m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3];
	}
	int best = -1;
	float bestDistance = GrabDistance;
	for (size_t i = 0; i < m_Ladders.size(); ++i)
	{
		const float distance = DistanceToBox(m_Ladders[i], palm, false);
		if (distance < bestDistance)
		{
			best = static_cast<int>(i);
			bestDistance = distance;
		}
	}
	if (best < 0)
		return false;

	HandState &hand = m_Hands[handIndex];
	hand.isHolding = true;
	hand.ladder = best;
	memcpy(hand.hold, palm, sizeof(palm));
	hand.since = Clock::now();
	vr.m_Grab.Vibrate(handIndex, 0.05f, 0.8f);
	Game::logMsg("[Climb] %s hand holds a ladder, %.0f below its top", handIndex == 0 ? "left" : "right", m_Ladders[best].maxs[2] - palm[2]);
	return true;
}

bool VrClimb::GrabLedge(VR &vr, Game &game, int handIndex)
{
	if (!m_IsEnabled || !m_HasLedges)
		return false;
	float palm[3];
	for (int row = 0; row < 3; ++row)
	{
		const float *m = vr.m_TrackingToWorld.m[row];
		const float *p = vr.m_Grab.GetHand(handIndex).palm;
		palm[row] = m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3];
	}
	float back[2] = { vr.m_HmdPosAbs.x - palm[0], vr.m_HmdPosAbs.y - palm[1] };
	const float distance = std::hypot(back[0], back[1]);
	if (distance < 4.0f)
		return false;
	back[0] /= distance;
	back[1] /= distance;

	constexpr unsigned int solidMask = 0x4600400B;
	CTraceFilterSkipNPCsAndPlayers filter(static_cast<IHandleEntity *>(const_cast<void *>(m_Player)), 0);
	const auto trace = [&](const Vector &from, const Vector &to, const Vector &half, CGameTrace &result)
	{
		Ray_t ray;
		ray.Init(from, to, Vector(-half.x, -half.y, -half.z), half);
		game.m_EngineTrace->TraceRay(ray, solidMask, &filter, &result);
	};
	// The surface under the fingers, and the wall below it
	CGameTrace top, wall, room;
	const float x = palm[0] - back[0] * 3.0f, y = palm[1] - back[1] * 3.0f;
	trace(Vector(x, y, palm[2] + 9.0f), Vector(x, y, palm[2] - 12.0f), Vector(0.8f, 0.8f, 0.2f), top);
	if (top.startsolid || top.fraction >= 1.0f || top.plane.normal.z < 0.7f)
		return false;
	const float height = top.endpos.z, tall = height - m_Feet[2];
	if (tall < LowestLedge || tall > HighestLedge)
		return false;
	trace(Vector(palm[0] + back[0] * 22.0f, palm[1] + back[1] * 22.0f, height - 5.0f), Vector(palm[0] - back[0] * 6.0f, palm[1] - back[1] * 6.0f, height - 5.0f), Vector(0.5f, 0.5f, 0.5f), wall);
	if (wall.startsolid || wall.fraction >= 1.0f || std::fabs(wall.plane.normal.z) > 0.5f)
		return false;
	const float inside = 20.0f;
	const Vector stand(wall.endpos.x - back[0] * inside, wall.endpos.y - back[1] * inside, height + 28.0f + 3.0f);
	trace(stand, Vector(stand.x, stand.y, stand.z + 1.0f), Vector(15.0f, 15.0f, 27.0f), room);

	HandState &hand = m_Hands[handIndex];
	hand.isHolding = true;
	hand.ladder = -1;
	hand.top = height;
	hand.hasRoom = !room.startsolid && !room.allsolid;
	memcpy(hand.back, back, sizeof(back));
	memcpy(hand.hold, palm, sizeof(palm));
	hand.since = Clock::now();
	vr.m_Grab.Vibrate(handIndex, 0.05f, 0.8f);
	Game::logMsg("[Climb] %s hand holds a ledge, %.0f above the feet%s", handIndex == 0 ? "left" : "right", tall, hand.hasRoom ? "" : ", no room on it");
	return true;
}

void VrClimb::UpdateLedge(VR &vr, int active, Clock::time_point now)
{
	m_IsOnLedge = false;
	const bool isHanging = active >= 0 && m_Hands[active].ladder < 0;
	if (now < m_LedgeUntil && !(isHanging && m_Hands[active].since > m_LedgeUntil - LedgeTime))
	{
		// Up first, and then forward
		const float missing = m_Ledge.top + 1.5f - m_Feet[2];
		const float forward = (m_LedgeStart[0] - m_Feet[0]) * m_Ledge.back[0] + (m_LedgeStart[1] - m_Feet[1]) * m_Ledge.back[1];
		if (missing <= 0.0f && forward > 26.0f)
		{
			m_LedgeUntil = Clock::time_point();
			return;
		}
		const float ahead = missing > 0.0f ? 12.0f : 150.0f;
		m_LedgeVelocity[0] = -m_Ledge.back[0] * ahead;
		m_LedgeVelocity[1] = -m_Ledge.back[1] * ahead;
		m_LedgeVelocity[2] = missing > 0.0f ? std::clamp(missing * 9.0f, 60.0f, 190.0f) : 0.0f;
		m_IsOnLedge = true;
		return;
	}
	if (!isHanging)
		return;

	const HandState &hand = m_Hands[active];
	const float *p = vr.m_Grab.GetHand(active).palm;
	float length = 0.0f;
	for (int row = 0; row < 3; ++row)
	{
		const float *m = vr.m_TrackingToWorld.m[row];
		const float palm = m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3];
		m_LedgeVelocity[row] = (hand.hold[row] - palm) / FollowTime;
		length += m_LedgeVelocity[row] * m_LedgeVelocity[row];
	}
	length = std::sqrt(length);
	for (float &value : m_LedgeVelocity)
		value *= length > MaxSpeed ? MaxSpeed / length : 1.0f;
	m_IsOnLedge = true;

	// The arms have done what they can
	float local[3];
	vr.m_Grab.GetBody().ToLocal(p, local);
	if (hand.hasRoom && local[1] < PulledDown && hand.top - m_Feet[2] < LedgeFinish && m_LedgeVelocity[2] > -40.0f)
	{
		m_Ledge = hand;
		m_LedgeStart[0] = m_Feet[0];
		m_LedgeStart[1] = m_Feet[1];
		m_LedgeUntil = now + LedgeTime;
		Game::logMsg("[Climb] over the ledge");
	}
}

bool VrClimb::GetLedgeVelocity(float velocity[3]) const
{
	if (!m_IsEnabled || !m_IsOnLedge)
		return false;
	memcpy(velocity, m_LedgeVelocity, sizeof(m_LedgeVelocity));
	return true;
}

void VrClimb::Update(VR &vr, Game &game, const void *localPlayer, const float origin[3])
{
	const Clock::time_point now = Clock::now();
	if (!m_IsEnabled || !vr.m_Grab.IsManaged())
	{
		Reset();
		return;
	}
	// The hands remember an index
	if (now > m_NextSearch && !IsHolding())
	{
		m_NextSearch = now + SearchInterval;
		FindLadders(game);
	}

	// The hand that took hold last pulls, the other one can let go
	int active = -1;
	for (int i = 0; i < 2; ++i)
	{
		HandState &hand = m_Hands[i];
		const VrGrab::HandState &grab = vr.m_Grab.GetHand(i);
		if (hand.isHolding && (grab.released || grab.GetSlot() != Holster::None || hand.ladder >= static_cast<int>(m_Ladders.size())))
			hand.isHolding = false;
		if (hand.isHolding && (active < 0 || hand.since > m_Hands[active].since))
			active = i;
	}

	memcpy(m_Feet, origin, sizeof(m_Feet));
	m_Player = localPlayer;
	UpdateLedge(vr, active, now);
	// A hand can still be on a ledge that the player is on top of already. That has no ladder.
	if (m_IsOnLedge || (active >= 0 && (m_Hands[active].ladder < 0 || m_Hands[active].ladder >= static_cast<int>(m_Ladders.size()))))
		active = -1;
	const bool isOnLadder = !m_IsOnLedge && localPlayer && static_cast<const char *>(localPlayer)[MoveTypeOffset] == MoveTypeLadder;
	m_Speed = 0.0f;
	m_IsWalking = false;
	bool isFinishing = false;
	if (active >= 0)
	{
		const HandState &hand = m_Hands[active];
		const Ladder &ladder = m_Ladders[hand.ladder];
		memcpy(m_LastNormal, ladder.normal, sizeof(m_LastNormal));
		const float *p = vr.m_Grab.GetHand(active).palm;
		const float *m = vr.m_TrackingToWorld.m[2];
		const float height = m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3];
		m_Speed = std::clamp((hand.hold[2] - height) / FollowTime, -MaxSpeed, MaxSpeed);

		// The last pull, nobody can push himself up to the feet with it
		float local[3];
		vr.m_Grab.GetBody().ToLocal(p, local);
		if (isOnLadder && ladder.maxs[2] - hand.hold[2] < LastHold && (m_WasFinishing || local[1] < PulledDown) && m_Speed > -40.0f)
		{
			isFinishing = true;
			if (!m_WasFinishing)
				m_FinishUntil = now + FinishTime;
		}

		if (!isOnLadder && DistanceToBox(ladder, origin, true) < WalkDistance && origin[2] < ladder.maxs[2] - 4.0f)
		{
			m_IsWalking = true;
			m_Walk[0] = -ladder.normal[0];
			m_Walk[1] = -ladder.normal[1];
		}
	}

	// Goes on for a moment if the hands let go too early
	if (isOnLadder && now < m_FinishUntil)
		isFinishing = true;
	if (isFinishing)
		m_Speed = FinishSpeed;
	if (m_WasOnLadder && !isOnLadder && m_WasFinishing)
		m_StepOffUntil = now + StepOffTime;
	if (now < m_StepOffUntil)
	{
		m_IsWalking = true;
		m_Walk[0] = -m_LastNormal[0];
		m_Walk[1] = -m_LastNormal[1];
	}
	m_WasOnLadder = isOnLadder;
	m_WasFinishing = isFinishing;
}

bool VrClimb::CanMount(const float origin[3]) const
{
	if (!m_IsEnabled || IsHolding())
		return true;
	// Unknown ladders are left to the game, and so is climbing down from the top
	const Ladder *ladder = FindNear(origin);
	return !ladder || origin[2] > ladder->maxs[2] - TopZone;
}

void VrClimb::AdjustVelocity(const float origin[3], float velocity[3]) const
{
	if (!m_IsEnabled)
		return;
	if (IsHolding() || m_WasFinishing)
	{
		velocity[0] = velocity[1] = 0.0f;
		velocity[2] = m_Speed;
		return;
	}
	const Ladder *ladder = FindNear(origin);
	if (!ladder || origin[2] > ladder->maxs[2] - TopZone)
		return;
	if (origin[2] < ladder->mins[2] + BottomZone)
	{
		velocity[2] = std::min(velocity[2], 0.0f);
		return;
	}
	// Hangs there until a hand moves it. Jumping still works.
	const float away = std::max(velocity[0] * ladder->normal[0] + velocity[1] * ladder->normal[1], 0.0f);
	velocity[0] = ladder->normal[0] * away;
	velocity[1] = ladder->normal[1] * away;
	velocity[2] = 0.0f;
}

bool VrClimb::GetWalk(float direction[2]) const
{
	if (!m_IsWalking)
		return false;
	direction[0] = m_Walk[0];
	direction[1] = m_Walk[1];
	return true;
}
