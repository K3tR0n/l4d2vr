#include "vr_smoke.h"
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
	// All in meters. These are relative to the headset: x right, y up, z back.
	constexpr float Lips[3] = { 0.010f, -0.088f, -0.030f };
	constexpr float LipsDirection[3] = { 0.16f, -0.26f, -0.95f };
	constexpr float EarPlace[3] = { 0.088f, 0.004f, 0.118f };
	constexpr float EarDirection[3] = { -0.08f, 0.14f, -0.99f };
	constexpr float EarReach = 0.12f;
	constexpr float MouthReach = 0.11f;
	constexpr float SnapReach = 0.17f;   // it turns to the mouth
	constexpr float PickReach = 0.14f;

	constexpr float BurnTime = 85.0f;    // seconds, without drawing at it
	constexpr float DrawnBurn = 2.4f;    // times faster
	constexpr float CigarBurnTime = 330.0f;
	constexpr float MaxAsh = 0.009f;
	constexpr float MaxCigarAsh = 0.022f;
	constexpr float TrailInterval = 0.030f;
	constexpr float TrailLife = 2.7f;

	constexpr auto LightTime = std::chrono::milliseconds(450);
	constexpr float LightReach = 0.055f;
	constexpr float BarrelHeat = 0.25f; // it can be seen glowing from here on
	constexpr float BarrelReach = 0.05f;
	constexpr auto FallenTime = std::chrono::seconds(60);

	// Packs, in game units
	constexpr float PackRange = 700.0f;
	constexpr float PackReach = 11.0f;
	constexpr int PackShare = 3; // next to every third weapon
	constexpr int CigarShare = 3; // and every third of them has cigars
	constexpr unsigned int SolidMask = 0x4600400B;

	float Random()
	{
		return static_cast<float>(rand()) / RAND_MAX * 2.0f - 1.0f;
	}

	float Length(const float v[3])
	{
		return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	}

	float Distance(const float a[3], const float b[3])
	{
		const float offset[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
		return Length(offset);
	}

	void Normalize(float v[3])
	{
		const float length = std::max(Length(v), 1e-6f);
		for (int i = 0; i < 3; ++i)
			v[i] /= length;
	}

	// The headset in the world, from meters
	HandMatrix GetHead(VR &vr)
	{
		HandMatrix head;
		memcpy(&head, &vr.m_Poses[vr::k_unTrackedDeviceIndex_Hmd].mDeviceToAbsoluteTracking, sizeof(head));
		return HandMatrixMultiply(vr.m_TrackingToWorld, head);
	}

	void Transform(const HandMatrix &m, const float in[3], float out[3], bool isPoint = true)
	{
		for (int row = 0; row < 3; ++row)
			out[row] = m.m[row][0] * in[0] + m.m[row][1] * in[1] + m.m[row][2] * in[2] + (isPoint ? m.m[row][3] : 0.0f);
	}

	// Between the thumb and the finger, and where it points then
	void GetPinch(VR &vr, int hand, float position[3], float direction[3])
	{
		const HandMatrix &m = vr.m_Hands.GetTransform(static_cast<VrHands::Hand>(hand));
		const float grip[3] = { hand == VrHands::Hand_Left ? -GloveGrip[0] : GloveGrip[0], GloveGrip[1], GloveGrip[2] };
		float palm[3];
		Transform(m, grip, palm);
		for (int row = 0; row < 3; ++row)
		{
			const float up = (m.m[row][1] - m.m[row][2]) * 0.70711f, forward = -(m.m[row][1] + m.m[row][2]) * 0.70711f;
			position[row] = palm[row] + up * 0.030f + forward * 0.048f;
			direction[row] = up * 0.80f + forward * 0.60f;
		}
		Normalize(direction);
	}
}

void VrSmoke::Reset()
{
	for (Cigarette &cigarette : m_Hands)
		cigarette = Cigarette();
	m_Fallen.clear();
	m_Packs.clear();
	m_Particles.clear();
	m_Trails.clear();
	m_Burnt.clear();
	m_Marks.clear();
	m_Pressed[0] = m_Pressed[1] = 0.0f;
	m_NextScream.clear();
	m_Mouthful = m_BlownAt = 0.0f;
	m_NextCough.clear();
	m_IsDrawing = false;
}

void VrSmoke::AddParticle(const float position[3], const float velocity[3], float life, float from, float to, float alpha)
{
	if (m_Particles.size() >= 400)
		return;
	Particle particle = {};
	memcpy(particle.position, position, sizeof(particle.position));
	memcpy(particle.velocity, velocity, sizeof(particle.velocity));
	particle.life = life;
	particle.from = from;
	particle.to = to;
	particle.alpha = alpha;
	particle.seed = Random() * 50.0f;
	m_Particles.push_back(particle);
}

// position is the end that goes into the mouth
void VrSmoke::Place(VR &vr, Cigarette &cigarette, const float position[3], const float direction[3])
{
	float forward[3] = { direction[0], direction[1], direction[2] };
	Normalize(forward);
	float side[3] = { forward[1], -forward[0], 0.0f };
	if (Length(side) < 0.1f)
	{
		side[0] = 1.0f;
		side[1] = 0.0f;
	}
	Normalize(side);
	const float up[3] = { side[1] * forward[2] - side[2] * forward[1], side[2] * forward[0] - side[0] * forward[2], side[0] * forward[1] - side[1] * forward[0] };
	for (int row = 0; row < 3; ++row)
	{
		cigarette.frame.m[row][0] = side[row] * vr.m_VRScale;
		cigarette.frame.m[row][1] = up[row] * vr.m_VRScale;
		cigarette.frame.m[row][2] = forward[row] * vr.m_VRScale;
		cigarette.frame.m[row][3] = position[row];
	}
	cigarette.hasFrame = true;
}

