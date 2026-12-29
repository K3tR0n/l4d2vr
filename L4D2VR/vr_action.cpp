#include "vr_action.h"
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
	// In game units, 43 are a meter
	constexpr float HandRadius = 4.0f;
	constexpr float StockLength = 0.24f;  // meters behind the grip
	constexpr float NeckHeight = 56.0f;
	constexpr float NeckReach = 15.0f;    // to the side
	constexpr float PartReach = 13.0f;
	constexpr float LyingHeight = 36.0f;  // of the neck
	constexpr float ReachDown = 24.0f;    // the real floor can be higher than the game's, e.g. on a chair
	constexpr float BodyReach = 15.0f;
	constexpr float BodyLost = 75.0f;
	constexpr float BodySpeed = 420.0f;
	constexpr float GloveReach = 32.0f;
	constexpr float ZombieLost = 110.0f;
	constexpr float MateReach = 32.0f;
	constexpr float MateLost = 60.0f;
	constexpr float PatientReach = 18.0f;
	constexpr float PullHeight = 6.0f;

	constexpr auto SearchInterval = std::chrono::milliseconds(100);
	constexpr auto HoldInterval = std::chrono::milliseconds(33);
	constexpr auto PullTime = std::chrono::milliseconds(3000);
	constexpr auto LongPullTime = std::chrono::milliseconds(6000); // without lifting the hand
	constexpr auto MaxChokeTime = std::chrono::seconds(20);
	constexpr auto SnapTime = std::chrono::milliseconds(120);
	constexpr auto SafeTime = std::chrono::milliseconds(500);

	// studiohdr_t and mstudiobone_t
	constexpr int StudioId = 0x54534449;
	constexpr int ChecksumOffset = 8;
	constexpr int NumBonesOffset = 156;
	constexpr int BonesOffset = 160;
	constexpr int BoneSize = 216;
	constexpr int MaxBones = 128;

	// The same order as in l4d2vr.nut
	const char *const PartNames[] =
	{
		"ValveBiped.Bip01_Neck1", "ValveBiped.Bip01_Head1", "ValveBiped.Bip01_Spine1", "ValveBiped.Bip01_Pelvis",
		"ValveBiped.Bip01_L_UpperArm", "ValveBiped.Bip01_R_UpperArm", "ValveBiped.Bip01_L_Hand", "ValveBiped.Bip01_R_Hand",
		"ValveBiped.Bip01_L_Thigh", "ValveBiped.Bip01_R_Thigh", "ValveBiped.Bip01_L_Foot", "ValveBiped.Bip01_R_Foot"
	};

	enum Joint { Pelvis, Spine, Neck, Head, LeftArm, LeftElbow, LeftHand, RightArm, RightElbow, RightHand, LeftHip, LeftKnee, LeftFoot, RightHip, RightKnee, RightFoot, Chest };
	const char *const JointNames[] =
	{
		"ValveBiped.Bip01_Pelvis", "ValveBiped.Bip01_Spine1", "ValveBiped.Bip01_Neck1", "ValveBiped.Bip01_Head1",
		"ValveBiped.Bip01_L_UpperArm", "ValveBiped.Bip01_L_Forearm", "ValveBiped.Bip01_L_Hand",
		"ValveBiped.Bip01_R_UpperArm", "ValveBiped.Bip01_R_Forearm", "ValveBiped.Bip01_R_Hand",
		"ValveBiped.Bip01_L_Thigh", "ValveBiped.Bip01_L_Calf", "ValveBiped.Bip01_L_Foot",
		"ValveBiped.Bip01_R_Thigh", "ValveBiped.Bip01_R_Calf", "ValveBiped.Bip01_R_Foot", "ValveBiped.Bip01_Spine2"
	};
	// What can be held of a body
	struct Limb
	{
		int from, to;
		float radius;
		float first, last; // where a hand fits
	};
	constexpr Limb Limbs[] =
	{
		{ LeftElbow, LeftHand, 1.7f, 0.15f, 1.0f }, { RightElbow, RightHand, 1.7f, 0.15f, 1.0f },
		{ LeftArm, LeftElbow, 2.2f, 0.2f, 0.9f }, { RightArm, RightElbow, 2.2f, 0.2f, 0.9f },
		{ LeftKnee, LeftFoot, 2.3f, 0.15f, 1.0f }, { RightKnee, RightFoot, 2.3f, 0.15f, 1.0f },
		{ LeftHip, LeftKnee, 3.3f, 0.25f, 0.95f }, { RightHip, RightKnee, 3.3f, 0.25f, 0.95f },
		{ Neck, Head, 2.7f, 0.0f, 1.6f },
		{ Pelvis, Spine, 5.0f, 0.0f, 1.0f }, { Spine, Neck, 5.2f, 0.0f, 0.85f }
	};
	constexpr int NumLimbs = static_cast<int>(sizeof(Limbs) / sizeof(Limbs[0]));
	constexpr int HeadLimb = 8;
	constexpr float ThickLimb = 4.0f; // only the clothes are held
	constexpr float FistRadius = 1.4f; // what fits into a closed hand

	constexpr float ShakeSpeed = 1.1f; // meters per second
	constexpr auto ShakeWindow = std::chrono::milliseconds(1200);
	constexpr size_t MinShakes = 4;
	constexpr auto StruggleInterval = std::chrono::milliseconds(120);

	constexpr float PipeBombEars = 430.0f;
	constexpr float GrenadeEars = 300.0f;
	constexpr auto EarStepTime = std::chrono::milliseconds(1550); // the presets fade after 1.6 seconds

	// Client offsets
	constexpr uintptr_t HealthOffset = 0xEC;
	constexpr uintptr_t TeamOffset = 0xE4;
	constexpr uintptr_t OriginOffset = 0x124;
	constexpr uintptr_t LifeStateOffset = 0x147;
	constexpr uintptr_t IsIncapacitatedOffset = 0x1EA9;
	constexpr int TeamSurvivors = 2;
	constexpr int TeamInfected = 3;

	int ReadInt(const char *data, int offset)
	{
		int value;
		memcpy(&value, data + offset, sizeof(value));
		return value;
	}

	// Something below the hand is closer than it looks
	float HandDistance(const float hand[3], const float point[3])
	{
		const float below = hand[2] - point[2];
		const float height = below > 0.0f ? std::max(below - ReachDown, 0.0f) : -below;
		return std::sqrt((hand[0] - point[0]) * (hand[0] - point[0]) + (hand[1] - point[1]) * (hand[1] - point[1]) + height * height);
	}

	// The game's ragdolls. Only what the game itself calls is used here. Common infected have the
	// second kind, which PhysX moves.
	class Ragdoll
	{
	public:
		explicit Ragdoll(const void *entity)
		{
			// C_BaseAnimating::m_pRagdoll
			constexpr uintptr_t ragdollOffset = 0x63C;
			static const void *const secondTable = Hooks::FindClientTable(".?AVCRagdoll2@@", 0);
			static const void *const firstTable = Hooks::FindClientTable(".?AVCRagdoll@@", 0);
			const char *data = entity ? *reinterpret_cast<const char *const *>(static_cast<const char *>(entity) + ragdollOffset) : nullptr;
			const void *table = data ? *reinterpret_cast<const void *const *>(data) : nullptr;
			if (!table || (table != secondTable && table != firstTable))
				return;
			m_Data = data;
			m_IsSecond = table == secondTable;
		}
		int GetCount() const
		{
			const int count = m_Data ? ReadInt(m_Data, m_IsSecond ? 8 : 4) : 0;
			return count > 0 && count <= 24 ? count : 0;
		}
		bool GetPosition(int element, float position[3]) const
		{
			void *part = GetPart(element);
			if (!part)
				return false;
			// PhysX::CActor or IPhysicsObject::GetPositionMatrix
			typedef void(__thiscall *tGetMatrix)(void *thisptr, HandMatrix *matrix);
			HandMatrix matrix = {};
			(*reinterpret_cast<tGetMatrix **>(part))[m_IsSecond ? 20 : 49](part, &matrix);
			for (int row = 0; row < 3; ++row)
				position[row] = matrix.m[row][3];
			return true;
		}
		void SetVelocity(int element, const float velocity[3]) const
		{
			void *part = GetPart(element);
			if (!part)
				return;
			const Vector wanted(velocity[0], velocity[1], velocity[2]);
			if (m_IsSecond)
			{
				typedef void(__thiscall *tSetVelocity)(void *thisptr, const Vector *velocity);
				typedef void(__thiscall *tWakeUp)(void *thisptr);
				(*reinterpret_cast<tWakeUp **>(part))[30](part);
				(*reinterpret_cast<tSetVelocity **>(part))[9](part, &wanted);
			}
			else
			{
				typedef void(__thiscall *tSetVelocity)(void *thisptr, const Vector *velocity, const Vector *angular);
				(*reinterpret_cast<tSetVelocity **>(part))[50](part, &wanted, nullptr);
			}
		}

	private:
		void *GetPart(int element) const
		{
			return *reinterpret_cast<void *const *>(m_Data + (m_IsSecond ? 0x24 : 0x1C) + element * 0x54);
		}

		const char *m_Data = nullptr;
		bool m_IsSecond = false;
	};

	float GetRadius(VrAction::Kind kind)
	{
		switch (kind)
		{
		case VrAction::Kind::Tank: return 24.0f;
		case VrAction::Kind::Charger: return 17.0f;
		case VrAction::Kind::Special: return 13.0f;
		case VrAction::Kind::Witch: return 14.0f;
		default: return 10.0f;
		}
	}

	bool IsZombie(VrAction::Kind kind)
	{
		return kind == VrAction::Kind::Common || kind == VrAction::Kind::Special || kind == VrAction::Kind::Charger
			|| kind == VrAction::Kind::Tank || kind == VrAction::Kind::Witch;
	}

	// False for everything that hands have nothing to do with
	bool GetKind(const char *name, int team, VrAction::Kind &kind)
	{
		if (strcmp(name, "Infected") == 0)
			kind = VrAction::Kind::Common;
		else if (strcmp(name, "Witch") == 0)
			kind = VrAction::Kind::Witch;
		else if (strcmp(name, "Tank") == 0)
			kind = VrAction::Kind::Tank;
		else if (strcmp(name, "Charger") == 0)
			kind = VrAction::Kind::Charger;
		else if (strcmp(name, "Hunter") == 0 || strcmp(name, "Smoker") == 0 || strcmp(name, "Boomer") == 0
			|| strcmp(name, "Spitter") == 0 || strcmp(name, "Jockey") == 0)
			kind = VrAction::Kind::Special;
		else if (strcmp(name, "CTerrorPlayer") == 0 || strcmp(name, "SurvivorBot") == 0)
		{
			if (team != TeamSurvivors && team != TeamInfected)
				return false;
			kind = team == TeamSurvivors ? VrAction::Kind::Teammate : VrAction::Kind::Special;
		}
		else if (strstr(name, "PipeBombProjectile"))
			kind = VrAction::Kind::PipeBomb;
		else if (strstr(name, "GrenadeLauncher_Projectile"))
			kind = VrAction::Kind::Grenade;
		else
			return false;
		return true;
	}

	float FlatDistance(const float a[3], const float b[3])
	{
		return std::hypot(a[0] - b[0], a[1] - b[1]);
	}

	void ToWorld(VR &vr, const float in[3], float out[3])
	{
		const HandMatrix &m = vr.m_TrackingToWorld;
		for (int row = 0; row < 3; ++row)
			out[row] = m.m[row][0] * in[0] + m.m[row][1] * in[1] + m.m[row][2] * in[2] + m.m[row][3];
	}

	void ToWorldDirection(VR &vr, const float in[3], float out[3])
	{
		const HandMatrix &m = vr.m_TrackingToWorld;
		for (int row = 0; row < 3; ++row)
			out[row] = m.m[row][0] * in[0] + m.m[row][1] * in[1] + m.m[row][2] * in[2];
	}
}

