#pragma once
// Small things that make the world feel real: blood on the hands, breath in the cold, a limp, a
// zombie as a shield, blades that get stuck, things that can be thrown, fuel that is poured out,
// signs for the bots, a chainsaw with a cord, and shots in small rooms.
#include "vr_hands_mesh.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <vector>

class VR;
class Game;

class VrLife
{
	typedef std::chrono::steady_clock Clock;

public:
	void Reset();
	// After the hands, what they hold, and the cigarettes were updated.
	void Update(VR &vr, Game &game, const void *localPlayer, int weaponID, int health, float floor);

	// A gun in this hand has fired.
	void OnShot(VR &vr, int hand);
	// A fist or a gun has touched somebody.
	void OnStrike(int hand, bool isGun)
	{
		AddBlood(hand, isGun ? 0.22f : 0.34f);
		SplashFace(isGun ? 0.35f : 0.28f);
	}
	// Fire hurts the player. Called by the server.
	void OnBurnt() { ++m_Burns; }

	// 0 to 1, and how dry it is.
	float GetBlood(int hand) const { return m_Hands[hand].blood; }
	void UseBlood(int hand, float amount) { m_Hands[hand].blood = std::max(m_Hands[hand].blood - amount, 0.0f); }
	float GetDryness(int hand) const { return m_Hands[hand].dryness; }

	// Something hits the player. True if the zombie in his hand is in the way. Called by the server.
	bool IsShielded(VR &vr, Game &game, int attacker);

	// Holds or looks for a thing of the map.
	bool IsReaching(int hand) const { return m_Hands[hand].isReaching; }
	// How much of the wanted speed is left, for the movement of the hurt player.
	float GetStride() const { return m_Stride; }

	bool IsSawRunning(int itemId) const { return !m_HasCord || (itemId != 0 && itemId == m_RunningSaw); }

	// Whether fuel lies on the ground around here.
	bool IsNearFuel(const float position[3]) const;
	// Whether a hand is at a pile of ammunition.
	bool IsAtPile(const float position[3]) const;

	bool m_CanJam = true;
	bool m_HasBlood = true;
	bool m_HasBreath = true;
	bool m_IsBreathForced = false; // on every map
	bool m_HasLimp = true;
	bool m_HasShield = true;
	bool m_CanStick = true;
	bool m_CanThrow = true;
	bool m_CanPour = true;
	bool m_HasSigns = true;
	bool m_HasCord = true;
	bool m_HasRooms = true;
	bool m_HasFaceBlood = true;
	bool m_CanBurn = true;
	bool m_CanWipeBile = true;
	bool m_CanCutTongue = true;

private:
	struct HandState
	{
		float blood = 0.0f;
		float dryness = 0.0f;
		Clock::time_point bloodSince;

		// Blades
		Clock::time_point nextCut;
		bool isStuck = false;
		float stuck[3] = {}; // of the palm, in the world
		Clock::time_point stuckUntil;

		// Things of the map
		bool isReaching = false;
		bool wasPressed = false;
		Clock::time_point nextMove;

		// The cord
		bool isPulling = false;
		bool wasTrigger = false;
		float cord[3] = {}; // from the saw to where it was taken, in tracking space
		bool isPulled = false;

		// Signs
		int sign = 0;
		Clock::time_point signSince;
		Clock::time_point nextSign;
		std::vector<Clock::time_point> waves;
		float waved = 0.0f;

		bool hasPeeked = false;

		// A smoker's tongue
		bool isAtTongue = false;
		float tongue[3] = {}; // where it was taken, in tracking space
		Clock::time_point nextTongue;

		// Patting out a fire
		Clock::time_point nextPat;
	};
	struct Mist
	{
		float position[3];
		float velocity[3];
		float age, life;
		float seed;
	};
	struct Puddle
	{
		float position[3];
		float yaw;
		Clock::time_point since;
	};

	void AddBlood(int hand, float amount);
	void SplashFace(float chance);
	void UpdateFace(VR &vr, float seconds);
	void UpdateBile(const void *localPlayer);
	void UpdateFire(VR &vr, Game &game, int health, float seconds, Clock::time_point now);
	void UpdateTongue(VR &vr, Game &game, int hand, Clock::time_point now);
	void ShowMagazine(VR &vr, int hand);
	void UpdateBlood(VR &vr, Clock::time_point now, float seconds);
	void UpdateBreath(VR &vr, Clock::time_point now, float seconds);
	void UpdateLimp(VR &vr, Game &game, const void *localPlayer, int health, float floor, Clock::time_point now);
	void UpdateShield(VR &vr, Game &game);
	void UpdateBlade(VR &vr, int hand, Clock::time_point now);
	void UpdateThing(VR &vr, Game &game, int hand, Clock::time_point now);
	void UpdateFuel(VR &vr, Game &game, const void *localPlayer, int weaponID, Clock::time_point now);
	void UpdateCord(VR &vr, int hand, Clock::time_point now);
	void UpdateSigns(VR &vr, Game &game, int hand, Clock::time_point now);
	void UpdateRoom(VR &vr, Game &game, const void *localPlayer, Clock::time_point now);
	void UpdatePiles(Game &game, Clock::time_point now);
	void UpdatePeek(VR &vr, int hand);
	bool IsFree(VR &vr, int hand) const;
	// The right hand carries a gas can
	bool m_HasCan = false;

	HandState m_Hands[2];
	std::vector<Mist> m_Mist;
	Clock::time_point m_LastUpdate;
	Clock::time_point m_BreathSince;
	bool m_IsCold = false;

	float m_Stride = 1.0f;
	float m_LastDrop[3] = {};
	bool m_LeftFoot = false;

	std::atomic<int> m_ShieldHits{ 0 };

	struct Splash
	{
		float x, y, size;
		float alpha;
		float dryness;
		float seed;
		bool isBile = false;
	};
	std::vector<Splash> m_Face;
	float m_VomitSeen = -1.0f; // when a boomer last hit, negative if nothing is known yet
	bool m_HasBile = false;
	Clock::time_point m_NextSquish;

	std::atomic<int> m_Burns{ 0 };
	float m_Heat = 0.0f; // how close the clothes are to catching fire
	float m_Fire = 0.0f; // 0 to 1
	Clock::time_point m_NextBurn;

	// Fuel on zombies
	struct Soaked
	{
		int index;
		float amount = 0.0f; // seconds under the stream
		Clock::time_point since;
	};
	void UpdateSoaked(VR &vr, Game &game, Clock::time_point now);
	// Whether somebody stands in the stream from here on
	bool Soak(VR &vr, const float spout[3], float seconds, Clock::time_point now, float splash[3]);
	std::vector<Soaked> m_Soaked;

	std::vector<Puddle> m_Puddles;
	bool m_WasPouring = false;
	int m_Poured = 0;
	Clock::time_point m_NextPour;
	Clock::time_point m_LastPour;
	Clock::time_point m_FireAt; // the puddles are gone then

	int m_RunningSaw = 0;

	bool m_IsRoomSmall = false;
	float m_Noise = 0.0f;
	Clock::time_point m_NextRoom;
	Clock::time_point m_NextRing;

	struct Pile
	{
		float position[3];
	};
	std::vector<Pile> m_Piles;
	Clock::time_point m_NextPiles;
};