bool VrSmoke::GetEnd(const Cigarette &cigarette, float tip[3]) const
{
	const float end[3] = { 0.0f, 0.0f, cigarette.GetHeadLength() + cigarette.GetFullLength() * cigarette.length };
	Transform(cigarette.frame, end, tip);
	return cigarette.exists && cigarette.hasFrame;
}

void VrSmoke::Burn(VR &vr, Cigarette &cigarette, float seconds, bool isDrawnAt)
{
	if (!cigarette.exists || !cigarette.isLit)
		return;
	const float burnt = std::min(seconds / (cigarette.isCigar ? CigarBurnTime : BurnTime) * (isDrawnAt ? DrawnBurn : 1.0f), cigarette.length);
	cigarette.length -= burnt;
	cigarette.ash += burnt * cigarette.GetFullLength();
	float tip[3];
	if (!GetEnd(cigarette, tip))
		return;
	if (cigarette.ash > (cigarette.isCigar ? MaxCigarAsh : MaxAsh))
	{
		// It falls off
		cigarette.ash = 0.0f;
		for (int i = 0; i < 3; ++i)
		{
			const float velocity[3] = { Random() * 2.0f, Random() * 2.0f, -14.0f };
			AddParticle(tip, velocity, 0.6f, 0.0015f, 0.004f, 0.30f);
		}
	}
	if (cigarette.length <= 0.0f)
	{
		cigarette.isLit = false;
		cigarette.ash = 0.0f;
		Game::logMsg("[Smoke] burnt down");
		return;
	}

	Trail &trail = m_Trails[cigarette.trail];
	trail.wait += seconds;
	trail.idle = 0.0f;
	while (trail.wait > TrailInterval)
	{
		trail.wait -= TrailInterval;
		TrailPoint point = {};
		memcpy(point.position, tip, sizeof(tip));
		point.position[2] += trail.wait * 0.24f * vr.m_VRScale;
		point.velocity[0] = Random() * 0.10f;
		point.velocity[1] = Random() * 0.10f;
		point.velocity[2] = 0.24f * vr.m_VRScale;
		trail.along += 0.115f;
		point.along = trail.along;
		// While somebody draws at it the smoke goes the other way
		point.alpha = (isDrawnAt ? 0.12f : 0.32f) * (cigarette.isCigar ? 1.35f : 1.0f);
		trail.points.push_back(point);
		// And what has come apart already, around it
		{
			const float velocity[3] = { Random() * 0.35f, Random() * 0.35f, 0.16f * vr.m_VRScale };
			AddParticle(point.position, velocity, 2.4f, 0.0025f, 0.026f, (isDrawnAt ? 0.09f : 0.155f) * (cigarette.isCigar ? 1.35f : 1.0f));
		}
	}
}

void VrSmoke::Ignite(Cigarette &cigarette)
{
	cigarette.isLit = true;
	cigarette.length = std::min(cigarette.length, 0.985f);
	cigarette.trail = ++m_LastTrail;
}

// It rises straight at first, then it starts to curl and comes apart
void VrSmoke::UpdateTrails(VR &vr, float seconds)
{
	for (auto it = m_Trails.begin(); it != m_Trails.end();)
	{
		std::vector<TrailPoint> &points = it->second.points;
		it->second.idle += seconds;
		for (TrailPoint &point : points)
		{
			point.age += seconds;
			const float part = point.age / TrailLife;
			const float turbulence = part * part * 16.0f;
			const float *p = point.position;
			const float phase = it->first * 2.1f;
			point.velocity[2] += (0.13f * vr.m_VRScale - point.velocity[2]) * std::min(seconds * 0.8f, 1.0f);
			point.position[0] += (point.velocity[0] + turbulence * (std::sin(p[2] * 0.42f + m_Time * 1.1f + phase) + 0.6f * std::sin(p[2] * 0.95f - m_Time * 1.7f))) * seconds;
			point.position[1] += (point.velocity[1] + turbulence * (std::cos(p[2] * 0.37f - m_Time * 0.9f + phase) + 0.6f * std::sin(p[2] * 0.88f + m_Time * 1.4f))) * seconds;
			point.position[2] += point.velocity[2] * seconds;
		}
		points.erase(std::remove_if(points.begin(), points.end(), [](const TrailPoint &point) { return point.age >= TrailLife; }), points.end());
		if (points.empty())
		{
			it = it->second.idle > 0.5f ? m_Trails.erase(it) : std::next(it);
			continue;
		}

		std::vector<VrSights::RibbonPoint> ribbon;
		for (size_t i = 0; i < points.size(); ++i)
		{
			const TrailPoint &point = points[i];
			const float part = point.age / TrailLife;
			VrSights::RibbonPoint out;
			memcpy(out.position, point.position, sizeof(out.position));
			out.width = (0.0034f + 0.042f * std::pow(part, 1.25f)) * vr.m_VRScale;
			out.alpha = point.alpha * std::min(point.age * 14.0f, 1.0f) * std::pow(1.0f - part, 1.7f);
			// Pulled apart by a quick hand
			if (i > 0)
				out.alpha *= std::clamp(1.6f - Distance(point.position, points[i - 1].position) / (0.030f * vr.m_VRScale), 0.0f, 1.0f);
			out.spread = std::min(part * 1.5f, 1.0f);
			out.along = point.along;
			ribbon.push_back(out);
		}
		vr.m_Sights.AddRibbon(std::move(ribbon));
		++it;
	}
}

