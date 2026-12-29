#pragma once
#include "vr_sight_mesh.h"
// Reloading by hand: the magazine comes out, another one is taken from the belt with the
// trigger and pushed in, and an empty gun has to be cocked. The game's own reload is blocked
// meanwhile, the server script counts the bullets.
#include "vr_fit.h"

#include <chrono>
#include <map>
#include <set>
#include <vector>

class VR;
class Game;

// What moves on a gun's viewmodel
struct GunParts
{
	enum Kind
	{
		Magazine,
		Shells // one by one
	};
	const char *model; // start of the file name
	uint32_t checksum;
	bool isSecond;     // the left one of two pistols
	Kind kind;
	const char *magazineBone; // or the shell
	float magazine[3];        // its middle, relative to that bone
	const char *slideBone;
	float slide[3];           // the same for the slide or bolt
	float travel;             // of the slide, in game units
	bool locksOpen;           // when the last bullet is gone
	bool isPump;              // has to be cocked after every shot

	// Where the opening is, measured from the muzzle in game units
	struct Chamber
	{
		float place[3]; // out of the opening, up, forward. The middle of the cartridge.
		float radius;   // of the cartridge
		float length;
		PropType type;
		bool isLeft;    // the opening
		bool isUpright; // the muzzle's directions
		bool isInSlide; // The place is the back of the opening, and it moves with the slide.
	};
	Chamber chamber;

	// The uppermost bullet in the magazine, relative to the magazine's bone
	struct Top
	{
		float place[3];
		float forward[3];
		float up[3];
	};
	Top top;
};

const GunParts *FindGunParts(const char *model, uint32_t checksum, bool isSecond);

class VrReload
{
	typedef std::chrono::steady_clock Clock;

public:
	struct Ammo
	{
		int clip = -1; // of the active weapon, -1 if unknown
		int type = -1; // of its bullets
		int weaponID = 0;
		int amounts[32] = {}; // that the player carries, by type
	};

	void Reset();

	// After the hands were updated. floor is the height of the player's feet.
	void Update(VR &vr, Game &game, const Ammo &ammo, float floor);

	// The reload button. False if the game has to do it.
	bool Eject(VR &vr, Game &game);
	// The slide release. False if no gun is waiting for it.
	bool ReleaseSlide(VR &vr, Game &game);

	// Whether this hand holds a gun that is reloaded by hand.
	// These are always drawn at rest, and their slides are moved here.
	bool IsPistol(int hand) const { return IsManual(hand) && m_Guns[hand].slot == 2 && !m_Guns[hand].parts->isPump; }
	bool IsManual(int hand) const { return m_IsEnabled && m_Guns[hand].parts; }
	// The game may not reload the active weapon.
	bool IsBlocking() const { return m_IsBlocking; }
	// The same for any gun of the player, even while it is being drawn.
	bool IsBlocking(int weaponID) const;
	bool IsHandBusy(int hand) const { return m_Hands[hand].action != Action::None; }

	// The other hand's gun made click.
	void OnEmpty(int hand);
	// It has fired.
	void OnShot(int hand);

	// A pump action shotgun. It's always drawn at rest, the game's animation would cock it.
	bool IsPump(int hand) const { return IsManual(hand) && m_IsPumpEnabled && m_Guns[hand].parts->isPump; }
	// Can't shoot before it's cocked.
	bool NeedsPump(int hand) const;
	// A round gets stuck, until the slide is pulled. False if this gun can't do that.
	bool Jam(int hand);
	// Looking into the chamber while the slide is pulled a little: 0 if it isn't, 1 with a bullet,
	// whose place is in frame, -1 without.
	int GetPeek(VR &vr, int hand, PropType &type, HandMatrix &frame) const;
	// How far the fore-end is pulled back, in game units, and in which direction.
	float GetPump(int hand, float back[3]) const;

	// Bullets in a magazine that a hand holds, -1 if it holds none. The place is next to it.
	int GetHeldMagazine(int hand, float place[3]) const;
	// The bullets on top of it, two at most.
	int GetHeldBullets(int hand, PropType &type, HandMatrix frames[2]) const;
	// Of the active weapon, -1 if unknown.
	int GetClip() const { return m_Ammo.clip; }
	// Bullets on the belt for the gun in this hand, -1 if unknown.
	int GetReserve(int hand) const;

	// Takes the magazine out of a gun that is about to be drawn, and moves its slide.
	void ApplyParts(int hand, std::vector<HandMatrix> &bones) const;

	// Magazines outside of guns. They are drawn with the gun's model.
	struct Loose
	{
		int itemId;
		std::vector<HandMatrix> bones;
	};
	const std::vector<Loose> &GetLoose() const { return m_Loose; }

