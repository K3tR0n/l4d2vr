#include "vr_fun.h"
#include "vr.h"
#include <Windows.h>
#include "sdk.h"
#include "trace.h"
#include "game.h"
#include "hooks.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace
{
	constexpr unsigned int SolidMask = 0x4600400B;
	// In game units, 43 are a meter
	constexpr float CoilReach = 9.0f;
	constexpr float CoilRange = 700.0f;
	constexpr int CoilShare = 3; // next to every third weapon
	constexpr int MaxOnArm = 3;
	constexpr float ArmStart = 0.075f, ArmStep = 0.052f; // from the wrist to the elbow, in meters
	constexpr float MinRope = 45.0f;
	constexpr float MaxRope = 330.0f;
	constexpr size_t MaxRopes = 4;
	constexpr auto TieTime = std::chrono::milliseconds(350);

	constexpr float PrintBlood = 0.12f; // needed on the hand
	constexpr size_t MaxPrints = 24;
	constexpr size_t MaxStrokes = 200;
	constexpr float PaintRange = 1100.0f;

	float Length(const float v[3])
	{
		return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	}

	float Distance(const float a[3], const float b[3])
	{
		const float offset[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
		return Length(offset);
	}

	float Dot(const float a[3], const float b[3])
	{
		return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
	}

	void Cross(const float a[3], const float b[3], float out[3])
	{
		out[0] = a[1] * b[2] - a[2] * b[1];
		out[1] = a[2] * b[0] - a[0] * b[2];
		out[2] = a[0] * b[1] - a[1] * b[0];
	}

	void Normalize(float v[3])
	{
		const float length = std::max(Length(v), 1e-6f);
		for (int i = 0; i < 3; ++i)
			v[i] /= length;
	}

	void ToWorld(VR &vr, const float in[3], float out[3])
	{
		const HandMatrix &m = vr.m_TrackingToWorld;
		for (int row = 0; row < 3; ++row)
			out[row] = m.m[row][0] * in[0] + m.m[row][1] * in[1] + m.m[row][2] * in[2] + m.m[row][3];
	}

	// Of the drawn hand: to the fingertips, and out of its back
	void GetFingers(VR &vr, int hand, float forward[3], float back[3])
	{
		const HandMatrix &m = vr.m_Hands.GetTransform(static_cast<VrHands::Hand>(hand));
		for (int row = 0; row < 3; ++row)
		{
			forward[row] = -(m.m[row][1] + m.m[row][2]);
			back[row] = m.m[row][1] - m.m[row][2];
		}
		Normalize(forward);
		Normalize(back);
	}

	// y along the given direction as far as the surface allows, z out of it
	HandMatrix GetFlat(const float position[3], const float along[3], const float normal[3], float width, float length)
	{
		float x[3], y[3];
		Cross(along, normal, x);
		if (Length(x) < 0.05f)
		{
			const float other[3] = { normal[2], normal[0], normal[1] };
			Cross(other, normal, x);
		}
		Normalize(x);
		Cross(normal, x, y);
		HandMatrix frame;
		for (int row = 0; row < 3; ++row)
		{
			frame.m[row][0] = x[row] * width;
			frame.m[row][1] = y[row] * length;
			frame.m[row][2] = normal[row] * width;
			frame.m[row][3] = position[row];
		}
		return frame;
	}

	HandMatrix GetStick(const float from[3], const float to[3], float unitsPerMeter)
	{
		float z[3] = { to[0] - from[0], to[1] - from[1], to[2] - from[2] };
		const float up[3] = { 0.0f, 0.0f, 1.0f }, side[3] = { 1.0f, 0.0f, 0.0f };
		float x[3], y[3];
		Cross(std::fabs(z[2]) > Length(z) * 0.95f ? side : up, z, x);
		Normalize(x);
		Cross(z, x, y);
		Normalize(y);
		HandMatrix frame;
		for (int row = 0; row < 3; ++row)
		{
			frame.m[row][0] = x[row] * unitsPerMeter;
			frame.m[row][1] = y[row] * unitsPerMeter;
			frame.m[row][2] = z[row];
			frame.m[row][3] = from[row];
		}
		return frame;
	}
}

void VrFun::Reset()
{
	m_Hands[0] = m_Hands[1] = HandState();
	m_Coils.clear();
	m_Dropped.clear();
	m_Ropes.clear();
	m_Before.clear();
	m_Tripped.clear();
	m_Prints.clear();
	m_Strokes.clear();
	m_HasScattered = false;
	m_Since = m_NextSearch = Clock::time_point();
}

bool VrFun::IsFree(VR &vr, int hand) const
{
	const VrGrab::HandState &grab = vr.m_Grab.GetHand(hand);
	return vr.m_IsControllerTracked[hand] && grab.GetSlot() == Holster::None && !grab.isSupporting && !vr.m_Sights.IsHolding(hand) && !vr.m_Reload.IsHandBusy(hand)
		&& !vr.m_Climb.IsHolding(hand) && !vr.m_Action.IsHolding(hand) && !vr.m_Touch.IsHandBusy(hand) && !vr.m_Radio.IsHolding(hand) && !m_Hands[hand].hasRope;
}

// What the hand is in front of, as the player sees it. behind is how far it may be from the wall.
bool VrFun::FindWall(VR &vr, Game &game, const void *localPlayer, const float point[3], float behind, float hit[3], float normal[3]) const
{
	const float eye[3] = { vr.m_HmdPosAbs.x, vr.m_HmdPosAbs.y, vr.m_HmdPosAbs.z };
	float way[3] = { point[0] - eye[0], point[1] - eye[1], point[2] - eye[2] };
	const float length = Length(way);
	if (length < 4.0f || length > 70.0f)
		return false;
	Normalize(way);
	const Vector start(eye[0], eye[1], eye[2]);
	const Vector end(eye[0] + way[0] * (length + behind), eye[1] + way[1] * (length + behind), eye[2] + way[2] * (length + behind));
	CGameTrace trace;
	Ray_t ray;
	CTraceFilterSkipNPCsAndPlayers filter(static_cast<IHandleEntity *>(const_cast<void *>(localPlayer)), 0);
	ray.Init(start, end);
	game.m_EngineTrace->TraceRay(ray, SolidMask, &filter, &trace);
	if (trace.startsolid || trace.fraction >= 1.0f)
		return false;
	hit[0] = trace.endpos.x;
	hit[1] = trace.endpos.y;
	hit[2] = trace.endpos.z;
	normal[0] = trace.plane.normal.x;
	normal[1] = trace.plane.normal.y;
	normal[2] = trace.plane.normal.z;
	// Far behind the wall it isn't touching it any more
	return Distance(hit, point) < 16.0f;
}

void VrFun::FindCoils(VR &vr, Game &game, const void *localPlayer, Clock::time_point now)
{
	if (!m_HasRopes || now < m_NextSearch)
		return;
	m_NextSearch = now + std::chrono::milliseconds(1100);
	const float here[3] = { vr.m_HmdPosAbs.x, vr.m_HmdPosAbs.y, vr.m_HmdPosAbs.z };
	const int last = std::min(game.m_ClientEntityList->GetHighestEntityIndex(), 2047);
	for (int i = 1; i <= last; ++i)
	{
		if (m_Coils.count(i))
			continue;
		const char *name = Hooks::GetNetworkClass(i);
		if (!name || strcmp(name, "CWeaponSpawn") != 0)
			continue;
		const char *entity = static_cast<const char *>(game.m_ClientEntityList->GetClientEntity(i));
		if (!entity)
			continue;
		constexpr uintptr_t originOffset = 0x124;
		const float *origin = reinterpret_cast<const float *>(entity + originOffset);
		if (Distance(origin, here) > CoilRange)
			continue;
		// The place decides, so that it's the same when the player comes back
		const unsigned int hash = static_cast<unsigned int>(static_cast<int>(origin[0]) * 19349663 ^ static_cast<int>(origin[1]) * 83492791 ^ static_cast<int>(origin[2]) * 73856093);
		Coil coil;
		for (int attempt = 0; attempt < 7 && !coil.exists && (hash >> 4) % CoilShare == 0; ++attempt)
		{
			const float angle = (hash >> 9 & 1023) / 1023.0f * 6.28f + attempt * 0.9f;
			const Vector start(origin[0] + std::cos(angle) * 17.0f, origin[1] + std::sin(angle) * 17.0f, origin[2] + 12.0f);
			const Vector end(start.x, start.y, origin[2] - 45.0f);
			CGameTrace trace;
			Ray_t ray;
			CTraceFilterSkipNPCsAndPlayers filter(static_cast<IHandleEntity *>(const_cast<void *>(localPlayer)), 0);
			ray.Init(start, end, Vector(-4.0f, -4.0f, -0.2f), Vector(4.0f, 4.0f, 0.2f));
			game.m_EngineTrace->TraceRay(ray, SolidMask, &filter, &trace);
			if (trace.startsolid || trace.allsolid || trace.fraction >= 1.0f || trace.plane.normal.z < 0.9f)
				continue;
			const float place[3] = { trace.endpos.x, trace.endpos.y, trace.endpos.z };
			if (vr.m_Sights.IsNearSight(place, 6.0f) || vr.m_Touch.m_Smoke.IsNearPack(place, 6.0f))
				continue;
			coil.exists = true;
			memcpy(coil.position, place, sizeof(place));
			Game::logMsg("[Fun] a rope at %.0f %.0f %.0f", place[0], place[1], place[2]);
		}
		m_Coils[i] = coil;
	}
}

bool VrFun::Grab(VR &vr, int handIndex)
{
	if (!m_HasRopes || m_Hands[handIndex].hasRope)
		return false;
	float palm[3];
	ToWorld(vr, vr.m_Grab.GetHand(handIndex).palm, palm);
	Coil *best = nullptr;
	float nearest = CoilReach;
	const auto check = [&](Coil &coil)
	{
		// What is below the hand counts, the real floor can be too high
		const float below = palm[2] - coil.position[2];
		const float side = std::hypot(coil.position[0] - palm[0], coil.position[1] - palm[1]);
		const bool isUnder = below > -5.0f && below < 42.0f;
		const float distance = !coil.exists ? nearest : isUnder ? side + std::fabs(below) * 0.03f : Distance(coil.position, palm);
		if (distance < nearest)
		{
			nearest = distance;
			best = &coil;
		}
	};
	for (auto &entry : m_Coils)
		check(entry.second);
	for (Coil &coil : m_Dropped)
		check(coil);
	const int otherArm = 1 - handIndex;
	float place[3];
	if (m_OnArm[otherArm] > 0 && GetArmPlace(vr, otherArm, ArmStart + ArmStep * (m_OnArm[otherArm] - 1), place) && Distance(place, palm) < 0.10f * vr.m_VRScale)
	{
		--m_OnArm[otherArm];
		Game::logMsg("[Fun] from the arm, %d left", m_OnArm[otherArm]);
	}
	else if (best)
	{
		best->exists = false;
	}
	else
	{
		// Untied at one of its ends
		for (size_t i = 0; i < m_Ropes.size() && !best; ++i)
		{
			if (std::min(Distance(m_Ropes[i].from, palm), Distance(m_Ropes[i].to, palm)) > 6.0f)
				continue;
			m_Ropes.erase(m_Ropes.begin() + i);
			nearest = 0.0f;
			break;
		}
		if (nearest > 0.0f)
			return false;
	}
	m_Hands[handIndex] = HandState();
	m_Hands[handIndex].hasRope = true;
	vr.m_Grab.Vibrate(handIndex, 0.06f, 0.7f);
	Game::logMsg("[Fun] took a rope");
	return true;
}

void VrFun::UpdateRope(VR &vr, Game &game, const void *localPlayer, int handIndex, Clock::time_point now)
{
	HandState &hand = m_Hands[handIndex];
	if (!hand.hasRope)
		return;
	const VrGrab::HandState &grab = vr.m_Grab.GetHand(handIndex);
	float palm[3];
	ToWorld(vr, grab.palm, palm);
	const bool isTooLong = hand.isTied && Distance(hand.knot, palm) > MaxRope;
	if (grab.released && !hand.isTied && m_OnArm[1 - handIndex] < MaxOnArm)
	{
		// Pushed over the other hand, onto the arm
		bool isAtArm = false;
		for (const float along : { 0.0f, 0.10f, 0.20f, 0.28f })
		{
			float place[3];
			isAtArm = isAtArm || (GetArmPlace(vr, 1 - handIndex, along, place) && Distance(place, palm) < 0.13f * vr.m_VRScale);
		}
		if (isAtArm)
		{
			++m_OnArm[1 - handIndex];
			hand = HandState();
			vr.m_Grab.Vibrate(1 - handIndex, 0.06f, 0.6f);
			Game::logMsg("[Fun] a rope around the arm, %d", m_OnArm[1 - handIndex]);
			return;
		}
	}
	if (grab.released || isTooLong)
	{
		// The coil lies where it was dropped
		CGameTrace trace;
		Ray_t ray;
		CTraceFilterSkipNPCsAndPlayers filter(static_cast<IHandleEntity *>(const_cast<void *>(localPlayer)), 0);
		ray.Init(Vector(palm[0], palm[1], palm[2]), Vector(palm[0], palm[1], palm[2] - 200.0f), Vector(-1.0f, -1.0f, -0.2f), Vector(1.0f, 1.0f, 0.2f));
		game.m_EngineTrace->TraceRay(ray, SolidMask, &filter, &trace);
		Coil coil;
		coil.exists = true;
		coil.position[0] = trace.endpos.x;
		coil.position[1] = trace.endpos.y;
		coil.position[2] = trace.endpos.z;
		m_Dropped.erase(std::remove_if(m_Dropped.begin(), m_Dropped.end(), [](const Coil &old) { return !old.exists; }), m_Dropped.end());
		m_Dropped.push_back(coil);
		hand = HandState();
		Game::logMsg("[Fun] dropped the rope%s", isTooLong ? ", it's too short for that" : "");
		return;
	}

	float hit[3], normal[3];
	const bool isAtWall = FindWall(vr, game, localPlayer, palm, 4.5f, hit, normal) && std::fabs(normal[2]) < 0.75f;
	const bool isFarEnough = !hand.isTied || Distance(hand.knot, hit) > MinRope;
	if (!isAtWall || !isFarEnough || (hand.isTouching && Distance(hand.touch, hit) > 5.0f))
	{
		hand.isTouching = false;
	}
	else if (!hand.isTouching)
	{
		hand.isTouching = true;
		hand.touchSince = now;
		memcpy(hand.touch, hit, sizeof(hit));
	}
	else
	{
		vr.m_Grab.Vibrate(handIndex, 0.02f, 0.25f);
		if (now - hand.touchSince > TieTime)
		{
			hand.isTouching = false;
			vr.m_Grab.Vibrate(handIndex, 0.10f, 1.0f);
			Hooks::PlayGunSound("physics/body/body_medium_impact_soft2.wav", 0.6f);
			for (int row = 0; row < 3; ++row)
				hit[row] += normal[row] * 0.7f;
			if (!hand.isTied)
			{
				hand.isTied = true;
				memcpy(hand.knot, hit, sizeof(hit));
				Game::logMsg("[Fun] tied one end");
			}
			else
			{
				Rope rope = {};
				memcpy(rope.from, hand.knot, sizeof(rope.from));
				memcpy(rope.to, hit, sizeof(rope.to));
				rope.left = 12;
				if (m_Ropes.size() >= MaxRopes)
					m_Ropes.erase(m_Ropes.begin());
				m_Ropes.push_back(rope);
				hand = HandState();
				Game::logMsg("[Fun] a trap of %.1f m", Distance(rope.from, rope.to) / vr.m_VRScale);
				return;
			}
		}
	}
	if (hand.isTied)
		ShowRope(vr, hand.knot, palm, 0.05f, 0.0f);
	// What is left of it in the hand
	const HandMatrix &m = vr.m_Hands.GetTransform(static_cast<VrHands::Hand>(handIndex));
	HandMatrix coil;
	for (int row = 0; row < 3; ++row)
	{
		const float size = hand.isTied ? 0.75f : 1.0f;
		for (int column = 0; column < 3; ++column)
			coil.m[row][column] = m.m[row][(column + 1) % 3] * size;
		coil.m[row][3] = palm[row] - (m.m[row][1] - m.m[row][2]) * 0.05f;
	}
	vr.m_Sights.AddProp(PropType::RopeCoil, coil);
}

// Whoever runs through one falls down
void VrFun::UpdateTraps(VR &vr, Game &game, Clock::time_point now)
{
	std::map<int, std::pair<float, float>> before;
	before.swap(m_Before);
	for (const VrAction::Target &target : vr.m_Action.m_Targets)
	{
		if (m_Ropes.empty() || (target.kind != VrAction::Kind::Common && target.kind != VrAction::Kind::Special && target.kind != VrAction::Kind::Charger))
			continue;
		const std::pair<float, float> place(target.origin[0], target.origin[1]);
		m_Before[target.index] = place;
		const auto old = before.find(target.index);
		if (old == before.end() || vr.m_Action.IsHeld(target.index))
			continue;
		const float move[2] = { place.first - old->second.first, place.second - old->second.second };
		if (std::hypot(move[0], move[1]) < 0.8f || std::hypot(move[0], move[1]) > 60.0f)
			continue;
		Clock::time_point &tripped = m_Tripped[target.index];
		if (now < tripped)
			continue;
		for (size_t i = 0; i < m_Ropes.size(); ++i)
		{
			Rope &rope = m_Ropes[i];
			// Where the two lines cross, from above. The feet are ahead of the middle.
			const float along[2] = { rope.to[0] - rope.from[0], rope.to[1] - rope.from[1] };
			const float cross = move[0] * along[1] - move[1] * along[0];
			if (std::fabs(cross) < 1e-3f)
				continue;
			const float reach = 9.0f / std::hypot(move[0], move[1]);
			const float to[2] = { rope.from[0] - old->second.first, rope.from[1] - old->second.second };
			const float time = (to[0] * along[1] - to[1] * along[0]) / cross;
			const float part = (to[0] * move[1] - to[1] * move[0]) / cross;
			if (time < 0.0f || time > 1.0f + reach || part < 0.02f || part > 0.98f)
				continue;
			const float height = rope.from[2] + (rope.to[2] - rope.from[2]) * part - target.origin[2];
			if (height < 2.0f || height > 60.0f)
				continue;
			tripped = now + std::chrono::milliseconds(2500);
			const float size = std::hypot(move[0], move[1]);
			char call[120];
			snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.Trip,%d,%.2f,%.2f)", target.index, move[0] / size, move[1] / size);
			vr.m_Grab.CallScript(game, call);
			rope.shake = 1.0f;
			rope.shakenAt = now;
			const float offset[3] = { target.origin[0] - vr.m_HmdPosAbs.x, target.origin[1] - vr.m_HmdPosAbs.y, target.origin[2] - vr.m_HmdPosAbs.z };
			Hooks::PlayGunSound("physics/body/body_medium_impact_soft5.wav", std::clamp(1.0f - Length(offset) / 900.0f, 0.05f, 0.9f));
			if (--rope.left <= 0)
			{
				Game::logMsg("[Fun] the rope broke");
				m_Ropes.erase(m_Ropes.begin() + i);
			}
			break;
		}
	}
}