void VrSmoke::Show(VR &vr, const Cigarette &cigarette, bool isDrawnAt, bool isInWorld)
{
	if (!cigarette.exists || !cigarette.hasFrame)
		return;
	const auto part = [&](PropType type, float from, float length)
	{
		HandMatrix frame = cigarette.frame;
		for (int row = 0; row < 3; ++row)
		{
			frame.m[row][3] += frame.m[row][2] * from;
			frame.m[row][2] *= length;
		}
		if (isInWorld)
			vr.m_Sights.AddWorldProp(type, frame);
		else
			vr.m_Sights.AddProp(type, frame);
	};
	const bool isCigar = cigarette.isCigar;
	const float head = cigarette.GetHeadLength();
	const float body = cigarette.GetFullLength() * cigarette.length;
	const float end = head + body;
	const float ember = isCigar ? 0.0042f : 0.0030f;
	part(isCigar ? PropType::CigarHead : PropType::CigaretteFilter, 0.0f, head);
	if (body > 0.0005f)
		part(isCigar ? PropType::CigarBody : PropType::CigarettePaper, head, body);
	const PropType ash = isCigar ? PropType::CigarAsh : PropType::CigaretteAsh;
	if (!isCigar && cigarette.length < 0.999f && body > 0.004f)
		part(PropType::BurntPaper, end - 0.0026f, 0.0026f);
	if (!cigarette.isLit)
	{
		// Burnt on before, or down to the filter
		if (cigarette.length < 0.999f)
			part(ash, end, 0.0018f);
		return;
	}
	part(isCigar ? (isDrawnAt ? PropType::CigarEmberBright : PropType::CigarEmber) : (isDrawnAt ? PropType::EmberBright : PropType::Ember), end, ember);
	part(ash, end + ember * 0.75f, 0.0022f + cigarette.ash);

	float tip[3];
	GetEnd(cigarette, tip);
	const float flicker = 1.0f + 0.10f * std::sin(m_Time * 5.0f) + 0.06f * std::sin(m_Time * 11.0f);
	const float size = (isDrawnAt ? 0.021f : 0.010f) * (isCigar ? 1.5f : 1.0f) * flicker * vr.m_VRScale;
	const float strength = (isDrawnAt ? 0.62f : 0.14f) * flicker;
	const float color[3] = { 1.0f * strength, 0.32f * strength, 0.06f * strength };
	vr.m_Sights.AddPuff(tip, size, color, 0.0f, 0.0f);
}

bool VrSmoke::Pinch(VR &vr, int handIndex)
{
	if (!m_IsEnabled || m_Hands[handIndex].exists)
		return false;
	float pinch[3], direction[3], place[3];
	GetPinch(vr, handIndex, pinch, direction);
	const HandMatrix head = GetHead(vr);
	Cigarette &hand = m_Hands[handIndex];
	const float scale = vr.m_VRScale;

	Transform(head, Lips, place);
	if (m_Mouth.exists && Distance(pinch, place) < MouthReach * scale)
	{
		hand = m_Mouth;
		// Taken out of the mouth, the smoke comes after it
		if (m_Mouth.isLit)
			m_Mouthful = std::max(m_Mouthful, 1.7f);
		m_Mouth = Cigarette();
	}
	Transform(head, EarPlace, place);
	if (!hand.exists && m_Ear.exists && Distance(pinch, place) < EarReach * scale)
	{
		hand = m_Ear;
		m_Ear = Cigarette();
		Game::logMsg("[Smoke] from behind the ear");
	}
	for (size_t i = 0; i < m_Fallen.size() && !hand.exists; ++i)
	{
		if (Distance(pinch, m_Fallen[i].position) > PickReach * scale)
			continue;
		hand = m_Fallen[i].cigarette;
		m_Fallen.erase(m_Fallen.begin() + i);
	}
	for (auto &entry : m_Packs)
	{
		Pack &pack = entry.second;
		if (hand.exists || !pack.exists || pack.isTaken || Distance(pinch, pack.position) > PickReach * scale)
			continue;
		pack.isTaken = --pack.left <= 0;
		hand.exists = true;
		hand.isCigar = pack.isCigar;
		Game::logMsg("[Smoke] took a %s, %d left", pack.isCigar ? "cigar" : "cigarette", pack.left);
	}
	if (!hand.exists)
		return false;
	hand.hasFrame = false;
	m_ToMouth[handIndex] = 1.0f;
	vr.m_Grab.Vibrate(handIndex, 0.03f, 0.5f);
	return true;
}

void VrSmoke::Release(VR &vr, int handIndex)
{
	Cigarette &hand = m_Hands[handIndex];
	const HandMatrix head = GetHead(vr);
	float pinch[3], direction[3], place[3];
	GetPinch(vr, handIndex, pinch, direction);
	Transform(head, Lips, place);
	const bool isUsedUp = hand.length <= 0.0f;
	if (!isUsedUp && !m_Mouth.exists && Distance(pinch, place) < MouthReach * vr.m_VRScale)
	{
		m_Mouth = hand;
		m_NextDraw = Clock::now() + std::chrono::seconds(3);
		hand = Cigarette();
		vr.m_Grab.Vibrate(handIndex, 0.03f, 0.5f);
		Game::logMsg("[Smoke] between the lips");
		return;
	}
	Transform(head, EarPlace, place);
	if (!isUsedUp && !m_Ear.exists && !hand.isLit && !hand.isCigar && Distance(pinch, place) < EarReach * vr.m_VRScale)
	{
		m_Ear = hand;
		hand = Cigarette();
		vr.m_Grab.Vibrate(handIndex, 0.03f, 0.5f);
		Game::logMsg("[Smoke] behind the ear");
		return;
	}

	Fallen fallen;
	fallen.cigarette = hand;
	const float *v = vr.m_Grab.GetHand(handIndex).velocity;
	const float velocity[3] = { v[0], v[1], v[2] };
	Transform(vr.m_TrackingToWorld, velocity, fallen.velocity, false);
	memcpy(fallen.position, pinch, sizeof(fallen.position));
	// A quick hand flicks it away
	const float speed = Length(velocity);
	if (hand.isLit && speed > 0.45f)
	{
		float way[3];
		for (int row = 0; row < 3; ++row)
			way[row] = fallen.velocity[row] / (speed * vr.m_VRScale) + direction[row] * 0.35f;
		way[2] += 0.22f;
		Normalize(way);
		for (int row = 0; row < 3; ++row)
			fallen.velocity[row] = way[row] * (3.6f + speed * 1.2f) * vr.m_VRScale;
		fallen.isFlicked = true;
		vr.m_Grab.Vibrate(handIndex, 0.02f, 0.6f);
		Game::logMsg("[Smoke] flicked away at %.1f m/s", speed);
	}
	fallen.yaw = Random() * 3.14159f;
	fallen.until = Clock::now() + FallenTime;
	m_Fallen.push_back(fallen);
	if (m_Fallen.size() > 8)
		m_Fallen.erase(m_Fallen.begin());
	hand = Cigarette();
}