void VrAction::Reset(Game *game)
{
	if (m_EarStep >= 0 && game)
		game->ClientCmd_Unrestricted("dsp_player 0");
	m_EarStep = -1;
	m_Hands[0] = m_Hands[1] = HandState();
	m_Targets.clear();
	m_Exploded.clear();
	m_Skeletons.clear();
	m_Bodies.clear();
	m_LastHeld[0] = m_LastHeld[1] = 0;
	for (int i = 0; i < 2; ++i)
	{
		m_HeldNow[i] = 0;
		m_Arms[i].isHeld = false;
		m_Arms[i].entity = nullptr;
	}
	for (Torn &torn : m_Torn)
		torn.entity = nullptr;
	m_Bursts.clear();
	m_BombTarget = 0;
	m_NextSearch = Clock::time_point();
}

void VrAction::UpdateTargets(Game &game, int localPlayer)
{
	const Clock::time_point now = Clock::now();
	const auto read = [&](Target &target, const char *entity)
	{
		memcpy(target.origin, entity + OriginOffset, sizeof(target.origin));
		if (target.kind == Kind::Teammate)
		{
			target.isDown = *reinterpret_cast<const bool *>(entity + IsIncapacitatedOffset);
			target.health = *reinterpret_cast<const int *>(entity + HealthOffset);
		}
	};

	if (now < m_NextSearch)
	{
		for (size_t i = 0; i < m_Targets.size();)
		{
			const char *entity = static_cast<const char *>(game.m_ClientEntityList->GetClientEntity(m_Targets[i].index));
			if (entity && *(entity + LifeStateOffset) == 0)
			{
				read(m_Targets[i++], entity);
				continue;
			}
			if (!entity && (m_Targets[i].kind == Kind::PipeBomb || m_Targets[i].kind == Kind::Grenade))
				m_Exploded.push_back(m_Targets[i]);
			m_Targets.erase(m_Targets.begin() + i);
		}
		return;
	}

	m_NextSearch = now + SearchInterval;
	std::vector<Target> before;
	before.swap(m_Targets);
	const int last = std::min(game.m_ClientEntityList->GetHighestEntityIndex(), 2047);
	for (int i = 1; i <= last; ++i)
	{
		if (i == localPlayer)
			continue;
		const char *name = Hooks::GetNetworkClass(i);
		const char *entity = name ? static_cast<const char *>(game.m_ClientEntityList->GetClientEntity(i)) : nullptr;
		Target target;
		target.index = i;
		if (!entity || !GetKind(name, *reinterpret_cast<const int *>(entity + TeamOffset), target.kind) || *(entity + LifeStateOffset) != 0)
			continue;
		read(target, entity);
		m_Targets.push_back(target);
	}
	// These are only gone when they went off
	for (const Target &old : before)
	{
		if (old.kind != Kind::PipeBomb && old.kind != Kind::Grenade)
			continue;
		const Target *still = FindTarget(old.index);
		if (!still || still->kind != old.kind)
			m_Exploded.push_back(old);
	}
}

const VrAction::Target *VrAction::FindTarget(int index) const
{
	for (const Target &target : m_Targets)
	{
		if (target.index == index)
			return &target;
	}
	return nullptr;
}

const VrAction::Target *VrAction::FindPatient(const float position[3]) const
{
	if (!m_CanHelp)
		return nullptr;
	for (const Target &target : m_Targets)
	{
		const float height = position[2] - target.origin[2];
		if (target.kind == Kind::Teammate && !target.isDown && target.health < 99
			&& height > 18.0f && height < 74.0f && FlatDistance(position, target.origin) < PatientReach)
			return &target;
	}
	return nullptr;
}

bool VrAction::Strike(VR &vr, Game &game, int handIndex, float speed)
{
	const VrGrab::HandState &hand = vr.m_Grab.GetHand(handIndex);
	const int owner = hand.isSupporting ? 1 - handIndex : handIndex;
	const VrGrab::HandState &holder = vr.m_Grab.GetHand(owner);
	const bool isGun = (holder.isGun && !holder.isChainsaw) || holder.hasSecondPistol;
	const bool isLong = isGun && holder.item == Holster::Primary;

	// The hand, and the gun from its stock to the muzzle
	constexpr int numPoints = 7;
	float points[numPoints][3];
	int count = 1;
	ToWorld(vr, hand.palm, points[0]);
	if (isGun)
	{
		float grip[3], muzzle[3], direction[3];
		ToWorld(vr, holder.palm, grip);
		const HandMatrix held = vr.GetHeldTransform(owner);
		float length = 0.0f;
		for (int row = 0; row < 3; ++row)
		{
			direction[row] = -held.m[row][1] - held.m[row][2];
			length += direction[row] * direction[row];
		}
		length = std::max(std::sqrt(length), 1e-6f);
		const float reach = (isLong ? 0.45f : 0.16f) * vr.m_VRScale / length;
		if (!vr.m_Grab.GetMuzzle(vr, owner, muzzle))
		{
			for (int row = 0; row < 3; ++row)
				muzzle[row] = grip[row] + direction[row] * reach;
		}
		const float behind = (isLong ? StockLength : 0.03f) * vr.m_VRScale / length;
		for (int i = 0; i < numPoints - 1; ++i)
		{
			const float along = static_cast<float>(i) / (numPoints - 2);
			for (int row = 0; row < 3; ++row)
			{
				const float butt = grip[row] - direction[row] * behind;
				points[count][row] = butt + (muzzle[row] - butt) * along;
			}
			++count;
		}
	}
	const bool isArm = HasArm(handIndex);
	for (int i = 1; i < numPoints && isArm; ++i)
	{
		const float along = static_cast<float>(i) / (numPoints - 1);
		for (int row = 0; row < 3; ++row)
			points[i][row] = points[0][row] + (m_Arms[handIndex].end[row] - points[0][row]) * along;
		count = i + 1;
	}

	const Target *best = nullptr;
	const float *place = nullptr;
	float bestDistance = 0.0f;
	for (const Target &target : m_Targets)
	{
		if (!IsZombie(target.kind) || (m_Hands[handIndex].hold != Hold::None && m_Hands[handIndex].target == target.index))
			continue;
		for (int i = 0; i < count; ++i)
		{
			const float height = points[i][2] - target.origin[2];
			const float distance = FlatDistance(points[i], target.origin) - GetRadius(target.kind) - HandRadius;
			if (height < 4.0f || height > (target.kind == Kind::Tank ? 88.0f : 76.0f) || distance > 0.0f)
				continue;
			if (!best || distance < bestDistance)
			{
				best = &target;
				place = points[i];
				bestDistance = distance;
			}
		}
	}
	if (!best)
	{
		// The face of a friend, with an empty hand
		Skin skin;
		const Clock::time_point now = Clock::now();
		if (!m_CanSlap || holder.GetSlot() != Holster::None || hand.isSupporting || now < m_NextSlap || !FindSkin(game, points[0], 4.5f, skin) || skin.kind != Kind::Teammate || !skin.isHead)
			return false;
		m_NextSlap = now + std::chrono::milliseconds(450);
		char call[80];
		snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.Slap,%d)", skin.index);
		vr.m_Grab.CallScript(game, call);
		Hooks::PlayGunSound("player/survivor/hit/int/punch_boxing_facehit1.wav", 0.8f);
		vr.m_Grab.Vibrate(handIndex, 0.07f, 0.9f);
		Game::logMsg("[Action] slapped %d at %.1f m/s", skin.index, speed);
		return true;
	}

	const int power = isLong || isArm ? 3 : isGun ? 2 : 1;
	char call[128];
	snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.Hit,%d,%d,%.1f,%.1f,%.1f)", best->index, power, place[0], place[1], place[2]);
	vr.m_Grab.CallScript(game, call);

	static const char *const bodySounds[] =
	{
		"player/survivor/hit/rifle_swing_hit_infected7.wav", "player/survivor/hit/rifle_swing_hit_infected8.wav",
		"player/survivor/hit/rifle_swing_hit_infected9.wav", "player/survivor/hit/rifle_swing_hit_infected10.wav",
		"player/survivor/hit/rifle_swing_hit_infected11.wav", "player/survivor/hit/rifle_swing_hit_infected12.wav"
	};
	Hooks::PlayGunSound(bodySounds[rand() % 6], isGun ? 0.85f : 0.5f);
	if (isArm)
		Hooks::PlayGunSound(rand() % 2 ? "physics/flesh/flesh_squishy_impact_hard1.wav" : "physics/flesh/flesh_squishy_impact_hard2.wav", 0.9f);
	vr.m_Grab.Vibrate(handIndex, isGun ? 0.09f : 0.06f, isGun ? 1.0f : 0.8f);
	vr.m_Life.OnStrike(handIndex, isGun);
	if (isGun && holder.item == Holster::Primary && vr.m_Grab.GetHand(1 - owner).isSupporting)
		vr.m_Grab.Vibrate(1 - handIndex, 0.07f, 0.7f);
	Game::logMsg("[Action] %s hit %d (%d) at %.1f m/s", isLong ? "long gun" : isGun ? "gun" : "fist", best->index, static_cast<int>(best->kind), speed);
	return true;
}

