#pragma once
#include "vr_hands_mesh.h"

#include <string>
#include <unordered_map>
#include <vector>

class Vector;
class QAngle;
struct ModelRenderInfo_t;
struct model_t;

// Center of the closed fist in the right controller's raw pose space, in meters
constexpr float GloveGrip[3] = { 0.011f, -0.021f, 0.111f };

// Puts held items into the gloves. The game animates its own (hidden) arms holding the
// item, so the item goes wherever that hand has to be to match the glove.
//
// The game only draws the active weapon. The last pose of every other item is remembered,
// so that it can be drawn in the other hand.
class VrFit
{
public:
	enum class Part
	{
		All,
		RightGun, // of a pair of pistols
		LeftGun
	};

	struct Attachment
	{
		int bone = -1;
		HandMatrix local = {}; // relative to that bone
	};

	struct Model
	{
		const char *header = nullptr; // studiohdr_t
		const void *hardwareData = nullptr;
		int checksum = 0;
		std::string name;

		model_t *model = nullptr;
		int skin = 0;
		int body = 0;

		bool hasHand = false;
		bool isPair = false;
		int handBones[2][9] = {}; // right, left
		int weaponBones[2] = { -1, -1 };
		int clipBone = -1;
		float handleShift = 0.0f;
		// For the right and the left gun of a pair, other models only have the first one
		Attachment muzzle[2];
		int gunBones[2] = { -1, -1 }; // that the gun really hangs on, custom models have their own
		Attachment shell[2]; // where empty cases come out

		std::vector<HandMatrix> bones; // as last drawn, in the world
		float basis[3][3] = {};        // of the viewmodel then, columns: left, up, forward

		// The same from a moment when the game's hands were still. An item that isn't active
		// must not be frozen in the middle of being drawn or reloaded.
		std::vector<HandMatrix> restBones;
		float restBasis[3][3] = {};
		int restCount = 0;
		int stillCount = 0;
		float lastPoints[3][3] = {};
		float restPoints[3][3] = {};
		std::vector<int> parents;
		std::vector<std::string> boneNames;

		// -1 if it doesn't have it
		int FindBone(const char *bone) const;
		bool IsBelow(int bone, int parent) const;

		// Relative to the viewmodel's origin: x forward, y left, z up
		bool isFitted = false;
		float grip[3] = {};
		float axes[3][3] = {}; // columns: fingers, left, thumb side
	};

	// Called for every model that is about to be drawn, state is a DrawModelState_t. Returns
	// null if it isn't a viewmodel. slot is the active weapon's, 0 if not certain. item
	// identifies what a hand holds, 0 if the active weapon isn't in one.
	const Model *Capture(const void *state, const ModelRenderInfo_t &info, const void *boneToWorld, int slot, int item);

	// Forgets everything. The models are unloaded between maps.
	void Reset();

	// Moves the viewmodel so that the item is in the hand. Guns keep the given angles,
	// because they have to point where they shoot.
	bool Apply(const HandMatrix &controllerToWorld, bool isLeftHand, bool keepAngles, Vector &origin, QAngle &angles) const;

	// Bones for drawing an item in a hand, independent of where it was last drawn. Either as it
	// moves right now, or at rest.
	bool Pose(const Model &model, bool isAtRest, const HandMatrix &controllerToWorld, bool isLeftHand, bool isGun, Part part, std::vector<HandMatrix> &bones) const;

	// The game's recoil and drawing animations move the gun inside of the hand. This puts bones
	// that move back to where the gun is at rest, only its own parts still move. False if that
	// isn't known yet.
	bool HoldStill(const Model &model, const HandMatrix &controllerToWorld, bool isLeftHand, Part part, std::vector<HandMatrix> &bones) const;

	// The same for an item that isn't in a hand. grip is where the hand would be. axes are the
	// columns left, up, forward of a gun, or fingers, their cross product and thumb side of the
	// hand that would hold something else.
	bool PoseAt(const Model &model, bool isAtRest, const float grip[3], const float axes[3][3], bool isGun, Part part, std::vector<HandMatrix> &bones) const;

	// Remembers how a weapon looks. Call after capturing, while it's certainly the active one.
	void NoteWeapon(void *weapon);
	// Null if it was never active.
	const Model *GetWeaponModel(void *weapon) const;

	// For a gun that is reloaded without the game's animation: takes the magazine out and puts
	// another one in. down points out of the magazine well, in the world.
	static void MoveMagazine(const Model &model, float progress, const float down[3], std::vector<HandMatrix> &bones);

	// Null if it was never active, or can't be drawn anymore.
	const Model *GetItemModel(int item) const;

	// Where a glove has to be to hold a weapon with the given bones, like the game's own hands
	// do. side is the direction to the weapon's left.
	bool GetMainGlove(const Model &model, const std::vector<HandMatrix> &bones, Part part, const float side[3], bool isLeftHand, float unitsPerMeter, HandMatrix &glove) const;
	// The same for the other hand. Melee weapons are held at any distance (in meters) along the
	// handle.
	bool GetSupportGlove(const Model &model, const std::vector<HandMatrix> &bones, bool isMelee, float along, const float side[3], bool isLeftHand, float unitsPerMeter, HandMatrix &glove) const;
	// In the world, false if the model doesn't have it.
	static bool GetAttachment(const Attachment &attachment, const std::vector<HandMatrix> &bones, HandMatrix &transform);
	const Model *GetCurrentModel() const { return m_Current >= 0 ? &m_Models[m_Current] : nullptr; }

	// The game alternates between the two guns of a pair, whichever trigger was pulled. They
	// look the same, so the hand that shot just gets the one that moves.
	Part GetPairPart(bool isSecondPistol) const { return isSecondPistol != m_IsPairSwapped ? Part::LeftGun : Part::RightGun; }
	void OnPairShot(bool isSecondPistol);

	// Whether the player has two pistols, as far as known.
	bool IsPair() const { return m_IsPair; }

	// World transform of the active weapon itself, as it was last drawn. Null if it has none.
	const HandMatrix *GetWeaponBone() const;

private:
	void UpdatePairSwap(const Model &model);
	void UpdateRest(Model &model, const Vector &origin, bool isCertain);
	Model *Find(const char *header, const ModelRenderInfo_t &info);
	const Model *GetLoaded(int index) const;

	std::vector<Model> m_Models;
	int m_Current = -1;
	std::unordered_map<int, int> m_Items;
	std::unordered_map<void *, int> m_Weapons;
	void *m_NotedWeapon = nullptr;
	int m_NotedModel = -1;
	int m_NotedCount = 0;
	int m_NewItem = 0;
	int m_NewModel = -1;
	int m_NewCount = 0;
	bool m_IsPair = false;
	bool m_IsPairSwapped = false;
	int m_PairShotChecks = 0; // left until giving up
	bool m_WasSecondPistol = false;
	float m_PairMovement[2] = {}; // of the right and the left hand when it shot
};