bool VrSmoke::FindUnlit(VR &vr, int handIndex, float tip[3]) const
{
	if (!m_IsEnabled)
		return false;
	float pinch[3], direction[3];
	GetPinch(vr, handIndex, pinch, direction);
	const Cigarette &other = m_Hands[1 - handIndex];
	for (const Cigarette *cigarette : { &m_Mouth, &other })
	{
		if (!cigarette->isLit && cigarette->length > 0.0f && GetEnd(*cigarette, tip) && Distance(pinch, tip) < 0.45f * vr.m_VRScale)
			return true;
	}
	return false;
}

bool VrSmoke::Light(VR &vr, int handIndex, const float flame[3])
{
	const Clock::time_point now = Clock::now();
	for (Cigarette *cigarette : { &m_Mouth, &m_Hands[1 - handIndex] })
	{
		float tip[3];
		if (cigarette->isLit || cigarette->length <= 0.0f || !GetEnd(*cigarette, tip) || Distance(flame, tip) > LightReach * vr.m_VRScale)
			continue;
		if (m_LightingSince == Clock::time_point())
			m_LightingSince = now;
		if (now - m_LightingSince < LightTime)
			return false;
		m_LightingSince = Clock::time_point();
		Ignite(*cigarette);
		if (cigarette == &m_Mouth)
			m_NextDraw = now;
		vr.m_Grab.Vibrate(handIndex, 0.06f, 0.6f);
		Game::logMsg("[Smoke] lit");
		return true;
	}
	m_LightingSince = Clock::time_point();
	return false;
}

bool VrSmoke::IsEmberNear(const float position[3], float distance) const
{
	const auto isNear = [&](const Cigarette &cigarette)
	{
		float tip[3];
		return cigarette.isLit && GetEnd(cigarette, tip) && Distance(tip, position) < distance;
	};
	return m_IsEnabled && (isNear(m_Hands[0]) || isNear(m_Hands[1]) || isNear(m_Mouth)
		|| std::any_of(m_Fallen.begin(), m_Fallen.end(), [&](const Fallen &fallen) { return isNear(fallen.cigarette); }));
}

bool VrSmoke::IsNearPack(const float position[3], float distance) const
{
	return std::any_of(m_Packs.begin(), m_Packs.end(), [&](const auto &entry) { return entry.second.exists && Distance(entry.second.position, position) < distance; });
}

// Packs lie next to some of the weapons that the map has
void VrSmoke::UpdatePacks(VR &vr, Game &game, const void *localPlayer, Clock::time_point now)
{
	const float here[3] = { vr.m_HmdPosAbs.x, vr.m_HmdPosAbs.y, vr.m_HmdPosAbs.z };
	if (now > m_NextPackSearch)
	{
		m_NextPackSearch = now + std::chrono::milliseconds(900);
		const int last = std::min(game.m_ClientEntityList->GetHighestEntityIndex(), 2047);
		for (int i = 1; i <= last; ++i)
		{
			if (m_Packs.count(i))
				continue;
			const char *name = Hooks::GetNetworkClass(i);
			if (!name || strcmp(name, "CWeaponSpawn") != 0)
				continue;
			const char *entity = static_cast<const char *>(game.m_ClientEntityList->GetClientEntity(i));
			if (!entity)
				continue;
			constexpr uintptr_t originOffset = 0x124;
			const float *origin = reinterpret_cast<const float *>(entity + originOffset);
			if (Distance(origin, here) > PackRange)
				continue;

			// The place decides, so that it's the same when the player comes back
			const unsigned int hash = static_cast<unsigned int>(static_cast<int>(origin[0]) * 73856093 ^ static_cast<int>(origin[1]) * 19349663 ^ static_cast<int>(origin[2]) * 83492791);
			Pack pack;
			pack.yaw = (hash >> 8 & 1023) / 1023.0f * 6.28f;
			if ((hash >> 3) % PackShare == 0)
			{
				for (int attempt = 0; attempt < 6 && !pack.exists; ++attempt)
				{
					const float angle = pack.yaw + attempt * 1.05f;
					const Vector start(origin[0] + std::cos(angle) * PackReach, origin[1] + std::sin(angle) * PackReach, origin[2] + 10.0f);
					const Vector end(start.x, start.y, origin[2] - 14.0f);
					CGameTrace trace;
					Ray_t ray;
					CTraceFilterSkipNPCsAndPlayers filter(static_cast<IHandleEntity *>(const_cast<void *>(localPlayer)), 0);
					ray.Init(start, end, Vector(-1.0f, -1.0f, -0.2f), Vector(1.0f, 1.0f, 0.2f));
					game.m_EngineTrace->TraceRay(ray, SolidMask, &filter, &trace);
					if (trace.startsolid || trace.allsolid || trace.fraction >= 1.0f || trace.plane.normal.z < 0.9f)
						continue;
					const float place[3] = { trace.endpos.x, trace.endpos.y, trace.endpos.z };
					if (vr.m_Sights.IsNearSight(place, 5.0f))
						continue;
					pack.exists = true;
					pack.position[0] = trace.endpos.x;
					pack.position[1] = trace.endpos.y;
					pack.position[2] = trace.endpos.z - 0.2f;
				}
				pack.isCigar = (hash >> 12) % CigarShare == 0;
				if (pack.exists)
					Game::logMsg("[Smoke] a pack at %.0f %.0f %.0f", pack.position[0], pack.position[1], pack.position[2]);
			}
			m_Packs[i] = pack;
		}
	}

	for (const auto &entry : m_Packs)
	{
		const Pack &pack = entry.second;
		if (!pack.exists || pack.isTaken || Distance(pack.position, here) > PackRange)
			continue;
		const float c = std::cos(pack.yaw) * vr.m_VRScale, s = std::sin(pack.yaw) * vr.m_VRScale;
		const HandMatrix frame = { { { c, -s, 0.0f, pack.position[0] }, { s, c, 0.0f, pack.position[1] }, { 0.0f, 0.0f, vr.m_VRScale, pack.position[2] } } };
		vr.m_Sights.AddWorldProp(pack.isCigar ? PropType::CigarTin : PropType::CigarettePack, frame);
	}
}