bool VrAction::Grab(VR &vr, Game &game, int handIndex)
{
	float palm[3];
	ToWorld(vr, vr.m_Grab.GetHand(handIndex).palm, palm);
	const Target *best = nullptr;
	float bestDistance = 1000.0f;
	Hold hold = Hold::None;
	int part = 0;
	for (const Target &target : m_Targets)
	{
		const float height = palm[2] - target.origin[2];
		const float distance = FlatDistance(palm, target.origin);
		if (distance >= bestDistance)
			continue;
		if (target.kind == Kind::Teammate && target.isDown && m_CanHelp)
		{
			// Hanging from a ledge the arms are far above the feet
			if (distance > MateReach || height < -14.0f || height > 92.0f)
				continue;
			hold = Hold::Teammate;
		}
		else if (target.kind == Kind::Common && m_CanChoke)
		{
			if (m_Hands[1 - handIndex].target == target.index)
				continue;
			if (distance > 80.0f)
				continue;
			float parts[NumParts][3];
			bool hasPart[NumParts];
			if (GetParts(vr.m_Game->m_ClientEntityList->GetClientEntity(target.index), parts, hasPart) && hasPart[0])
			{
				// Only the throat, but whatever is closest if it lies on the ground
				const bool isLying = parts[0][2] - target.origin[2] < LyingHeight;
				int nearest = -1;
				float reach = PartReach;
				for (int i = 0; i < (isLying ? NumParts : 1); ++i)
				{
					const float *point = parts[i];
					const float offset = isLying ? HandDistance(palm, point)
						: std::sqrt((palm[0] - point[0]) * (palm[0] - point[0]) + (palm[1] - point[1]) * (palm[1] - point[1]) + (palm[2] - point[2]) * (palm[2] - point[2]));
					if (hasPart[i] && offset < reach)
					{
						nearest = i;
						reach = offset;
					}
				}
				if (nearest < 0)
					continue;
				part = nearest;
			}
			else
			{
				if (distance > NeckReach || std::fabs(height - NeckHeight) > 14.0f)
					continue;
				part = 0;
			}
			hold = Hold::Zombie;
		}
		else
		{
			continue;
		}
		best = &target;
		bestDistance = distance;
	}
	if (!best)
		return false;

	HandState &hand = m_Hands[handIndex];
	hand.hold = hold;
	hand.target = best->index;
	hand.part = part;
	hand.isDone = false;
	hand.since = Clock::now();
	hand.nextCall = hand.nextTick = hand.since;
	memcpy(hand.start, palm, sizeof(hand.start));
	vr.m_Grab.Vibrate(handIndex, 0.08f, 0.9f);
	if (hold == Hold::Zombie)
		m_LastHeld[handIndex] = best->index;
	Game::logMsg("[Action] holds %s of %d", hold == Hold::Zombie ? PartNames[part] : "the hand", best->index);
	return true;
}

bool VrAction::IsHeld(int entity) const
{
	for (int i = 0; i < 2; ++i)
	{
		if (m_LastHeld[i] == entity && entity != 0 && (m_Hands[i].hold == Hold::Zombie || Clock::now() < m_HeldUntil[i]))
			return true;
	}
	return false;
}

int VrAction::GetHeldZombie() const
{
	for (const HandState &hand : m_Hands)
	{
		if (hand.hold == Hold::Zombie && hand.isUpright)
			return hand.target;
	}
	return 0;
}

void VrAction::Deafen()
{
	if (!m_IsRingingEnabled || m_EarStep >= 0)
		return;
	m_EarStep = 0;
	m_EarSteps = 2;
	m_NextEarStep = Clock::now();
}

const VrAction::Skeleton &VrAction::GetSkeleton(const char *header)
{
	const auto key = std::make_pair(header, ReadInt(header, ChecksumOffset));
	const auto known = m_Skeletons.find(key);
	if (known != m_Skeletons.end())
		return known->second;
	Skeleton &skeleton = m_Skeletons[key];
	skeleton.numBones = ReadInt(header, NumBonesOffset);
	const int bones = ReadInt(header, BonesOffset);
	static_assert(sizeof(JointNames) / sizeof(JointNames[0]) == NumJoints, "one name for every joint");
	std::fill_n(skeleton.parts, NumParts, -1);
	std::fill_n(skeleton.joints, NumJoints, -1);
	for (int bone = 0; bone < skeleton.numBones && bone < MaxBones; ++bone)
	{
		const char *entry = header + bones + bone * BoneSize;
		const char *name = entry + ReadInt(entry, 0);
		for (int i = 0; i < NumParts; ++i)
		{
			if (strcmp(name, PartNames[i]) == 0)
				skeleton.parts[i] = bone;
		}
		for (int i = 0; i < NumJoints; ++i)
		{
			if (strcmp(name, JointNames[i]) == 0)
				skeleton.joints[i] = bone;
		}
	}
	return skeleton;
}

// Where the hand has the middle of what it holds, in the world. A neck is in front of the palm.
void VrAction::GetHoldPoint(VR &vr, int handIndex, float point[3]) const
{
	ToWorld(vr, vr.m_Grab.GetHand(handIndex).palm, point);
	const HandState &hand = m_Hands[handIndex];
	if (hand.hold != Hold::Zombie || hand.part != 0)
		return;
	const float away[2] = { point[0] - vr.m_HmdPosAbs.x, point[1] - vr.m_HmdPosAbs.y };
	const float length = std::hypot(away[0], away[1]);
	if (length < 1.0f)
		return;
	point[0] += away[0] / length * 2.2f;
	point[1] += away[1] / length * 2.2f;
}

const HandMatrix *VrAction::GetBones(const void *entity, int &numBones, const Skeleton *&skeleton)
{
	// C_BaseAnimating
	constexpr uintptr_t bonesOffset = 0x8F8; // m_CachedBoneData, a CUtlVector
	constexpr uintptr_t numBonesOffset = 0x904;
	constexpr uintptr_t studioOffset = 0x934; // m_pStudioHdr
	if (!entity)
		return nullptr;
	const char *data = static_cast<const char *>(entity);
	const HandMatrix *bones = *reinterpret_cast<const HandMatrix *const *>(data + bonesOffset);
	numBones = ReadInt(data, numBonesOffset);
	const char *const *studio = *reinterpret_cast<const char *const *const *>(data + studioOffset);
	const char *header = studio ? *studio : nullptr;
	if (!bones || numBones <= 0 || numBones > MaxBones || !header || ReadInt(header, 0) != StudioId)
		return nullptr;
	skeleton = &GetSkeleton(header);
	return bones;
}

bool VrAction::GetLimb(const void *entity, int limb, float from[3], float to[3])
{
	int numBones;
	const Skeleton *skeleton;
	const HandMatrix *bones = limb >= 0 ? GetBones(entity, numBones, skeleton) : nullptr;
	if (!bones)
		return false;
	const int first = skeleton->joints[Limbs[limb].from], last = skeleton->joints[Limbs[limb].to];
	if (first < 0 || last < 0 || first >= numBones || last >= numBones)
		return false;
	for (int row = 0; row < 3; ++row)
	{
		from[row] = bones[first].m[row][3];
		to[row] = bones[last].m[row][3];
	}
	const float length = std::sqrt((to[0] - from[0]) * (to[0] - from[0]) + (to[1] - from[1]) * (to[1] - from[1]) + (to[2] - from[2]) * (to[2] - from[2]));
	return length > 1.0f && length < 40.0f;
}

bool VrAction::FindSkin(Game &game, const float point[3], float reach, Skin &skin)
{
	float nearest = reach;
	bool isFound = false;
	for (const Target &target : m_Targets)
	{
		if (target.kind == Kind::PipeBomb || target.kind == Kind::Grenade || FlatDistance(point, target.origin) > 70.0f || std::fabs(point[2] - target.origin[2]) > 110.0f)
			continue;
		const void *entity = game.m_ClientEntityList->GetClientEntity(target.index);
		int numBones;
		const Skeleton *skeleton;
		const HandMatrix *bones = GetBones(entity, numBones, skeleton);
		bool hasLimb = false;
		for (int limb = 0; bones && limb < NumLimbs; ++limb)
		{
			float from[3], to[3];
			if (!GetLimb(entity, limb, from, to))
				continue;
			hasLimb = true;
			float axis[3], length = 0.0f, along = 0.0f, distance = 0.0f;
			for (int row = 0; row < 3; ++row)
			{
				axis[row] = to[row] - from[row];
				length += axis[row] * axis[row];
				along += (point[row] - from[row]) * axis[row];
			}
			along = std::clamp(along / length, 0.0f, std::max(Limbs[limb].last, 1.0f));
			for (int row = 0; row < 3; ++row)
			{
				const float offset = point[row] - from[row] - axis[row] * along;
				distance += offset * offset;
			}
			// The heads of a tank or a charger are wider, but so is everything else
			const float wide = target.kind == Kind::Tank ? 2.2f : target.kind == Kind::Charger ? 1.5f : 1.0f;
			distance = std::sqrt(distance) - Limbs[limb].radius * wide;
			if (distance >= nearest)
				continue;
			nearest = distance;
			isFound = true;
			skin.index = target.index;
			skin.kind = target.kind;
			skin.isHead = limb == HeadLimb;
			skin.bone = skeleton->joints[Limbs[limb].from];
			const HandMatrix &bone = bones[skin.bone];
			for (int column = 0; column < 3; ++column)
			{
				skin.local[column] = 0.0f;
				for (int row = 0; row < 3; ++row)
					skin.local[column] += bone.m[row][column] * (point[row] - bone.m[row][3]);
			}
		}
		// Bones with other names
		const float height = point[2] - target.origin[2];
		const float distance = FlatDistance(point, target.origin) - GetRadius(target.kind);
		if (!hasLimb && height > 4.0f && height < 74.0f && distance < nearest)
		{
			nearest = distance;
			isFound = true;
			skin.index = target.index;
			skin.kind = target.kind;
			skin.bone = -1;
			skin.isHead = height > 56.0f;
			for (int row = 0; row < 3; ++row)
				skin.local[row] = point[row] - target.origin[row];
		}
	}
	return isFound;
}

