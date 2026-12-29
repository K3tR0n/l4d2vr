#pragma once
// Holster zones around the player's body. Everything here is in tracking space:
// meters, x right, y up, -z forward.
#include "vr_hands_mesh.h"

// The values match the game's item slots.
enum class Holster
{
	None = 0,
	Primary,   // right shoulder
	Secondary, // right hip
	Throwable, // left hip
	Medkit,    // left shoulder
	Pills      // chest
};

class VrBody
{
public:
	// The body follows the head, but doesn't turn with every glance.
	void Update(const HandMatrix &head, float deltaSeconds);

	// Leaning down to the ground. The hands then reach for that, not for the belt or the chest.
	// standing is the usual height of the headset, 0 if it isn't known.
	void UpdateLean(const HandMatrix &head, float standing);
	bool IsBent() const { return m_IsBent; }

	// The holster an empty hand would take an item from.
	Holster FindHolster(const float position[3]) const;

	// Whether an item that is let go here ends up in its holster. Much more tolerant than
	// FindHolster, because it's already known which holster is meant.
	bool CanStore(Holster holster, const float position[3]) const;

	// Direction in body orientation.
	void ToLocalDirection(const float direction[3], float local[3]) const;

	// Position relative to the neck, in body orientation.
	void ToLocal(const float position[3], float local[3]) const;
	void FromLocal(const float local[3], float position[3]) const;
	bool IsValid() const { return m_Valid; }

private:
	float m_Neck[3] = {};
	float m_Yaw = 0.0f;
	bool m_Valid = false;
	bool m_IsBent = false;
};
