#include "vr_grab.h"
#include "vr.h"
#include <Windows.h>
#include "sdk.h"
#include "game.h"
#include "hooks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace
{
	// The sling, relative to the neck. Matches SlingPlace in vr_player.cpp.
	// Pulled that long before the item was there, the player already wants to shoot
	constexpr auto EarlyTrigger = std::chrono::milliseconds(1200);
	constexpr auto ShortLoss = std::chrono::milliseconds(400);
	constexpr auto TriggerDelay = std::chrono::milliseconds(180);
	constexpr float SlingGrip[3] = { 0.06f, -0.42f, -0.17f };
	constexpr float SlingReach = 0.19f;
	constexpr float SlingSpeed = 1.3f;  // meters per second
	constexpr float SlingLength = 0.95f; // meters

	constexpr auto ReleaseTolerance = std::chrono::milliseconds(200);
	// Throwing has to happen right away
	constexpr auto ThrowTolerance = std::chrono::milliseconds(50);
	constexpr float ThrowSpeed = 1.6f; // meters per second
	constexpr float ThrowBoost = 1.5f;
	constexpr float MinDropSpeed = 0.7f; // slower movements just drop it
	constexpr auto ThrowWindow = std::chrono::milliseconds(110);
	// A hand that reaches its holster this long after pressing the grip still counts, and so
	// does one that just left it when letting go. Tracking is poor behind the head.
	constexpr auto EarlyPress = std::chrono::milliseconds(1200);
	constexpr auto LateRelease = std::chrono::milliseconds(500);
	constexpr auto DrawTimeout = std::chrono::milliseconds(500);
	constexpr auto PickupTimeout = std::chrono::milliseconds(500); // after the last try
	constexpr auto PickupInterval = std::chrono::milliseconds(90);
	constexpr float ReachSpeed = 0.35f; // meters per second
	constexpr auto ReachTime = std::chrono::milliseconds(600);
	constexpr auto BodyDelay = std::chrono::milliseconds(220);
	constexpr auto PickupPriority = std::chrono::milliseconds(300); // before the other hand may interrupt

	// Center of the palm in the controller's raw pose space, in meters
	constexpr float Palm[3] = { 0.0f, -0.01f, 0.09f };

	// Distance between the palms for passing an item to the other hand, in meters
	constexpr float PassDistance = 0.20f;
	constexpr float SecondPistolDistance = 0.13f;
	constexpr auto SecondPistolDelay = std::chrono::milliseconds(400);

	// Where the other hand can hold a gun, measured from the grip along the barrel, and a
	// melee weapon, along its handle in both directions
	constexpr float SupportGunStart = 0.08f;
	constexpr float SupportGunEnd = 0.70f;
	constexpr float SupportMeleeEnd = 0.85f;
	constexpr float SupportDistance = 0.17f;
	constexpr float MinSupportSpan = 0.08f;

	// Time for a new item to show up before going back to the gun in the other hand. It can
	// only be drawn there after the game has shown it once. Melee weapons stay active: a shot
	// waits for the gun to be ready, but a swing would be lost.
	constexpr auto ShowItemTime = std::chrono::milliseconds(400);
	constexpr auto SwitchTimeout = std::chrono::milliseconds(600);
	constexpr auto SwapTimeout = std::chrono::milliseconds(1000);
	constexpr int MaxFailedSwitches = 3;
	constexpr auto RefusedInterval = std::chrono::seconds(3);
	constexpr auto MinAttackTime = std::chrono::milliseconds(120);
	constexpr auto AttackGap = std::chrono::milliseconds(45);
	// Both hands count as shooting at once if one did so within this time
	constexpr auto BothHandsTime = std::chrono::milliseconds(400);
	// Guns that the game doesn't shoot are reloaded by the script
	constexpr auto ReloadTime = std::chrono::milliseconds(2300);
	constexpr int ReloadSignal = 40000;
	constexpr auto SwingTime = std::chrono::milliseconds(1500);
	// Hands are checked against doors this often, and only if they moved this far (game units)
	constexpr auto TouchInterval = std::chrono::milliseconds(50);
	constexpr float TouchDistance = 1.0f;

	// Directions in the controller's raw pose space. Guns point 45 degrees down from it, a
	// handle sticks out of the fist on the side of the thumb.
	constexpr float BarrelDirection[3] = { 0.0f, -0.70711f, -0.70711f };
	constexpr float HandleDirection[3] = { 0.0f, 0.598f, -0.801f };

	// A hand has to slow down to this between two shoves, in meters per second
	constexpr float ShoveRearmSpeed = 1.0f;
	constexpr auto ShoveDuration = std::chrono::milliseconds(120);
	constexpr auto ShoveInterval = std::chrono::milliseconds(450);
	// Drawing, storing and throwing items are fast movements too
	constexpr auto ShoveGrabDelay = std::chrono::milliseconds(400);

	Holster HolsterForWeapon(int weaponID)
	{
		switch (weaponID)
		{
		case C_WeaponCSBase::UZI:
		case C_WeaponCSBase::PUMPSHOTGUN:
		case C_WeaponCSBase::AUTOSHOTGUN:
		case C_WeaponCSBase::M16A1:
		case C_WeaponCSBase::HUNTING_RIFLE:
		case C_WeaponCSBase::MAC10:
		case C_WeaponCSBase::SHOTGUN_CHROME:
		case C_WeaponCSBase::SCAR:
		case C_WeaponCSBase::SNIPER_MILITARY:
		case C_WeaponCSBase::SPAS:
		case C_WeaponCSBase::GRENADE_LAUNCHER:
		case C_WeaponCSBase::AK47:
		case C_WeaponCSBase::MP5:
		case C_WeaponCSBase::SG552:
		case C_WeaponCSBase::AWP:
		case C_WeaponCSBase::SCOUT:
		case C_WeaponCSBase::M60:
			return Holster::Primary;
		case C_WeaponCSBase::PISTOL:
		case C_WeaponCSBase::MAGNUM:
		case C_WeaponCSBase::MELEE:
		case C_WeaponCSBase::CHAINSAW:
			return Holster::Secondary;
		case C_WeaponCSBase::MOLOTOV:
		case C_WeaponCSBase::PIPE_BOMB:
		case C_WeaponCSBase::VOMITJAR:
			return Holster::Throwable;
		case C_WeaponCSBase::FIRST_AID_KIT:
		case C_WeaponCSBase::DEFIBRILLATOR:
		case C_WeaponCSBase::AMMO_PACK:
		case C_WeaponCSBase::INCENDIARY_AMMO:
		case C_WeaponCSBase::FRAG_AMMO:
			return Holster::Medkit;
		case C_WeaponCSBase::PAIN_PILLS:
		case C_WeaponCSBase::ADRENALINE:
			return Holster::Pills;
		default:
			return Holster::None;
		}
	}

	bool IsCarriedProp(int weaponID)
	{
		switch (weaponID)
		{
		case C_WeaponCSBase::GASCAN:
		case C_WeaponCSBase::PROPANE_TANK:
		case C_WeaponCSBase::OXYGEN_TANK:
		case C_WeaponCSBase::GNOME_CHOMPSKI:
		case C_WeaponCSBase::COLA_BOTTLES:
		case C_WeaponCSBase::FIREWORKS_BOX:
			return true;
		default:
			return false;
		}
	}

	// How fast a gun shoots when the script does it, 0 if it can't
	struct FireRate
	{
		int milliseconds;
		bool isAutomatic;
		float spread; // degrees
	};
	FireRate GetFireRate(int weaponID)
	{
		switch (weaponID)
		{
		case C_WeaponCSBase::PISTOL: return { 150, false, 1.5f };
		case C_WeaponCSBase::MAGNUM: return { 150, false, 1.25f };
		case C_WeaponCSBase::UZI: return { 63, true, 1.0f };
		case C_WeaponCSBase::MAC10: return { 63, true, 1.2f };
		case C_WeaponCSBase::MP5: return { 75, true, 1.1f };
		case C_WeaponCSBase::M16A1: return { 88, true, 0.4f };
		case C_WeaponCSBase::AK47: return { 130, true, 1.0f };
		case C_WeaponCSBase::SCAR: return { 70, true, 0.35f };
		case C_WeaponCSBase::SG552: return { 83, true, 0.4f };
		case C_WeaponCSBase::M60: return { 110, true, 1.0f };
		case C_WeaponCSBase::PUMPSHOTGUN: return { 900, true, 0.8f };
		case C_WeaponCSBase::SHOTGUN_CHROME: return { 900, true, 0.8f };
		case C_WeaponCSBase::AUTOSHOTGUN: return { 250, true, 0.8f };
		case C_WeaponCSBase::SPAS: return { 250, true, 0.75f };
		case C_WeaponCSBase::HUNTING_RIFLE: return { 250, false, 0.1f };
		case C_WeaponCSBase::SNIPER_MILITARY: return { 250, false, 0.5f };
		case C_WeaponCSBase::AWP: return { 1050, false, 0.1f };
		case C_WeaponCSBase::SCOUT: return { 900, false, 0.1f };
		default: return { 0, false, 0.0f };
		}
	}

	void TransformPoint(const HandMatrix &matrix, const float in[3], float out[3])
	{
		for (int row = 0; row < 3; ++row)
			out[row] = matrix.m[row][0] * in[0] + matrix.m[row][1] * in[1] + matrix.m[row][2] * in[2] + matrix.m[row][3];
	}

	float Dot(const float a[3], const float b[3])
	{
		return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
	}

	void Rotate(const float matrix[3][3], const float in[3], float out[3])
	{
		for (int row = 0; row < 3; ++row)
			out[row] = Dot(matrix[row], in);
	}

	float Subtract(const float a[3], const float b[3], float out[3])
	{
		for (int i = 0; i < 3; ++i)
			out[i] = a[i] - b[i];
		return std::sqrt(Dot(out, out));
	}
}

void VrGrab::Init(vr::IVRInput *input)
{
	m_Input = input;
	HandState &left = m_Hands[VrHands::Hand_Left];
	HandState &right = m_Hands[VrHands::Hand_Right];
	input->GetActionHandle("/actions/main/in/GrabLeft", &left.grabAction);
	input->GetActionHandle("/actions/main/in/GrabRight", &right.grabAction);
	input->GetActionHandle("/actions/main/in/SecondaryAttack", &left.triggerAction);
	input->GetActionHandle("/actions/main/in/PrimaryAttack", &right.triggerAction);
	input->GetActionHandle("/actions/main/in/TriggerPullLeft", &left.pullAction);
	input->GetActionHandle("/actions/main/in/TriggerPullRight", &right.pullAction);
	input->GetActionHandle("/actions/base/out/vibration_left", &left.hapticAction);
	input->GetActionHandle("/actions/base/out/vibration_right", &right.hapticAction);
}