void VrAction::SetNormal(Game &game, Skin &skin, const float normal[3])
{
	int numBones;
	const Skeleton *skeleton;
	const HandMatrix *bones = skin.bone >= 0 ? GetBones(game.m_ClientEntityList->GetClientEntity(skin.index), numBones, skeleton) : nullptr;
	for (int column = 0; column < 3; ++column)
	{
		skin.normal[column] = bones && skin.bone < numBones ? 0.0f : normal[column];
		for (int row = 0; row < 3 && bones && skin.bone < numBones; ++row)
			skin.normal[column] += bones[skin.bone].m[row][column] * normal[row];
	}
}

bool VrAction::GetSkin(Game &game, const Skin &skin, float point[3], float normal[3])
{
	const Target *target = FindTarget(skin.index);
	const void *entity = target && target->kind == skin.kind ? game.m_ClientEntityList->GetClientEntity(skin.index) : nullptr;
	if (!entity)
		return false;
	if (skin.bone < 0)
	{
		for (int row = 0; row < 3; ++row)
			point[row] = target->origin[row] + skin.local[row];
		if (normal)
			memcpy(normal, skin.normal, sizeof(skin.normal));
		return true;
	}
	int numBones;
	const Skeleton *skeleton;
	const HandMatrix *bones = GetBones(entity, numBones, skeleton);
	if (!bones || skin.bone >= numBones)
		return false;
	const HandMatrix &bone = bones[skin.bone];
	for (int row = 0; row < 3; ++row)
		point[row] = bone.m[row][0] * skin.local[0] + bone.m[row][1] * skin.local[1] + bone.m[row][2] * skin.local[2] + bone.m[row][3];
	for (int row = 0; row < 3 && normal; ++row)
		normal[row] = bone.m[row][0] * skin.normal[0] + bone.m[row][1] * skin.normal[1] + bone.m[row][2] * skin.normal[2];
	return true;
}

bool VrAction::GetParts(const void *entity, float parts[NumParts][3], bool hasPart[NumParts])
{
	int numBones;
	const Skeleton *known;
	const HandMatrix *bones = GetBones(entity, numBones, known);
	if (!bones)
		return false;
	const Skeleton &skeleton = *known;
	const float *origin = reinterpret_cast<const float *>(static_cast<const char *>(entity) + OriginOffset);
	for (int i = 0; i < NumParts; ++i)
	{
		hasPart[i] = skeleton.parts[i] >= 0 && skeleton.parts[i] < numBones;
		for (int row = 0; row < 3 && hasPart[i]; ++row)
		{
			parts[i][row] = bones[skeleton.parts[i]].m[row][3];
			// Not set up yet
			hasPart[i] = std::fabs(parts[i][row] - origin[row]) < 200.0f;
		}
	}
	return true;
}

const Vector *VrAction::GetZombieOrigin(const void *entity) const
{
	for (const HandState &hand : m_Hands)
	{
		if (hand.entity == entity && entity)
			return &hand.origin;
	}
	return nullptr;
}

const QAngle *VrAction::GetZombieAngles(const void *entity) const
{
	for (const HandState &hand : m_Hands)
	{
		if (hand.entity == entity && entity)
			return &hand.angles;
	}
	return nullptr;
}

// Moves the zombie so that the held part is in the hand. The bones are the ones of the last frame.
void VrAction::PoseZombie(VR &vr, Game &game, int handIndex, float seconds, Clock::time_point now)
{
	HandState &hand = m_Hands[handIndex];
	const void *entity = hand.hold == Hold::Zombie && FindTarget(hand.target) ? game.m_ClientEntityList->GetClientEntity(hand.target) : nullptr;
	float parts[NumParts][3];
	bool hasPart[NumParts];
	if (!entity || !GetParts(entity, parts, hasPart) || !hasPart[hand.part])
	{
		hand.entity = nullptr;
		return;
	}
	const float *part = parts[hand.part];
	if (hand.entity != entity)
	{
		hand.origin = Hooks::GetRenderOrigin(entity);
		hand.angles = Hooks::GetRenderAngles(entity);
		hand.isUpright = parts[0][2] - hand.origin.z > LyingHeight;
		hand.hasPart = false;
	}
	// Bones that weren't set up again since then say nothing new
	if (!hand.hasPart || memcmp(part, hand.lastPart, sizeof(hand.lastPart)) != 0)
	{
		hand.offset[0] = part[0] - hand.origin.x;
		hand.offset[1] = part[1] - hand.origin.y;
		hand.offset[2] = part[2] - hand.origin.z;
		memcpy(hand.lastPart, part, sizeof(hand.lastPart));
		hand.hasPart = true;
	}

	float point[3];
	GetHoldPoint(vr, handIndex, point);
	const float amount = now - hand.since > SnapTime ? 1.0f : 1.0f - std::exp(-seconds / 0.030f);
	hand.origin.x += (point[0] - hand.offset[0] - hand.origin.x) * amount;
	hand.origin.y += (point[1] - hand.offset[1] - hand.origin.y) * amount;
	hand.origin.z += (point[2] - hand.offset[2] - hand.origin.z) * amount;
	if (hand.isUpright)
	{
		// Face to face, without turning around at once
		const float wanted = std::atan2(vr.m_HmdPosAbs.y - point[1], vr.m_HmdPosAbs.x - point[0]) * 57.29578f;
		const float turn = std::remainder(wanted - hand.angles.y, 360.0f);
		hand.angles = QAngle(0.0f, hand.angles.y + turn * (1.0f - std::exp(-seconds / 0.10f)), 0.0f);
	}
	hand.entity = entity;
}

void VrAction::CollectBodies()
{
	const Clock::time_point now = Clock::now();
	const unsigned int last = m_NumSeen.load();
	if (last - m_NumCollected > MaxSeen)
		m_NumCollected = last - MaxSeen;
	const void *previous = nullptr;
	for (; m_NumCollected != last; ++m_NumCollected)
	{
		const void *entity = m_Seen[m_NumCollected % MaxSeen];
		if (!entity || entity == previous)
			continue;
		previous = entity;
		typedef const int *(__thiscall *tGetRefEHandle)(const void *thisptr);
		const int *handle = (*reinterpret_cast<tGetRefEHandle *const *>(entity))[2](entity);
		if (!handle)
			continue;
		const auto known = std::find_if(m_Bodies.begin(), m_Bodies.end(), [handle](const Body &body) { return body.handle == *handle; });
		if (known != m_Bodies.end())
			known->when = now;
		else
			m_Bodies.push_back({ *handle, now });
	}
}

bool VrAction::GrabBody(VR &vr, int handIndex)
{
	if (!m_CanChoke)
		return false;
	const Clock::time_point now = Clock::now();
	float palm[3];
	ToWorld(vr, vr.m_Grab.GetHand(handIndex).palm, palm);
	float reach = BodyReach;
	HandState found;
	for (const Body &body : m_Bodies)
	{
		if (now - body.when > std::chrono::milliseconds(300))
			continue;
		const void *entity = vr.m_Game->m_ClientEntityList->GetClientUnknownFromHandle(body.handle);
		const Ragdoll ragdoll(entity);
		bool hasLimbs = false;
		for (int limb = 0; limb < NumLimbs && ragdoll.GetCount() > 0; ++limb)
		{
			float from[3], to[3];
			if (!GetLimb(entity, limb, from, to))
				continue;
			hasLimbs = true;
			// The closest place on it
			float along = 0.0f, length = 0.0f;
			for (int row = 0; row < 3; ++row)
			{
				along += (palm[row] - from[row]) * (to[row] - from[row]);
				length += (to[row] - from[row]) * (to[row] - from[row]);
			}
			along = std::clamp(along / length, Limbs[limb].first, Limbs[limb].last);
			const float point[3] = { from[0] + (to[0] - from[0]) * along, from[1] + (to[1] - from[1]) * along, from[2] + (to[2] - from[2]) * along };
			const float distance = std::max(HandDistance(palm, point) - Limbs[limb].radius, 0.0f);
			if (distance > reach)
				continue;
			// The part of the ragdoll that has this bone
			int nearest = -1;
			float best = 1000.0f;
			for (int i = 0; i < ragdoll.GetCount(); ++i)
			{
				float place[3];
				if (!ragdoll.GetPosition(i, place))
					continue;
				const float offset = (place[0] - from[0]) * (place[0] - from[0]) + (place[1] - from[1]) * (place[1] - from[1]) + (place[2] - from[2]) * (place[2] - from[2]);
				if (offset < best)
				{
					best = offset;
					nearest = i;
				}
			}
			if (nearest < 0)
				continue;
			reach = distance;
			found.body = body.handle;
			found.part = nearest;
			found.limb = limb;
			found.along = along;
			std::fill_n(found.axis, 3, 0.0f);
		}
		for (int i = 0; i < ragdoll.GetCount() && !hasLimbs; ++i)
		{
			float place[3];
			if (!ragdoll.GetPosition(i, place) || HandDistance(palm, place) > reach)
				continue;
			reach = HandDistance(palm, place);
			found.body = body.handle;
			found.part = i;
			found.limb = -1;
		}
	}
	if (found.body == -1)
	{
		static int numLogs = 0;
		if (numLogs++ < 40)
			Game::logMsg("[Action] no body near the hand, %d known", static_cast<int>(m_Bodies.size()));
		return false;
	}
	found.hold = Hold::Body;
	found.since = found.nextTick = now;
	m_Hands[handIndex] = found;
	vr.m_Grab.Vibrate(handIndex, 0.06f, 0.7f);
	Game::logMsg("[Action] holds a body at %d, limb %d at %.2f", found.part, found.limb, found.along);
	return true;
}