// Only while there's enough wet blood on it. One finger writes, the whole hand leaves a print.
void VrFun::UpdatePaint(VR &vr, Game &game, const void *localPlayer, int handIndex)
{
	HandState &hand = m_Hands[handIndex];
	const VrGrab::HandState &grab = vr.m_Grab.GetHand(handIndex);
	const float blood = vr.m_Life.GetBlood(handIndex);
	if (!m_CanPaint || !IsFree(vr, handIndex) || blood < PrintBlood)
	{
		hand.isOnWall = false;
		hand.stroke = -1;
		return;
	}
	float palm[3], forward[3], back[3], point[3];
	ToWorld(vr, grab.palm, palm);
	GetFingers(vr, handIndex, forward, back);
	const bool isPointing = grab.pressed && grab.pull < 0.25f;
	const float scale = vr.m_VRScale;
	for (int row = 0; row < 3; ++row)
		point[row] = palm[row] + forward[row] * (isPointing ? 0.115f : 0.035f) * scale + back[row] * (isPointing ? 0.02f : 0.0f) * scale;

	float hit[3], normal[3];
	if (!FindWall(vr, game, localPlayer, point, isPointing ? 2.2f : 3.0f, hit, normal))
	{
		hand.isOnWall = false;
		hand.wasPrinted = false;
		hand.stroke = -1;
		return;
	}
	for (int row = 0; row < 3; ++row)
		hit[row] += normal[row] * 0.09f;

	if (!hand.isOnWall)
	{
		hand.isOnWall = true;
		hand.stroke = -1;
		memcpy(hand.last, hit, sizeof(hit));
		vr.m_Grab.Vibrate(handIndex, 0.03f, 0.4f);
	}
	// A flat hand, not the side of it
	const bool isFlat = std::fabs(Dot(back, normal)) > 0.45f || std::fabs(Dot(forward, normal)) < 0.55f;
	if (!isPointing && !hand.wasPrinted && isFlat)
	{
		hand.wasPrinted = true;
		Print print;
		print.isLeft = handIndex == VrHands::Hand_Left;
		print.frame = GetFlat(hit, forward, normal, scale, scale);
		if (m_Prints.size() >= MaxPrints)
			m_Prints.erase(m_Prints.begin());
		m_Prints.push_back(print);
		vr.m_Life.UseBlood(handIndex, 0.05f);
		Hooks::PlayGunSound("physics/flesh/flesh_squishy_impact_hard4.wav", 0.25f);
		Game::logMsg("[Fun] a bloody print");
	}

	const float moved = Distance(hand.last, hit);
	if (moved < (isPointing ? 0.45f : 1.6f))
		return;
	if (moved > 14.0f)
	{
		memcpy(hand.last, hit, sizeof(hit));
		hand.stroke = -1;
		return;
	}
	const float width = isPointing ? 0.0065f : 0.030f;
	bool isLonger = false;
	if (hand.stroke >= 0 && hand.stroke < static_cast<int>(m_Strokes.size()))
	{
		// Straight on: the same stroke, there would be far too many otherwise
		Stroke &stroke = m_Strokes[hand.stroke];
		float a[3], b[3];
		for (int row = 0; row < 3; ++row)
		{
			a[row] = stroke.to[row] - stroke.from[row];
			b[row] = hit[row] - stroke.to[row];
		}
		Normalize(a);
		Normalize(b);
		if (Dot(a, b) > 0.985f && Dot(stroke.normal, normal) > 0.99f && stroke.width == width)
		{
			memcpy(stroke.to, hit, sizeof(hit));
			isLonger = true;
		}
	}
	if (!isLonger)
	{
		Stroke stroke;
		memcpy(stroke.from, hand.last, sizeof(hit));
		memcpy(stroke.to, hit, sizeof(hit));
		memcpy(stroke.normal, normal, sizeof(normal));
		stroke.width = width;
		if (m_Strokes.size() >= MaxStrokes)
		{
			m_Strokes.erase(m_Strokes.begin());
			for (HandState &other : m_Hands)
				other.stroke = std::max(other.stroke - 1, -1);
		}
		m_Strokes.push_back(stroke);
		hand.stroke = static_cast<int>(m_Strokes.size()) - 1;
	}
	memcpy(hand.last, hit, sizeof(hit));
	// About four meters of writing with a hand full of it
	vr.m_Life.UseBlood(handIndex, moved / scale * (isPointing ? 0.20f : 0.45f));
}

