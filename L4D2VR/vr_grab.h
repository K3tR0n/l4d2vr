#pragma once
#include "openvr.h"
#include "vr_body.h"
#include "vr_fit.h"
#include "vr_hands.h"

#include <chrono>
#include <vector>

class VR;
class Game;

// Items are only in the hand while the grip is held. Letting go puts them into the
// matching holster or drops them. Dropping and picking up is done by the server script
// l4d2vr.nut, so all of this is only active while hosting a local server.
class VrGrab
{
	typedef std::chrono::steady_clock Clock;

public:
	static constexpr int NumItems = 5;

	enum class State
	{
		Unmanaged, // the weapon is always in the hand, like without this feature
		Managed,
		Carrying   // gas cans etc., picked up and dropped by the game
	};

	struct HandState
	{
		vr::VRActionHandle_t grabAction = vr::k_ulInvalidActionHandle;
		vr::VRActionHandle_t triggerAction = vr::k_ulInvalidActionHandle;
		vr::VRActionHandle_t pullAction = vr::k_ulInvalidActionHandle;
		vr::VRActionHandle_t hapticAction = vr::k_ulInvalidActionHandle;

		bool pressed = false; // grip
		bool justPressed = false;
		bool released = true;
		bool triedGround = false;
		Clock::time_point pressedSince;
		Clock::time_point lastPressed;

		// The last movements while the grip was held, for throwing
		struct Movement
		{
			Clock::time_point when;
			float velocity[3];
		};
		std::vector<Movement> movements;

		bool isTriggerPressed = false;
		bool isTriggerBlocked = false;
		bool wasLost = false;
		// As the controller says it, blocked or not
		bool isTriggerDown = false;
		bool wasDownWhenLost = false;
		bool isTriggerStale = false; // blocked because its release may have been missed
		float pullWhenLost = 0.0f;
		Clock::time_point lostSince;
		Clock::time_point triggerSince;
		Clock::time_point triggerOpens; // a blocked one shoots from then on, if it's still pulled
		float pull = 0.0f;
		float blockedPull = 0.0f;
		Clock::time_point attackQueuedUntil;
		Clock::time_point attackUntil;
		Clock::time_point lastAttack;
		bool isFiringAside = false; // both hands shoot, the game only does it for one
		bool wantsShot = false;
		Clock::time_point nextShot;
		Clock::time_point reloadStarted;
		float reloadProgress = -1.0f; // 0 to 1, negative if it isn't being reloaded by the mod
		Clock::time_point lastTouch;
		float touch[3] = {}; // where it was then, in the world

		// Tracking space
		float palm[3] = {};
		float rotation[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
		float velocity[3] = {};
		Holster holster = Holster::None;
		Holster hover = Holster::None;
		bool isAtChest = false; // where a long gun hangs
		bool canShove = false;

		// What it holds
		Holster item = Holster::None;
		void *weapon = nullptr;
		bool isGun = false;
		bool isMelee = false;
		bool isChainsaw = false;
		int weaponID = 0;
		bool wantsSwitch = false;
		// The game has room for one item per slot. If both hands hold one of the same slot, the
		// script keeps one of them until it's needed.
		bool isStashed = false;
		int failedSwitches = 0;
		int id = 0; // different for every item that is taken
		Clock::time_point lastStorable;
		bool hasSecondPistol = false; // the other hand has the first one, item is None
		bool isSupporting = false;    // holds the other hand's weapon too, item is None
		float supportDirection[3] = {}; // to this hand, as seen by the other one
		float supportAlong = 0.0f;      // distance along the weapon, in meters

		Holster GetSlot() const { return hasSecondPistol ? Holster::Secondary : item; }
		void ClearItem()
		{
			item = Holster::None;
			weapon = nullptr;
			isGun = isMelee = isChainsaw = wantsSwitch = isStashed = hasSecondPistol = isSupporting = false;
			isFiringAside = wantsShot = false;
			failedSwitches = id = weaponID = 0;
			reloadStarted = Clock::time_point();
			reloadProgress = -1.0f;
			lastStorable = attackQueuedUntil = attackUntil = Clock::time_point();
		}
		void MoveItemFrom(HandState &other)
		{
			ClearItem();
			item = other.item;
			weapon = other.weapon;
			isGun = other.isGun;
			isMelee = other.isMelee;
			isChainsaw = other.isChainsaw;
			weaponID = other.weaponID;
			isStashed = other.isStashed;
			id = other.id;
			other.ClearItem();
		}
	};

	void Init(vr::IVRInput *input);

	// Before the poses are used, because pulling a trigger decides which hand aims.
	void UpdateTriggers(VR &vr);
	// items are the player's weapons by slot. Weapons are only compared, so they have to be
	// something unique: the game soon uses the address of a removed one for another.
	void Update(VR &vr, Game &game, void *activeWeapon, int weaponID, void *const items[NumItems]);

