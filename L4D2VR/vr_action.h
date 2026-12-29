#pragma once
// What the hands do to others: hits with a fist or a gun, zombies held by the throat, dead bodies
// that are dragged, teammates that are pulled up or bandaged, and shaking off a special infected.
// Everything is decided by where the hands really are, the server script l4d2vr.nut only does the
// result.
#include "vr_hands_mesh.h"
#include "vector.h"

#include <atomic>
#include <bitset>
#include <chrono>
#include <map>
#include <vector>

class VR;
class Game;

class VrAction
{
	typedef std::chrono::steady_clock Clock;

public:
	enum class Kind
	{
		Common,
		Special,
		Charger,
		Tank,
		Witch,
		Teammate,
		PipeBomb,
		Grenade
	};
	struct Target
	{
		int index = 0;
		Kind kind = Kind::Common;
		float origin[3] = {}; // at the feet
		bool isDown = false;  // teammates
		int health = 100;
	};

	// A place on somebody's skin, that moves along with him
	struct Skin
	{
		int index = 0;
		Kind kind = Kind::Common;
		int bone = -1;       // -1: relative to the feet
		float local[3] = {};
		float normal[3] = {}; // away from it, like local
		bool isHead = false;
	};
	// Whether this point in the world touches somebody, reach is in game units.
	bool FindSkin(Game &game, const float point[3], float reach, Skin &skin);
	void SetNormal(Game &game, Skin &skin, const float normal[3]);
	// Where it is now. False if he's gone or dead.
	bool GetSkin(Game &game, const Skin &skin, float point[3], float normal[3] = nullptr);

	void Reset(Game *game = nullptr);

	// Finds everybody, before the hands grab something.
	void UpdateTargets(Game &game, int localPlayer);
	// After the hands were updated.
	void Update(VR &vr, Game &game);

	// A hand is swung fast enough. Returns true if it, or the gun it holds, touches a zombie.
	bool Strike(VR &vr, Game &game, int hand, float speed);

	// An empty hand starts to grab. Returns true if it holds somebody now.
	bool Grab(VR &vr, Game &game, int hand);
	bool IsHolding(int hand) const { return m_Hands[hand].hold != Hold::None || m_Arms[hand].isHeld; }
	// A dead zombie's arm
	bool HasArm(int hand) const { return m_Arms[hand].isHeld; }
	const Vector *GetArmOrigin(const void *entity) const;
	const QAngle *GetArmAngles(const void *entity) const;
	// The torn off part of a body disappears. bones may be null, the entity's own are changed too.
	// May be called from other threads.
	void HideTorn(const void *entity, HandMatrix *bones, int maxBones) const;
	// Bots have to leave the zombie in the hand alone. Called by the server.
	// The zombie with a bomb in his mouth
	bool HasBomb() const { return m_BombTarget != 0; }
	bool IsBomb(int entity) const { return entity != 0 && m_BombTarget == entity; }
	bool IsHoldingZombie() const { return m_HeldNow[0] != 0 || m_HeldNow[1] != 0; }
	bool IsHeldNow(int entity) const { return entity != 0 && (m_HeldNow[0] == entity || m_HeldNow[1] == entity); }
	// Dead bodies come after the items on the ground.
	bool GrabBody(VR &vr, int hand);
	// Whether this zombie is in a hand, or just was. It can't hurt the player then.
	bool IsHeld(int entity) const;
	// One that stands and is held by the throat, 0 for none.
	int GetHeldZombie() const;
	// The ears ring for a moment.
	void Deafen();

	// The game draws zombies and bodies without telling anybody, but it asks each of them where it
	// is. These answer for a zombie in a hand, so that it doesn't lag behind. Null for all others.
	// May be called from other threads.
	const Vector *GetZombieOrigin(const void *entity) const;
	const QAngle *GetZombieAngles(const void *entity) const;
	// A dead body is asked, so it's somewhere in view.
	void NoteBody(const void *entity) { m_Seen[m_NumSeen.fetch_add(1) % MaxSeen] = entity; }
	// A hand that holds a body is shown on it, around what it holds. held is the controller's
	// transform. Call after the bodies were drawn. False if the hand is somewhere else.
	bool GetGlove(VR &vr, int hand, const HandMatrix &held, HandMatrix &glove);
	// After everything was drawn, while all of them still exist.
	void CollectBodies();

	// A hurt teammate whose upper body is at this place in the world, null for none.
	const Target *FindPatient(const float position[3]) const;

	bool m_CanHelp = true;
	bool m_CanChoke = true;
	bool m_CanSlap = true;
	bool m_CanTear = true;
	bool m_CanSmash = true;
	bool m_CanStuff = true;
	bool m_CanStruggle = true;
	bool m_IsRingingEnabled = true;