// A limb goes through the fist, out at the thumb
void VrAction::UpdateAxis(HandState &hand, const HandMatrix &held, const float from[3], const float to[3])
{
	float thumb[3], axis[3], length = 0.0f, same = 0.0f, turned = 0.0f, size = 0.0f;
	const bool isNew = hand.axis[0] == 0.0f && hand.axis[1] == 0.0f && hand.axis[2] == 0.0f;
	for (int row = 0; row < 3; ++row)
	{
		thumb[row] = held.m[row][1] - held.m[row][2];
		axis[row] = to[row] - from[row];
		length += axis[row] * axis[row];
		size += thumb[row] * thumb[row];
		same += axis[row] * (isNew ? thumb[row] : hand.axis[row]);
		turned += axis[row] * thumb[row];
	}
	length = std::sqrt(length) * (same < 0.0f ? -1.0f : 1.0f);
	// The hand can also turn around too far
	if (!isNew && turned / (length * std::sqrt(size)) < -0.35f)
	{
		length = -length;
		std::fill_n(hand.axis, 3, 0.0f);
	}
	const bool isJump = hand.axis[0] == 0.0f && hand.axis[1] == 0.0f && hand.axis[2] == 0.0f;
	for (int row = 0; row < 3; ++row)
		hand.axis[row] += (axis[row] / length - hand.axis[row]) * (isJump ? 1.0f : 0.35f);
}

// Pulls one part of it to the hand, the rest hangs on that
void VrAction::UpdateBody(VR &vr, Game &game, int handIndex, Clock::time_point now)
{
	HandState &hand = m_Hands[handIndex];
	const VrGrab::HandState &grab = vr.m_Grab.GetHand(handIndex);
	const void *entity = game.m_ClientEntityList->GetClientUnknownFromHandle(hand.body);
	const Ragdoll ragdoll(entity);
	float palm[3], place[3];
	ToWorld(vr, grab.palm, palm);
	if (hand.part >= ragdoll.GetCount() || !ragdoll.GetPosition(hand.part, place))
	{
		hand = HandState();
		return;
	}
	// What the fingers are around, not the joint that is next to it
	float from[3], to[3];
	if (GetLimb(entity, hand.limb, from, to))
	{
		const HandMatrix held = vr.GetHeldTransform(handIndex);
		const float side = (handIndex == VrHands::Hand_Left ? 1.0f : -1.0f) * std::max(Limbs[hand.limb].radius - FistRadius, 0.0f) / vr.m_VRScale;
		for (int row = 0; row < 3; ++row)
		{
			place[row] = from[row] + (to[row] - from[row]) * hand.along;
			palm[row] += held.m[row][0] * side;
		}
		UpdateAxis(hand, held, from, to);
	}
	const float offset[3] = { palm[0] - place[0], palm[1] - place[1], palm[2] - place[2] };
	const float distance = std::sqrt(offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2]);
	if (grab.released || distance > BodyLost)
	{
		Game::logMsg("[Action] let go of the body%s", grab.released ? "" : ", lost it");
		hand = HandState();
		return;
	}
	if (TearArm(vr, game, handIndex, entity, now))
		return;
	const float speed = std::min(distance * 18.0f, BodySpeed) / std::max(distance, 1e-3f);
	const float velocity[3] = { offset[0] * speed, offset[1] * speed, offset[2] * speed };
	ragdoll.SetVelocity(hand.part, velocity);
	if (distance > 6.0f && now >= hand.nextTick)
	{
		// It's heavy
		hand.nextTick = now + std::chrono::milliseconds(120);
		vr.m_Grab.Vibrate(handIndex, 0.03f, std::min(distance / 40.0f, 0.6f));
	}
}

// One strong pull, or both hands on the same body
bool VrAction::TearArm(VR &vr, Game &game, int handIndex, const void *entity, Clock::time_point now)
{
	HandState &hand = m_Hands[handIndex];
	constexpr int numArmLimbs = 4; // the first ones of Limbs, left and right by turns
	if (!m_CanTear || hand.limb < 0 || hand.limb >= numArmLimbs || now - hand.since < std::chrono::milliseconds(300) || m_Arms[handIndex].isHeld)
		return false;
	const bool isLeft = hand.limb % 2 == 0;
	const HandState &other = m_Hands[1 - handIndex];
	const bool isPinned = other.hold == Hold::Body && other.body == hand.body && other.limb != hand.limb;
	const float *v = vr.m_Grab.GetHand(handIndex).velocity;
	const float speed = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	if (speed < (isPinned ? 1.2f : 2.1f))
		return false;

	int numBones;
	const Skeleton *skeleton;
	const HandMatrix *bones = GetBones(entity, numBones, skeleton);
	const int upper = bones ? skeleton->joints[isLeft ? LeftArm : RightArm] : -1, elbow = bones ? skeleton->joints[isLeft ? LeftElbow : RightElbow] : -1;
	if (upper < 0 || elbow < 0 || upper >= numBones || elbow >= numBones)
		return false;
	float shoulder[3], away[3], pull[3], length = 0.0f, along = 0.0f;
	ToWorld(vr, vr.m_Grab.GetHand(handIndex).palm, away);
	ToWorldDirection(vr, v, pull);
	for (int row = 0; row < 3; ++row)
	{
		shoulder[row] = bones[upper].m[row][3];
		away[row] -= shoulder[row];
		along += away[row] * pull[row];
		const float offset = bones[elbow].m[row][3] - shoulder[row];
		length += offset * offset;
	}
	// Away from the body
	if (along < 0.0f)
		return false;

	typedef const int *(__thiscall *tGetRefEHandle)(const void *thisptr);
	const int *handle = (*reinterpret_cast<tGetRefEHandle *const *>(entity))[2](entity);
	const char *const *studio = *reinterpret_cast<const char *const *const *>(static_cast<const char *>(entity) + 0x934);
	const char *header = studio ? *studio : nullptr;
	if (!handle || !header)
		return false;
	Torn &torn = m_Torn[m_NextTorn++ % MaxTorn];
	torn.entity = nullptr;
	torn.handle = *handle;
	torn.bone = upper;
	torn.length = std::sqrt(length);
	torn.neck = -1;
	torn.children.reset();
	const int first = ReadInt(header, BonesOffset);
	// Parents come before their children
	for (int bone = upper + 1; bone < numBones; ++bone)
	{
		const int parent = ReadInt(header, first + bone * BoneSize + 4);
		torn.children[bone] = parent == upper || (parent >= 0 && parent < 128 && torn.children[parent]);
	}
	torn.entity = entity;

	Arm &arm = m_Arms[handIndex];
	arm.isHeld = true;
	arm.isLeft = isLeft;
	arm.entity = nullptr;
	arm.index = 0;
	arm.since = now;
	char call[160];
	snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.TakeArm,%d,%d,%.1f,%.1f,%.1f)", handIndex, isLeft ? 1 : 0, shoulder[0], shoulder[1], shoulder[2]);
	vr.m_Grab.CallScript(game, call);
	Hooks::PlayGunSound("physics/flesh/flesh_squishy_impact_hard2.wav", 1.0f);
	Hooks::PlayGunSound("physics/body/body_medium_break3.wav", 0.9f);
	vr.m_Grab.Vibrate(handIndex, 0.22f, 1.0f);
	vr.m_Life.OnStrike(handIndex, false);
	vr.m_Life.OnStrike(handIndex, false);
	Game::logMsg("[Action] tore off the %s arm at %.1f m/s", isLeft ? "left" : "right", speed);
	hand = HandState();
	return true;
}

void VrAction::HideTorn(const void *entity, HandMatrix *bones, int maxBones) const
{
	constexpr float stump = 0.32f; // of the upper arm
	for (const Torn &torn : m_Torn)
	{
		if (!entity || torn.entity.load() != entity)
			continue;
		typedef const int *(__thiscall *tGetRefEHandle)(const void *thisptr);
		const int *handle = (*reinterpret_cast<tGetRefEHandle *const *>(entity))[2](entity);
		if (!handle || *handle != torn.handle)
			continue;
		constexpr uintptr_t bonesOffset = 0x8F8, numBonesOffset = 0x904;
		const char *data = static_cast<const char *>(entity);
		HandMatrix *own = *reinterpret_cast<HandMatrix *const *>(data + bonesOffset);
		const std::pair<HandMatrix *, int> sets[] = { { bones, maxBones }, { own, ReadInt(data, numBonesOffset) } };
		for (const auto &set : sets)
		{
			const int count = std::min(set.second, MaxBones);
			if (!set.first || torn.bone >= count)
				continue;
			HandMatrix &upper = set.first[torn.bone];
			if (torn.neck >= 0)
			{
				if (torn.neck >= count)
					continue;
				for (int bone = torn.bone; bone < count; ++bone)
				{
					if (bone != torn.bone && !torn.children[bone])
						continue;
					for (int row = 0; row < 3; ++row)
					{
						set.first[bone].m[row][0] = set.first[bone].m[row][1] = set.first[bone].m[row][2] = 0.0f;
						set.first[bone].m[row][3] = set.first[torn.neck].m[row][3];
					}
				}
				continue;
			}
			const float size = std::sqrt(upper.m[0][0] * upper.m[0][0] + upper.m[1][0] * upper.m[1][0] + upper.m[2][0] * upper.m[2][0]);
			if (size < 1e-3f)
				continue;
			float end[3];
			for (int row = 0; row < 3; ++row)
			{
				// Both can be the same, or were changed already
				upper.m[row][0] *= stump / size;
				end[row] = upper.m[row][3] + upper.m[row][0] * torn.length;
			}
			for (int bone = torn.bone + 1; bone < count; ++bone)
			{
				if (!torn.children[bone])
					continue;
				for (int row = 0; row < 3; ++row)
				{
					set.first[bone].m[row][0] = set.first[bone].m[row][1] = set.first[bone].m[row][2] = 0.0f;
					set.first[bone].m[row][3] = end[row];
				}
			}
		}
	}
}