// On the forearm, along from the wrist in meters
bool VrFun::GetArmPlace(VR &vr, int arm, float along, float place[3]) const
{
	if (!vr.m_IsControllerTracked[arm])
		return false;
	const VrHands::Hand hand = static_cast<VrHands::Hand>(arm);
	if (vr.m_Hands.HasWrist(hand))
	{
		const HandMatrix &wrist = vr.m_Hands.GetWrist(hand);
		for (int row = 0; row < 3; ++row)
			place[row] = wrist.m[row][3] + wrist.m[row][2] * along;
		return true;
	}
	const HandMatrix held = vr.GetHeldTransform(arm);
	ToWorld(vr, vr.m_Grab.GetHand(arm).palm, place);
	for (int row = 0; row < 3; ++row)
		place[row] += held.m[row][2] * (along + 0.07f);
	return true;
}

void VrFun::Splat(VR &vr, const float place[3], const float normal[3])
{
	if (!m_CanPaint)
		return;
	const float scale = vr.m_VRScale;
	const float up[3] = { 0.0f, 0.0f, 1.0f }, other[3] = { 1.0f, 0.0f, 0.0f };
	float x[3], y[3];
	Cross(std::fabs(normal[2]) > 0.9f ? other : up, normal, x);
	Normalize(x);
	Cross(normal, x, y);
	const auto add = [&](float x0, float y0, float x1, float y1, float width)
	{
		Stroke stroke;
		for (int row = 0; row < 3; ++row)
		{
			const float base = place[row] + normal[row] * (0.08f + 0.02f * (m_Strokes.size() % 4));
			stroke.from[row] = base + (x[row] * x0 + y[row] * y0) * scale;
			stroke.to[row] = base + (x[row] * x1 + y[row] * y1) * scale;
			stroke.normal[row] = normal[row];
		}
		stroke.width = width;
		if (m_Strokes.size() >= MaxStrokes)
			m_Strokes.erase(m_Strokes.begin());
		m_Strokes.push_back(stroke);
	};
	const auto random = [] { return static_cast<float>(rand()) / RAND_MAX; };
	for (HandState &hand : m_Hands)
		hand.stroke = -1;
	for (int i = 0; i < 4; ++i)
	{
		const float a = random() * 6.28f, r = random() * 0.05f;
		add(std::cos(a) * r, std::sin(a) * r, std::cos(a) * r + 0.02f, std::sin(a) * r, 0.035f + 0.025f * random());
	}
	for (int i = 0; i < 11; ++i)
	{
		const float a = i * 0.571f + random() * 0.4f, from = 0.05f + 0.03f * random(), to = from + 0.05f + 0.16f * random();
		add(std::cos(a) * from, std::sin(a) * from, std::cos(a) * to, std::sin(a) * to, 0.005f + 0.009f * random());
	}
	if (std::fabs(normal[2]) < 0.6f)
	{
		// Runs down the wall
		for (int i = 0; i < 4; ++i)
		{
			const float at = (random() - 0.5f) * 0.12f;
			add(at, -0.02f, at, -0.12f - 0.24f * random(), 0.004f + 0.003f * random());
		}
	}
}

