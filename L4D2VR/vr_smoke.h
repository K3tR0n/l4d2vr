#pragma once
// Cigarettes and cigars. One is behind the right ear, more lie next to the weapons of a map. They are pinched
// with the trigger, lit with the lighter, and get shorter while they burn. One that is let go at
// the mouth stays between the lips. It's all drawn by the mod, the game doesn't know about it.
#include "vr_hands_mesh.h"
#include "vr_sight_mesh.h"
#include "vr_action.h"

#include <chrono>
#include <map>
#include <vector>

class VR;
class Game;

class VrSmoke
{
	typedef std::chrono::steady_clock Clock;

public:
	// Between maps. The one behind the ear and the one in the mouth stay.
	void Reset();

	// After the lighter and the other tools were updated.
	void Update(VR &vr, Game &game, const void *localPlayer);

	// An empty hand has pulled the trigger. Returns true if it took one.
	bool Pinch(VR &vr, int hand);
	bool IsHolding(int hand) const { return m_Hands[hand].exists; }

	// Whether a pack lies closer than this, in game units.
	bool IsNearPack(const float position[3], float distance) const;

	// The end of one that this hand could light, in the world. hand is the one with the lighter.
	bool FindUnlit(VR &vr, int hand, float tip[3]) const;
	// Whether something that burns is this close, in game units.
	bool IsEmberNear(const float position[3], float distance) const;
	// The burning end of the one in this hand, in the world
	bool GetMouthEmber(float tip[3]) const { return m_IsEnabled && m_Mouth.isLit && GetEnd(m_Mouth, tip); }
	bool GetEmber(int hand, float tip[3]) const { return m_IsEnabled && m_Hands[hand].isLit && GetEnd(m_Hands[hand], tip); }
	// True if this flame has been at an end for long enough.
	bool Light(VR &vr, int hand, const float flame[3]);

	bool m_IsEnabled = true;
	bool m_CanBurn = true; // others, with the end

private:
	struct Cigarette
	{
		bool exists = false;
		bool isLit = false;
		bool isCigar = false;
		int trail = 0; // its smoke
		float length = 1.0f; // of the paper that is left
		float ash = 0.0f;    // meters

		float GetRadius() const { return isCigar ? CigarRadius : CigaretteRadius; }
		float GetHeadLength() const { return isCigar ? CigarHeadLength : CigaretteFilter; }
		float GetFullLength() const { return isCigar ? CigarBodyLength : CigarettePaper; }
		HandMatrix frame = {}; // as last drawn: z to the end, from meters to the world
		bool hasFrame = false;
	};
	struct Fallen
	{
		Cigarette cigarette;
		float position[3];
		float velocity[3];
		float yaw;
		bool isLying = false;
		bool isFlicked = false;
		float sparks = 0.0f;
		Clock::time_point until;
	};
	struct Pack
	{
		bool exists = false;
		bool isTaken = false; // nothing left
		int left = 7;         // cigarettes or cigars
		bool isCigar = false;
		float position[3];
		float yaw;
	};
	struct Particle
	{
		float position[3];
		float velocity[3];
		float age;
		float life;
		float from, to; // radius
		float alpha;
		float seed;
	};

	// The thread of smoke that rises from the end
	struct TrailPoint
	{
		float position[3];
		float velocity[3];
		float age;
		float along;
		float alpha;
	};
	struct Trail
	{
		std::vector<TrailPoint> points; // the newest is the last
		float wait = 0.0f;
		float idle = 0.0f; // since something was added
		float along = 0.0f;
	};

	void Place(VR &vr, Cigarette &cigarette, const float position[3], const float direction[3]);
	bool GetEnd(const Cigarette &cigarette, float tip[3]) const;
	void Burn(VR &vr, Cigarette &cigarette, float seconds, bool isDrawnAt);
	void Show(VR &vr, const Cigarette &cigarette, bool isDrawnAt, bool isInWorld = false);
	void Ignite(Cigarette &cigarette);
	void UpdateTrails(VR &vr, float seconds);
	void Release(VR &vr, int hand);
	bool Touch(VR &vr, Game &game, const VrAction::Skin &skin, bool isCigar, Clock::time_point now);
	void BurnSkin(VR &vr, Game &game, float seconds, Clock::time_point now);
	void StubOut(VR &vr, Game &game, const void *localPlayer, float seconds, Clock::time_point now);
	void PutOut(VR &vr, int hand, const float tip[3]);
	void LightAtBarrel(VR &vr, Clock::time_point now);
	void UpdatePacks(VR &vr, Game &game, const void *localPlayer, Clock::time_point now);
	void UpdateFallen(VR &vr, Game &game, const void *localPlayer, float seconds, Clock::time_point now);
	void UpdateBreath(VR &vr, Game &game, bool isDrawing, float seconds, Clock::time_point now);
	void UpdateParticles(VR &vr, float seconds);
	void AddParticle(const float position[3], const float velocity[3], float life, float from, float to, float alpha);

	Cigarette m_Hands[2];
	Cigarette m_Mouth;
	Cigarette m_Ear;
	bool m_HasStarted = false;
	std::vector<Fallen> m_Fallen;
	std::map<int, Pack> m_Packs; // by entity
	std::vector<Particle> m_Particles;
	std::map<int, Trail> m_Trails;
	int m_LastTrail = 0;

	// Where they were put out
	struct Mark
	{
		VrAction::Skin skin; // index 0: on the map
		float position[3];
		float normal[3];
		float size;
	};
	std::vector<Mark> m_Marks;
	float m_Pressed[2] = {}; // seconds

	// Small flames where somebody was touched
	struct Burnt
	{
		VrAction::Skin skin;
		Clock::time_point since;
		float smoke = 0.0f;
	};
	std::vector<Burnt> m_Burnt;
	std::map<int, Clock::time_point> m_NextScream; // by entity

	float m_BlownAt = 0.0f; // seconds that somebody has been in it
	std::map<int, Clock::time_point> m_NextCough;
	float m_Mouthful = 0.0f; // smoke that has to come out again, in seconds of drawing
	bool m_IsDrawing = false;
	Clock::time_point m_DrawUntil;
	Clock::time_point m_NextDraw;
	Clock::time_point m_LightingSince;
	Clock::time_point m_BarrelSince;
	Clock::time_point m_NextPackSearch;
	Clock::time_point m_LastUpdate;
	float m_Time = 0.0f;
	float m_ToMouth[2] = { 1.0f, 1.0f }; // meters
};