	bool m_IsEnabled = true;
	bool m_IsPumpEnabled = true;
	bool m_CanUseBelt = true; // with only one hand
	bool m_LosesBullets = true; // with a magazine that is thrown away

private:
	enum class Action
	{
		None,
		Holding, // a magazine or shell
		Pulling  // the slide
	};

	struct GunState
	{
		bool isOut = false;   // no magazine
		bool isEmpty = false; // nothing left to shoot, needs cocking
		bool isFresh = false; // a full magazine is in, but it wasn't cocked yet
		bool isClosed = false; // the slide was let go while there was nothing to load
		bool isOldInside = false; // that magazine had been in the gun before
		bool needsPump = false;
		bool isJammed = false;
		bool isPumpBack = false;
		float pumpFront = 0.0f; // where the hand was before pulling, in meters along the barrel
		int clip = -1;          // last seen
		int magazine = 0;       // bullets in the magazine that was taken out
		int ammoType = -1;    // known once it was the active weapon
		bool isEndless = false;
		Clock::time_point inserted;
		float insertedFrom = 0.0f; // how far below its place, in game units
		Clock::time_point changed;
	};

	struct GunInHand
	{
		const GunParts *parts = nullptr;
		const VrFit::Model *model = nullptr;
		VrFit::Part part = VrFit::Part::All;
		std::vector<HandMatrix> bones; // at rest
		int magazineBone = -1;
		int spareBone = -1; // a second magazine, for the animation of some custom models
		int slideBone = -1;
		int itemId = 0;
		void *weapon = nullptr;
		int slot = 0;
		bool isStashed = false;
		float seat[3] = {};  // middle of the magazine, in the world
		float slide[3] = {};
		float axes[3][3] = {}; // columns: left, up, forward
	};

	struct HandState
	{
		Action action = Action::None;
		bool wasPressed = false;
		bool isArmed = false; // was away from the gun since it was taken out
		float start[3] = {};  // of the pull, relative to the gun
		bool isPulled = false;
		bool isOld = false;   // the magazine was in the gun
		int bullets = 0;
		float place[3] = {};  // for showing them
		HandMatrix bone = {}; // of the magazine
		bool hasBone = false;
		int itemId = 0;       // the gun it belongs to
	};

	struct Falling
	{
		Loose loose;
		float middle[3];
		float velocity[3];
		float spin[3]; // axis times radians per second
		bool isLying;
		Clock::time_point until;
	};

	bool FindGun(VR &vr, int hand, GunInHand &gun) const;
	// Whether something is at the place of the magazine, or on the way into it. The hand that
	// holds the gun is in the way, so the last bit happens by itself.
	bool IsAtSeat(const GunInHand &gun, const float point[3], float extra, float &below) const;
	bool HasReserve(const GunInHand &gun);
	static void SetEmpty(GunState &state);
	void Load(VR &vr, Game &game, int gunHand);
	void UpdateBelt(VR &vr, Game &game, int gunHand, float seconds);
	void UpdatePump(VR &vr, Game &game, int hand);
	GunState &GetState(const GunInHand &gun) { return m_States[gun.weapon]; }
	void MakeLoose(const GunInHand &gun, const float axes[3][3], const float middle[3], Loose &loose) const;
	void LetFall(const Loose &loose, const float middle[3], const float velocity[3]);
	void UpdateFalling(float deltaSeconds, float floor);
	void StartAction(VR &vr, Game &game, int hand);
	void UpdateAction(VR &vr, Game &game, int hand);
	void TakeOut(VR &vr, Game &game, int gunHand, bool isFalling);
	void Call(VR &vr, Game &game, const char *function, const GunInHand &gun, int argument);

	GunInHand m_Guns[2];
	HandState m_Hands[2];
	std::map<void *, GunState> m_States; // by weapon
	Clock::time_point m_Fired[2];
	// The gun is rubbed along the belt
	float m_BeltTime[2] = {};
	float m_BeltPath[2] = {};
	float m_BeltLast[2][3] = {};
	float m_Pull[2] = {};                // of the slide, by the hand that holds the gun
	std::vector<Falling> m_Falling;
	std::vector<Loose> m_Loose;
	Ammo m_Ammo;
	bool m_IsBlocking = false;
	bool m_IsAvailable = false;
	std::set<int> m_Unknown; // guns whose parts aren't known, by weapon ID
	Clock::time_point m_UnknownSince;
	float m_UnitsPerMeter = 43.2f;
	Clock::time_point m_LastUpdate;
	Clock::time_point m_NextEventCheck;
};