void VrSmoke::UpdateFallen(VR &vr, Game &game, const void *localPlayer, float seconds, Clock::time_point now)
{
	m_Fallen.erase(std::remove_if(m_Fallen.begin(), m_Fallen.end(), [now](const Fallen &fallen) { return now > fallen.until; }), m_Fallen.end());
	for (Fallen &fallen : m_Fallen)
	{
		if (!fallen.isLying)
		{
			fallen.velocity[2] -= 420.0f * seconds;
			if (fallen.isFlicked)
			{
				fallen.yaw += seconds * 17.0f;
				fallen.sparks += seconds;
				if (fallen.sparks > 0.03f && fallen.cigarette.isLit)
				{
					fallen.sparks = 0.0f;
					const float size = 0.007f * vr.m_VRScale, color[3] = { 0.75f, 0.26f, 0.05f };
					vr.m_Sights.AddPuff(fallen.position, size, color, 0.0f, 0.0f);
					const float drift[3] = { fallen.velocity[0] * 0.08f + Random() * 2.0f, fallen.velocity[1] * 0.08f + Random() * 2.0f, 3.0f };
					AddParticle(fallen.position, drift, 0.7f, 0.003f, 0.016f, 0.10f);
				}
				// Right at somebody
				VrAction::Skin skin;
				if (fallen.cigarette.isLit && m_CanBurn && vr.m_Action.FindSkin(game, fallen.position, 2.0f, skin))
				{
					Touch(vr, game, skin, fallen.cigarette.isCigar, now);
					fallen.isFlicked = false;
					fallen.velocity[0] *= -0.15f;
					fallen.velocity[1] *= -0.15f;
				}
			}
			const Vector start(fallen.position[0], fallen.position[1], fallen.position[2]);
			const Vector end(start.x + fallen.velocity[0] * seconds, start.y + fallen.velocity[1] * seconds, start.z + fallen.velocity[2] * seconds);
			CGameTrace trace;
			Ray_t ray;
			CTraceFilterSkipNPCsAndPlayers filter(static_cast<IHandleEntity *>(const_cast<void *>(localPlayer)), 0);
			ray.Init(start, end, Vector(-0.2f, -0.2f, -0.2f), Vector(0.2f, 0.2f, 0.2f));
			game.m_EngineTrace->TraceRay(ray, SolidMask, &filter, &trace);
			const bool hasHit = trace.fraction < 1.0f && !trace.startsolid;
			const Vector place = hasHit ? trace.endpos : end;
			fallen.position[0] = place.x;
			fallen.position[1] = place.y;
			fallen.position[2] = place.z;
			if (hasHit)
			{
				fallen.isLying = trace.plane.normal.z > 0.6f;
				fallen.isFlicked = false;
				// Off the walls it falls down
				fallen.velocity[0] *= -0.2f;
				fallen.velocity[1] *= -0.2f;
			}
		}
		const float direction[3] = { std::cos(fallen.yaw), std::sin(fallen.yaw), fallen.isLying ? 0.0f : 0.3f };
		Place(vr, fallen.cigarette, fallen.position, direction);
		Burn(vr, fallen.cigarette, seconds, false);
		Show(vr, fallen.cigarette, false, true);
	}
}

