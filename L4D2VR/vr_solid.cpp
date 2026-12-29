#include "vr_solid.h"
#include "vr.h"
#include <Windows.h>
#include "sdk.h"
#include "game.h"
#include "trace.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
	constexpr float HandRadius = 1.6f; // game units
	constexpr float GunRadius = 0.9f;
	constexpr float MaxPush = 45.0f;
	constexpr float TouchDepth = 1.0f;
	constexpr float InwardShare = 0.7f;
	constexpr float MinInto = 0.30f;  // the wrist doesn't bend further, then the hand goes back
	constexpr float LeanTime = 0.045f; // seconds
	constexpr float ReturnShare = 0.35f; // of the way back, per frame
	// If the model isn't known yet
	constexpr float DefaultLength = 16.0f;
	constexpr float MeleeLength = 26.0f;

	constexpr unsigned int SolidMask = CONTENTS_SOLID | CONTENTS_WINDOW | CONTENTS_GRATE | CONTENTS_MOVEABLE;

	// Without people, and things that lie around
	class SolidFilter : public CTraceFilterSkipNPCsAndPlayers
	{
	public:
		explicit SolidFilter(IHandleEntity *player) : CTraceFilterSkipNPCsAndPlayers(player, 0) {}
		bool ShouldHitEntity(IHandleEntity *entity, int contentsMask) override
		{
			if (!CTraceFilterSkipNPCsAndPlayers::ShouldHitEntity(entity, contentsMask))
				return false;
			constexpr uintptr_t collisionGroupOffset = 0x380;
			const int group = entity ? *reinterpret_cast<const int *>(reinterpret_cast<const char *>(entity) + collisionGroupOffset) : 0;
			constexpr int debris = 1, interactiveDebris = 3, weapon = 11;
			return !(group >= debris && group <= interactiveDebris) && group != weapon;
		}
	};

	float Dot(const Vector &a, const Vector &b)
	{
		return a.x * b.x + a.y * b.y + a.z * b.z;
	}

	Vector Unit(const Vector &v)
	{
		return v * (1.0f / std::max(std::sqrt(Dot(v, v)), 1e-6f));
	}

	// Where a gun points whose muzzle leans against a surface: aside, as far as it's needed.
	// Straight against a wall it turns inwards, to the left of a right hand.
	Vector LeanAgainst(const Vector &barrel, const Vector &inwards, const Vector &surface, float room, float length)
	{
		const Vector flat = barrel - surface * Dot(barrel, surface);
		const Vector side = inwards - surface * Dot(inwards, surface);
		const float slant = std::sqrt(Dot(flat, flat));
		const Vector aside = Unit(flat + Unit(side) * (InwardShare * std::max(1.0f - slant, 0.0f)));
		const float into = std::clamp(room / length, MinInto, 0.999f);
		return Unit(aside * std::sqrt(1.0f - into * into) - surface * into);
	}

	// How far the end has to move so that nothing is in the way. False if the start is inside.
	bool Trace(Game &game, SolidFilter &filter, const Vector &start, const Vector &end, float radius, Vector &push, Vector *surface = nullptr, float *room = nullptr)
	{
		CGameTrace trace;
		Ray_t ray;
		ray.Init(start, end, Vector(-radius, -radius, -radius), Vector(radius, radius, radius));
		game.m_EngineTrace->TraceRay(ray, SolidMask, &filter, &trace);
		push = Vector(0, 0, 0);
		if (trace.startsolid || trace.allsolid)
			return false;
		if (trace.fraction >= 1.0f)
			return true;
		// Out of the surface, so that it can slide along
		const Vector normal = trace.plane.normal;
		const Vector inside = end - trace.endpos;
		const float depth = -(inside.x * normal.x + inside.y * normal.y + inside.z * normal.z);
		if (depth > 0.0f)
			push = normal * (depth + 0.05f);
		if (surface)
		{
			// The way from the surface to the start
			const Vector away = start - trace.endpos;
			*surface = normal;
			*room = away.x * normal.x + away.y * normal.y + away.z * normal.z;
		}
		return true;
	}
}