const Vector *VrAction::GetArmOrigin(const void *entity) const
{
	for (const Arm &arm : m_Arms)
	{
		if (entity && arm.entity.load() == entity)
			return &arm.origin;
	}
	return nullptr;
}

const QAngle *VrAction::GetArmAngles(const void *entity) const
{
	for (const Arm &arm : m_Arms)
	{
		if (entity && arm.entity.load() == entity)
			return &arm.angles;
	}
	return nullptr;
}

// Held at the wrist like a club, the shoulder is at the other end
void VrAction::UpdateArm(VR &vr, Game &game, int handIndex, Clock::time_point now)
{
	Arm &arm = m_Arms[handIndex];
	if (!arm.isHeld)
		return;
	// In the model's own space
	constexpr float wrists[2][3] = { { -4.45f, -0.86f, 5.45f }, { 3.95f, -0.33f, 5.48f } };
	constexpr float shoulders[2][3] = { { 4.83f, -0.34f, 18.73f }, { -5.37f, 0.19f, 18.79f } };
	const float *wrist = wrists[arm.isLeft], *top = shoulders[arm.isLeft];

	const HandMatrix held = vr.GetHeldTransform(handIndex);
	float palm[3];
	ToWorld(vr, vr.m_Grab.GetHand(handIndex).palm, palm);
	float club[3], side[3], third[3], along[3], across[3], up[3];
	float sizeClub = 0.0f, sizeSide = 0.0f, sizeAlong = 0.0f;
	for (int row = 0; row < 3; ++row)
	{
		// The same way as HandleDirection in vr_grab.cpp
		club[row] = held.m[row][1] * 0.598f - held.m[row][2] * 0.801f;
		side[row] = held.m[row][0];
		along[row] = top[row] - wrist[row];
		sizeClub += club[row] * club[row];
		sizeSide += side[row] * side[row];
		sizeAlong += along[row] * along[row];
	}
	for (int row = 0; row < 3; ++row)
	{
		club[row] /= std::max(std::sqrt(sizeClub), 1e-6f);
		side[row] /= std::max(std::sqrt(sizeSide), 1e-6f);
		along[row] /= std::sqrt(sizeAlong);
	}
	// The model's y, at a right angle to the arm
	const float lean = along[1];
	float sizeAcross = 0.0f;
	for (int row = 0; row < 3; ++row)
	{
		across[row] = (row == 1 ? 1.0f : 0.0f) - along[row] * lean;
		sizeAcross += across[row] * across[row];
	}
	for (float &value : across)
		value /= std::sqrt(sizeAcross);
	for (int i = 0; i < 3; ++i)
	{
		third[i] = club[(i + 1) % 3] * side[(i + 2) % 3] - club[(i + 2) % 3] * side[(i + 1) % 3];
		up[i] = along[(i + 1) % 3] * across[(i + 2) % 3] - along[(i + 2) % 3] * across[(i + 1) % 3];
	}
	float turn[3][3];
	for (int row = 0; row < 3; ++row)
	{
		for (int column = 0; column < 3; ++column)
			turn[row][column] = club[row] * along[column] + side[row] * across[column] + third[row] * up[column];
	}
	float place[3];
	for (int row = 0; row < 3; ++row)
	{
		place[row] = palm[row];
		arm.end[row] = palm[row];
		for (int column = 0; column < 3; ++column)
		{
			place[row] -= turn[row][column] * wrist[column];
			arm.end[row] += turn[row][column] * (top[column] - wrist[column]);
		}
	}
	arm.origin = Vector(place[0], place[1], place[2]);
	QAngle::VectorAngles(Vector(turn[0][0], turn[1][0], turn[2][0]), Vector(turn[0][2], turn[1][2], turn[2][2]), arm.angles);

	// What the script has made for this hand
	if (arm.index && game.m_ClientEntityList->GetClientEntity(arm.index) != arm.entity.load())
	{
		arm.entity = nullptr;
		arm.isHeld = false;
		return;
	}
	const int last = arm.index ? 0 : std::min(game.m_ClientEntityList->GetHighestEntityIndex(), 2047);
	for (int i = 1; i <= last; ++i)
	{
		const char *name = Hooks::GetNetworkClass(i);
		if (!name || strcmp(name, "CDynamicProp") != 0 || m_Arms[1 - handIndex].index == i)
			continue;
		const void *entity = game.m_ClientEntityList->GetClientEntity(i);
		const char *const *studio = entity ? *reinterpret_cast<const char *const *const *>(static_cast<const char *>(entity) + 0x934) : nullptr;
		const char *header = studio ? *studio : nullptr;
		constexpr int nameOffset = 12;
		if (!header || ReadInt(header, 0) != StudioId || !strstr(header + nameOffset, arm.isLeft ? "limb_male_larm01" : "limb_male_rarm01"))
			continue;
		arm.index = i;
		arm.entity = entity;
		Game::logMsg("[Action] the arm is entity %d", i);
		break;
	}

	const VrGrab::HandState &grab = vr.m_Grab.GetHand(handIndex);
	const bool isMissing = !arm.index && now - arm.since > std::chrono::milliseconds(2500);
	if (!grab.released && !isMissing)
		return;
	if (isMissing)
		Game::logMsg("[Action] the arm never came");
	float fastest[3] = {}, thrown[3];
	for (const VrGrab::HandState::Movement &movement : grab.movements)
	{
		const float *v = movement.velocity;
		if (v[0] * v[0] + v[1] * v[1] + v[2] * v[2] > fastest[0] * fastest[0] + fastest[1] * fastest[1] + fastest[2] * fastest[2])
			memcpy(fastest, v, sizeof(fastest));
	}
	ToWorldDirection(vr, fastest, thrown);
	char call[220];
	snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.DropArm,%d,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f)", handIndex,
		place[0], place[1], place[2], arm.angles.x, arm.angles.y, arm.angles.z, thrown[0], thrown[1], thrown[2]);
	vr.m_Grab.CallScript(game, call);
	arm.isHeld = false;
	arm.entity = nullptr;
	arm.index = 0;
}

void VrAction::Smash(VR &vr, Game &game, int handIndex, const float head[3], float speed, bool isDeadly, Clock::time_point now)
{
	const HandState &hand = m_Hands[handIndex];
	m_NextSmash[handIndex] = now + std::chrono::milliseconds(320);
	++m_NumSmashes[handIndex];
	char call[120];
	snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.Smash,%d,%s,%.1f,%.1f,%.1f)", hand.target, isDeadly ? "true" : "false", head[0], head[1], head[2]);
	vr.m_Grab.CallScript(game, call);
	Hooks::PlayGunSound(isDeadly ? "physics/body/body_medium_break2.wav" : "physics/body/body_medium_impact_soft7.wav", 1.0f);
	Hooks::PlayGunSound(isDeadly ? "physics/flesh/flesh_squishy_impact_hard2.wav" : "physics/flesh/flesh_squishy_impact_hard4.wav", isDeadly ? 1.0f : 0.5f);
	vr.m_Grab.Vibrate(handIndex, isDeadly ? 0.18f : 0.08f, 1.0f);
	vr.m_Life.OnStrike(handIndex, false);
	Game::logMsg("[Action] smashed the head of %d at %.1f m/s%s", hand.target, speed, isDeadly ? ", it burst" : "");
	if (!isDeadly)
		return;
	vr.m_Life.OnStrike(handIndex, false);
	vr.m_Life.OnStrike(handIndex, false);
	Burst burst;
	memcpy(burst.place, head, sizeof(burst.place));
	burst.until = now + std::chrono::milliseconds(900);
	for (const Body &body : m_Bodies)
		burst.known.push_back(body.handle);
	m_Bursts.push_back(burst);
}

