#pragma once
// Hands and guns don't go through walls, cars and other solid things.
#include <chrono>

class VR;
class Game;

class VrSolid
{
public:
	// Between the feel of the guns and everything that needs to know where they are.
	void Update(VR &vr, Game &game, void *localPlayer);
	bool m_IsEnabled = true;

private:
	bool m_IsTouching[2] = {};
	float m_Push[2][3] = {};
	float m_Turn[2][3] = {}; // the gun leans against something, axis times radians
	std::chrono::steady_clock::time_point m_LastUpdate;
};