// What was drawn in comes out as a cloud, once the cigarette is away from the mouth or the drag is over
void VrSmoke::UpdateBreath(VR &vr, Game &game, bool isDrawing, float seconds, Clock::time_point now)
{
	if (isDrawing)
	{
		m_Mouthful = std::min(m_Mouthful + seconds, 2.2f);
		return;
	}
	if (m_Mouthful <= 0.0f)
		return;
	if (m_Mouthful < 0.25f)
	{
		m_Mouthful = 0.0f;
		return;
	}
	const HandMatrix head = GetHead(vr);
	constexpr float mouth[3] = { 0.0f, -0.088f, -0.045f };
	float place[3];
	Transform(head, mouth, place);
	m_Mouthful = std::max(m_Mouthful - seconds * 1.4f, 0.0f);
	const int count = static_cast<int>(seconds * 58.0f + (rand() % 100) / 100.0f);
	for (int i = 0; i < count; ++i)
	{
		const float local[3] = { Random() * 0.13f, -0.10f + Random() * 0.10f, -1.75f - 0.35f * Random() };
		float velocity[3];
		Transform(head, local, velocity, false);
		AddParticle(place, velocity, 2.8f + Random() * 0.5f, 0.012f, 0.24f, 0.158f);
	}

	// Right into somebody's face
	float forward[3];
	constexpr float ahead[3] = { 0.0f, -0.06f, -1.0f };
	Transform(head, ahead, forward, false);
	Normalize(forward);
	bool isBlown = false;
	for (const VrAction::Target &target : vr.m_Action.m_Targets)
	{
		if (target.kind != VrAction::Kind::Teammate || target.isDown)
			continue;
		const float face[3] = { target.origin[0] - place[0], target.origin[1] - place[1], target.origin[2] + 60.0f - place[2] };
		const float distance = Length(face);
		const float along = (face[0] * forward[0] + face[1] * forward[1] + face[2] * forward[2]) / std::max(distance, 1.0f);
		if (distance > 88.0f || along < 0.88f)
			continue;
		isBlown = true;
		m_BlownAt += seconds;
		if (m_BlownAt < 0.35f || now < m_NextCough[target.index])
			break;
		m_NextCough[target.index] = now + std::chrono::seconds(7);
		char call[80];
		snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.Cough,%d)", target.index);
		vr.m_Grab.CallScript(game, call);
		Game::logMsg("[Smoke] blown at %d", target.index);
		break;
	}
	if (!isBlown)
		m_BlownAt = 0.0f;
	if (m_Mouthful < 0.25f)
		m_Mouthful = 0.0f;
}

void VrSmoke::UpdateParticles(VR &vr, float seconds)
{
	for (Particle &particle : m_Particles)
	{
		particle.age += seconds;
		const float drag = std::exp(-seconds * 1.5f);
		const float rise = 0.075f * vr.m_VRScale;
		particle.velocity[0] *= drag;
		particle.velocity[1] *= drag;
		if (particle.velocity[2] > -10.0f)
			particle.velocity[2] = rise + (particle.velocity[2] - rise) * drag;
		// It curls more the higher it gets
		const float curl = std::min(particle.age, 1.5f) * 1.6f;
		particle.position[0] += (particle.velocity[0] + std::sin(m_Time * 1.9f + particle.position[2] * 0.55f) * curl) * seconds;
		particle.position[1] += (particle.velocity[1] + std::cos(m_Time * 1.6f + particle.position[2] * 0.48f) * curl) * seconds;
		particle.position[2] += particle.velocity[2] * seconds;
	}
	m_Particles.erase(std::remove_if(m_Particles.begin(), m_Particles.end(), [](const Particle &particle) { return particle.age >= particle.life; }), m_Particles.end());
	constexpr float gray[3] = { 0.44f, 0.46f, 0.50f };
	for (const Particle &particle : m_Particles)
	{
		const float part = particle.age / particle.life;
		const float size = particle.from + (particle.to - particle.from) * std::sqrt(part);
		const float fade = std::min(part * 12.0f, 1.0f) * (1.0f - part) * (1.0f - part);
		vr.m_Sights.AddPuff(particle.position, size * vr.m_VRScale, gray, particle.alpha * fade, particle.seed);
	}
}

// As soon as a barrel glows it's hot enough, anywhere on the red part
void VrSmoke::LightAtBarrel(VR &vr, Clock::time_point now)
{
	bool isTouching = false;
	for (int gun = 0; gun < 2; ++gun)
	{
		const float *muzzle = vr.m_Sights.GetDrawnMuzzle(gun);
		const float heat = muzzle ? vr.m_Feel.GetHeat(vr, gun) : 0.0f;
		if (heat < BarrelHeat)
			continue;
		const float *forward = vr.m_Sights.GetDrawnForward(gun);
		for (Cigarette *cigarette : { &m_Mouth, &m_Hands[1 - gun] })
		{
			float tip[3];
			if (cigarette->isLit || cigarette->length <= 0.0f || !GetEnd(*cigarette, tip))
				continue;
			// To the closest point of the barrel's first centimeters
			float along = 0.0f;
			for (int i = 0; i < 3; ++i)
				along += (muzzle[i] - tip[i]) * forward[i];
			along = std::clamp(along, 0.0f, 0.12f * vr.m_VRScale);
			const float point[3] = { muzzle[0] - forward[0] * along, muzzle[1] - forward[1] * along, muzzle[2] - forward[2] * along };
			if (Distance(tip, point) > BarrelReach * vr.m_VRScale)
				continue;
			isTouching = true;
			if (m_BarrelSince == Clock::time_point())
				m_BarrelSince = now;
			if (now - m_BarrelSince < LightTime)
				continue;
			Ignite(*cigarette);
			if (cigarette == &m_Mouth)
				m_NextDraw = now;
			else
				vr.m_Grab.Vibrate(1 - gun, 0.06f, 0.6f);
			vr.m_Grab.Vibrate(gun, 0.05f, 0.4f);
			Game::logMsg("[Smoke] lit at the barrel");
		}
	}
	if (!isTouching)
		m_BarrelSince = Clock::time_point();
}

// False if he has just been burnt
bool VrSmoke::Touch(VR &vr, Game &game, const VrAction::Skin &skin, bool isCigar, Clock::time_point now)
{
	Clock::time_point &next = m_NextScream[skin.index];
	if (now < next)
		return false;
	next = now + std::chrono::milliseconds(1700);
	if (m_Burnt.size() >= 6)
		m_Burnt.erase(m_Burnt.begin());
	Burnt burnt;
	burnt.skin = skin;
	burnt.since = now;
	m_Burnt.push_back(burnt);
	char call[96];
	snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.Singe,%d,%d)", skin.index, isCigar ? 1 : 0);
	vr.m_Grab.CallScript(game, call);
	Hooks::PlayGunSound("ambient/fire/gascan_ignite1.wav", 0.12f);
	Game::logMsg("[Smoke] burns %d (%d), bone %d", skin.index, static_cast<int>(skin.kind), skin.bone);
	return true;
}