void VrGrab::Reset()
{
	m_State = State::Unmanaged;
	m_IsHost = false;
	m_Request = Request();
	m_Shots.clear();
	m_Shells.clear();
	m_ScriptChecked = m_ScriptLoaded = Clock::time_point();
	m_LostShots = 0;
	for (HandState &hand : m_Hands)
		hand.ClearItem();
	for (HandState &stash : m_FreeStash)
		stash.ClearItem();
	for (HandState &worn : m_Rack)
		worn.ClearItem();
}

bool VrGrab::IsGun(int weaponID)
{
	return HolsterForWeapon(weaponID) == Holster::Primary
		|| weaponID == C_WeaponCSBase::PISTOL
		|| weaponID == C_WeaponCSBase::MAGNUM
		|| weaponID == C_WeaponCSBase::CHAINSAW;
}

bool VrGrab::IsHandEmpty() const
{
	return m_State == State::Managed && !IsActive(VrHands::Hand_Left) && !IsActive(VrHands::Hand_Right);
}

int VrGrab::GetSettledSlot() const
{
	return m_ActiveItem != Holster::None && Clock::now() - m_ActiveSince > std::chrono::milliseconds(120) ? static_cast<int>(m_ActiveItem) : 0;
}

bool VrGrab::GetStored(Holster slot, bool isExtra, Stored &stored) const
{
	if (m_State == State::Unmanaged || !m_HasInventory)
		return false;
	const int index = static_cast<int>(slot) - 1;
	if (isExtra)
	{
		stored.weapon = m_FreeStash[index].weapon;
		stored.itemId = m_FreeStash[index].id;
		return m_FreeStash[index].item != Holster::None;
	}
	stored.weapon = m_Items[index];
	stored.itemId = 0;
	return m_Items[index] && FindOwner(slot) < 0;
}

int VrGrab::GetInventoryPlace() const
{
	if (!m_HasInventory || !m_Items[static_cast<int>(Holster::Primary) - 1] || FindOwner(Holster::Primary) >= 0)
		return -1;
	const int place = m_IsSlung ? OnChest : OnBack;
	if (m_Rack[place].item == Holster::None)
		return place;
	const int other = m_IsSlung ? OnBack : OnChest;
	return m_Rack[other].item == Holster::None ? other : Spare;
}

int VrGrab::FindWorn(bool isAtChest) const
{
	for (const int place : { isAtChest ? OnChest : OnBack, isAtChest ? OnBack : OnChest, Spare })
	{
		if (HasWorn(place))
			return place;
	}
	return -1;
}

bool VrGrab::GetWorn(int place, Stored &stored) const
{
	if (m_State == State::Unmanaged || !m_HasInventory || !HasWorn(place))
		return false;
	const HandState &worn = m_Rack[place];
	stored.weapon = worn.item != Holster::None ? worn.weapon : m_Items[static_cast<int>(Holster::Primary) - 1];
	stored.itemId = worn.id;
	return true;
}

// Another long gun has come into the inventory, and the script took out the one before
void VrGrab::MakeRoom(int place)
{
	constexpr int slot = static_cast<int>(Holster::Primary) - 1;
	void *before = m_Request.itemsBefore[slot];
	if (place < 0 || !before || before == m_Items[slot])
		return;
	HandState &worn = m_Rack[place];
	worn.ClearItem();
	SetItem(worn, Holster::Primary, before, m_Request.weaponBefore);
	Log(place == OnChest ? "keeps on the chest" : "keeps on the back", m_Request.hand, Holster::Primary);
}

// Puts the long gun of a hand on the body. False if that place is taken.
bool VrGrab::PutOnBody(Game &game, int handIndex, int place)
{
	HandState &hand = m_Hands[handIndex];
	if (HasWorn(place))
		return false;
	if (hand.isStashed)
	{
		char call[80];
		snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.Park,%d,1)", place);
		RunScript(game, call);
		m_Rack[place].MoveItemFrom(hand);
		m_Rack[place].isStashed = false;
	}
	else
	{
		m_IsSlung = place == OnChest;
	}
	return true;
}

int VrGrab::FindOwner(Holster item) const
{
	if (item == Holster::None)
		return -1;
	for (int i = 0; i < VrHands::Hand_Count; ++i)
	{
		if (m_Hands[i].item == item && !m_Hands[i].isStashed)
			return i;
	}
	return -1;
}

bool VrGrab::IsActive(int handIndex) const
{
	const HandState &hand = m_Hands[handIndex];
	const HandState &owner = hand.hasSecondPistol ? m_Hands[1 - handIndex] : hand;
	// While two items of the same slot trade places, the slot alone doesn't say which one it is
	return owner.item != Holster::None && owner.item == m_ActiveItem && !owner.isStashed && owner.weapon == m_ActiveWeapon;
}

int VrGrab::GetSettledItemId() const
{
	const int owner = GetSettledSlot() ? FindOwner(m_ActiveItem) : -1;
	return owner >= 0 && IsActive(owner) && m_Request.type == Request::None ? m_Hands[owner].id : 0;
}

void VrGrab::Vibrate(int hand, float seconds, float amplitude) const
{
	m_Input->TriggerHapticVibrationAction(m_Hands[hand].hapticAction, 0.0f, seconds, 120.0f, amplitude, vr::k_ulInvalidInputValueHandle);
}

void VrGrab::RunScript(Game &game, const char *call)
{
	// Both commands need sv_cheats by default
	if (!m_ScriptAllowed)
		m_ScriptAllowed = game.AllowCheatCommand("script") && game.AllowCheatCommand("script_execute");
	if (!m_ScriptAllowed)
		return;

	// Defines the functions, does nothing if that was already done on this map
	// The game reads and compiles the whole file for that, so not every time
	const Clock::time_point now = Clock::now();
	if (now - m_ScriptLoaded > std::chrono::seconds(1))
	{
		m_ScriptLoaded = now;
		game.ClientCmd_Unrestricted("script_execute l4d2vr");
	}
	game.ClientCmd_Unrestricted(call);
}

bool VrGrab::UpdateHand(VR &vr, int handIndex, Clock::time_point now)
{
	HandState &hand = m_Hands[handIndex];

	// While the headset doesn't see the controller nothing can be said about its buttons. The
	// hand stays where it was, and keeps what it holds.
	if (!vr.m_IsControllerTracked[handIndex])
	{
		hand.justPressed = false;
		hand.lastPressed = hand.pressed ? now : hand.lastPressed;
		hand.released = !hand.pressed;
		memset(hand.velocity, 0, sizeof(hand.velocity));
		return true;
	}

	vr::InputDigitalActionData_t data = {};
	const bool available = m_Input
		&& m_Input->GetDigitalActionData(hand.grabAction, &data, sizeof(data), vr::k_ulInvalidInputValueHandle) == vr::VRInputError_None
		&& data.bActive;
	const bool pressed = available && data.bState;
	hand.justPressed = pressed && !hand.pressed;
	hand.pressed = pressed;
	if (hand.justPressed)
	{
		hand.pressedSince = now;
		hand.triedGround = false;
	}
	if (pressed)
		hand.lastPressed = now;
	const vr::TrackedDevicePose_t &pose = vr.m_ControllerPoses[handIndex];
	HandMatrix controller;
	memcpy(&controller, &pose.mDeviceToAbsoluteTracking, sizeof(controller));
	TransformPoint(controller, Palm, hand.palm);
	for (int row = 0; row < 3; ++row)
		memcpy(hand.rotation[row], controller.m[row], sizeof(hand.rotation[row]));
	memcpy(hand.velocity, pose.vVelocity.v, sizeof(hand.velocity));
	hand.holster = m_Body.FindHolster(hand.palm);
	hand.isAtChest = false;
	if (HasWorn(OnChest) && hand.holster != Holster::Primary && !m_Body.IsBent())
	{
		float local[3];
		m_Body.ToLocal(hand.palm, local);
		const float x = local[0] - SlingGrip[0], y = local[1] - SlingGrip[1], z = local[2] - SlingGrip[2];
		// The pills are right above it
		if (x * x + y * y + z * z < SlingReach * SlingReach && !(hand.holster == Holster::Pills && y > 0.10f))
			hand.holster = Holster::Primary;
		hand.isAtChest = hand.holster == Holster::Primary;
	}

	if (pressed)
	{
		auto &movements = hand.movements;
		movements.erase(std::remove_if(movements.begin(), movements.end(),
			[now](const HandState::Movement &old) { return now - old.when > ThrowWindow; }), movements.end());
		HandState::Movement movement = { now, { hand.velocity[0], hand.velocity[1], hand.velocity[2] } };
		movements.push_back(movement);
	}
	float thrown[3];
	GetThrow(handIndex, thrown);
	hand.released = now - hand.lastPressed > (Dot(thrown, thrown) > ThrowSpeed * ThrowSpeed ? ThrowTolerance : ReleaseTolerance);
	return available;
}

void VrGrab::Draw(Game &game, int hand, Clock::time_point now)
{
	m_Request = Request();
	m_Request.type = Request::Draw;
	m_Request.hand = hand;
	m_Request.item = m_Hands[hand].holster;
	m_Request.until = now + DrawTimeout;

	char command[16];
	snprintf(command, sizeof(command), "slot%d", static_cast<int>(m_Request.item));
	game.ClientCmd_Unrestricted(command);
}

// One that the script keeps
void VrGrab::DrawWorn(Game &game, int hand, int place, Clock::time_point now)
{
	constexpr int slot = static_cast<int>(Holster::Primary) - 1;
	m_Request = Request();
	m_Request.type = Request::Draw;
	m_Request.hand = hand;
	m_Request.item = Holster::Primary;
	m_Request.isSwap = true;
	m_Request.place = place;
	m_Request.wornPlace = GetInventoryPlace();
	m_Request.until = now + SwapTimeout;
	memcpy(m_Request.itemsBefore, m_Items, sizeof(m_Items));
	m_Request.weaponBefore = m_WeaponIDs[slot];
	char call[80];
	snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.Unpark,%d,%d)", place, m_Request.wornPlace);
	RunScript(game, call);
}

