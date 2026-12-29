#pragma once
// Climbing ladders by hand: a hand that grips one stays where it is, and the player moves
// instead. The game's own ladder movement does the rest, only its speed is replaced.
#include "vr_hands_mesh.h"

#include <chrono>
#include <vector>

class VR;
class Game;

class VrClimb
{
	typedef std::chrono::steady_clock Clock;

public:
	struct Ladder
	{
		float mins[3];
		float maxs[3];
		float normal[3]; // to the side that is climbed
	};

	void Reset();

	// After the hands were updated. localPlayer is a C_BasePlayer.
	void Update(VR &vr, Game &game, const void *localPlayer, const float origin[3]);

	// An empty hand starts to grab. Returns true if it holds a ladder now.
	bool Grab(VR &vr, int hand);
	// The same for the edge of a wall or a car. Comes after everything that can be picked up.
	bool GrabLedge(VR &vr, Game &game, int hand);
	// How the game has to move the player who hangs there. False if he doesn't.
	bool GetLedgeVelocity(float velocity[3]) const;
	bool IsHolding(int hand) const { return m_Hands[hand].isHolding; }
	bool IsHolding() const { return m_Hands[0].isHolding || m_Hands[1].isHolding; }
	// Where the hand has hold of it, in the world.
	const float *GetHold(int hand) const { return m_Hands[hand].hold; }

	// For the game's movement code. origin is at the player's feet.
	bool CanMount(const float origin[3]) const;
	void AdjustVelocity(const float origin[3], float velocity[3]) const;

	// Steps onto the ladder or off at its top. False if the player doesn't have to move.
	bool GetWalk(float direction[2]) const;

	bool m_IsEnabled = true;
	bool m_HasLedges = true;

	// Public for tests
	std::vector<Ladder> m_Ladders;

private:
	struct HandState
	{
		bool isHolding = false;
		int ladder = -1; // or a ledge
		float top = 0.0f;
		float back[2] = {}; // from the ledge to the player
		bool hasRoom = false; // to stand on it
		float hold[3] = {};
		Clock::time_point since;
	};

	void FindLadders(Game &game);
	const Ladder *FindNear(const float origin[3]) const;

	void UpdateLedge(VR &vr, int active, Clock::time_point now);

	HandState m_Hands[2];
	float m_Feet[3] = {};
	const void *m_Player = nullptr;
	bool m_IsOnLedge = false;
	float m_LedgeVelocity[3] = {};
	HandState m_Ledge; // the last one, while the player gets onto it
	float m_LedgeStart[2] = {};
	Clock::time_point m_LedgeUntil;
	float m_Speed = 0.0f; // up, in game units per second
	bool m_IsWalking = false;
	float m_Walk[2] = {};
	bool m_WasOnLadder = false;
	bool m_WasFinishing = false; // over the top, the hands have done their part
	float m_LastNormal[3] = {};
	Clock::time_point m_StepOffUntil;
	Clock::time_point m_FinishUntil;
	Clock::time_point m_NextSearch;
};