void VrSmoke::PutOut(VR &vr, int handIndex, const float tip[3])
{
	Cigarette &hand = m_Hands[handIndex];
	hand.isLit = false;
	hand.ash = 0.0f;
	hand.length = std::max(hand.length - 0.04f, 0.0f);
	m_Pressed[handIndex] = 0.0f;
	for (int i = 0; i < 7; ++i)
	{
		const float velocity[3] = { Random() * 4.0f, Random() * 4.0f, 6.0f + Random() * 3.0f };
		AddParticle(tip, velocity, 1.4f, 0.005f, 0.045f, 0.16f);
	}
	vr.m_Grab.Vibrate(handIndex, 0.10f, 0.7f);
	Hooks::PlayGunSound("ambient/machines/steam_release_2.wav", 0.10f);
}

// Pressed against a wall, a table or a forehead
void VrSmoke::StubOut(VR &vr, Game &game, const void *localPlayer, float seconds, Clock::time_point now)
{
	constexpr float wallTime = 0.40f, skinTime = 0.90f;
	for (int i = 0; i < 2; ++i)
	{
		Cigarette &hand = m_Hands[i];
		float tip[3];
		if (!GetEmber(i, tip) || m_ToMouth[i] < 0.12f)
		{
			m_Pressed[i] = 0.0f;
			continue;
		}
		const float scale = vr.m_VRScale;
		const float forward[3] = { hand.frame.m[0][2] / scale, hand.frame.m[1][2] / scale, hand.frame.m[2][2] / scale };
		const float back[3] = { -forward[0], -forward[1], -forward[2] };
		Mark mark = {};
		mark.size = (hand.isCigar ? 2.0f : 1.0f) * scale;

		VrAction::Skin skin;
		const bool isSkin = m_CanBurn && vr.m_Action.FindSkin(game, tip, 1.1f, skin);
		bool isWall = false;
		if (!isSkin)
		{
			// From the filter to just behind the end
			const Vector start(hand.frame.m[0][3], hand.frame.m[1][3], hand.frame.m[2][3]);
			const Vector end(tip[0] + forward[0] * 0.5f, tip[1] + forward[1] * 0.5f, tip[2] + forward[2] * 0.5f);
			CGameTrace trace;
			Ray_t ray;
			CTraceFilterSkipNPCsAndPlayers filter(static_cast<IHandleEntity *>(const_cast<void *>(localPlayer)), 0);
			ray.Init(start, end);
			game.m_EngineTrace->TraceRay(ray, SolidMask, &filter, &trace);
			isWall = trace.fraction < 1.0f && !trace.startsolid;
			if (isWall)
			{
				const float normal[3] = { trace.plane.normal.x, trace.plane.normal.y, trace.plane.normal.z };
				const float place[3] = { trace.endpos.x, trace.endpos.y, trace.endpos.z };
				for (int row = 0; row < 3; ++row)
				{
					mark.normal[row] = normal[row];
					mark.position[row] = place[row] + normal[row] * 0.06f;
				}
			}
		}
		if (!isSkin && !isWall)
		{
			m_Pressed[i] = 0.0f;
			continue;
		}
		m_Pressed[i] += seconds;
		vr.m_Grab.Vibrate(i, 0.02f, 0.15f);
		if (m_Pressed[i] < (isSkin ? skinTime : wallTime))
			continue;
		if (isSkin)
		{
			mark.skin = skin;
			vr.m_Action.SetNormal(game, mark.skin, back);
			m_NextScream[skin.index] = Clock::time_point();
			Touch(vr, game, skin, hand.isCigar, now);
		}
		if (m_Marks.size() >= 30)
			m_Marks.erase(m_Marks.begin());
		m_Marks.push_back(mark);
		PutOut(vr, i, tip);
		Game::logMsg("[Smoke] put out on %s", isSkin ? "somebody" : "the wall");
	}

	for (size_t i = 0; i < m_Marks.size();)
	{
		Mark &mark = m_Marks[i];
		if (mark.skin.index && !vr.m_Action.GetSkin(game, mark.skin, mark.position, mark.normal))
		{
			m_Marks.erase(m_Marks.begin() + i);
			continue;
		}
		const float *n = mark.normal;
		float side[3] = { n[1], -n[0], 0.0f };
		if (Length(side) < 0.1f)
		{
			side[0] = 1.0f;
			side[1] = 0.0f;
		}
		Normalize(side);
		const float up[3] = { n[1] * side[2] - n[2] * side[1], n[2] * side[0] - n[0] * side[2], n[0] * side[1] - n[1] * side[0] };
		HandMatrix frame;
		for (int row = 0; row < 3; ++row)
		{
			frame.m[row][0] = side[row] * mark.size;
			frame.m[row][1] = up[row] * mark.size;
			frame.m[row][2] = n[row] * mark.size;
			frame.m[row][3] = mark.position[row];
		}
		vr.m_Sights.AddWorldProp(PropType::BurnMark, frame);
		++i;
	}
}