void VrGrab::PickUp(VR &vr, Game &game, int hand, Clock::time_point now)
{
	m_Request = Request();
	m_Request.type = Request::PickUp;
	m_Request.hand = hand;
	m_Request.started = now;
	m_Request.activeBefore = m_ActiveWeapon;
	m_Request.wasPair = vr.m_Fit.IsPair();
	m_Request.weaponBefore = m_WeaponIDs[static_cast<int>(Holster::Primary) - 1];
	memcpy(m_Request.itemsBefore, m_Items, sizeof(m_Items));
	m_Hands[hand].triedGround = true;
	SearchGround(vr, game, now);
}

void VrGrab::SearchGround(VR &vr, Game &game, Clock::time_point now)
{
	m_Request.nextTry = now + PickupInterval;
	m_Request.until = now + PickupTimeout;

	const HandState &other = m_Hands[1 - m_Request.hand];
	const int keep = m_HasInventory && !other.isStashed ? static_cast<int>(other.item) : 0;
	// It's missing for a moment while the script tries
	if (m_Items[static_cast<int>(Holster::Primary) - 1])
		m_Request.wornPlace = GetInventoryPlace();
	float position[3];
	TransformPoint(vr.m_TrackingToWorld, m_Hands[m_Request.hand].palm, position);
	// On its way it only takes what it's at already
	const HandState &hand = m_Hands[m_Request.hand];
	const bool isMoving = Dot(hand.velocity, hand.velocity) > ReachSpeed * ReachSpeed && now - hand.pressedSince < ReachTime;
	char call[128];
	snprintf(call, sizeof(call), "script ::L4D2VR.Grab(%.1f,%.1f,%.1f,%d,%d,%.1f)", position[0], position[1], position[2], keep, m_Request.wornPlace, isMoving ? 6.5f : 1000.0f);
	RunScript(game, call);
}

void VrGrab::Switch(Game &game, int hand, Clock::time_point now)
{
	const HandState &owner = m_Hands[m_Hands[hand].hasSecondPistol ? 1 - hand : hand];
	m_Request = Request();
	m_Request.type = Request::Switch;
	m_Request.hand = hand;
	m_Request.item = owner.item;
	m_Request.isSwap = owner.isStashed;
	m_Request.isNew = !owner.weapon;
	m_Request.until = now + (owner.isStashed ? SwapTimeout : SwitchTimeout);
	memcpy(m_Request.itemsBefore, m_Items, sizeof(m_Items));
	m_Request.weaponBefore = m_WeaponIDs[static_cast<int>(m_Request.item) - 1];

	char call[80];
	if (m_Request.isSwap && m_Request.item == Holster::Primary && GetInventoryPlace() >= 0)
	{
		m_Request.wornPlace = GetInventoryPlace();
		snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.Park,%d,0)", m_Request.wornPlace);
		RunScript(game, call);
	}
	snprintf(call, sizeof(call), "script ::L4D2VR.%s(%d)", owner.isStashed ? "Equip" : "Switch", static_cast<int>(m_Request.item));
	RunScript(game, call);
}

// The hand slows down while the fingers open, so the fastest moment just before that counts.
void VrGrab::GetThrow(int hand, float velocity[3]) const
{
	velocity[0] = velocity[1] = velocity[2] = 0.0f;
	for (const HandState::Movement &movement : m_Hands[hand].movements)
	{
		if (Dot(movement.velocity, movement.velocity) > Dot(velocity, velocity))
			memcpy(velocity, movement.velocity, sizeof(movement.velocity));
	}
}

// Whether it goes off when the hand lets go of it
bool VrGrab::IsPrimed(VR &vr, int handIndex) const
{
	const HandState &hand = m_Hands[handIndex];
	if (hand.item != Holster::Throwable || !IsActive(handIndex))
		return false;
	return vr.m_Touch.IsLit(vr, handIndex) || (!vr.m_Touch.IsUsedByTouch(vr, handIndex) && hand.isTriggerPressed);
}

// The game throws when the attack button is let go, but always at the same speed to where the
// player looks. The script gives it the hand's.
void VrGrab::ThrowPrimed(VR &vr, Game &game, int hand)
{
	const HandMatrix &toWorld = vr.m_TrackingToWorld;
	float v[3], position[3], velocity[3];
	GetThrow(hand, v);
	const float speed = std::sqrt(Dot(v, v));
	// Things fall twice as fast in the game
	const float boost = speed < MinDropSpeed ? 0.0f : ThrowBoost;
	TransformPoint(toWorld, m_Hands[hand].palm, position);
	for (int row = 0; row < 3; ++row)
		velocity[row] = Dot(toWorld.m[row], v) * boost;
	Game::logMsg("[Grab] threw at %.1f m/s", speed);
	char call[160];
	snprintf(call, sizeof(call), "script ::L4D2VR.ThrowPrimed(%.1f,%.1f,%.1f,%.1f,%.1f,%.1f)",
		position[0], position[1], position[2], velocity[0], velocity[1], velocity[2]);
	RunScript(game, call);
}

void VrGrab::Drop(VR &vr, Game &game, int hand, Holster item)
{
	const HandMatrix &toWorld = vr.m_TrackingToWorld;
	float v[3];
	GetThrow(hand, v);
	const float speed = std::sqrt(Dot(v, v));
	if (speed < MinDropSpeed)
		v[0] = v[1] = v[2] = 0.0f;
	Game::logMsg("[Grab] let go at %.1f m/s", speed);
	float position[3];
	float velocity[3];
	TransformPoint(toWorld, m_Hands[hand].palm, position);
	for (int row = 0; row < 3; ++row)
		velocity[row] = Dot(toWorld.m[row], v);

	// It keeps pointing where the hand did
	const HandMatrix held = vr.GetHeldTransform(hand);
	float forward[3], up[3];
	for (int row = 0; row < 3; ++row)
	{
		forward[row] = -held.m[row][1] - held.m[row][2];
		up[row] = held.m[row][1] - held.m[row][2];
	}
	QAngle angles;
	QAngle::VectorAngles(Vector(forward[0], forward[1], forward[2]), Vector(up[0], up[1], up[2]), angles);

	char call[240];
	snprintf(call, sizeof(call), "script ::L4D2VR.%s(%d,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f)",
		m_Hands[hand].isStashed ? "DropStashed" : "Drop", static_cast<int>(item),
		position[0], position[1], position[2], velocity[0], velocity[1], velocity[2], angles.x, angles.y, angles.z);
	RunScript(game, call);
}

static const char *GetMuzzleFlash(int weaponID)
{
	// The same ones the viewmodels use
	switch (weaponID)
	{
	case C_WeaponCSBase::PISTOL:
	case C_WeaponCSBase::MAGNUM:
		return "weapon_muzzle_flash_pistol_FP";
	case C_WeaponCSBase::UZI:
	case C_WeaponCSBase::MP5:
		return "weapon_muzzle_flash_smg_FP";
	case C_WeaponCSBase::MAC10:
		return "weapon_muzzle_flash_smg_silenced_FP";
	case C_WeaponCSBase::PUMPSHOTGUN:
	case C_WeaponCSBase::SHOTGUN_CHROME:
		return "weapon_muzzle_flash_shotgun_FP";
	case C_WeaponCSBase::AUTOSHOTGUN:
	case C_WeaponCSBase::SPAS:
		return "weapon_muzzle_flash_autoshotgun_FP";
	case C_WeaponCSBase::HUNTING_RIFLE:
	case C_WeaponCSBase::SNIPER_MILITARY:
	case C_WeaponCSBase::AWP:
	case C_WeaponCSBase::SCOUT:
		return "weapon_muzzle_flash_huntingrifle_FP";
	default:
		return "weapon_muzzle_flash_assaultrifle_FP";
	}
}

struct GunSound
{
	const char *wave;
	float volume;
};

// From scripts/game_sounds_weapons.txt
static GunSound GetGunSound(int weaponID)
{
	switch (weaponID)
	{
	case C_WeaponCSBase::PISTOL: return { ")weapons/pistol/gunfire/pistol_fire.wav", 0.7f };
	case C_WeaponCSBase::MAGNUM: return { ")weapons/magnum/gunfire/magnum_shoot.wav", 1.0f };
	case C_WeaponCSBase::UZI: return { ")weapons/SMG/gunfire/smg_fire_1.wav", 1.0f };
	case C_WeaponCSBase::MAC10: return { ")weapons/SMG_silenced/gunfire/smg_fire_1.wav", 1.0f };
	case C_WeaponCSBase::MP5: return { ")weapons/mp5Navy/gunfire/mp5-1.wav", 1.0f };
	case C_WeaponCSBase::M16A1: return { ")weapons/rifle/gunfire/rifle_fire_1.wav", 1.0f };
	case C_WeaponCSBase::AK47: return { ")weapons/rifle_ak47/gunfire/rifle_fire_1.wav", 0.7f };
	case C_WeaponCSBase::SCAR: return { ")weapons/rifle_desert/gunfire/rifle_fire_1.wav", 1.0f };
	case C_WeaponCSBase::SG552: return { ")weapons/sg552/gunfire/sg552-1.wav", 1.0f };
	case C_WeaponCSBase::M60: return { ")weapons/machinegun_m60/gunfire/machinegun_fire_1.wav", 1.0f };
	case C_WeaponCSBase::PUMPSHOTGUN: return { ")weapons/shotgun/gunfire/shotgun_fire_1.wav", 0.75f };
	case C_WeaponCSBase::SHOTGUN_CHROME: return { ")weapons/shotgun_chrome/gunfire/shotgun_fire_1.wav", 1.0f };
	case C_WeaponCSBase::AUTOSHOTGUN: return { ")weapons/auto_shotgun/gunfire/auto_shotgun_fire_1.wav", 1.0f };
	case C_WeaponCSBase::SPAS: return { ")weapons/auto_shotgun_spas/gunfire/shotgun_fire_1.wav", 1.0f };
	case C_WeaponCSBase::HUNTING_RIFLE: return { ")weapons/hunting_rifle/gunfire/hunting_rifle_fire_1.wav", 1.0f };
	case C_WeaponCSBase::SNIPER_MILITARY: return { ")weapons/sniper_military/gunfire/sniper_military_fire_1.wav", 0.85f };
	case C_WeaponCSBase::AWP: return { ")weapons/awp/gunfire/awp1.wav", 1.0f };
	case C_WeaponCSBase::SCOUT: return { ")weapons/scout/gunfire/scout_fire-1.wav", 1.0f };
	default: return { nullptr, 0.0f };
	}
}