	// Called when there is no local player, e.g. between maps.
	void Reset();

	// Called when the server that runs in this process handles the local player's input.
	void OnServerInput() { m_IsHost = true; }

	// Long guns on the body: one on the back, one in front of the chest. The last is only used
	// when the game gives one while both are taken.
	enum Worn { OnBack, OnChest, Spare, NumWorn };
	bool m_HasSling = true;
	bool IsManaged() const { return m_State != State::Unmanaged; }
	bool IsAttacking() const { return m_IsAttacking; }
	// The active gun has fired.
	void NoteShot();
	// This hand takes something from a holster, where a thumb easily touches the stick.
	bool IsDrawing(int hand) const;
	// The game always has an active weapon. It must be hidden and unusable when this is set.
	bool IsHandEmpty() const;

	// The physical hand that uses the active weapon, a VrHands::Hand.
	int GetWeaponHand() const { return m_ActiveHand; }

	// The weapon hand holds one of two pistols, the other one may be in the other hand
	bool HasPair(const VR &vr) const;
	// The game shoots for the weapon hand. Returns true if the effects have to be moved from
	// the game's own gun to the given position.
	bool OnPairShot(VR &vr, bool isServer, float muzzle[3]);
	const HandState &GetHand(int hand) const { return m_Hands[hand]; }
	const VrBody &GetBody() const { return m_Body; }
	Holster GetActiveItem() const { return m_ActiveItem; }
	// Whether what this hand holds is the game's active weapon.
	bool IsActive(int hand) const;
	// Identifies what a hand holds, 0 if nothing.
	int GetItemId(int hand) const { return m_Hands[m_Hands[hand].hasSecondPistol ? 1 - hand : hand].id; }
	// The same for the active weapon, 0 while the game is still switching.
	int GetSettledItemId() const;
	// The active weapon's slot, 0 while the game is still switching.
	int GetSettledSlot() const;

	// How far the other hand turns the weapon in this one, in tracking space. False if it's
	// held with one hand.
	bool GetSupportRotation(int hand, float rotation[3][3]) const;

	static bool IsGun(int weaponID);

	// Where the item of a hand is drawn right now
	bool PoseItem(VR &vr, int hand, const VrFit::Model *&model, VrFit::Part &part, std::vector<HandMatrix> &bones) const;

	bool GetMuzzle(VR &vr, int hand, float muzzle[3]) const;

	// The active weapon, null while the game may still show another one.
	void *GetSettledWeapon() const { return GetSettledSlot() ? m_ActiveWeapon : nullptr; }

	// What is in the holsters. isExtra asks for the second item of a slot.
	struct Stored
	{
		void *weapon = nullptr;
		int itemId = 0; // if the weapon isn't known
	};
	bool GetStored(Holster slot, bool isExtra, Stored &stored) const;
	bool GetWorn(int place, Stored &stored) const;

	// Runs a function of l4d2vr.nut. Only while hosting.
	bool CanHang(int hand) const;
	void CallScript(Game &game, const char *call) { RunScript(game, call); }

	void Vibrate(int hand, float seconds, float amplitude) const;

	// Throws out an empty case.
	void EjectShell(int hand) { m_Shells.push_back({ hand, GetItemId(hand), m_Hands[m_Hands[hand].hasSecondPistol ? 1 - hand : hand].weaponID, Clock::now() }); }
	// Makes what this hand holds the active weapon.
	void RequestSwitch(int hand) { m_Hands[hand].wantsSwitch = true; }

	// True for a moment after hitting something with a hand, or whatever it holds.
	bool IsShoving() const { return Clock::now() < m_ShoveUntil; }

private:
	// Something the game takes a moment to do. Only one at a time.
	struct Request
	{
		enum Type
		{
			None,
			Draw,
			PickUp,
			Switch // to an item that is already in a hand
		};
		Type type = None;
		int hand = 0;
		Holster item = Holster::None;
		Clock::time_point until;
		void *activeBefore = nullptr;
		void *itemsBefore[NumItems] = {};
		bool wasPair = false;
		bool isSwap = false; // the item is stashed
		bool isNew = false;  // and was just taken
		int weaponBefore = 0;
		int place = -1; // of the long gun that is drawn, if the script has it
		int wornPlace = -1; // of the one that has to make room for the new one
		Clock::time_point started;
		Clock::time_point nextTry;
	};

