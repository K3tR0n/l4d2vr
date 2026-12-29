#pragma once
// The player's own body, seen when looking down. The game animates it like for everybody else,
// it is just moved under the headset. Head and arms are left out, the hands have their own.
#include "vr_fit.h"
#include "vr_hands_mesh.h"

#include <chrono>
#include <vector>

class VR;
struct ModelRenderInfo_t;

class VrPlayer
{
public:
	void Reset();

	// Once per eye, before anything of it is drawn.
	void BeginEye() { m_IsPending = true; }
	// Draws the body. Call while the game draws the viewmodels, so that it's always in front of
	// the world and correctly behind weapons and hands.
	void Draw(VR &vr, void *localPlayer);

	bool IsDrawing() const { return m_IsDrawing; }
	// While IsDrawing. Bones for the model that the game is about to draw, null to skip it.
	const HandMatrix *PoseBones(VR &vr, const void *state, const ModelRenderInfo_t &info, const void *boneToWorld);

	// Everything in the holsters, to be drawn where it's taken from.
	struct Item
	{
		const VrFit::Model *model;
		std::vector<HandMatrix> bones;
	};
	void CollectItems(VR &vr, std::vector<Item> &items) const;

	// Height of the feet, or the given guess if it isn't known.
	float GetFloor(float guess) const { return m_HasFloor ? m_Floor : guess; }

	bool m_IsEnabled = true;

private:
	enum Role : char
	{
		Body,
		Head,
		LeftArm,
		RightArm
	};

	void ReadModel(const char *header);

	const char *m_Header = nullptr;
	int m_Checksum = 0;
	std::vector<Role> m_Roles; // by bone
	int m_Pelvis = -1;
	int m_Neck = -1;
	bool m_IsPending = false;
	bool m_IsDrawing = false;
	bool m_WasLogged = false;
	bool m_HasFloor = false;
	bool m_IsUpright = false;
	float m_Floor = 0.0f;
};