void VrSolid::Update(VR &vr, Game &game, void *localPlayer)
{
	const auto now = std::chrono::steady_clock::now();
	const float seconds = std::min(std::chrono::duration<float>(now - m_LastUpdate).count(), 0.1f);
	m_LastUpdate = now;
	for (int i = 0; i < 2; ++i)
	{
		constexpr float none[3] = {};
		vr.m_Feel.SetPush(i, none);
		vr.m_Feel.SetDeflection(i, none);
		if (!m_IsEnabled || !localPlayer || !vr.m_Grab.IsManaged() || !vr.m_IsControllerTracked[i])
		{
			memset(m_Push[i], 0, sizeof(m_Push[i]));
			memset(m_Turn[i], 0, sizeof(m_Turn[i]));
			continue;
		}

		const VrGrab::HandState &hand = vr.m_Grab.GetHand(i);
		const HandMatrix held = vr.GetHeldTransform(i);
		const float grip[3] = { i == VrHands::Hand_Left ? -GloveGrip[0] : GloveGrip[0], GloveGrip[1], GloveGrip[2] };
		const auto point = [&](const float local[3])
		{
			float out[3];
			for (int row = 0; row < 3; ++row)
				out[row] = held.m[row][0] * local[0] + held.m[row][1] * local[1] + held.m[row][2] * local[2] + held.m[row][3];
			return Vector(out[0], out[1], out[2]);
		};
		const Vector palm = point(grip);

		SolidFilter filter(static_cast<IHandleEntity *>(localPlayer));
		Vector push(0, 0, 0), more;
		// First the hand itself, seen from the head
		Vector from = vr.m_HmdPosAbs;
		for (int step = 0; step < 2; ++step)
		{
			if (!Trace(game, filter, from, palm + push, HandRadius, more))
				break;
			push += more;
		}

		// Then what sticks out of it. A supporting hand is on the gun already.
		bool isLeaning = false;
		const bool hasGun = hand.GetSlot() != Holster::None && (hand.isGun || hand.hasSecondPistol);
		if (hasGun || (hand.item != Holster::None && (hand.isMelee || hand.isChainsaw)))
		{
			constexpr float barrel[3] = { 0.0f, -0.70711f, -0.70711f };
			constexpr float handle[3] = { 0.0f, 0.598f, -0.801f };
			const float *direction = hand.isMelee ? handle : barrel;
			float along[3];
			float scale = 0.0f;
			for (int row = 0; row < 3; ++row)
			{
				along[row] = held.m[row][0] * direction[0] + held.m[row][1] * direction[1] + held.m[row][2] * direction[2];
				scale += along[row] * along[row];
			}
			scale = std::max(std::sqrt(scale), 1e-6f);
			float length = hand.isMelee ? MeleeLength : DefaultLength;
			float muzzle[3];
			if (hasGun && vr.m_Grab.GetMuzzle(vr, i, muzzle))
			{
				const float distance = ((muzzle[0] - palm.x) * along[0] + (muzzle[1] - palm.y) * along[1] + (muzzle[2] - palm.z) * along[2]) / scale;
				if (distance > 3.0f && distance < 60.0f)
					length = distance + 1.0f;
			}
			const Vector direction3(along[0] / scale, along[1] / scale, along[2] / scale);
			Vector surface(0, 0, 0);
			float room = 0.0f;
			float wantedTurn[3] = {};
			if (Trace(game, filter, palm + push, palm + push + direction3 * length, GunRadius, more, &surface, &room) && Dot(surface, surface) > 0.5f)
			{
				const float inwardsSign = i == VrHands::Hand_Left ? 1.0f : -1.0f;
				const Vector inwards = Unit(Vector(held.m[0][0], held.m[1][0], held.m[2][0]) * inwardsSign);
				const Vector leaning = LeanAgainst(direction3, inwards, surface, room, length);
				// The shortest turn to there
				const Vector axis(direction3.y * leaning.z - direction3.z * leaning.y, direction3.z * leaning.x - direction3.x * leaning.z, direction3.x * leaning.y - direction3.y * leaning.x);
				const float sine = std::sqrt(Dot(axis, axis));
				const float angle = std::atan2(sine, Dot(direction3, leaning));
				if (sine > 1e-4f)
				{
					wantedTurn[0] = axis.x / sine * angle;
					wantedTurn[1] = axis.y / sine * angle;
					wantedTurn[2] = axis.z / sine * angle;
				}
				isLeaning = true;
			}
			const float share = 1.0f - std::exp(-seconds / LeanTime);
			for (int row = 0; row < 3; ++row)
				m_Turn[i][row] += (wantedTurn[row] - m_Turn[i][row]) * share;
			vr.m_Feel.SetDeflection(i, m_Turn[i]);

			// Whatever is still inside, like in a corner, goes back
			const HandMatrix leaned = vr.GetHeldTransform(i);
			Vector pointing(0, 0, 0);
			float *out[3] = { &pointing.x, &pointing.y, &pointing.z };
			for (int row = 0; row < 3; ++row)
				*out[row] = leaned.m[row][0] * direction[0] + leaned.m[row][1] * direction[1] + leaned.m[row][2] * direction[2];
			const Vector tip = palm + Unit(pointing) * length;
			for (int step = 0; step < 3; ++step)
			{
				if (!Trace(game, filter, palm + push, tip + push, GunRadius, more) || (more.x == 0.0f && more.y == 0.0f && more.z == 0.0f))
					break;
				push += more;
			}
		}
		else
		{
			memset(m_Turn[i], 0, sizeof(m_Turn[i]));
		}

		float wanted[3] = { push.x, push.y, push.z };
		const float depth = std::sqrt(wanted[0] * wanted[0] + wanted[1] * wanted[1] + wanted[2] * wanted[2]);
		if (depth > MaxPush)
		{
			for (float &value : wanted)
				value *= MaxPush / depth;
		}
		// Pushed out at once, but it doesn't jump back
		const float before = std::sqrt(m_Push[i][0] * m_Push[i][0] + m_Push[i][1] * m_Push[i][1] + m_Push[i][2] * m_Push[i][2]);
		const float share = depth < before ? ReturnShare : 1.0f;
		for (int row = 0; row < 3; ++row)
			m_Push[i][row] += (wanted[row] - m_Push[i][row]) * share;
		vr.m_Feel.SetPush(i, m_Push[i]);

		const bool isTouching = isLeaning || depth > TouchDepth;
		if (isTouching && !m_IsTouching[i])
			vr.m_Grab.Vibrate(i, 0.03f, hasGun ? 0.6f : 0.3f);
		m_IsTouching[i] = isTouching;
	}
}
