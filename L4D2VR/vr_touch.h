#pragma once
// Things that are used with the hands instead of a button: pills are brought to the mouth,
// adrenaline is stabbed into the leg, a bandage is wrapped around the arm, molotovs and pipe
// bombs are lit with a lighter, and the flashlight is on the chest.
#include "vr_hands_mesh.h"
#include "vr_smoke.h"

#include <chrono>

class VR;
class Game;

class VrTouch
{
	typedef std::chrono::steady_clock Clock;

public:
	void Reset();

	// After the hands and the reloading were updated.
	void Update(VR &vr, Game &game, const void *localPlayer);

	// Whether this hand uses what it holds right now.
	bool IsUsing(VR &vr, int hand) const;
	// The trigger doesn't use these items.
	bool IsUsedByTouch(VR &vr, int hand) const;
	// It has a bandage, the lighter or a cigarette.
	bool IsHandBusy(int hand) const { return m_Hands[hand].tool != Tool::None || m_Smoke.IsHolding(hand); }
	// The lighter, or a cigarette that burns.
	bool IsFlameNear(VR &vr, const float position[3], float distance) const;
	// A molotov or pipe bomb that burns already.
	bool IsLit(VR &vr, int hand) const;

	bool m_AreItemsEnabled = true;
	bool m_IsLightEnabled = true;
	VrSmoke m_Smoke;

private:
	enum class Tool
	{
		None,
		Bandage,
		Lighter,
		CigaretteLighter
	};
	struct HandState
	{
		int itemId = 0;
		bool isArmed = false; // was away from the mouth or leg since it was taken
		bool wasPressed = false;
		Clock::time_point wantedUntil; // the game has to switch to it first
		Clock::time_point usedFrom;
		Clock::time_point usedUntil;
		int usedItem = 0;
		std::chrono::milliseconds useDelay{ 0 };
		std::chrono::milliseconds useTime{ 0 };

		Tool tool = Tool::None; // in an otherwise empty hand

		// The bandage around this arm
		float wrapped = 0.0f; // radians, the sign is the direction
		float wrapStart = 0.0f;
		float lastAngle = 0.0f;
		bool hasAngle = false;
		bool hasStarted = false;
		Clock::time_point wrapUntil; // stays on for a while

		// The bandage in this hand around a teammate
		int patient = 0;
		float wound = 0.0f; // radians
		float last[3] = {};
		float step[3] = {};
		float axis[3] = {};
		float center[3] = {};
	};

	void Use(int hand, std::chrono::milliseconds delay, std::chrono::milliseconds time);
	void UpdateBandage(VR &vr, Game &game, int kitHand);
	bool WrapTeammate(VR &vr, Game &game, int hand, const float palm[3]);
	void ShowStrip(VR &vr, const float start[3], const float across[3], const float middle[3], HandMatrix &roll);
	void ShowLighter(VR &vr, int hand, float flame[3]);
	void UpdateCigaretteLighter(VR &vr, int hand);
	void UpdateLighter(VR &vr, int bombHand);
	void ShowWrap(VR &vr, int arm);

	HandState m_Hands[2];
	int m_LitItem = 0;
	float m_Flame[3] = {};
	Clock::time_point m_FlameSeen;
	Clock::time_point m_LightingSince;
	Clock::time_point m_NextSwitch;
	Clock::time_point m_NextLight;
};