static const char *GetShellCasing(int weaponID)
{
	switch (weaponID)
	{
	case C_WeaponCSBase::PISTOL:
	case C_WeaponCSBase::MAC10:
		return "weapon_shell_casing_9mm_L4D2_fp";
	case C_WeaponCSBase::MAGNUM:
		return "weapon_shell_casing_desert_eagle_fp";
	case C_WeaponCSBase::UZI:
	case C_WeaponCSBase::MP5:
		return "weapon_shell_casing_9mm_fp";
	case C_WeaponCSBase::PUMPSHOTGUN:
	case C_WeaponCSBase::SHOTGUN_CHROME:
		return "weapon_shell_casing_shotgun_L4D2_Orange_fp";
	case C_WeaponCSBase::AUTOSHOTGUN:
	case C_WeaponCSBase::SPAS:
		return "weapon_shell_casing_shotgun_L4D2_Red_fp";
	case C_WeaponCSBase::M16A1:
	case C_WeaponCSBase::SCAR:
		return "weapon_shell_casing_rifle_fp";
	case C_WeaponCSBase::AK47:
		return "weapon_shell_casing_rifle_L4D2_fp";
	case C_WeaponCSBase::M60:
		return "weapon_shell_casing_rifle_M60_fp";
	default:
		return "weapon_shell_casing_rifle";
	}
}

static std::chrono::milliseconds GetShellDelay(int weaponID)
{
	switch (weaponID)
	{
	case C_WeaponCSBase::PUMPSHOTGUN:
	case C_WeaponCSBase::SHOTGUN_CHROME:
		return std::chrono::milliseconds(300);
	case C_WeaponCSBase::AWP:
	case C_WeaponCSBase::SCOUT:
		return std::chrono::milliseconds(500);
	default:
		return std::chrono::milliseconds(0);
	}
}

// Where the item of a hand is drawn right now
bool VrGrab::PoseItem(VR &vr, int hand, const VrFit::Model *&model, VrFit::Part &part, std::vector<HandMatrix> &bones) const
{
	model = vr.m_Fit.GetItemModel(GetItemId(hand));
	part = model && model->isPair ? vr.m_Fit.GetPairPart(m_Hands[hand].hasSecondPistol) : VrFit::Part::All;
	return model && vr.m_Fit.Pose(*model, true, vr.GetHeldTransform(hand), hand == VrHands::Hand_Left, true, part, bones);
}

bool VrGrab::GetMuzzle(VR &vr, int hand, float muzzle[3]) const
{
	const VrFit::Model *model;
	VrFit::Part part;
	std::vector<HandMatrix> bones;
	HandMatrix attachment;
	if (!PoseItem(vr, hand, model, part, bones) || !VrFit::GetAttachment(model->muzzle[part == VrFit::Part::LeftGun ? 1 : 0], bones, attachment))
		return false;
	for (int row = 0; row < 3; ++row)
		muzzle[row] = attachment.m[row][3];
	return true;
}

bool VrGrab::HasPair(const VR &vr) const
{
	const HandState &hand = m_Hands[m_ActiveHand];
	return m_State == State::Managed && vr.m_Fit.IsPair() && hand.GetSlot() == Holster::Secondary && IsActive(m_ActiveHand)
		&& (hand.isGun || hand.hasSecondPistol);
}

bool VrGrab::OnPairShot(VR &vr, bool isServer, float muzzle[3])
{
	if (!HasPair(vr))
		return false;
	(isServer ? m_PairServerShot : m_PairClientShot) = true;
	if (isServer || !GetMuzzle(vr, m_ActiveHand, muzzle))
		return false;

	vr.m_Fit.OnPairShot(m_Hands[m_ActiveHand].hasSecondPistol);
	m_Shells.push_back({ m_ActiveHand, GetItemId(m_ActiveHand), C_WeaponCSBase::PISTOL, Clock::now() });
	return true;
}

void VrGrab::UpdatePairShots(Clock::time_point now)
{
	// The game takes the direction from the weapon hand when it gets to the shot, first on
	// the client and then on the server. Until then nothing may change.
	if (m_PairHand >= 0)
	{
		const auto elapsed = now - m_PairStarted;
		if ((m_PairClientShot && m_PairServerShot) || elapsed > std::chrono::milliseconds(m_PairClientShot || m_PairServerShot ? 100 : 170))
		{
			m_PairHand = -1;
			m_PairNext = now + AttackGap;
		}
	}
	if (m_PairHand < 0 && !m_PairQueue.empty() && now >= m_PairNext)
	{
		m_PairHand = m_PairQueue.front();
		m_PairQueue.erase(m_PairQueue.begin());
		m_PairStarted = now;
		m_PairClientShot = m_PairServerShot = false;
	}
	if (m_PairHand >= 0)
		m_ActiveHand = m_PairHand;
	m_IsAttacking = m_PairHand >= 0;
}

void VrGrab::EjectShells(VR &vr, Clock::time_point now)
{
	size_t kept = 0;
	for (const Shell &shell : m_Shells)
	{
		if (now < shell.when)
		{
			m_Shells[kept++] = shell;
			continue;
		}

		const VrFit::Model *model;
		VrFit::Part part;
		std::vector<HandMatrix> bones;
		HandMatrix port;
		if (GetItemId(shell.hand) != shell.itemId || !PoseItem(vr, shell.hand, model, part, bones)
			|| !VrFit::GetAttachment(model->shell[part == VrFit::Part::LeftGun ? 1 : 0], bones, port))
			continue;

		// MatrixAngles of the engine: the columns are forward, left and up
		constexpr float degrees = 57.29578f;
		const float flat = std::sqrt(port.m[0][0] * port.m[0][0] + port.m[1][0] * port.m[1][0]);
		QAngle angles(std::atan2(-port.m[2][0], flat) * degrees, 0.0f, 0.0f);
		if (flat > 0.001f)
		{
			angles.y = std::atan2(port.m[1][0], port.m[0][0]) * degrees;
			angles.z = std::atan2(port.m[2][1], port.m[2][2]) * degrees;
		}
		else
		{
			angles.y = std::atan2(-port.m[0][1], port.m[1][1]) * degrees;
		}
		Hooks::ShowParticle(GetShellCasing(shell.weaponID), Vector(port.m[0][3], port.m[1][3], port.m[2][3]), angles);
	}
	m_Shells.resize(kept);
}

void VrGrab::Shoot(VR &vr, Game &game, int handIndex, Clock::time_point now)
{
	const HandState &hand = m_Hands[handIndex];
	const HandMatrix &toWorld = vr.m_TrackingToWorld;
	float position[3], direction[3];
	TransformPoint(toWorld, hand.palm, position);
	const HandMatrix held = vr.GetHeldTransform(handIndex);
	for (int row = 0; row < 3; ++row)
		direction[row] = Dot(held.m[row], BarrelDirection);
	const float length = std::sqrt(Dot(direction, direction));
	for (float &value : direction)
		value /= length;

	// From the line of sight, so that it hits what the sight shows
	float sightOrigin[3];
	if (vr.m_Sights.GetShotOrigin(handIndex, vr.GetHeldTransform(handIndex), sightOrigin))
		memcpy(position, sightOrigin, sizeof(position));

	// Without the model the flash is a bit off
	float muzzle[3] = { position[0] + direction[0] * 20.0f, position[1] + direction[1] * 20.0f, position[2] + direction[2] * 20.0f };
	GetMuzzle(vr, handIndex, muzzle);

	m_LastShot = m_LastShot % 30000 + 1;
	const bool isReal = m_LostShots < 5;
	if (isReal)
	{
		constexpr float degrees = 57.29578f;
		const float angle = static_cast<float>(rand()) / RAND_MAX * 6.2832f;
		const float radius = std::sqrt(static_cast<float>(rand()) / RAND_MAX) * GetFireRate(hand.weaponID).spread;
		Shot shot = {};
		shot.id = m_LastShot;
		shot.weaponID = hand.weaponID;
		shot.hand = handIndex;
		shot.itemId = hand.id;
		memcpy(shot.origin, position, sizeof(shot.origin));
		memcpy(shot.muzzle, muzzle, sizeof(shot.muzzle));
		shot.angles[0] = -std::asin(std::clamp(direction[2], -1.0f, 1.0f)) * degrees + std::sin(angle) * radius;
		shot.angles[1] = std::atan2(direction[1], direction[0]) * degrees + std::cos(angle) * radius;
		shot.until = now + std::chrono::milliseconds(250);
		m_Shots.push_back(shot);
	}

	// The script is loaded already, it was needed for taking the item
	char call[255];
	snprintf(call, sizeof(call), "script ::L4D2VR.Shoot(%d,%d,%d,%d,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.4f,%.4f,%.4f)",
		static_cast<int>(hand.item), hand.isStashed ? 1 : 0, (isReal ? 1 : 0) | (vr.m_Reload.IsManual(handIndex) || vr.m_Reload.IsBlocking(hand.weaponID) ? 2 : 0), m_LastShot,
		position[0], position[1], position[2], muzzle[0], muzzle[1], muzzle[2], direction[0], direction[1], direction[2]);
	game.ClientCmd_Unrestricted(call);
	Vibrate(handIndex, 0.03f, 0.6f);
}

void VrGrab::ConfirmShots(VR &vr, Game &game, Clock::time_point now)
{
	if (m_Shots.empty())
		return;

	const int confirmed = game.GetConVarInt("ent_debugkeys");
	size_t kept = 0;
	for (const Shot &shot : m_Shots)
	{
		if (confirmed == -shot.id)
		{
			m_LostShots = 0; // the clip is empty
			if (GetItemId(shot.hand) == shot.itemId)
				vr.m_Reload.OnEmpty(shot.hand);
		}
		else if (confirmed == -shot.id - ReloadSignal)
		{
			m_LostShots = 0;
			if (GetItemId(shot.hand) == shot.itemId)
				m_Hands[shot.hand].reloadStarted = now;
		}
		else if (confirmed == shot.id || (confirmed > shot.id && confirmed - shot.id < 50))
		{
			m_LostShots = 0;
			Hooks::FireBullets(shot.weaponID, Vector(shot.origin[0], shot.origin[1], shot.origin[2]), QAngle(shot.angles[0], shot.angles[1], 0.0f), shot.id & 255,
				Vector(shot.muzzle[0], shot.muzzle[1], shot.muzzle[2]));
			const GunSound sound = GetGunSound(shot.weaponID);
			if (sound.wave)
				Hooks::PlayGunSound(sound.wave, sound.volume);
			Hooks::ShowParticle(GetMuzzleFlash(shot.weaponID), Vector(shot.muzzle[0], shot.muzzle[1], shot.muzzle[2]), QAngle(shot.angles[0], shot.angles[1], 0.0f));
			if (!vr.m_Reload.IsPump(shot.hand))
				m_Shells.push_back({ shot.hand, shot.itemId, shot.weaponID, now + GetShellDelay(shot.weaponID) });
			if (GetItemId(shot.hand) == shot.itemId)
			{
				vr.m_Reload.OnShot(shot.hand);
				vr.m_Feel.OnShot(vr, shot.hand);
				vr.m_Life.OnShot(vr, shot.hand);
			}
		}
		else if (now < shot.until)
		{
			m_Shots[kept++] = shot;
		}
		else
		{
			++m_LostShots;
			if (m_LostShots == 5)
				Game::logMsg("[Grab] shots are not confirmed, the script does the damage");
		}
	}
	m_Shots.resize(kept);
}