void VrFun::ShowRope(VR &vr, const float from[3], const float to[3], float slack, float shake)
{
	constexpr int count = 9;
	const float length = Distance(from, to);
	float last[3] = { from[0], from[1], from[2] };
	for (int i = 1; i <= count; ++i)
	{
		const float part = static_cast<float>(i) / count;
		float next[3];
		for (int row = 0; row < 3; ++row)
			next[row] = from[row] + (to[row] - from[row]) * part;
		next[2] -= length * slack * 4.0f * part * (1.0f - part);
		next[2] += shake * 3.0f * std::sin(m_Time * 45.0f + part * 9.0f) * std::sin(part * 3.14159f);
		vr.m_Sights.AddWorldProp(PropType::Rope, GetStick(last, next, vr.m_VRScale));
		memcpy(last, next, sizeof(next));
	}
}

void VrFun::Show(VR &vr, Clock::time_point now)
{
	const float here[3] = { vr.m_HmdPosAbs.x, vr.m_HmdPosAbs.y, vr.m_HmdPosAbs.z };
	const float scale = vr.m_VRScale;
	const auto showCoil = [&](const Coil &coil)
	{
		if (!coil.exists || Distance(coil.position, here) > CoilRange)
			return;
		const HandMatrix frame = { { { scale, 0.0f, 0.0f, coil.position[0] }, { 0.0f, scale, 0.0f, coil.position[1] }, { 0.0f, 0.0f, scale, coil.position[2] } } };
		vr.m_Sights.AddWorldProp(PropType::RopeCoil, frame);
	};
	for (const auto &entry : m_Coils)
		showCoil(entry.second);
	for (const Coil &coil : m_Dropped)
		showCoil(coil);
	for (int arm = 0; arm < 2; ++arm)
	{
		const bool hasWrist = vr.m_Hands.HasWrist(static_cast<VrHands::Hand>(arm));
		for (int i = 0; i < m_OnArm[arm]; ++i)
		{
			constexpr float size = 0.74f;
			const float along = ArmStart + ArmStep * i;
			if (hasWrist)
			{
				const HandMatrix local = { { { size, 0.0f, 0.0f, 0.0f }, { 0.0f, size, 0.0f, 0.0f }, { 0.0f, 0.0f, size, along } } };
				vr.m_Sights.AddProp(PropType::RopeCoil, local, arm);
			}
			else
			{
				HandMatrix frame = vr.GetHeldTransform(arm);
				float place[3];
				if (!GetArmPlace(vr, arm, along, place))
					continue;
				for (int row = 0; row < 3; ++row)
				{
					for (int column = 0; column < 3; ++column)
						frame.m[row][column] *= size;
					frame.m[row][3] = place[row];
				}
				vr.m_Sights.AddProp(PropType::RopeCoil, frame);
			}
		}
	}
	for (const Rope &rope : m_Ropes)
	{
		const float age = std::chrono::duration<float>(now - rope.shakenAt).count();
		ShowRope(vr, rope.from, rope.to, 0.012f, rope.shake > 0.0f ? std::max(1.0f - age / 0.7f, 0.0f) : 0.0f);
	}
	for (const Print &print : m_Prints)
	{
		const float place[3] = { print.frame.m[0][3], print.frame.m[1][3], print.frame.m[2][3] };
		if (Distance(place, here) < PaintRange)
			vr.m_Sights.AddWorldProp(print.isLeft ? PropType::HandPrintLeft : PropType::HandPrintRight, print.frame);
	}
	for (const Stroke &stroke : m_Strokes)
	{
		if (Distance(stroke.from, here) > PaintRange)
			continue;
		const float middle[3] = { (stroke.from[0] + stroke.to[0]) * 0.5f, (stroke.from[1] + stroke.to[1]) * 0.5f, (stroke.from[2] + stroke.to[2]) * 0.5f };
		const float along[3] = { stroke.to[0] - stroke.from[0], stroke.to[1] - stroke.from[1], stroke.to[2] - stroke.from[2] };
		const float width = stroke.width * scale;
		// Its ends are round and overlap
		vr.m_Sights.AddWorldProp(PropType::BloodStroke, GetFlat(middle, along, stroke.normal, width, Length(along) * 0.5f + width * 0.6f));
	}
}

void VrFun::Update(VR &vr, Game &game, const void *localPlayer)
{
	const Clock::time_point now = Clock::now();
	const float seconds = std::min(std::chrono::duration<float>(now - m_LastUpdate).count(), 0.1f);
	m_LastUpdate = now;
	m_Time = std::fmod(m_Time + seconds, 1000.0f);
	if (!vr.m_Grab.IsManaged())
	{
		m_Hands[0] = m_Hands[1] = HandState();
		return;
	}
	if (m_Since == Clock::time_point())
		m_Since = now;
	if (m_HasHats && !m_HasScattered && now - m_Since > std::chrono::seconds(4))
	{
		m_HasScattered = true;
		vr.m_Grab.CallScript(game, "script ::L4D2VR.Run(::L4D2VR.ScatterHats)");
	}
	FindCoils(vr, game, localPlayer, now);
	for (int i = 0; i < 2; ++i)
	{
		UpdateRope(vr, game, localPlayer, i, now);
		UpdatePaint(vr, game, localPlayer, i);
	}
	UpdateTraps(vr, game, now);
	Show(vr, now);
}