// The head of the zombie in the hand hits a wall, or the one in the other hand
void VrAction::UpdateSmash(VR &vr, Game &game, Clock::time_point now)
{
	constexpr float hitSpeed = 1.2f, burstSpeed = 2.2f; // meters per second
	constexpr int neck = 0, head = 1;
	float heads[2][3], necks[2][3], speeds[2][3];
	bool hasHead[2] = {};
	for (int i = 0; i < 2; ++i)
	{
		const HandState &hand = m_Hands[i];
		if (!m_CanSmash || hand.hold != Hold::Zombie)
		{
			m_NumSmashes[i] = 0;
			continue;
		}
		if (m_SmashTarget[i] != hand.target)
		{
			m_SmashTarget[i] = hand.target;
			m_NumSmashes[i] = 0;
			m_NextSmash[i] = now + std::chrono::milliseconds(250);
		}
		float parts[NumParts][3];
		bool hasPart[NumParts];
		if (!GetParts(game.m_ClientEntityList->GetClientEntity(hand.target), parts, hasPart) || !hasPart[neck] || !hasPart[head])
			continue;
		hasHead[i] = true;
		memcpy(heads[i], parts[head], sizeof(heads[i]));
		memcpy(necks[i], parts[neck], sizeof(necks[i]));
		ToWorldDirection(vr, vr.m_Grab.GetHand(i).velocity, speeds[i]);
	}

	const auto length = [](const float v[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); };
	if (hasHead[0] && hasHead[1] && now > m_NextSmash[0] && now > m_NextSmash[1])
	{
		const float offset[3] = { heads[0][0] - heads[1][0], heads[0][1] - heads[1][1], heads[0][2] - heads[1][2] };
		const float relative[3] = { speeds[0][0] - speeds[1][0], speeds[0][1] - speeds[1][1], speeds[0][2] - speeds[1][2] };
		const float distance = length(offset);
		// How quickly they come together
		const float speed = -(offset[0] * relative[0] + offset[1] * relative[1] + offset[2] * relative[2]) / std::max(distance, 1.0f) / vr.m_VRScale;
		if (distance < 13.0f && speed > hitSpeed)
		{
			const bool isDeadly = speed > burstSpeed * 1.2f || std::max(m_NumSmashes[0], m_NumSmashes[1]) >= 2;
			for (int i = 0; i < 2; ++i)
				Smash(vr, game, i, heads[i], speed, isDeadly, now);
			return;
		}
	}

	for (int i = 0; i < 2; ++i)
	{
		const float speed = hasHead[i] ? length(speeds[i]) / vr.m_VRScale : 0.0f;
		if (speed < hitSpeed || now < m_NextSmash[i])
			continue;
		float way[3];
		for (int row = 0; row < 3; ++row)
			way[row] = speeds[i][row] / (speed * vr.m_VRScale);
		const float reach = 7.0f + speed * vr.m_VRScale * 0.03f;
		const Vector start(necks[i][0], necks[i][1], necks[i][2] + 2.0f);
		// From the neck over the head, and straight on from the head
		const Vector middle(heads[i][0], heads[i][1], heads[i][2] + 2.0f);
		const Vector end(middle.x + way[0] * reach, middle.y + way[1] * reach, middle.z + way[2] * reach);
		CTraceFilterSkipNPCsAndPlayers filter(static_cast<IHandleEntity *>(static_cast<void *>(game.GetClientEntity(game.m_EngineClient->GetLocalPlayer()))), 0);
		constexpr unsigned int solidMask = 0x4600400B;
		CGameTrace trace;
		Ray_t ray;
		ray.Init(start, middle);
		game.m_EngineTrace->TraceRay(ray, solidMask, &filter, &trace);
		if (trace.fraction >= 1.0f && !trace.startsolid)
		{
			ray.Init(middle, end);
			game.m_EngineTrace->TraceRay(ray, solidMask, &filter, &trace);
		}
		if (trace.startsolid || trace.fraction >= 1.0f)
			continue;
		const float normal[3] = { trace.plane.normal.x, trace.plane.normal.y, trace.plane.normal.z };
		// Not only along it
		if (-(normal[0] * way[0] + normal[1] * way[1] + normal[2] * way[2]) < 0.35f)
			continue;
		const bool isDeadly = speed > burstSpeed || m_NumSmashes[i] >= 2;
		const float place[3] = { trace.endpos.x, trace.endpos.y, trace.endpos.z };
		if (isDeadly)
			vr.m_Fun.Splat(vr, place, normal);
		Smash(vr, game, i, heads[i], speed, isDeadly, now);
	}
}

// The body only appears a moment later, and still has its head
void VrAction::HideHeads(Clock::time_point now)
{
	for (size_t i = 0; i < m_Bursts.size();)
	{
		const Burst &burst = m_Bursts[i];
		bool isDone = now > burst.until;
		for (const Body &body : m_Bodies)
		{
			if (isDone)
				break;
			if (std::find(burst.known.begin(), burst.known.end(), body.handle) != burst.known.end())
				continue;
			bool isTorn = false;
			for (const Torn &torn : m_Torn)
				isTorn = isTorn || (torn.entity.load() && torn.handle == body.handle && torn.neck >= 0);
			const void *entity = isTorn ? nullptr : g_Game->m_ClientEntityList->GetClientUnknownFromHandle(body.handle);
			int numBones;
			const Skeleton *skeleton;
			const HandMatrix *bones = GetBones(entity, numBones, skeleton);
			const int neck = bones ? skeleton->joints[Neck] : -1, head = bones ? skeleton->joints[Head] : -1;
			if (neck < 0 || head < 0 || neck >= numBones || head >= numBones)
				continue;
			const float offset[3] = { bones[neck].m[0][3] - burst.place[0], bones[neck].m[1][3] - burst.place[1], bones[neck].m[2][3] - burst.place[2] };
			if (offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2] > 45.0f * 45.0f)
				continue;
			const char *header = **reinterpret_cast<const char *const *const *>(static_cast<const char *>(entity) + 0x934);
			Torn &torn = m_Torn[m_NextTorn++ % MaxTorn];
			torn.entity = nullptr;
			torn.handle = body.handle;
			torn.bone = head;
			torn.neck = neck;
			torn.length = 0.0f;
			torn.children.reset();
			const int first = ReadInt(header, BonesOffset);
			for (int bone = head + 1; bone < std::min(numBones, 128); ++bone)
			{
				const int parent = ReadInt(header, first + bone * BoneSize + 4);
				torn.children[bone] = parent == head || (parent >= 0 && parent < 128 && torn.children[parent]);
			}
			torn.entity = entity;
			isDone = true;
			Game::logMsg("[Action] without its head");
		}
		if (isDone)
			m_Bursts.erase(m_Bursts.begin() + i);
		else
			++i;
	}
}

// A pipe bomb into the mouth of the zombie in the other hand
void VrAction::UpdateBomb(VR &vr, Game &game, Clock::time_point now)
{
	constexpr auto fuse = std::chrono::milliseconds(6500); // the same as in l4d2vr.nut
	if (m_BombTarget)
	{
		if (const Target *target = FindTarget(m_BombTarget))
			memcpy(m_BombPlace, target->origin, sizeof(m_BombPlace));
		if (now < m_BombEnd)
			return;
		m_BombTarget = 0;
		const float offset[3] = { m_BombPlace[0] - vr.m_HmdPosAbs.x, m_BombPlace[1] - vr.m_HmdPosAbs.y, m_BombPlace[2] + 50.0f - vr.m_HmdPosAbs.z };
		const float distance = std::sqrt(offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2]);
		if (distance < PipeBombEars)
			Deafen();
		for (int i = 0; i < 2; ++i)
			vr.m_Grab.Vibrate(i, 0.35f, std::clamp(1.2f - distance / 900.0f, 0.1f, 1.0f));
		return;
	}
	bool isAtMouth = false;
	for (int i = 0; i < 2 && m_CanStuff && !isAtMouth; ++i)
	{
		const VrGrab::HandState &grab = vr.m_Grab.GetHand(1 - i);
		if (m_Hands[i].hold != Hold::Zombie || !vr.m_IsControllerTracked[1 - i] || grab.item != Holster::Throwable || grab.weaponID != C_WeaponCSBase::PIPE_BOMB)
			continue;
		float parts[NumParts][3], palm[3];
		bool hasPart[NumParts];
		constexpr int head = 1;
		if (!GetParts(game.m_ClientEntityList->GetClientEntity(m_Hands[i].target), parts, hasPart) || !hasPart[head])
			continue;
		ToWorld(vr, grab.palm, palm);
		const float offset[3] = { palm[0] - parts[head][0], palm[1] - parts[head][1], palm[2] - parts[head][2] - 2.0f };
		if (offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2] > 12.0f * 12.0f)
			continue;
		isAtMouth = true;
		if (m_StuffSince == Clock::time_point())
			m_StuffSince = now;
		vr.m_Grab.Vibrate(1 - i, 0.02f, 0.3f);
		if (now - m_StuffSince < std::chrono::milliseconds(300))
			continue;
		m_StuffSince = Clock::time_point();
		m_BombTarget = m_Hands[i].target;
		m_BombEnd = now + fuse;
		char call[80];
		snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.Stuff,%d)", m_BombTarget.load());
		vr.m_Grab.CallScript(game, call);
		Hooks::PlayGunSound("physics/flesh/flesh_squishy_impact_hard3.wav", 0.7f);
		vr.m_Grab.Vibrate(1 - i, 0.12f, 1.0f);
		Game::logMsg("[Action] stuffed a bomb into %d", m_BombTarget.load());
		return;
	}
	if (!isAtMouth)
		m_StuffSince = Clock::time_point();
}

bool VrAction::GetGlove(VR &vr, int handIndex, const HandMatrix &held, HandMatrix &glove)
{
	HandState &hand = m_Hands[handIndex];
	if (hand.hold != Hold::Body)
		return false;
	const void *entity = vr.m_Game->m_ClientEntityList->GetClientUnknownFromHandle(hand.body);
	const bool isLeft = handIndex == VrHands::Hand_Left;
	const float scale = vr.m_VRScale;
	const float amount = std::min(std::chrono::duration<float>(Clock::now() - hand.since).count() / std::chrono::duration<float>(SnapTime).count(), 1.0f);

	float from[3], to[3], place[3];
	HandMatrix turn = { { { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f } } };
	float depth = 0.0f;
	if (GetLimb(entity, hand.limb, from, to))
	{
		const Limb &limb = Limbs[hand.limb];
		depth = std::max(limb.radius - FistRadius, 0.0f);
		float thumb[3], axis[3] = { hand.axis[0], hand.axis[1], hand.axis[2] };
		for (int row = 0; row < 3; ++row)
		{
			place[row] = from[row] + (to[row] - from[row]) * hand.along;
			thumb[row] = (held.m[row][1] - held.m[row][2]) * 0.70711f / scale;
		}
		if (axis[0] == 0.0f && axis[1] == 0.0f && axis[2] == 0.0f)
			memcpy(axis, thumb, sizeof(axis));
		const float size = std::max(std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]), 1e-3f);

		// The shortest turn there
		const float to3[3] = { axis[0] / size, axis[1] / size, axis[2] / size };
		float pivot[3] = { thumb[1] * to3[2] - thumb[2] * to3[1], thumb[2] * to3[0] - thumb[0] * to3[2], thumb[0] * to3[1] - thumb[1] * to3[0] };
		const float sine = std::sqrt(pivot[0] * pivot[0] + pivot[1] * pivot[1] + pivot[2] * pivot[2]);
		constexpr float maxTurn = 1.4f;
		const float angle = std::min(std::atan2(sine, thumb[0] * to3[0] + thumb[1] * to3[1] + thumb[2] * to3[2]), maxTurn) * amount * (limb.radius > ThickLimb ? 0.3f : 1.0f);
		if (sine > 1e-4f)
		{
			const float c = std::cos(angle), s = std::sin(angle);
			for (float &value : pivot)
				value /= sine;
			for (int row = 0; row < 3; ++row)
			{
				for (int column = 0; column < 3; ++column)
					turn.m[row][column] = pivot[row] * pivot[column] * (1.0f - c) + (row == column ? c : 0.0f);
			}
			turn.m[0][1] -= pivot[2] * s;
			turn.m[0][2] += pivot[1] * s;
			turn.m[1][0] += pivot[2] * s;
			turn.m[1][2] -= pivot[0] * s;
			turn.m[2][0] -= pivot[1] * s;
			turn.m[2][1] += pivot[0] * s;
		}
	}
	else
	{
		const Ragdoll ragdoll(entity);
		if (hand.part >= ragdoll.GetCount() || !ragdoll.GetPosition(hand.part, place))
			return false;
	}

	const float grip[3] = { isLeft ? -GloveGrip[0] : GloveGrip[0], GloveGrip[1], GloveGrip[2] };
	float palm[3];
	for (int row = 0; row < 3; ++row)
		palm[row] = held.m[row][0] * grip[0] + held.m[row][1] * grip[1] + held.m[row][2] * grip[2] + held.m[row][3];
	glove = HandMatrixMultiply(turn, held);
	// Arms aren't endless, a heavy body can stay far behind
	const float away = std::sqrt((place[0] - palm[0]) * (place[0] - palm[0]) + (place[1] - palm[1]) * (place[1] - palm[1]) + (place[2] - palm[2]) * (place[2] - palm[2]));
	for (int row = 0; row < 3 && away > GloveReach; ++row)
		place[row] = palm[row] + (place[row] - palm[row]) * GloveReach / away;
	for (int row = 0; row < 3; ++row)
	{
		// The palm is on the surface of something thick
		const float out = glove.m[row][0] / scale * (isLeft ? -depth : depth);
		const float target = palm[row] + (place[row] + out - palm[row]) * amount;
		glove.m[row][3] = target - glove.m[row][0] * grip[0] - glove.m[row][1] * grip[1] - glove.m[row][2] * grip[2];
	}
	return true;
}