void VrGrab::Punch(VR &vr, Game &game, int hand)
{
	float position[3];
	TransformPoint(vr.m_TrackingToWorld, m_Hands[hand].palm, position);
	char call[128];
	snprintf(call, sizeof(call), "script ::L4D2VR.Punch(%.1f,%.1f,%.1f)", position[0], position[1], position[2]);
	RunScript(game, call);
}

void VrGrab::TouchDoors(VR &vr, Game &game, int handIndex, Clock::time_point now)
{
	HandState &hand = m_Hands[handIndex];
	// Melee weapons are for breaking them
	if (hand.wasLost || hand.isMelee || now - hand.lastTouch < TouchInterval)
		return;
	float position[3], offset[3];
	TransformPoint(vr.m_TrackingToWorld, hand.palm, position);
	if (Subtract(position, hand.touch, offset) < TouchDistance)
		return;
	hand.lastTouch = now;
	memcpy(hand.touch, position, sizeof(hand.touch));

	// This happens all the time, so don't read the script's file for it more than needed
	char call[128];
	snprintf(call, sizeof(call), "script ::L4D2VR.Touch(%d,%.1f,%.1f,%.1f)", handIndex, position[0], position[1], position[2]);
	if (now - m_ScriptChecked > std::chrono::seconds(5))
	{
		m_ScriptChecked = now;
		RunScript(game, call);
	}
	else if (m_ScriptAllowed)
	{
		game.ClientCmd_Unrestricted(call);
	}
}

void VrGrab::Log(const char *event, int hand, Holster item) const
{
	float local[3];
	m_Body.ToLocal(m_Hands[hand].palm, local);
	Game::logMsg("[Grab] %s item %d, %s hand at %.2f %.2f %.2f", event, static_cast<int>(item),
		hand == VrHands::Hand_Left ? "left" : "right", local[0], local[1], local[2]);
}

void VrGrab::SetItem(HandState &hand, Holster item, void *weapon, int weaponID)
{
	hand.item = item;
	hand.weapon = weapon;
	hand.isGun = IsGun(weaponID);
	hand.isMelee = weaponID == C_WeaponCSBase::MELEE;
	hand.isChainsaw = weaponID == C_WeaponCSBase::CHAINSAW;
	hand.weaponID = weaponID;
}

void VrGrab::Take(int handIndex, Holster item, void *weapon, int weaponID, const char *event)
{
	HandState &hand = m_Hands[handIndex];
	hand.ClearItem();
	hand.id = ++m_LastId;
	SetItem(hand, item, weapon, weaponID);
	m_ActiveHand = handIndex;
	m_ActiveSince = Clock::now();
	BlockTrigger(handIndex, true);
	Log(event, handIndex, item);
	Vibrate(handIndex, 0.06f, 0.8f);
}

void VrGrab::TakeSecondPistol(int handIndex)
{
	HandState &hand = m_Hands[handIndex];
	hand.ClearItem();
	hand.hasSecondPistol = true;
	BlockTrigger(handIndex, true);
	Log("took second pistol, ", handIndex, Holster::Secondary);
	Vibrate(handIndex, 0.06f, 0.8f);
}

void VrGrab::BlockTrigger(int handIndex, bool isDrawing)
{
	// A controller that isn't seen by the headset for a moment, e.g. behind the back, can
	// miss that the trigger was let go. Without this it would fire until the next pull.
	HandState &hand = m_Hands[handIndex];
	const Clock::time_point now = Clock::now();
	hand.isTriggerBlocked = true;
	hand.isTriggerStale = false;
	hand.blockedPull = hand.pull;
	hand.triggerOpens = Clock::time_point::max();
	if (!isDrawing || !hand.isTriggerDown)
		return;
	// But one that was seen being pulled just now is meant
	const bool isMeant = now - hand.triggerSince < EarlyTrigger;
	if (isMeant)
		hand.triggerOpens = now + TriggerDelay;
	Game::logMsg("[Grab] the trigger is pulled since %.2f s, %.2f%s", std::min(std::chrono::duration<float>(now - hand.triggerSince).count(), 999.0f), hand.pull, isMeant ? "" : ", ignored");
}

bool VrGrab::IsDrawing(int handIndex) const
{
	const HandState &hand = m_Hands[handIndex];
	if (m_State != State::Managed)
		return false;
	if (hand.pressed && hand.holster != Holster::None && hand.GetSlot() == Holster::None)
		return true;
	return hand.GetSlot() != Holster::None && m_ActiveHand == handIndex && Clock::now() - m_ActiveSince < std::chrono::milliseconds(250);
}

void VrGrab::UpdateTriggers(VR &vr)
{
	const Clock::time_point now = Clock::now();
	const bool wasAttacking = m_IsAttacking;
	const bool hasPair = HasPair(vr);
	m_IsAttacking = false;

	for (int i = 0; i < VrHands::Hand_Count; ++i)
	{
		HandState &hand = m_Hands[i];
		vr::InputDigitalActionData_t trigger = {};
		bool pressed = m_Input && m_Input->GetDigitalActionData(hand.triggerAction, &trigger, sizeof(trigger), vr::k_ulInvalidInputValueHandle) == vr::VRInputError_None
			&& trigger.bActive && trigger.bState;
		vr::InputAnalogActionData_t pull = {};
		if (m_Input && m_Input->GetAnalogActionData(hand.pullAction, &pull, sizeof(pull), vr::k_ulInvalidInputValueHandle) == vr::VRInputError_None && pull.bActive)
		{
			hand.pull = pull.x;
			// The click is only sent when it changes. If that was missed, the pull still tells.
			pressed = pressed ? pull.x > 0.15f : pull.x > 0.7f;
		}

		if (!vr.m_IsControllerTracked[i])
		{
			if (!hand.wasLost)
			{
				hand.lostSince = now;
				hand.wasDownWhenLost = hand.isTriggerDown;
				hand.pullWhenLost = hand.pull;
			}
			hand.wasLost = true;
			pressed = false;
		}
		else if (hand.wasLost)
		{
			// Its trigger may have been let go in the meantime
			hand.wasLost = false;
			if (pressed && hand.wasDownWhenLost)
			{
				// Still the same pull, which isn't a new one for what is drawn next
				hand.isTriggerDown = true;
				if (now - hand.lostSince > ShortLoss && std::fabs(hand.pull - hand.pullWhenLost) < 0.02f)
				{
					BlockTrigger(i);
					hand.isTriggerStale = true;
				}
			}
		}
		if (pressed && !hand.isTriggerDown)
			hand.triggerSince = now;
		hand.isTriggerDown = pressed;

		if (hand.isTriggerBlocked)
		{
			// It moves, so there is a finger on it
			if (hand.isTriggerStale && std::fabs(hand.pull - hand.blockedPull) > 0.03f)
				hand.triggerOpens = now;
			// Let go a bit and pulled again is a new pull, even if the game never saw it end
			hand.blockedPull = std::min(hand.blockedPull, hand.pull);
			if (!pressed || hand.pull > hand.blockedPull + 0.1f || now >= hand.triggerOpens)
				hand.isTriggerBlocked = false;
		}
		if (hand.isTriggerBlocked)
			pressed = false;
		const bool justPressed = pressed && !hand.isTriggerPressed;
		hand.isTriggerPressed = pressed;

		if (m_State == State::Unmanaged)
		{
			m_IsAttacking |= pressed && i == VrHands::Hand_Right;
			continue;
		}
		if (m_State == State::Carrying)
		{
			m_IsAttacking |= pressed;
			continue;
		}

		const Holster slot = hand.GetSlot();
		// Melee weapons are swung
		if (slot == Holster::None || hand.isMelee)
			continue;
		if (vr.m_Touch.IsUsedByTouch(vr, i))
		{
			if (vr.m_Touch.IsUsing(vr, i) && IsActive(i))
			{
				m_ActiveHand = i;
				m_IsAttacking = true;
			}
			continue;
		}
		if (vr.m_Reload.NeedsPump(i) || (hand.isChainsaw && !vr.m_Life.IsSawRunning(hand.id)))
		{
			if (justPressed)
			{
				Hooks::PlayGunSound("weapons/ClipEmpty_Rifle.wav", 0.8f);
				Vibrate(i, 0.02f, 0.4f);
			}
			hand.isFiringAside = false;
			hand.attackQueuedUntil = hand.attackUntil = Clock::time_point();
			continue;
		}
		if (!pressed)
			hand.isFiringAside = false;
		if (pressed)
			hand.lastAttack = now;
		if (!IsActive(i))
		{
			// Switching would interrupt the other gun
			const HandState &other = m_Hands[1 - i];
			const FireRate rate = GetFireRate(hand.weaponID);
			if (justPressed && rate.milliseconds > 0 && other.item != Holster::None && other.isGun && now - other.lastAttack < BothHandsTime)
				hand.isFiringAside = true;
			// A swing in the other hand made the melee weapon the active one
			if (pressed && rate.milliseconds > 0 && other.item != Holster::None && other.isMelee && now - other.lastAttack < SwingTime)
				hand.isFiringAside = true;
			if (hand.isFiringAside)
			{
				if (now >= hand.nextShot && (justPressed || rate.isAutomatic))
				{
					hand.wantsShot = true;
					hand.nextShot = now + std::chrono::milliseconds(rate.milliseconds);
				}
				continue;
			}
			if (justPressed)
			{
				hand.wantsSwitch = true;
				hand.attackQueuedUntil = now + std::chrono::milliseconds(1000);
			}
			continue;
		}

		if (hasPair)
		{
			if (justPressed && m_PairQueue.size() < 4)
				m_PairQueue.push_back(i);
			continue;
		}

		if (now < hand.attackQueuedUntil)
		{
			// Pulled while the item wasn't active yet, and maybe let go already
			hand.attackQueuedUntil = Clock::time_point();
			hand.attackUntil = now + MinAttackTime;
		}
		if (justPressed)
		{
			// The other pistol's trigger is still pulled, but this is another shot
			if (wasAttacking && m_ActiveHand != i)
				m_AttackPausedUntil = now + AttackGap;
			hand.attackUntil = std::max(hand.attackUntil, now + AttackGap * 2);
		}
		if (justPressed || (pressed && !m_Hands[1 - i].isTriggerPressed) || now < hand.attackUntil)
			m_ActiveHand = i;
		m_IsAttacking |= pressed || now < hand.attackUntil;
	}

	if (hasPair)
	{
		UpdatePairShots(now);
		return;
	}
	m_PairQueue.clear();
	m_PairHand = -1;

	if (now < m_AttackPausedUntil)
		m_IsAttacking = false;
	UnlockGun(vr, now);
}