	// Public for tests
	std::vector<Target> m_Targets;

private:
	enum class Hold
	{
		None,
		Zombie,
		Body,
		Teammate
	};
	struct HandState
	{
		Hold hold = Hold::None;
		int target = 0;
		int part = 0;   // of the zombie, or an element of the ragdoll
		int body = -1;  // entity handle
		int limb = -1;  // of the body, -1 if its bones aren't known
		float along = 0.0f;        // that limb, 0 to 1
		float axis[3] = {};        // of the limb, smooth, to the hand's thumb
		bool isDone = false;
		float start[3] = {}; // of the palm
		Clock::time_point since;
		Clock::time_point nextCall;
		Clock::time_point nextTick;
		Clock::time_point bodyUntil; // the zombie that it held has just died

		// Where the held zombie is shown
		const void *entity = nullptr;
		Vector origin = { 0, 0, 0 };
		QAngle angles = { 0, 0, 0 };
		bool isUpright = true;
		bool hasPart = false;
		float lastPart[3] = {}; // in the world
		float offset[3] = {};   // from the origin to the part

		float shake[3] = {}; // the direction before it turned around
		std::vector<Clock::time_point> shakes;
	};

	static constexpr int NumParts = 12;
	static constexpr int NumJoints = 17;
	struct Skeleton
	{
		int numBones = 0;
		int parts[NumParts];
		int joints[NumJoints];
	};
	struct Body
	{
		int handle;
		Clock::time_point when;
	};

	const Target *FindTarget(int index) const;
	const Skeleton &GetSkeleton(const char *header);
	// Where the bones of a zombie were when it was last drawn. False if that isn't known.
	bool GetParts(const void *entity, float parts[NumParts][3], bool hasPart[NumParts]);
	// Both ends of a part of the body, as it was last drawn
	bool GetLimb(const void *entity, int limb, float from[3], float to[3]);
	const HandMatrix *GetBones(const void *entity, int &numBones, const Skeleton *&skeleton);
	void PoseZombie(VR &vr, Game &game, int hand, float seconds, Clock::time_point now);
	void GetHoldPoint(VR &vr, int hand, float point[3]) const;
	static void UpdateAxis(HandState &hand, const HandMatrix &held, const float from[3], const float to[3]);
	void UpdateBody(VR &vr, Game &game, int hand, Clock::time_point now);
	void UpdateHold(VR &vr, Game &game, int hand, Clock::time_point now);
	void UpdateArm(VR &vr, Game &game, int hand, Clock::time_point now);
	bool TearArm(VR &vr, Game &game, int hand, const void *entity, Clock::time_point now);
	void UpdateSmash(VR &vr, Game &game, Clock::time_point now);
	void Smash(VR &vr, Game &game, int hand, const float head[3], float speed, bool isDeadly, Clock::time_point now);
	void HideHeads(Clock::time_point now);
	void UpdateBomb(VR &vr, Game &game, Clock::time_point now);
	void UpdateShake(VR &vr, Game &game, int hand, Clock::time_point now);
	void UpdateEars(VR &vr, Game &game, Clock::time_point now);

	HandState m_Hands[2];
	std::atomic<int> m_HeldNow[2] = {};

	struct Arm
	{
		bool isHeld = false;
		bool isLeft = false;
		std::atomic<const void *> entity{ nullptr }; // that the script has made, null until it's there
		int index = 0;
		Vector origin;
		QAngle angles;
		float end[3] = {}; // the shoulder, in the world
		Clock::time_point since;
	};
	Arm m_Arms[2];
	struct Torn
	{
		std::atomic<const void *> entity{ nullptr };
		int handle = 0;
		int bone = 0; // the upper arm
		float length = 0.0f;
		int neck = -1; // the whole head is gone, down to here
		std::bitset<128> children;
	};
	static constexpr int MaxTorn = 12;
	Torn m_Torn[MaxTorn];
	int m_NextTorn = 0;

	// Heads against walls and each other
	int m_NumSmashes[2] = {};
	int m_SmashTarget[2] = {};
	Clock::time_point m_NextSmash[2];
	struct Burst
	{
		float place[3];
		Clock::time_point until;
		std::vector<int> known; // the bodies that were there before
	};
	std::vector<Burst> m_Bursts;

	// In a zombie's mouth
	std::atomic<int> m_BombTarget{ 0 };
	float m_BombPlace[3] = {};
	Clock::time_point m_BombEnd;
	Clock::time_point m_StuffSince;
	std::map<std::pair<const char *, int>, Skeleton> m_Skeletons; // by header and checksum
	std::vector<Body> m_Bodies;                                   // drawn a moment ago
	static constexpr unsigned int MaxSeen = 512;
	std::atomic<const void *> m_Seen[MaxSeen] = {};
	std::atomic<unsigned int> m_NumSeen{ 0 };
	unsigned int m_NumCollected = 0;
	Clock::time_point m_LastUpdate;
	int m_LastHeld[2] = {};
	Clock::time_point m_HeldUntil[2];
	Clock::time_point m_NextSearch;
	Clock::time_point m_NextSlap;
	Clock::time_point m_NextStruggle;

	std::vector<Target> m_Exploded;
	int m_EarStep = -1; // -1 if they are fine
	int m_EarSteps = 0;
	Clock::time_point m_NextEarStep;
};