// The end of a cigarette on somebody's skin. It hurts a bit, and burns there for a moment.
void VrSmoke::BurnSkin(VR &vr, Game &game, float seconds, Clock::time_point now)
{
	constexpr float reach = 1.1f; // game units, clothes are thicker than the bones tell
	constexpr float flameTime = 2.4f;
	for (int i = 0; i < 2 && m_CanBurn; ++i)
	{
		float tip[3];
		VrAction::Skin skin;
		// Not while smoking
		if (!GetEmber(i, tip) || m_ToMouth[i] < 0.12f || !vr.m_Action.FindSkin(game, tip, reach, skin))
			continue;
		if (Touch(vr, game, skin, m_Hands[i].isCigar, now))
			vr.m_Grab.Vibrate(i, 0.08f, 0.5f);
	}

	for (size_t i = 0; i < m_Burnt.size();)
	{
		Burnt &burnt = m_Burnt[i];
		const float age = std::chrono::duration<float>(now - burnt.since).count();
		float place[3];
		if (age > flameTime || !vr.m_Action.GetSkin(game, burnt.skin, place))
		{
			m_Burnt.erase(m_Burnt.begin() + i);
			continue;
		}
		// Like a lighter's: up quickly, then it slowly dies
		const float size = std::min(age / 0.18f, 1.0f) * std::min((flameTime - age) / 0.9f, 1.0f);
		const float flicker = 1.0f + 0.13f * std::sin(m_Time * 21.0f + i * 2.0f) + 0.08f * std::sin(m_Time * 37.0f + i);
		const float tall = 0.042f * size * flicker * vr.m_VRScale, wide = 0.036f * size * (2.0f - flicker) * vr.m_VRScale;
		const HandMatrix frame = { { { wide, 0.0f, 0.0f, place[0] }, { 0.0f, 0.0f, -wide, place[1] }, { 0.0f, tall, 0.0f, place[2] } } };
		vr.m_Sights.AddWorldProp(PropType::Flame, frame);
		burnt.smoke += seconds;
		if (burnt.smoke > 0.07f)
		{
			burnt.smoke = 0.0f;
			const float velocity[3] = { Random() * 2.0f, Random() * 2.0f, 9.0f };
			const float above[3] = { place[0], place[1], place[2] + tall };
			AddParticle(above, velocity, 1.1f, 0.006f, 0.035f, 0.10f);
		}
		++i;
	}
}

void VrSmoke::Update(VR &vr, Game &game, const void *localPlayer)
{
	const Clock::time_point now = Clock::now();
	const float seconds = std::min(std::chrono::duration<float>(now - m_LastUpdate).count(), 0.1f);
	m_LastUpdate = now;
	m_Time = std::fmod(m_Time + seconds, 1000.0f);
	vr.m_Sights.ClearPuffs();
	if (!m_IsEnabled || !vr.m_Grab.IsManaged() || !vr.m_Poses[vr::k_unTrackedDeviceIndex_Hmd].bPoseIsValid)
		return;
	if (!m_HasStarted)
	{
		m_HasStarted = true;
		m_Ear.exists = true;
	}

	const HandMatrix head = GetHead(vr);
	float lips[3], out[3];
	Transform(head, Lips, lips);
	Transform(head, LipsDirection, out, false);
	Normalize(out);

	bool isDrawing = false;
	for (int i = 0; i < 2; ++i)
	{
		Cigarette &hand = m_Hands[i];
		if (!hand.exists)
			continue;
		if (vr.m_IsControllerTracked[i] && !vr.m_Grab.GetHand(i).isTriggerPressed)
		{
			Release(vr, i);
			continue;
		}
		// The filter comes to the lips by itself when it's close
		float pinch[3], direction[3], place[3];
		GetPinch(vr, i, pinch, direction);
		const float distance = Distance(pinch, lips) / vr.m_VRScale;
		m_ToMouth[i] = distance;
		float turn = std::clamp((SnapReach - distance) / (SnapReach - MouthReach * 0.75f), 0.0f, 1.0f);
		turn = turn * turn * (3.0f - 2.0f * turn);
		for (int row = 0; row < 3; ++row)
		{
			direction[row] += (out[row] - direction[row]) * turn;
			place[row] = pinch[row] - direction[row] * 0.018f * vr.m_VRScale * (1.0f - turn);
			place[row] += (lips[row] - place[row]) * turn;
		}
		Place(vr, hand, place, direction);
		const bool isAtMouth = turn > 0.95f && hand.isLit;
		isDrawing = isDrawing || isAtMouth;
		Burn(vr, hand, seconds, isAtMouth && m_Mouthful < 2.2f);
		Show(vr, hand, isAtMouth && m_Mouthful < 2.2f);
	}

	if (m_Mouth.exists)
	{
		// Now and then a drag, without a hand
		if (m_Mouth.isLit && now > m_NextDraw)
		{
			m_DrawUntil = now + std::chrono::milliseconds(1500);
			m_NextDraw = now + std::chrono::milliseconds(6500 + rand() % 3000);
		}
		const bool isDrag = m_Mouth.isLit && now < m_DrawUntil;
		isDrawing = isDrawing || isDrag;
		Place(vr, m_Mouth, lips, out);
		Burn(vr, m_Mouth, seconds, isDrag);
		Show(vr, m_Mouth, isDrag);
		if (m_Mouth.length <= 0.0f)
		{
			// Only the filter is left
			Fallen fallen;
			fallen.cigarette = m_Mouth;
			memcpy(fallen.position, lips, sizeof(lips));
			for (int row = 0; row < 3; ++row)
				fallen.velocity[row] = out[row] * 60.0f;
			fallen.yaw = Random() * 3.14159f;
			fallen.until = now + FallenTime;
			m_Fallen.push_back(fallen);
			m_Mouth = Cigarette();
		}
	}
	LightAtBarrel(vr, now);
	BurnSkin(vr, game, seconds, now);
	StubOut(vr, game, localPlayer, seconds, now);
	if (m_Ear.exists)
	{
		float place[3], direction[3];
		Transform(head, EarPlace, place);
		Transform(head, EarDirection, direction, false);
		Place(vr, m_Ear, place, direction);
		Show(vr, m_Ear, false);
	}

	UpdatePacks(vr, game, localPlayer, now);
	UpdateFallen(vr, game, localPlayer, seconds, now);
	UpdateBreath(vr, game, isDrawing && m_Mouthful < 2.2f, seconds, now);
	UpdateTrails(vr, seconds);
	UpdateParticles(vr, seconds);
}