void VrGrab::NoteShot()
{
	m_LastFired = Clock::now();
	if (!m_IsAttacking && m_State == State::Managed && m_PairHand < 0 && m_LastFired - m_LastAttacking > std::chrono::milliseconds(250))
		Game::logMsg("[Grab] a shot without the trigger, pull %.2f %.2f", m_Hands[0].pull, m_Hands[1].pull);
}

// A gun that was drawn while the game thought that the trigger was pulled doesn't shoot until it
// has seen it let go, and sometimes it misses that.
void VrGrab::UnlockGun(VR &vr, Clock::time_point now)
{
	if (!m_IsAttacking)
	{
		m_AttackSince = Clock::time_point();
		return;
	}
	m_LastAttacking = now;
	if (m_AttackSince == Clock::time_point())
		m_AttackSince = now;
	const HandState &hand = m_Hands[m_ActiveHand];
	const FireRate rate = GetFireRate(hand.weaponID);
	if (m_State != State::Managed || hand.item == Holster::None || !hand.isGun || rate.milliseconds == 0 || vr.m_Reload.GetClip() <= 0 || now < m_NextUnlock)
		return;
	// Just drawn: the game still shows how that is done, but the gun is in the hand already
	if (m_LastFired < m_ActiveSince && m_UnlockedFor != m_ActiveSince && now - m_ActiveSince < std::chrono::seconds(3) && now - m_AttackSince > std::chrono::milliseconds(40))
	{
		m_UnlockedFor = m_ActiveSince;
		CallScript(*vr.m_Game, "script ::L4D2VR.Run(::L4D2VR.Unlock)");
		return;
	}
	// The others shoot once for every pull
	if (!rate.isAutomatic && m_LastFired >= m_AttackSince)
		return;
	const auto wait = std::chrono::milliseconds(rate.milliseconds + 350);
	if (now - m_AttackSince < std::chrono::milliseconds(450) || now - m_LastFired < wait || now - m_ActiveSince < std::chrono::milliseconds(700))
		return;
	m_NextUnlock = now + std::chrono::milliseconds(900);
	m_AttackPausedUntil = now + AttackGap;
	m_IsAttacking = false;
	m_AttackSince = Clock::time_point();
	Game::logMsg("[Grab] the gun doesn't shoot, weapon %d clip %d pull %.2f, unlocking it", hand.weaponID, vr.m_Reload.GetClip(), hand.pull);
	CallScript(*vr.m_Game, "script ::L4D2VR.Run(::L4D2VR.Unlock)");
}

bool VrGrab::IsNearSupport(int ownerIndex, int handIndex) const
{
	const HandState &owner = m_Hands[ownerIndex];
	const HandState &hand = m_Hands[handIndex];
	if (owner.item != Holster::Primary && !owner.isMelee && !owner.isChainsaw)
		return false;

	float direction[3], offset[3];
	Rotate(owner.rotation, owner.isMelee ? HandleDirection : m_Barrel, direction);
	Subtract(hand.palm, owner.palm, offset);
	float along = Dot(offset, direction);
	const float distance = std::sqrt(std::max(0.0f, Dot(offset, offset) - along * along));
	if (owner.isMelee)
		along = std::fabs(along);
	return distance < SupportDistance && along > (owner.isMelee ? MinSupportSpan : SupportGunStart)
		&& along < (owner.isMelee ? SupportMeleeEnd : SupportGunEnd);
}

void VrGrab::StartSupport(int ownerIndex, int handIndex)
{
	const HandState &owner = m_Hands[ownerIndex];
	HandState &hand = m_Hands[handIndex];
	float offset[3];
	const float length = Subtract(hand.palm, owner.palm, offset);
	if (length < MinSupportSpan)
		return;

	// Remember the direction as seen by the main hand, so that nothing moves right now
	for (int column = 0; column < 3; ++column)
	{
		hand.supportDirection[column] = 0.0f;
		for (int row = 0; row < 3; ++row)
			hand.supportDirection[column] += owner.rotation[row][column] * offset[row] / length;
	}
	float axis[3];
	Rotate(owner.rotation, owner.isMelee ? HandleDirection : m_Barrel, axis);
	hand.supportAlong = Dot(offset, axis);
	hand.isSupporting = true;
	Log("supporting", handIndex, owner.item);
	Vibrate(handIndex, 0.05f, 0.6f);
}

bool VrGrab::GetSupportRotation(int handIndex, float rotation[3][3]) const
{
	const HandState &owner = m_Hands[handIndex];
	const HandState &other = m_Hands[1 - handIndex];
	if (m_State != State::Managed || !other.isSupporting || owner.item == Holster::None)
		return false;

	float from[3], to[3];
	Rotate(owner.rotation, other.supportDirection, from);
	const float length = Subtract(other.palm, owner.palm, to);
	if (length < MinSupportSpan)
		return false;
	for (float &value : to)
		value /= length;

	// Shortest rotation between the two directions
	const float axis[3] = { from[1] * to[2] - from[2] * to[1], from[2] * to[0] - from[0] * to[2], from[0] * to[1] - from[1] * to[0] };
	const float cosine = Dot(from, to);
	if (cosine < -0.9f)
		return false;
	const float k = 1.0f / (1.0f + cosine);
	const float cross[3][3] = { { 0.0f, -axis[2], axis[1] }, { axis[2], 0.0f, -axis[0] }, { -axis[1], axis[0], 0.0f } };
	for (int row = 0; row < 3; ++row)
	{
		for (int column = 0; column < 3; ++column)
			rotation[row][column] = (row == column ? cosine : 0.0f) + cross[row][column] + axis[row] * axis[column] * k;
	}
	return true;
}

void VrGrab::UpdateShove(VR &vr, Game &game, int handIndex, const float headVelocity[3], float minSpeed, int weaponID, Clock::time_point now)
{
	HandState &hand = m_Hands[handIndex];
	const float relative[3] = { hand.velocity[0] - headVelocity[0], hand.velocity[1] - headVelocity[1], hand.velocity[2] - headVelocity[2] };
	float velocity[3], position[3];
	m_Body.ToLocalDirection(relative, velocity);
	m_Body.ToLocal(hand.palm, position);

	const float speed = std::sqrt(velocity[0] * velocity[0] + velocity[1] * velocity[1] + velocity[2] * velocity[2]);
	if (speed < ShoveRearmSpeed)
		hand.canShove = true;
	if (!hand.canShove || minSpeed <= 0.0f || speed < minSpeed || now < m_NextShove)
		return;

	// Swinging these does something else
	if (m_State == State::Unmanaged && handIndex == m_ActiveHand
		&& (weaponID == C_WeaponCSBase::MELEE || HolsterForWeapon(weaponID) == Holster::Throwable))
		return;
	HandState &owner = hand.isSupporting ? m_Hands[1 - handIndex] : hand;
	if (owner.item != Holster::None && owner.isMelee)
	{
		owner.lastAttack = now;
		// The game only swings the active weapon
		if (!IsActive(hand.isSupporting ? 1 - handIndex : handIndex))
			owner.wantsSwitch = true;
		return;
	}
	if (hand.item == Holster::Throwable || m_State == State::Carrying)
		return;

	const Clock::time_point gripChanged = hand.pressed ? hand.pressedSince : hand.lastPressed;
	if (now - gripChanged < ShoveGrabDelay)
		return;

	// In front of the body, and not while pulling the arm back or lowering it
	const bool isInFront = position[2] < -0.18f;
	const bool isPullingBack = velocity[2] > speed * 0.35f;
	const bool isLowering = velocity[1] < speed * -0.85f;
	if (!isInFront || isPullingBack || isLowering)
		return;

	// Only what the hand really touches is hit. The game's own shove hits everything in front,
	// it's used where the script can't be.
	if (m_IsHost && !vr.m_IsGameShoveWanted)
	{
		if (vr.m_Action.Strike(vr, game, handIndex, speed))
		{
			hand.canShove = false;
			m_NextShove = now + ShoveInterval;
		}
		return;
	}

	hand.canShove = false;
	m_ShoveUntil = now + ShoveDuration;
	m_NextShove = now + ShoveInterval;
	m_PunchHand = handIndex;
	Vibrate(handIndex, 0.05f, 0.7f);
	Game::logMsg("[Shove] %s hand, %.1f m/s", handIndex == VrHands::Hand_Left ? "left" : "right", speed);
}

