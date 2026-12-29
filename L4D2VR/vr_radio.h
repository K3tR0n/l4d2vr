#pragma once
// A radio that is carried in the hand or on the shoulder and plays the player's own music, and
// bottles that can be drunk. Both are things of the game, but a hand shows them where it is.
#include "vector.h"

#include <atomic>
#include <chrono>
#include <map>

class VR;
class Game;

class VrRadio
{
	typedef std::chrono::steady_clock Clock;

public:
	void Reset();
	void Update(VR &vr, Game &game);
	// An empty hand starts to grab. True if it took the radio.
	bool Grab(VR &vr, Game &game, int hand);
	bool IsHolding(int hand) const { return m_Place == hand; }

	// Null for everything that isn't in a hand. May be called from other threads.
	const Vector *GetOrigin(const void *entity) const;
	const QAngle *GetAngles(const void *entity) const;

	// How drunk the player is, 0 to 1
	float GetDrunk() const { return m_Drunk; }

	bool m_IsEnabled = true;
	bool m_CanDrink = true;
	float m_Volume = 1.0f;

private:
	enum Place { World = -1, LeftHand, RightHand, Shoulder };
	struct Shown
	{
		std::atomic<const void *> entity{ nullptr };
		int index = 0;
		Vector origin;
		QAngle angles;
	};

	void UpdateRadio(VR &vr, Game &game, Clock::time_point now);
	void UpdateBottle(VR &vr, Game &game, int hand, Clock::time_point now);
	void UpdateDrunk(VR &vr, float seconds);
	void PoseRadio(VR &vr);

	int m_Place = World;
	bool m_IsOn = false;
	bool m_WasTrigger = false;
	bool m_HasSkipped = false;
	Clock::time_point m_TriggerSince;
	Shown m_Radio;
	int m_WorldIndex = 0; // while it stands somewhere
	float m_WorldPlace[3] = {};
	Clock::time_point m_TakenAt;
	Clock::time_point m_NextSearch;
	Clock::time_point m_NextNoise;
	bool m_IsLeftShoulder = false;

	Shown m_Bottles[2];
	Clock::time_point m_NextBottleSearch[2];
	Clock::time_point m_SipSince[2];
	std::map<int, int> m_Sips; // by entity
	float m_Drunk = 0.0f;
	float m_Wanted = 0.0f; // it takes a while
	float m_Sway = 0.0f;   // degrees, as last added to the view
	float m_Time = 0.0f;
	Clock::time_point m_LastUpdate;
	Clock::time_point m_Since;
	bool m_HasScattered = false;
};