	bool UpdateHand(VR &vr, int hand, Clock::time_point now);
	void UpdateRequest(VR &vr, Game &game, int weaponID, Clock::time_point now);
	void UpdateGrip(VR &vr, Game &game, int hand, Clock::time_point now);
	void UpdateShove(VR &vr, Game &game, int hand, const float headVelocity[3], float minSpeed, int weaponID, Clock::time_point now);
	void Draw(Game &game, int hand, Clock::time_point now);
	void DrawWorn(Game &game, int hand, int place, Clock::time_point now);
	// Where the long gun of the inventory is, -1 if there's none or it's in a hand
	int GetInventoryPlace() const;
	bool HasWorn(int place) const { return m_Rack[place].item != Holster::None || GetInventoryPlace() == place; }
	// The gun that a hand there reaches for, -1 if none
	int FindWorn(bool isAtChest) const;
	void MakeRoom(int place);
	bool PutOnBody(Game &game, int hand, int place);
	void PickUp(VR &vr, Game &game, int hand, Clock::time_point now);
	void Switch(Game &game, int hand, Clock::time_point now);
	void Drop(VR &vr, Game &game, int hand, Holster item);
	void GetThrow(int hand, float velocity[3]) const;
	bool IsPrimed(VR &vr, int hand) const;
	void ThrowPrimed(VR &vr, Game &game, int hand);
	void Shoot(VR &vr, Game &game, int hand, Clock::time_point now);
	void ConfirmShots(VR &vr, Game &game, Clock::time_point now);
	void TouchDoors(VR &vr, Game &game, int hand, Clock::time_point now);
	void EjectShells(VR &vr, Clock::time_point now);
	void UpdatePairShots(Clock::time_point now);
	void SearchGround(VR &vr, Game &game, Clock::time_point now);
	void SetItem(HandState &hand, Holster item, void *weapon, int weaponID);
	void Punch(VR &vr, Game &game, int hand);
	void Take(int hand, Holster item, void *weapon, int weaponID, const char *event);
	void TakeSecondPistol(int hand);
	void BlockTrigger(int hand, bool isDrawing = false);
	void UnlockGun(VR &vr, Clock::time_point now);
	bool IsNearSupport(int owner, int hand) const;
	void StartSupport(int owner, int hand);
	int FindOwner(Holster item) const;
	void Log(const char *event, int hand, Holster item) const;
	void RunScript(Game &game, const char *call);

	vr::IVRInput *m_Input = nullptr;
	HandState m_Hands[VrHands::Hand_Count];
	VrBody m_Body;
	State m_State = State::Unmanaged;
	bool m_IsHost = false;
	bool m_ScriptAllowed = false;

	// Of guns, in the controller's raw pose space
	float m_Barrel[3] = { 0.0f, -0.70711f, -0.70711f };
	int m_ActiveHand = VrHands::Hand_Right;
	Holster m_ActiveItem = Holster::None;
	void *m_ActiveWeapon = nullptr;
	Clock::time_point m_ActiveSince;
	void *m_Items[NumItems] = {};
	bool m_HasInventory = false;
	int m_WeaponIDs[NumItems] = {}; // as last seen
	HandState m_FreeStash[NumItems]; // stashed items that are in a holster
	HandState m_Rack[NumWorn]; // long guns on the body that aren't in the inventory
	Clock::time_point m_LastItems; // when the player last had anything
	int m_LastId = 0;

	Request m_Request;
	Clock::time_point m_ReturnAt;
	Clock::time_point m_NextSwitch;
	Clock::time_point m_AttackSince; // the game was told to shoot, and still is
	Clock::time_point m_LastFired;
	Clock::time_point m_LastAttacking;
	Clock::time_point m_UnlockedFor; // m_ActiveSince of the item that was made ready
	Clock::time_point m_NextUnlock;
	int m_RefusedSwitches = 0;

	// Shots of the hand that the game isn't shooting for. The script has to confirm them,
	// because only the server knows how many bullets are left.
	struct Shot
	{
		int id;
		int weaponID;
		float origin[3];
		float muzzle[3];
		float angles[2]; // pitch, yaw
		int hand;
		int itemId;
		Clock::time_point until;
	};
	std::vector<Shot> m_Shots;

	// Empty cases, pump and bolt action guns throw them out a bit later
	struct Shell
	{
		int hand;
		int itemId;
		int weaponID;
		Clock::time_point when;
	};
	std::vector<Shell> m_Shells;

	// Shots of two pistols, one after the other in the order the triggers were pulled
	std::vector<int> m_PairQueue;
	int m_PairHand = -1; // that is shooting right now
	bool m_PairClientShot = false;
	bool m_PairServerShot = false;
	Clock::time_point m_PairStarted;
	Clock::time_point m_PairNext;
	int m_LastShot = 0;
	int m_LostShots = 0;
	Clock::time_point m_ScriptChecked;
	Clock::time_point m_ScriptLoaded;

	bool m_IsAttacking = false;
	bool m_IsSlung = false;
	Clock::time_point m_AttackPausedUntil;
	Clock::time_point m_LastUpdate;
	Clock::time_point m_ShoveUntil;
	Clock::time_point m_NextShove;
	int m_PunchHand = -1; // hit something this frame
};