void VrGrab::UpdateRequest(VR &vr, Game &game, int weaponID, Clock::time_point now)
{
	if (m_Request.type == Request::None)
		return;

	HandState &hand = m_Hands[m_Request.hand];
	HandState &other = m_Hands[1 - m_Request.hand];
	const Request::Type type = m_Request.type;

	// The hand may still be on its way
	if (type == Request::PickUp && m_Request.item == Holster::None && hand.pressed
		&& now - hand.pressedSince < EarlyPress && now > m_Request.nextTry)
		SearchGround(vr, game, now);

	if (type == Request::PickUp && m_Request.item == Holster::None)
	{
		if (vr.m_Fit.IsPair() && !m_Request.wasPair && other.item == Holster::Secondary)
		{
			m_Request.type = Request::None;
			TakeSecondPistol(m_Request.hand);
			return;
		}
		// Both pistols are in the other hand. Reaching for anything that isn't there takes one.
		if (vr.m_Fit.IsPair() && other.item == Holster::Secondary && other.isGun && now - m_Request.started > SecondPistolDelay)
		{
			m_Request.type = Request::None;
			TakeSecondPistol(m_Request.hand);
			return;
		}
		if (vr.m_Fit.IsPair() && !m_Request.wasPair)
			m_Request.item = Holster::Secondary;
		for (int i = 0; m_HasInventory && i < NumItems; ++i)
		{
			if (m_Items[i] && m_Items[i] != m_Request.itemsBefore[i])
				m_Request.item = static_cast<Holster>(i + 1);
		}
		if (!m_HasInventory && m_ActiveWeapon && m_ActiveWeapon != m_Request.activeBefore)
			m_Request.item = m_ActiveItem;
	}

	const int slot = static_cast<int>(m_Request.item) - 1;
	bool hasArrived = m_Request.item != Holster::None && m_ActiveItem == m_Request.item;
	// The inventory changes before the active weapon does
	if (hasArrived && m_HasInventory)
		hasArrived = m_ActiveWeapon == m_Items[slot];
	if (hasArrived && m_Request.isSwap)
		hasArrived = m_Items[slot] != m_Request.itemsBefore[slot];
	if (hasArrived)
	{
		m_RefusedSwitches = 0;
		m_Request.type = Request::None;
		if (type == Request::Switch)
		{
			m_ActiveHand = m_Request.hand;
			if (!m_Request.isSwap)
				return;

			// The two items of this slot have traded places
			HandState &owner = hand.hasSecondPistol ? other : hand;
			HandState &rest = hand.hasSecondPistol ? hand : other;
			owner.isStashed = false;
			owner.failedSwitches = 0;
			Log("swapped to", m_Request.hand, m_Request.item);
			SetItem(owner, m_Request.item, m_ActiveWeapon, weaponID);
			m_ActiveSince = now;
			if (rest.item == m_Request.item)
			{
				rest.isStashed = true;
			}
			else if (m_Request.item == Holster::Primary)
			{
				MakeRoom(m_Request.wornPlace);
			}
			else if (m_Request.itemsBefore[slot])
			{
				HandState &stash = m_FreeStash[slot];
				stash.ClearItem();
				SetItem(stash, m_Request.item, m_Request.itemsBefore[slot], m_Request.weaponBefore);
				stash.isStashed = true;
			}
			if (m_Request.isNew && rest.item != Holster::None && rest.isGun && !owner.isGun && !owner.isMelee)
				m_ReturnAt = now + ShowItemTime;
			return;
		}

		if (m_Request.item == Holster::Primary)
		{
			if (m_Request.place >= 0)
				m_Rack[m_Request.place].ClearItem();
			MakeRoom(m_Request.wornPlace);
		}
		// The script has put away the one in the other hand
		if ((type == Request::PickUp || m_Request.place >= 0) && other.item == m_Request.item && !other.isStashed)
		{
			if (m_HasInventory)
			{
				other.isStashed = true;
				m_FreeStash[slot].ClearItem();
			}
			else
			{
				other.ClearItem();
			}
		}
		Take(m_Request.hand, m_Request.item, m_ActiveWeapon, weaponID, type == Request::Draw ? "drew" : "picked up");
		if (other.item != Holster::None && other.isGun && !hand.isGun && !hand.isMelee)
			m_ReturnAt = now + ShowItemTime;
		return;
	}

	if (now > m_Request.until)
	{
		m_Request.type = Request::None;
		if (type == Request::Switch)
		{
			HandState &owner = hand.hasSecondPistol ? other : hand;
			// The game refuses guns without any ammo. Don't ask all the time.
			++m_RefusedSwitches;
			if (m_RefusedSwitches >= MaxFailedSwitches)
				m_NextSwitch = now + RefusedInterval;
			if (m_RefusedSwitches <= MaxFailedSwitches)
				Log("could not switch to", m_Request.hand, m_Request.item);
			if (owner.isStashed && ++owner.failedSwitches >= MaxFailedSwitches)
			{
				Log("could not get back", m_Request.hand, m_Request.item);
				owner.ClearItem();
			}
		}
		else
			Log(type == Request::Draw ? "could not draw" : "found nothing, ", m_Request.hand, m_Request.item);
		if (type == Request::Draw && m_Request.place >= 0)
		{
			HandState &worn = m_Rack[m_Request.place];
			if (++worn.failedSwitches >= 2)
				worn.ClearItem();
			return;
		}
		// Nothing in that holster, maybe something on the ground was meant
		if (type == Request::Draw && hand.pressed && !hand.triedGround)
			PickUp(vr, game, m_Request.hand, now);
	}
}

void VrGrab::UpdateGrip(VR &vr, Game &game, int handIndex, Clock::time_point now)
{
	HandState &hand = m_Hands[handIndex];
	HandState &other = m_Hands[1 - handIndex];
	const bool isFree = hand.item == Holster::None && !hand.hasSecondPistol && !hand.isSupporting;

	if (vr.m_Sights.IsHolding(handIndex))
	{
		if (hand.released)
			vr.m_Sights.Release(vr, handIndex);
		hand.triedGround = true;
		return;
	}
	if (isFree && hand.justPressed && vr.m_Sights.Grab(vr, handIndex))
		return;
	if (vr.m_Radio.IsHolding(handIndex) || (isFree && hand.justPressed && vr.m_Radio.Grab(vr, game, handIndex)))
	{
		hand.triedGround = true;
		return;
	}
	if (vr.m_Fun.IsHolding(handIndex) || (isFree && hand.justPressed && vr.m_Fun.Grab(vr, handIndex)))
	{
		hand.triedGround = true;
		return;
	}
	if (vr.m_Climb.IsHolding(handIndex) || (isFree && hand.justPressed && vr.m_Climb.Grab(vr, handIndex)))
	{
		hand.triedGround = true;
		return;
	}
	if (vr.m_Action.IsHolding(handIndex)
		|| (isFree && hand.justPressed && hand.holster == Holster::None && !IsNearSupport(1 - handIndex, handIndex) && vr.m_Action.Grab(vr, game, handIndex)))
	{
		hand.triedGround = true;
		return;
	}
	// The trigger holds a magazine
	if (vr.m_Reload.IsHandBusy(handIndex) || vr.m_Touch.IsHandBusy(handIndex))
	{
		hand.triedGround = true;
		return;
	}

	if (isFree)
	{
		if (!hand.pressed || now - hand.pressedSince > EarlyPress)
			return;
		const bool isOwnRequest = m_Request.hand == handIndex;
		const bool isSearching = m_Request.type == Request::PickUp && m_Request.item == Holster::None;
		if (IsNearSupport(1 - handIndex, handIndex))
		{
			if (isOwnRequest && isSearching)
				m_Request = Request();
			StartSupport(1 - handIndex, handIndex);
			return;
		}

		const bool isPistolFree = other.item == Holster::Secondary && other.isGun && vr.m_Fit.IsPair();
		float offset[3];
		if (isPistolFree && (hand.holster == Holster::Secondary || Subtract(hand.palm, other.palm, offset) < SecondPistolDistance))
		{
			TakeSecondPistol(handIndex);
			return;
		}

		const bool isInterruptible = isSearching && now - m_Request.started > PickupPriority;
		if (m_Request.type != Request::None && !isOwnRequest && !isInterruptible)
		{
			// Wait for the other hand, without missing this press
			hand.pressedSince = now;
			return;
		}
		if (m_Request.type != Request::None && !isSearching)
			return;

		if ((isSearching || m_Request.type == Request::None) && hand.triedGround && hand.holster == Holster::None && now - hand.pressedSince > BodyDelay
			&& vr.m_Climb.GrabLedge(vr, game, handIndex))
		{
			m_Request = Request();
			return;
		}

		// Nothing on the ground wants to be picked up, maybe a dead body
		if ((isSearching || m_Request.type == Request::None) && hand.triedGround && now - hand.pressedSince > BodyDelay && vr.m_Action.GrabBody(vr, handIndex))
		{
			m_Request = Request();
			return;
		}

		const int slot = static_cast<int>(hand.holster) - 1;
		const int worn = hand.holster == Holster::Primary && m_HasInventory ? FindWorn(hand.isAtChest) : -1;
		if (worn >= 0 && worn != GetInventoryPlace())
		{
			DrawWorn(game, handIndex, worn, now);
		}
		else if (hand.holster != Holster::None && FindOwner(hand.holster) < 0 && (!m_HasInventory || m_Items[slot]))
		{
			Draw(game, handIndex, now);
		}
		else if (hand.holster != Holster::None && m_FreeStash[slot].item != Holster::None)
		{
			m_Request = Request();
			hand.MoveItemFrom(m_FreeStash[slot]);
			hand.id = ++m_LastId;
			hand.weapon = nullptr; // not shown yet
			hand.wantsSwitch = true;
			BlockTrigger(handIndex, true);
			Log("drew stashed", handIndex, hand.item);
			Vibrate(handIndex, 0.06f, 0.8f);
		}
		else if (!(isSearching && isOwnRequest) && !hand.triedGround)
		{
			PickUp(vr, game, handIndex, now);
		}
		return;
	}

	if (hand.item != Holster::None && m_Body.CanStore(hand.item, hand.palm))
		hand.lastStorable = now;
	if (!hand.released)
		return;

	if (hand.isSupporting || hand.hasSecondPistol)
	{
		hand.ClearItem();
		return;
	}
	// The script is just taking it out of the stash
	if (hand.isStashed && m_Request.type == Request::Switch && m_Request.isSwap && m_Request.hand == handIndex)
		return;

	const Holster item = hand.item;
	float offset[3];
	const bool canPass = other.item == Holster::None && !other.hasSecondPistol && other.pressed
		&& (other.isSupporting || Subtract(hand.palm, other.palm, offset) < PassDistance);
	if (item == Holster::Secondary && other.hasSecondPistol)
	{
		// The game can't drop just one of them, the other hand keeps its pistol
		other.MoveItemFrom(hand);
		m_ActiveHand = 1 - handIndex;
	}
	else if (canPass)
	{
		Log("passed", handIndex, item);
		other.MoveItemFrom(hand);
		m_ActiveHand = 1 - handIndex;
		BlockTrigger(1 - handIndex);
		Vibrate(1 - handIndex, 0.06f, 0.8f);
	}
	else if (IsPrimed(vr, handIndex))
	{
		// Too late for the holster
		Log("threw", handIndex, item);
		ThrowPrimed(vr, game, handIndex);
		hand.ClearItem();
		// The game has to let go of it before it takes something else
		m_NextSwitch = now + std::chrono::milliseconds(800);
	}
	else
	{
		const bool isAtBack = now - hand.lastStorable < LateRelease + ReleaseTolerance;
		const bool isLongGun = item == Holster::Primary && m_HasInventory;
		// Behind the shoulder, or in front if there's one already
		if (isLongGun && ((isAtBack && PutOnBody(game, handIndex, OnBack)) || ((isAtBack ? m_HasSling : CanHang(handIndex)) && PutOnBody(game, handIndex, OnChest))))
		{
			Log(isAtBack ? "stored" : "hangs", handIndex, item);
			Vibrate(handIndex, 0.05f, 0.5f);
		}
		else if (isAtBack && !isLongGun)
		{
			Log("stored", handIndex, item);
			Vibrate(handIndex, 0.04f, 0.5f);
			if (hand.isStashed)
				m_FreeStash[static_cast<int>(item) - 1].MoveItemFrom(hand);
		}
		else
		{
			Log("dropped", handIndex, item);
			Drop(vr, game, handIndex, item);
		}
		hand.ClearItem();
		if (other.isSupporting)
			other.ClearItem();
	}
}

