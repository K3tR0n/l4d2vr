#pragma once
// Things to play with: ropes that are tied between two places and make zombies fall, and what a
// bloody hand leaves on a wall.
#include "vr_hands_mesh.h"

#include <chrono>
#include <map>
#include <vector>

class VR;
class Game;

class VrFun
{
	typedef std::chrono::steady_clock Clock;

public:
	void Reset();
	// After the hands and everybody else were updated.
	void Update(VR &vr, Game &game, const void *localPlayer);

	// An empty hand starts to grab. True if it took a rope.
	bool Grab(VR &vr, int hand);
	bool IsHolding(int hand) const { return m_Hands[hand].hasRope; }

	// Blood that bursts onto a wall
	void Splat(VR &vr, const float place[3], const float normal[3]);

	bool m_HasRopes = true;
	bool m_CanPaint = true;
	bool m_HasHats = true;

private:
	struct HandState
	{
		// The rope: first one end, then the other
		bool hasRope = false;
		bool isTied = false;
		float knot[3] = {};
		float touch[3] = {};
		Clock::time_point touchSince;
		bool isTouching = false;

		// Blood
		bool isOnWall = false;
		bool wasPrinted = false;
		float last[3] = {};
		int stroke = -1; // that is still getting longer
	};
	struct Coil
	{
		bool exists = false;
		float position[3] = {};
	};
	struct Rope
	{
		float from[3], to[3];
		int left = 12; // before it breaks
		float shake = 0.0f;
		Clock::time_point shakenAt;
	};
	struct Print
	{
		HandMatrix frame;
		bool isLeft;
	};
	struct Stroke
	{
		float from[3], to[3], normal[3];
		float width; // meters
	};

	bool FindWall(VR &vr, Game &game, const void *localPlayer, const float point[3], float behind, float hit[3], float normal[3]) const;
	bool IsFree(VR &vr, int hand) const;
	void FindCoils(VR &vr, Game &game, const void *localPlayer, Clock::time_point now);
	void UpdateRope(VR &vr, Game &game, const void *localPlayer, int hand, Clock::time_point now);
	void UpdateTraps(VR &vr, Game &game, Clock::time_point now);
	void UpdatePaint(VR &vr, Game &game, const void *localPlayer, int hand);
	void Show(VR &vr, Clock::time_point now);
	bool GetArmPlace(VR &vr, int arm, float along, float place[3]) const;
	void ShowRope(VR &vr, const float from[3], const float to[3], float slack, float shake);

	HandState m_Hands[2];
	std::map<int, Coil> m_Coils; // by the entity they lie next to
	std::vector<Coil> m_Dropped;
	int m_OnArm[2] = {}; // ropes around the forearms
	std::vector<Rope> m_Ropes;
	std::map<int, std::pair<float, float>> m_Before; // where the zombies were
	std::map<int, Clock::time_point> m_Tripped;
	std::vector<Print> m_Prints;
	std::vector<Stroke> m_Strokes;
	Clock::time_point m_NextSearch;
	Clock::time_point m_Since;
	bool m_HasScattered = false;
	float m_Time = 0.0f;
	Clock::time_point m_LastUpdate;
};
