#pragma once
// How guns feel in the hands: the recoil, and that heavy ones are slow to turn. Both are much
// better with two hands, and with the stock at the shoulder. Barrels get hot, and hands shake
// when the health is low.
#include "vr_hands_mesh.h"

#include <chrono>
#include <map>

class VR;

class VrFeel
{
	typedef std::chrono::steady_clock Clock;

public:
	void Reset();

	// After the hands were moved to the controllers.
	void Update(VR &vr);

	// A gun in this hand has fired, and the bullet's direction isn't needed anymore.
	void OnShot(VR &vr, int hand);

	bool IsShouldered(int hand) const { return m_Hands[hand].isShouldered; }

	// Lets hot barrels glow and smoke. After everything that uses the hands was updated.
	void ShowHeat(VR &vr);
	// 0 is cold, 1 glows brightly.
	float GetHeat(VR &vr, int hand) const;

	// Moves what a hand holds, in the world. Something solid is in the way.
	void SetPush(int hand, const float push[3]);
	void AddPush(int hand, const float push[3]);
	// Turns it around the grip, in the world: the axis times radians.
	void SetDeflection(int hand, const float turn[3]);

	// Turns the transform of a held gun around the grip.
	HandMatrix Apply(int hand, const HandMatrix &held) const;

	// The same turn for directions in the world. False if there is none.
	bool GetRotation(int hand, const HandMatrix &held, float rotation[3][3]) const;

	float m_Recoil = 1.0f; // 0 disables
	float m_Weight = 1.0f;
	float m_Tremble = 0.0f; // 0 to 1
	float m_Heating = 1.0f; // 0 disables
	float m_GunAngle = 10.0f; // degrees that guns point further down than 45, to spare the wrist

private:
	struct HandState
	{
		int itemId = 0;
		bool hasSmooth = false;
		float smooth[3][3] = {}; // in tracking space
		float pitch = 0.0f;      // of the recoil, in radians
		float yaw = 0.0f;
		float back = 0.0f;       // in meters
		float wantedPitch = 0.0f;
		float wantedYaw = 0.0f;
		float wantedBack = 0.0f;
		Clock::time_point lastShot;
		Clock::time_point nextSmoke;
		bool isShouldered = false;

		bool isMoved = false;
		float turn[3][3] = {}; // in the controller's raw pose space
		float shift[3] = {};
		float push[3] = {};
		float tremor[3] = {}; // of the hand, in the world
		bool isDeflected = false;
		float deflection[3][3] = {};
	};

	struct Barrel
	{
		float heat = 0.0f;
		Clock::time_point when;
	};
	// By weapon, so that it stays hot in the holster
	typedef std::pair<const void *, bool> GunKey;
	static GunKey GetGun(VR &vr, int hand);
	static float Cooled(const Barrel &barrel, Clock::time_point now);

	HandState m_Hands[2];
	std::map<GunKey, Barrel> m_Barrels;
	Clock::time_point m_LastUpdate;
};