void VrAction::UpdateHold(VR &vr, Game &game, int handIndex, Clock::time_point now)
{
	HandState &hand = m_Hands[handIndex];
	if (hand.hold == Hold::None)
		return;
	if (hand.hold == Hold::Body)
	{
		UpdateBody(vr, game, handIndex, now);
		return;
	}
	const VrGrab::HandState &grab = vr.m_Grab.GetHand(handIndex);
	const Target *target = FindTarget(hand.target);
	float palm[3];
	ToWorld(vr, grab.palm, palm);
	char call[160];

	if (hand.hold == Hold::Zombie)
	{
		const bool isTired = now - hand.since > MaxChokeTime;
		const bool isLost = !target || target->kind != Kind::Common || FlatDistance(palm, target->origin) > ZombieLost;
		if (!grab.released && !isTired && !isLost)
		{
			if (now >= hand.nextCall)
			{
				hand.nextCall = now + HoldInterval;
				float point[3];
				GetHoldPoint(vr, handIndex, point);
				snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.Choke,%d,%d,%d,%.1f,%.1f,%.1f)", handIndex, hand.target, hand.part, point[0], point[1], point[2]);
				game.ClientCmd_Unrestricted(call);
			}
			if (now >= hand.nextTick)
			{
				// It fights back
				hand.nextTick = now + std::chrono::milliseconds(110 + rand() % 160);
				vr.m_Grab.Vibrate(handIndex, 0.03f, 0.2f + 0.3f * rand() / RAND_MAX);
			}
			return;
		}
		// The hand slows down while it opens
		float fastest[3] = {}, thrown[3];
		for (const VrGrab::HandState::Movement &movement : grab.movements)
		{
			const float *v = movement.velocity;
			if (v[0] * v[0] + v[1] * v[1] + v[2] * v[2] > fastest[0] * fastest[0] + fastest[1] * fastest[1] + fastest[2] * fastest[2])
				memcpy(fastest, v, sizeof(fastest));
		}
		ToWorldDirection(vr, fastest, thrown);
		snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.LetGo,%d,%.1f,%.1f,%.1f)", handIndex, thrown[0], thrown[1], thrown[2]);
		game.ClientCmd_Unrestricted(call);
		Game::logMsg("[Action] let go of the zombie after %.1f s%s", std::chrono::duration<float>(now - hand.since).count(),
			isTired ? ", tired" : !target ? ", it's dead" : isLost ? ", it's too far away" : "");
		m_HeldUntil[handIndex] = now + SafeTime;
		hand.hold = Hold::None;
		hand.target = 0;
		// It died in the hand
		if (!target && !grab.released)
			hand.bodyUntil = now + std::chrono::milliseconds(600);
		return;
	}

	const bool isStillDown = target && target->kind == Kind::Teammate && target->isDown;
	if (grab.released || (!hand.isDone && (!isStillDown || FlatDistance(palm, target->origin) > MateLost)))
	{
		hand.hold = Hold::None;
		hand.target = 0;
		return;
	}
	if (hand.isDone)
		return;
	const auto held = now - hand.since;
	const float progress = std::min(std::chrono::duration<float>(held).count() / std::chrono::duration<float>(PullTime).count(), 1.0f);
	if (now >= hand.nextTick)
	{
		// Steady at the end: now pull
		hand.nextTick = now + std::chrono::milliseconds(progress < 1.0f ? 320 : 90);
		vr.m_Grab.Vibrate(handIndex, 0.04f, 0.2f + 0.6f * progress);
	}
	if (progress >= 1.0f && (palm[2] - hand.start[2] > PullHeight || held > LongPullTime))
	{
		hand.isDone = true;
		snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.PullUp,%d)", hand.target);
		vr.m_Grab.CallScript(game, call);
		vr.m_Grab.Vibrate(handIndex, 0.2f, 1.0f);
		Game::logMsg("[Action] pulled %d up", hand.target);
	}
}

// Counts how often the hand turns around quickly
void VrAction::UpdateShake(VR &vr, Game &game, int handIndex, Clock::time_point now)
{
	HandState &hand = m_Hands[handIndex];
	const float *v = vr.m_Grab.GetHand(handIndex).velocity;
	const float *head = vr.m_Poses[vr::k_unTrackedDeviceIndex_Hmd].vVelocity.v;
	const float relative[3] = { v[0] - head[0], v[1] - head[1], v[2] - head[2] };
	const float speed = std::sqrt(relative[0] * relative[0] + relative[1] * relative[1] + relative[2] * relative[2]);
	if (speed < ShakeSpeed)
		return;
	const float turned = relative[0] * hand.shake[0] + relative[1] * hand.shake[1] + relative[2] * hand.shake[2];
	if (turned < 0.0f)
	{
		hand.shakes.push_back(now);
		hand.shakes.erase(std::remove_if(hand.shakes.begin(), hand.shakes.end(),
			[now](Clock::time_point when) { return now - when > ShakeWindow; }), hand.shakes.end());
		if (hand.shakes.size() >= MinShakes && now > m_NextStruggle)
		{
			m_NextStruggle = now + StruggleInterval;
			vr.m_Grab.CallScript(game, "script ::L4D2VR.Run(::L4D2VR.Struggle)");
		}
	}
	for (int i = 0; i < 3; ++i)
		hand.shake[i] = relative[i];
}

void VrAction::UpdateEars(VR &vr, Game &game, Clock::time_point now)
{
	for (const Target &bomb : m_Exploded)
	{
		const float reach = bomb.kind == Kind::PipeBomb ? PipeBombEars : GrenadeEars;
		const float offset[3] = { bomb.origin[0] - vr.m_HmdPosAbs.x, bomb.origin[1] - vr.m_HmdPosAbs.y, bomb.origin[2] - vr.m_HmdPosAbs.z };
		const float distance = std::sqrt(offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2]);
		Game::logMsg("[Action] explosion %.1f m away", distance / vr.m_VRScale);
		if (!m_IsRingingEnabled || distance > reach)
			continue;
		m_EarStep = 0;
		m_EarSteps = distance < reach * 0.45f ? 4 : 2;
		m_NextEarStep = now;
	}
	m_Exploded.clear();
	if (m_EarStep < 0 || now < m_NextEarStep)
		return;
	if (m_EarStep >= m_EarSteps)
	{
		m_EarStep = -1;
		game.ClientCmd_Unrestricted("dsp_player 0");
		return;
	}
	// Of scripts/dsp_presets.txt. The first ones ring, the others only sound dull. A preset only
	// starts again if it isn't the current one.
	static int variant = 0;
	variant = (variant + 1) % 3;
	char command[24];
	snprintf(command, sizeof(command), "dsp_player %d", (m_EarStep * 2 < m_EarSteps ? 35 : 32) + variant);
	game.ClientCmd_Unrestricted(command);
	++m_EarStep;
	m_NextEarStep = now + EarStepTime;
}

void VrAction::Update(VR &vr, Game &game)
{
	const Clock::time_point now = Clock::now();
	const float seconds = std::min(std::chrono::duration<float>(now - m_LastUpdate).count(), 0.1f);
	m_LastUpdate = now;
	UpdateEars(vr, game, now);
	m_Bodies.erase(std::remove_if(m_Bodies.begin(), m_Bodies.end(),
		[now](const Body &body) { return now - body.when > std::chrono::seconds(1); }), m_Bodies.end());
	for (int i = 0; i < 2; ++i)
	{
		if (!vr.m_Grab.IsManaged())
		{
			m_Hands[i] = HandState();
			m_HeldNow[i] = 0;
			m_Arms[i].isHeld = false;
			m_Arms[i].entity = nullptr;
			m_Arms[i].index = 0;
			continue;
		}
		UpdateHold(vr, game, i, now);
		UpdateArm(vr, game, i, now);
		m_HeldNow[i] = m_Hands[i].hold == Hold::Zombie ? m_Hands[i].target : 0;
		PoseZombie(vr, game, i, seconds, now);
		HandState &hand = m_Hands[i];
		if (hand.hold == Hold::None && now < hand.bodyUntil && (!vr.m_Grab.GetHand(i).pressed || GrabBody(vr, i)))
			m_Hands[i].bodyUntil = Clock::time_point();
		if (m_CanStruggle && vr.m_IsControllerTracked[i])
			UpdateShake(vr, game, i, now);
	}
	UpdateSmash(vr, game, now);
	HideHeads(now);
	UpdateBomb(vr, game, now);
}