// Let go, but not thrown away
bool VrGrab::CanHang(int handIndex) const
{
	const HandState &hand = m_Hands[handIndex];
	if (!m_HasSling || hand.item != Holster::Primary || !hand.isGun)
		return false;
	float v[3], local[3];
	GetThrow(handIndex, v);
	m_Body.ToLocal(hand.palm, local);
	return Dot(v, v) < SlingSpeed * SlingSpeed && Dot(local, local) < SlingLength * SlingLength;
}

void VrGrab::Update(VR &vr, Game &game, void *activeWeapon, int weaponID, void *const items[NumItems])
{
	const Clock::time_point now = Clock::now();
	const float deltaSeconds = std::min(std::chrono::duration<float>(now - m_LastUpdate).count(), 0.1f);
	m_LastUpdate = now;
	const float down = (45.0f + vr.m_Feel.m_GunAngle) / 57.29578f;
	m_Barrel[1] = -std::sin(down);
	m_Barrel[2] = -std::cos(down);

	const vr::TrackedDevicePose_t &hmdPose = vr.m_Poses[vr::k_unTrackedDeviceIndex_Hmd];
	if (hmdPose.bPoseIsValid)
	{
		HandMatrix head;
		memcpy(&head, &hmdPose.mDeviceToAbsoluteTracking, sizeof(head));
		m_Body.Update(head, deltaSeconds);
		m_Body.UpdateLean(head, vr.m_StandingHeight);
	}

	const bool leftAvailable = UpdateHand(vr, VrHands::Hand_Left, now);
	const bool rightAvailable = UpdateHand(vr, VrHands::Hand_Right, now);

	const Holster activeItem = HolsterForWeapon(weaponID);
	if (activeWeapon != m_ActiveWeapon || activeItem != m_ActiveItem)
		m_ActiveSince = now;
	m_ActiveWeapon = activeWeapon;
	m_ActiveItem = activeItem;

	memcpy(m_Items, items, sizeof(m_Items));
	if (activeWeapon && activeItem != Holster::None)
	{
		if (!m_HasInventory && m_Items[static_cast<int>(activeItem) - 1] == activeWeapon)
		{
			Game::logMsg("[Grab] inventory available");
			m_HasInventory = true;
		}
		m_WeaponIDs[static_cast<int>(activeItem) - 1] = weaponID;
	}

	// Dead, the long guns on the body fall down too
	if (std::any_of(std::begin(m_Items), std::end(m_Items), [](const void *item) { return item != nullptr; }))
		m_LastItems = now;
	const bool hasRack = std::any_of(std::begin(m_Rack), std::end(m_Rack), [](const HandState &worn) { return worn.item != Holster::None; });
	if (hasRack && now - m_LastItems > std::chrono::seconds(1))
	{
		for (HandState &worn : m_Rack)
			worn.ClearItem();
		RunScript(game, "script ::L4D2VR.Run(::L4D2VR.DropRack)");
	}

	m_PunchHand = -1;
	if (hmdPose.bPoseIsValid)
	{
		for (int i = 0; i < VrHands::Hand_Count; ++i)
		{
			// Pumping and swallowing are quick movements too
			if (vr.m_Reload.IsHandBusy(i) || vr.m_Touch.IsUsedByTouch(vr, i) || vr.m_Touch.IsHandBusy(i) || vr.m_Climb.IsHolding(i) || vr.m_Fun.IsHolding(i) || vr.m_Radio.IsHolding(i) || (vr.m_Action.IsHolding(i) && !vr.m_Action.HasArm(i)) || (m_Hands[i].isSupporting && vr.m_Reload.NeedsPump(1 - i)))
				continue;
			UpdateShove(vr, game, i, hmdPose.vVelocity.v, vr.m_ShoveSpeed, weaponID, now);
		}
	}

	if (m_PunchHand >= 0 && m_IsHost)
		Punch(vr, game, m_PunchHand);

	if (!m_IsHost || !vr.m_GrabEnabled || (!leftAvailable && !rightAvailable))
	{
		// Lost input for a moment, e.g. while the SteamVR menu is open
		if (m_IsHost && vr.m_GrabEnabled && m_State != State::Unmanaged)
			return;
		m_State = State::Unmanaged;
		m_ActiveHand = vr.m_LeftHanded ? VrHands::Hand_Left : VrHands::Hand_Right;
		return;
	}
	if (m_State == State::Unmanaged)
		Game::logMsg("[Grab] active");
	m_State = IsCarriedProp(weaponID) ? State::Carrying : State::Managed;
	if (m_State == State::Carrying)
	{
		// Needs both hands, everything else goes back into the holsters
		for (int i = 0; i < VrHands::Hand_Count; ++i)
		{
			HandState &hand = m_Hands[i];
			const bool isLongGun = hand.item == Holster::Primary && m_HasInventory;
			if (isLongGun && (PutOnBody(game, i, OnBack) || PutOnBody(game, i, OnChest) || PutOnBody(game, i, Spare)))
				hand.ClearItem();
			if (hand.isStashed)
				m_FreeStash[static_cast<int>(hand.item) - 1].MoveItemFrom(hand);
			hand.ClearItem();
		}
		m_Request = Request();
		return;
	}

	UpdateRequest(vr, game, weaponID, now);

	for (int i = 0; i < VrHands::Hand_Count; ++i)
	{
		if (m_Hands[i].wantsShot && m_ScriptAllowed && m_Hands[i].item != Holster::None)
			Shoot(vr, game, i, now);
		m_Hands[i].wantsShot = false;
	}
	ConfirmShots(vr, game, now);
	EjectShells(vr, now);
	for (int i = 0; i < VrHands::Hand_Count; ++i)
	{
		// Once it's the active weapon the game does it, with its own animation
		HandState &hand = m_Hands[i];
		const float progress = std::chrono::duration<float>(now - hand.reloadStarted).count() / std::chrono::duration<float>(ReloadTime).count();
		hand.reloadProgress = progress < 1.0f && !IsActive(i) ? progress : -1.0f;
		if (IsActive(i))
			hand.reloadStarted = Clock::time_point();
	}

	// Used up, thrown, or taken away by the game
	for (int i = 0; i < VrHands::Hand_Count; ++i)
	{
		HandState &hand = m_Hands[i];
		HandState &other = m_Hands[1 - i];
		if (hand.item != Holster::None && !hand.isStashed && m_Request.type == Request::None)
		{
			const bool isGone = m_HasInventory
				? m_Items[static_cast<int>(hand.item) - 1] != hand.weapon
				: hand.item == m_ActiveItem && hand.weapon != m_ActiveWeapon;
			if (isGone)
			{
				Log("lost", i, hand.item);
				hand.ClearItem();
			}
		}
		if (hand.hasSecondPistol && other.item != Holster::Secondary)
			hand.ClearItem();
		if (hand.isSupporting && other.item == Holster::None)
			hand.ClearItem();
	}

	for (int i = 0; i < VrHands::Hand_Count; ++i)
		UpdateGrip(vr, game, i, now);

	// Keep the game's active weapon in line with what the hands need
	if (m_Request.type == Request::None)
	{
		const int owner = FindOwner(m_ActiveItem);
		int wanted = -1;
		for (int i = 0; i < VrHands::Hand_Count; ++i)
		{
			HandState &hand = m_Hands[i];
			if (hand.wantsSwitch && hand.GetSlot() != Holster::None && !IsActive(i))
				wanted = i;
			hand.wantsSwitch = false;
		}
		if (wanted >= 0)
			m_ReturnAt = Clock::time_point();

		// A gun should always be ready to shoot
		const bool isReturning = m_ReturnAt != Clock::time_point() && now > m_ReturnAt;
		const bool isUnheld = owner < 0 && now - m_ActiveSince > std::chrono::milliseconds(200) && now > m_NextSwitch;
		if (wanted < 0 && (isReturning || isUnheld))
		{
			m_ReturnAt = Clock::time_point();
			for (int i = 0; i < VrHands::Hand_Count; ++i)
			{
				if (m_Hands[i].item != Holster::None && (wanted < 0 || m_Hands[i].isGun))
					wanted = i;
			}
		}
		if (wanted >= 0 && !IsActive(wanted))
		{
			m_NextSwitch = now + SwitchTimeout;
			Switch(game, wanted, now);
		}
		else if (owner >= 0 && !IsActive(m_ActiveHand))
		{
			m_ActiveHand = owner;
		}

		// A holster that still has a stashed item isn't empty
		for (int i = 0; i < NumItems && m_HasInventory && m_Request.type == Request::None && now > m_NextSwitch; ++i)
		{
			if (m_Items[i] || m_FreeStash[i].item == Holster::None)
				continue;
			m_FreeStash[i].ClearItem();
			m_NextSwitch = now + SwapTimeout;
			char call[64];
			snprintf(call, sizeof(call), "script ::L4D2VR.Equip(%d)", i + 1);
			RunScript(game, call);
		}
	}

	for (int i = 0; i < VrHands::Hand_Count; ++i)
	{
		if (!vr.m_Climb.IsHolding(i) && !vr.m_Action.IsHolding(i))
			TouchDoors(vr, game, i, now);
	}

	// Short tick when a hand reaches a holster it could use
	for (int i = 0; i < VrHands::Hand_Count; ++i)
	{
		HandState &hand = m_Hands[i];
		Holster hover = Holster::None;
		if (hand.item != Holster::None)
			hover = m_Body.CanStore(hand.item, hand.palm) ? hand.item : Holster::None;
		else if (!hand.hasSecondPistol && !hand.isSupporting && hand.holster != Holster::None
			&& (!m_HasInventory || (hand.holster == Holster::Primary && FindWorn(hand.isAtChest) >= 0) || m_Items[static_cast<int>(hand.holster) - 1] || m_FreeStash[static_cast<int>(hand.holster) - 1].item != Holster::None))
			hover = hand.holster;
		if (hover != hand.hover && hover != Holster::None)
			Vibrate(i, 0.02f, 0.25f);
		hand.hover = hover;
	}
}
