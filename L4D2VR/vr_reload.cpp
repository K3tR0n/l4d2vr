#include "vr_reload.h"
#include "vr.h"
#include <Windows.h>
#include "sdk.h"
#include "game.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace
{
	// Measured from the models
	const GunParts Parts[] =
	{
		{ "v_pistola.", 2003122783u, false, GunParts::Magazine, "ValveBiped.weapon_clip", { 0.00f, -2.43f, 0.97f }, "ValveBiped.weapon_charger_slide", { 0.63f, 1.17f, 7.92f }, 1.6f, true, false, { { 0.00f, 0.12f, -3.99f }, 0.210f, 1.28f, PropType::Cartridge, false, false, true }, { { 0.03f, 0.60f, 0.54f }, { -0.000f, -0.000f, 1.000f }, { 0.000f, 1.000f, -0.000f } } },
		{ "v_dual_pistola.", 4198512708u, false, GunParts::Magazine, "ValveBiped.weapon_clip", { 0.00f, -2.41f, 0.96f }, "ValveBiped.weapon_charger_slide", { 0.63f, 1.17f, 7.92f }, 1.6f, true, false, { { 0.00f, 0.12f, -3.99f }, 0.210f, 1.28f, PropType::Cartridge, false, false, true }, { { 0.03f, 0.60f, 0.54f }, { -0.000f, -0.000f, 1.000f }, { 0.000f, 1.000f, -0.000f } } },
		{ "v_dual_pistola.", 4198512708u, true, GunParts::Magazine, "ValveBiped.weapon_clip_l", { 0.03f, -1.66f, 0.78f }, "ValveBiped.weapon_charger_slide_l", { 0.00f, 0.14f, 2.61f }, 1.6f, true, false, { { 0.00f, 0.10f, -5.22f }, 0.210f, 1.28f, PropType::Cartridge, false, false, true }, { { 0.01f, 1.05f, 0.32f }, { -0.000f, 0.374f, 0.927f }, { 0.000f, 0.927f, -0.374f } } },
		{ "v_desert_eagle.", 2917316943u, false, GunParts::Magazine, "ValveBiped.weapon_clip", { -0.13f, -2.67f, 1.06f }, "ValveBiped.weapon_charger_slide", { 0.48f, 2.18f, 9.15f }, 2.0f, true, false, { { 0.00f, 0.52f, -9.42f }, 0.300f, 1.75f, PropType::MagnumCartridge, false, false, true }, { { -0.12f, 0.34f, 0.04f }, { -0.000f, -0.000f, 1.000f }, { 0.000f, 1.000f, -0.000f } } },
		{ "v_smg.", 4032219149u, false, GunParts::Magazine, "ValveBiped.weapon_clip", { -0.17f, -4.23f, 0.08f }, "ValveBiped.weapon_bolt", { 0.01f, 0.23f, -8.21f }, 3.0f, false, false, { { 0.06f, 0.52f, -12.60f }, 0.210f, 1.28f, PropType::Cartridge, false, false, false }, { { -0.14f, -0.05f, 0.08f }, { -0.000f, -0.000f, 1.000f }, { 0.000f, 1.000f, -0.000f } } },
		{ "v_silenced_smg.", 3360499204u, false, GunParts::Magazine, "ValveBiped.weapon_clip", { -0.08f, -3.32f, -0.01f }, "ValveBiped.weapon_bolt", { -0.20f, -0.28f, -9.23f }, 3.0f, false, false, { { 0.08f, 0.36f, -16.35f }, 0.250f, 1.40f, PropType::Cartridge, false, false, false }, { { -0.14f, 0.83f, -0.01f }, { -0.000f, -0.000f, 1.000f }, { 0.000f, 1.000f, -0.000f } } },
		{ "v_smg_mp5.", 746074130u, false, GunParts::Magazine, "ValveBiped.weapon_clip", { -0.13f, -3.09f, 0.93f }, "ValveBiped.weapon_bolt", { 0.67f, 0.29f, -0.33f }, 3.0f, false, false, { { -0.42f, 0.00f, -11.20f }, 0.210f, 1.28f, PropType::Cartridge, false, true, false }, { { -0.16f, -0.16f, -0.14f }, { 0.000f, -0.000f, 1.000f }, { 0.000f, 1.000f, 0.000f } } },
		{ "v_rifle.", 3277618588u, false, GunParts::Magazine, "ValveBiped.weapon_clip", { -0.01f, -3.15f, 0.44f }, "ValveBiped.weapon_bolt", { -0.03f, 0.73f, -5.17f }, 3.0f, false, false, { { 0.36f, 0.22f, -28.90f }, 0.207f, 2.45f, PropType::RifleCartridge, false, false, false }, { { 0.00f, 0.57f, -0.02f }, { -0.000f, -0.000f, 1.000f }, { 0.000f, 1.000f, -0.000f } } },
		{ "v_rifle_ak47.", 3270340604u, false, GunParts::Magazine, "ValveBiped.weapon_clip", { -0.01f, -4.09f, 3.21f }, "ValveBiped.weapon_bolt", { -1.41f, 0.12f, -0.61f }, 3.5f, false, false, { { 0.05f, 0.75f, -22.60f }, 0.245f, 2.42f, PropType::AkCartridge, false, false, false }, { { 0.00f, 1.12f, 1.16f }, { -0.000f, -0.000f, 1.000f }, { 0.000f, 1.000f, -0.000f } } },
		{ "v_desert_rifle.", 3776611816u, false, GunParts::Magazine, "ValveBiped.weapon_clip", { 0.00f, -3.91f, 0.45f }, "ValveBiped.weapon_bolt", { 0.40f, 0.33f, 0.73f }, 3.0f, false, false, { { 0.34f, -0.02f, -21.10f }, 0.210f, 2.45f, PropType::RifleCartridge, false, false, false }, { { 0.00f, 1.34f, -0.21f }, { -0.000f, -0.000f, 1.000f }, { 0.000f, 1.000f, -0.000f } } },
		{ "v_rif_sg552.", 1582432951u, false, GunParts::Magazine, "ValveBiped.weapon_clip", { 0.02f, -1.98f, 0.63f }, "ValveBiped.weapon_bolt", { 0.72f, 0.92f, 1.50f }, 3.0f, false, false, { { 0.58f, 0.85f, -15.90f }, 0.207f, 2.45f, PropType::RifleCartridge, true, true, false }, { { 0.04f, 0.78f, 0.15f }, { 0.000f, -0.000f, 1.000f }, { 0.000f, 1.000f, 0.000f } } },
		{ "v_huntingrifle.", 4068759009u, false, GunParts::Magazine, "ValveBiped.weapon_clip", { 0.05f, 0.20f, 0.10f }, "ValveBiped.weapon_bolt", { -0.55f, 0.00f, 2.55f }, 3.0f, false, false, { { 0.16f, 0.06f, -19.90f }, 0.207f, 2.45f, PropType::RifleCartridge, false, false, false }, { { 0.00f, 1.93f, 0.34f }, { -0.000f, -0.000f, 1.000f }, { 0.000f, 1.000f, -0.000f } } },
		{ "v_sniper_military.", 1046396963u, false, GunParts::Magazine, "ValveBiped.weapon_clip", { 0.03f, -1.25f, 2.71f }, "ValveBiped.weapon_bolt", { -0.24f, -0.01f, 2.56f }, 3.0f, false, false, { { 0.05f, 0.75f, -29.95f }, 0.260f, 3.00f, PropType::SniperCartridge, false, false, false }, { { 0.00f, 2.57f, 2.46f }, { -0.000f, -0.000f, 1.000f }, { 0.000f, 1.000f, -0.000f } } },
		{ "v_snip_awp.", 1241414224u, false, GunParts::Magazine, "ValveBiped.weapon_clip", { 0.00f, -0.82f, 0.70f }, "ValveBiped.weapon_bolt", { 1.46f, -0.38f, 0.00f }, 3.0f, false, false, { { 1.55f, 0.23f, -23.60f }, 0.240f, 3.10f, PropType::SniperCartridge, true, false, false }, { { 0.00f, 0.70f, 0.70f }, { 0.060f, 0.000f, 0.998f }, { -0.000f, 1.000f, -0.000f } } },
		{ "v_snip_scout.", 2116180069u, false, GunParts::Magazine, "ValveBiped.weapon_clip", { -0.25f, -0.83f, 1.72f }, "ValveBiped.weapon_bolt", { 0.89f, 0.91f, 2.99f }, 3.0f, false, false, { { 0.62f, 0.65f, -30.00f }, 0.260f, 2.80f, PropType::SniperCartridge, true, false, false }, { { -0.28f, -0.05f, 1.76f }, { 0.000f, 0.000f, 1.000f }, { 0.000f, 1.000f, -0.000f } } },
		{ "v_pumpshotgun.", 1072869431u, false, GunParts::Shells, "ValveBiped.weapon_clip_bullets", { 0.00f, 0.06f, 1.38f }, "ValveBiped.weapon_charger_slide", { 0.00f, 0.40f, -5.50f }, 4.45f, false, true, { { 0.06f, 0.00f, -25.70f }, 0.420f, 2.80f, PropType::ShotShell, false, false, false } },
		{ "v_shotgun_chrome.", 2213402774u, false, GunParts::Shells, "ValveBiped.weapon_clip_bullets", { 0.00f, 0.06f, 1.38f }, "ValveBiped.weapon_charger_slide", { 0.00f, 0.40f, -5.50f }, 4.45f, false, true, { { 0.06f, -0.03f, -25.90f }, 0.420f, 2.80f, PropType::ShotShell, false, false, false } },
		{ "v_autoshotgun.", 3958882222u, false, GunParts::Shells, "ValveBiped.weapon_clip", { 0.00f, 0.20f, 0.06f }, "", {}, 0.0f, false, false },
		{ "v_shotgun_spas.", 3826711315u, false, GunParts::Shells, "ValveBiped.weapon_clip", { 0.00f, 0.19f, 0.04f }, "", {}, 0.0f, false, false },
		// A custom Glock
		{ "v_pistola.", 3955489712u, false, GunParts::Magazine, "RW_Magazine1", { -0.38f, 0.04f, -0.61f }, "RW_Bolt", { -0.68f, 0.04f, -0.21f }, 1.6f, true, false, { { 0.00f, 0.06f, -4.84f }, 0.210f, 1.28f, PropType::Cartridge, false, false, true }, { { 0.35f, -0.00f, 1.88f }, { 1.000f, 0.000f, 0.000f }, { -0.000f, -0.000f, 1.000f } } },
		{ "v_dual_pistola.", 33679482u, false, GunParts::Magazine, "RW_Magazine1", { -0.38f, 0.04f, -0.61f }, "RW_Bolt", { -0.68f, 0.04f, -0.21f }, 1.6f, true, false, { { 0.00f, 0.06f, -4.84f }, 0.210f, 1.28f, PropType::Cartridge, false, false, true }, { { 0.35f, -0.00f, 1.88f }, { 1.000f, 0.000f, 0.000f }, { -0.000f, -0.000f, 1.000f } } },
		{ "v_dual_pistola.", 33679482u, true, GunParts::Magazine, "LW_Magazine1", { -0.39f, 0.04f, -0.60f }, "LW_Bolt", { -0.68f, 0.04f, -0.21f }, 1.6f, true, false, { { 0.00f, 0.06f, -4.84f }, 0.210f, 1.28f, PropType::Cartridge, false, false, true }, { { 0.35f, -0.00f, 1.88f }, { 1.000f, 0.000f, 0.000f }, { -0.000f, -0.000f, 1.000f } } },
	};

	constexpr float BarrelDirection[3] = { 0.0f, -0.70711f, -0.70711f };
	constexpr float UpDirection[3] = { 0.0f, 0.70711f, -0.70711f };
	constexpr float LeftDirection[3] = { -1.0f, 0.0f, 0.0f };

	// In meters
	constexpr float ShellDistance = 0.10f;
	// Below the magazine's place. In a pistol that is where the hand is, and the controllers
	// bump into each other.
	constexpr float SeatReach = 0.10f;
	constexpr float PistolSeatReach = 0.17f;
	constexpr float SeatWidth = 0.085f;
	constexpr float SeatAbove = 0.06f;
	constexpr float ArmDistance = 0.03f; // further than that
	constexpr float DropTolerance = 0.03f; // when letting go of it close enough
	constexpr auto InsertTime = std::chrono::milliseconds(110);
	constexpr float SlideDistance = 0.10f;
	constexpr float PulledAmount = 0.75f; // of the slide's travel
	constexpr float ReturnedAmount = 0.25f;
	constexpr float JammedPull = 0.45f; // how far back a jammed slide stays
	// The belt all around the hips, relative to the neck
	constexpr float BeltTop = -0.33f;
	constexpr float BeltBottom = -0.90f;
	constexpr float BeltWidth = 0.45f;
	constexpr float BeltDepth = 0.36f;

	// The clip needs a moment to arrive from the server
	constexpr auto ClipDelay = std::chrono::milliseconds(700);
	constexpr auto FallingTime = std::chrono::seconds(5);
	constexpr float Gravity = 800.0f; // game units

	// Of the hand along the barrel
	constexpr float PumpBackDistance = 0.055f;
	constexpr float PumpFrontDistance = 0.025f;

	float Dot(const float a[3], const float b[3])
	{
		return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
	}

	float Distance(const float a[3], const float b[3])
	{
		const float delta[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
		return std::sqrt(Dot(delta, delta));
	}

	void TransformPoint(const HandMatrix &matrix, const float in[3], float out[3])
	{
		for (int row = 0; row < 3; ++row)
			out[row] = Dot(matrix.m[row], in) + matrix.m[row][3];
	}

	// How a gun in this hand would point. Columns: left, up, forward
	void GunAxes(const HandMatrix &controller, float axes[3][3])
	{
		const float *directions[3] = { LeftDirection, UpDirection, BarrelDirection };
		for (int column = 0; column < 3; ++column)
		{
			float axis[3];
			for (int row = 0; row < 3; ++row)
				axis[row] = Dot(controller.m[row], directions[column]);
			const float length = std::max(std::sqrt(Dot(axis, axis)), 1e-6f);
			for (int row = 0; row < 3; ++row)
				axes[row][column] = axis[row] / length;
		}
	}

	void GetPalm(const HandMatrix &controller, bool isLeft, float palm[3])
	{
		const float grip[3] = { isLeft ? -GloveGrip[0] : GloveGrip[0], GloveGrip[1], GloveGrip[2] };
		TransformPoint(controller, grip, palm);
	}

	void Collapse(HandMatrix &matrix, const float point[3])
	{
		for (int row = 0; row < 3; ++row)
		{
			matrix.m[row][0] = matrix.m[row][1] = matrix.m[row][2] = 0.0f;
			matrix.m[row][3] = point[row];
		}
	}

	bool IsAtBelt(const float local[3])
	{
		return local[1] < BeltTop && local[1] > BeltBottom && std::fabs(local[0]) < BeltWidth && std::fabs(local[2]) < BeltDepth;
	}

	// Whether the game would reload this weapon by itself
	constexpr auto UnknownDelay = std::chrono::milliseconds(1000);

	bool HasMagazine(int weaponID)
	{
		switch (weaponID)
		{
		case C_WeaponCSBase::PISTOL:
		case C_WeaponCSBase::MAGNUM:
		case C_WeaponCSBase::UZI:
		case C_WeaponCSBase::MAC10:
		case C_WeaponCSBase::MP5:
		case C_WeaponCSBase::M16A1:
		case C_WeaponCSBase::AK47:
		case C_WeaponCSBase::SCAR:
		case C_WeaponCSBase::SG552:
		case C_WeaponCSBase::HUNTING_RIFLE:
		case C_WeaponCSBase::SNIPER_MILITARY:
		case C_WeaponCSBase::AWP:
		case C_WeaponCSBase::SCOUT:
		case C_WeaponCSBase::PUMPSHOTGUN:
		case C_WeaponCSBase::SHOTGUN_CHROME:
		case C_WeaponCSBase::AUTOSHOTGUN:
		case C_WeaponCSBase::SPAS:
			return true;
		default:
			return false;
		}
	}

	int GetMagazineSize(int weaponID)
	{
		switch (weaponID)
		{
		case C_WeaponCSBase::PISTOL:
		case C_WeaponCSBase::HUNTING_RIFLE:
		case C_WeaponCSBase::SCOUT:
			return 15;
		case C_WeaponCSBase::MAGNUM:
			return 8;
		case C_WeaponCSBase::SNIPER_MILITARY:
			return 30;
		case C_WeaponCSBase::AWP:
			return 20;
		case C_WeaponCSBase::AK47:
			return 40;
		case C_WeaponCSBase::SCAR:
			return 60;
		default:
			return 50;
		}
	}

	// The game's animation of a shot cocks the gun, with sound and an empty case. Events at a
	// negative time never happen.
	void RemovePumpEvents(const char *header)
	{
		const auto read = [](const char *data) { return *reinterpret_cast<const int *>(data); };
		constexpr int sequenceSize = 212, eventSize = 80;
		const int numSequences = read(header + 188);
		const char *sequences = header + read(header + 192);
		if (memcmp(header, "IDST", 4) != 0 || numSequences < 0 || numSequences > 512)
			return;
		for (int i = 0; i < numSequences; ++i)
		{
			const char *sequence = sequences + i * sequenceSize;
			const int numEvents = read(sequence + 24);
			if (numEvents < 0 || numEvents > 64)
				return;
			for (int j = 0; j < numEvents; ++j)
			{
				char *event = const_cast<char *>(sequence) + read(sequence + 28) + j * eventSize;
				const char *options = event + 12;
				float &cycle = *reinterpret_cast<float *>(event);
				const char *activity = sequence + read(sequence + 8);
				const bool isShot = strncmp(activity, "ACT_VM_PRIMARYATTACK", 20) == 0;
				const size_t length = strnlen(options, 64);
				const bool isPump = length > 5 && length < 64 && strcmp(options + length - 5, ".Pump") == 0;
				if (cycle > 0.0f && (isPump || (isShot && strstr(options, "shell_casing"))))
				{
					cycle = -1.0f;
					Game::logMsg("[Reload] no \"%s\" by itself", options);
				}
			}
		}
	}

	int GetShellCapacity(int weaponID)
	{
		return weaponID == C_WeaponCSBase::AUTOSHOTGUN || weaponID == C_WeaponCSBase::SPAS ? 10 : 8;
	}
}

const GunParts *FindGunParts(const char *model, uint32_t checksum, bool isSecond)
{
	std::string name = model;
	for (char &letter : name)
		letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
	const size_t slash = name.find_last_of("/\\");
	if (slash != std::string::npos)
		name.erase(0, slash + 1);
	for (const GunParts &parts : Parts)
	{
		if (parts.checksum == checksum && parts.isSecond == isSecond && name.compare(0, strlen(parts.model), parts.model) == 0)
			return &parts;
	}
	return nullptr;
}

void VrReload::Reset()
{
	for (int i = 0; i < 2; ++i)
	{
		m_Guns[i] = GunInHand();
		m_Hands[i] = HandState();
		m_Pull[i] = 0.0f;
	}
	m_States.clear();
	m_Falling.clear();
	m_Loose.clear();
	m_IsBlocking = m_IsAvailable = false;
}

bool VrReload::IsBlocking(int weaponID) const
{
	return m_IsAvailable && HasMagazine(weaponID) && m_Unknown.count(weaponID) == 0;
}

bool VrReload::FindGun(VR &vr, int handIndex, GunInHand &gun) const
{
	const VrGrab::HandState &hand = vr.m_Grab.GetHand(handIndex);
	const VrGrab::HandState &owner = hand.hasSecondPistol ? vr.m_Grab.GetHand(1 - handIndex) : hand;
	if (owner.item == Holster::None || !owner.isGun || !vr.m_Grab.PoseItem(vr, handIndex, gun.model, gun.part, gun.bones))
		return false;
	const GunParts *parts = FindGunParts(gun.model->name.c_str(), static_cast<uint32_t>(gun.model->checksum), gun.part == VrFit::Part::LeftGun);
	if (!parts)
		return false;
	gun.magazineBone = gun.model->FindBone(parts->magazineBone);
	gun.slideBone = parts->slideBone[0] ? gun.model->FindBone(parts->slideBone) : -1;
	if (gun.magazineBone < 0)
		return false;
	std::string spare = parts->magazineBone;
	if (spare.back() == '1')
	{
		spare.back() = '2';
		gun.spareBone = gun.model->FindBone(spare.c_str());
	}

	gun.itemId = vr.m_Grab.GetItemId(handIndex);
	gun.weapon = owner.weapon;
	gun.slot = static_cast<int>(owner.item);
	gun.isStashed = owner.isStashed;
	TransformPoint(gun.bones[gun.magazineBone], parts->magazine, gun.seat);
	if (gun.slideBone >= 0)
		TransformPoint(gun.bones[gun.slideBone], parts->slide, gun.slide);
	GunAxes(vr.GetHeldTransform(handIndex), gun.axes);
	gun.parts = parts;
	return true;
}

void VrReload::Call(VR &vr, Game &game, const char *function, const GunInHand &gun, int argument)
{
	char call[96];
	if (argument < 0)
		snprintf(call, sizeof(call), "script ::L4D2VR.%s(%d,%d)", function, gun.slot, gun.isStashed ? 1 : 0);
	else
		snprintf(call, sizeof(call), "script ::L4D2VR.%s(%d,%d,%d)", function, gun.slot, gun.isStashed ? 1 : 0, argument);
	vr.m_Grab.CallScript(game, call);
	Game::logMsg("[Reload] %s slot %d, %s", function, gun.slot, gun.model->name.c_str());
}

void VrReload::MakeLoose(const GunInHand &gun, const float axes[3][3], const float middle[3], Loose &loose) const
{
	// Turn it from the gun's direction to the wanted one, around its middle
	HandMatrix move;
	for (int row = 0; row < 3; ++row)
	{
		for (int column = 0; column < 3; ++column)
			move.m[row][column] = Dot(axes[row], gun.axes[column]);
		move.m[row][3] = middle[row] - Dot(move.m[row], gun.seat);
	}
	loose.itemId = gun.itemId;
	loose.bones.resize(gun.bones.size());
	for (size_t i = 0; i < gun.bones.size(); ++i)
	{
		if (gun.model->IsBelow(static_cast<int>(i), gun.magazineBone))
			loose.bones[i] = HandMatrixMultiply(move, gun.bones[i]);
		else
			Collapse(loose.bones[i], middle);
	}
}

void VrReload::LetFall(const Loose &loose, const float middle[3], const float velocity[3])
{
	if (m_Falling.size() >= 4)
		m_Falling.erase(m_Falling.begin());
	Falling falling = {};
	falling.loose = loose;
	memcpy(falling.middle, middle, sizeof(falling.middle));
	memcpy(falling.velocity, velocity, sizeof(falling.velocity));
	for (float &value : falling.spin)
		value = static_cast<float>(rand() % 200 - 100) * 0.02f;
	falling.until = Clock::now() + FallingTime;
	m_Falling.push_back(falling);
}

void VrReload::UpdateFalling(float deltaSeconds, float floor)
{
	const Clock::time_point now = Clock::now();
	m_Falling.erase(std::remove_if(m_Falling.begin(), m_Falling.end(), [now](const Falling &falling) { return now > falling.until; }), m_Falling.end());
	for (Falling &falling : m_Falling)
	{
		if (falling.isLying)
			continue;
		falling.velocity[2] -= Gravity * deltaSeconds;
		float middle[3];
		for (int axis = 0; axis < 3; ++axis)
			middle[axis] = falling.middle[axis] + falling.velocity[axis] * deltaSeconds;
		if (middle[2] < floor + 0.8f)
		{
			middle[2] = floor + 0.8f;
			falling.isLying = true;
		}

		// A small turn, good enough for the short way down
		const float x = falling.spin[0] * deltaSeconds, y = falling.spin[1] * deltaSeconds, z = falling.spin[2] * deltaSeconds;
		const float angle = std::sqrt(x * x + y * y + z * z);
		HandMatrix move = HandMatrixIdentity();
		if (angle > 1e-6f)
		{
			const float axis[3] = { x / angle, y / angle, z / angle };
			const float c = std::cos(angle), s = std::sin(angle);
			const float cross[3][3] = { { 0.0f, -axis[2], axis[1] }, { axis[2], 0.0f, -axis[0] }, { -axis[1], axis[0], 0.0f } };
			for (int row = 0; row < 3; ++row)
			{
				for (int column = 0; column < 3; ++column)
					move.m[row][column] = (row == column ? c : 0.0f) + axis[row] * axis[column] * (1.0f - c) + cross[row][column] * s;
			}
		}
		for (int row = 0; row < 3; ++row)
			move.m[row][3] = middle[row] - Dot(move.m[row], falling.middle);
		for (HandMatrix &bone : falling.loose.bones)
			bone = HandMatrixMultiply(move, bone);
		memcpy(falling.middle, middle, sizeof(middle));
	}
}

bool VrReload::IsAtSeat(const GunInHand &gun, const float point[3], float extra, float &below) const
{
	const float offset[3] = { (point[0] - gun.seat[0]) / m_UnitsPerMeter, (point[1] - gun.seat[1]) / m_UnitsPerMeter, (point[2] - gun.seat[2]) / m_UnitsPerMeter };
	const float up[3] = { gun.axes[0][1], gun.axes[1][1], gun.axes[2][1] };
	below = -Dot(offset, up);
	const float aside = std::sqrt(std::max(Dot(offset, offset) - below * below, 0.0f));
	const float reach = gun.parts->locksOpen ? PistolSeatReach : SeatReach;
	return below > -SeatAbove - extra && below < reach + extra && aside < SeatWidth + extra;
}

bool VrReload::HasReserve(const GunInHand &gun)
{
	const GunState &state = GetState(gun);
	return state.isEndless || state.ammoType < 0 || m_Ammo.amounts[state.ammoType] > 0;
}

void VrReload::OnEmpty(int hand)
{
	if (!IsManual(hand))
		return;
	GunState &state = GetState(m_Guns[hand]);
	if (!state.isFresh)
		SetEmpty(state);
}

void VrReload::OnShot(int hand)
{
	if (hand < 0 || hand > 1 || !IsManual(hand))
		return;
	GunState &state = GetState(m_Guns[hand]);
	m_Fired[hand] = Clock::now();
	if (state.clip > 0)
		--state.clip;
	if (IsPump(hand))
	{
		state.needsPump = true;
		state.isPumpBack = false;
		state.pumpFront = -1.0f;
	}
}

bool VrReload::NeedsPump(int hand) const
{
	if (!IsManual(hand))
		return false;
	const auto found = m_States.find(m_Guns[hand].weapon);
	return found != m_States.end() && (found->second.isJammed || (IsPump(hand) && found->second.needsPump));
}

bool VrReload::Jam(int hand)
{
	if (!IsManual(hand) || m_Guns[hand].parts->kind != GunParts::Magazine || m_Guns[hand].slideBone < 0)
		return false;
	GunState &state = GetState(m_Guns[hand]);
	if (state.isJammed || state.isEmpty || state.isOut || state.clip < 2)
		return false;
	state.isJammed = true;
	Game::logMsg("[Reload] %s is jammed", m_Guns[hand].model->name.c_str());
	return true;
}

int VrReload::GetPeek(VR &vr, int hand, PropType &type, HandMatrix &frame) const
{
	if (!IsManual(hand) || m_Guns[hand].slideBone < 0)
		return 0;
	const GunInHand &gun = m_Guns[hand];
	const GunParts::Chamber &chamber = gun.parts->chamber;
	const auto found = m_States.find(gun.weapon);
	HandMatrix muzzle;
	if (found == m_States.end() || chamber.length <= 0.0f || !VrFit::GetAttachment(gun.model->muzzle[gun.part == VrFit::Part::LeftGun ? 1 : 0], gun.bones, muzzle))
		return 0;
	const GunState &state = found->second;
	float offset = m_Pull[hand];
	bool isThere;
	if (gun.parts->kind == GunParts::Shells)
	{
		// First the old one, and on the way forward the next one
		if (offset < gun.parts->travel * 0.15f)
			return 0;
		isThere = !state.isPumpBack || state.clip != 0;
	}
	else
	{
		if (!state.isJammed && (offset < gun.parts->travel * 0.18f || offset > gun.parts->travel * PulledAmount))
			return 0;
		isThere = !state.isEmpty && !state.isFresh && state.clip != 0;
	}
	if (!isThere)
		return -1;
	if (state.isJammed)
		offset = std::max(offset, gun.parts->travel * JammedPull);

	type = chamber.type;
	const float side = chamber.isLeft ? -1.0f : 1.0f;
	float across = chamber.place[0], height = chamber.place[1], along = chamber.place[2];
	// The direction of the bullet: out, up, forward
	float direction[3] = { 0.0f, 0.0f, 1.0f };
	if (chamber.isInSlide)
	{
		// The slide holds its end
		along -= offset;
		if (state.isJammed)
		{
			// Upright, caught between the slide and the barrel
			direction[0] = 0.42f, direction[1] = 0.86f, direction[2] = 0.29f;
			along += offset * 0.40f;
			height -= chamber.radius * 0.5f;
		}
	}
	else
	{
		if (state.isJammed)
		{
			direction[0] = 0.40f, direction[1] = 0.14f, direction[2] = 0.906f;
			across += chamber.radius * 0.9f;
		}
		across -= direction[0] * chamber.length * 0.5f;
		height -= direction[1] * chamber.length * 0.5f;
		along -= direction[2] * chamber.length * 0.5f;
	}

	float forward[3], up[3], out[3];
	for (int row = 0; row < 3; ++row)
	{
		// Forward, left and up, but in most models it lies on its side
		const float *m = muzzle.m[row];
		forward[row] = m[0];
		up[row] = chamber.isUpright ? m[2] : m[1];
		out[row] = (chamber.isUpright ? -m[1] : m[2]) * side;
	}
	float z[3], x[3];
	for (int row = 0; row < 3; ++row)
		z[row] = out[row] * direction[0] + up[row] * direction[1] + forward[row] * direction[2];
	// Any direction across it will do
	const float along0 = Dot(out, z);
	for (int row = 0; row < 3; ++row)
		x[row] = out[row] - z[row] * along0;
	const float size = std::sqrt(std::max(Dot(x, x), 1e-6f));
	for (float &value : x)
		value /= size;
	const float y[3] = { z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0] };
	const float width = chamber.radius / CartridgeRadius, length = chamber.length / CartridgeLength;
	for (int row = 0; row < 3; ++row)
	{
		frame.m[row][0] = x[row] * width;
		frame.m[row][1] = y[row] * width;
		frame.m[row][2] = z[row] * length;
		frame.m[row][3] = muzzle.m[row][3] + out[row] * across + up[row] * height + forward[row] * along;
	}
	return 1;
}

float VrReload::GetPump(int hand, float back[3]) const
{
	if (!IsPump(hand))
		return 0.0f;
	for (int row = 0; row < 3; ++row)
		back[row] = -m_Guns[hand].axes[row][2];
	return m_Pull[hand];
}

int VrReload::GetHeldMagazine(int hand, float place[3]) const
{
	const HandState &state = m_Hands[hand];
	if (state.action != Action::Holding || !IsManual(1 - hand) || m_Guns[1 - hand].parts->kind != GunParts::Magazine)
		return -1;
	memcpy(place, state.place, sizeof(state.place));
	return state.bullets;
}

int VrReload::GetHeldBullets(int hand, PropType &type, HandMatrix frames[2]) const
{
	const HandState &state = m_Hands[hand];
	if (state.action != Action::Holding || state.bullets <= 0 || !IsManual(1 - hand) || !state.hasBone)
		return 0;
	const GunParts &parts = *m_Guns[1 - hand].parts;
	if (parts.kind != GunParts::Magazine || parts.chamber.length <= 0.0f)
		return 0;
	type = parts.chamber.type;
	const float radius = parts.chamber.radius, length = parts.chamber.length;
	const HandMatrix &bone = state.bone;
	float forward[3], up[3], side[3], place[3];
	TransformPoint(bone, parts.top.place, place);
	for (int row = 0; row < 3; ++row)
	{
		forward[row] = Dot(bone.m[row], parts.top.forward);
		up[row] = Dot(bone.m[row], parts.top.up);
	}
	for (int row = 0; row < 3; ++row)
		side[row] = up[(row + 1) % 3] * forward[(row + 2) % 3] - up[(row + 2) % 3] * forward[(row + 1) % 3];
	// Pistol magazines have room for one next to the other further down only
	const int count = std::min(state.bullets, length > 2.0f ? 2 : 1);
	for (int i = 0; i < count; ++i)
	{
		// The second one lies lower, on the other side
		const float across = count == 1 ? 0.0f : radius * (i == 0 ? 0.25f : -0.25f), below = i * radius * 1.7f;
		for (int row = 0; row < 3; ++row)
		{
			frames[i].m[row][0] = side[row] * radius / CartridgeRadius;
			frames[i].m[row][1] = up[row] * radius / CartridgeRadius;
			frames[i].m[row][2] = forward[row] * length / CartridgeLength;
			frames[i].m[row][3] = place[row] + side[row] * across - up[row] * below - forward[row] * length * 0.5f;
		}
	}
	return count;
}

int VrReload::GetReserve(int hand) const
{
	if (!IsManual(hand))
		return -1;
	const auto found = m_States.find(m_Guns[hand].weapon);
	if (found == m_States.end() || found->second.isEndless || found->second.ammoType < 0)
		return -1;
	return m_Ammo.amounts[found->second.ammoType];
}

// The magazine is out, and the gun's grip is pushed along the belt: a new one sticks to it. Going
// on like that also pulls the slide.
void VrReload::UpdateBelt(VR &vr, Game &game, int gunHand, float seconds)
{
	const GunInHand &gun = m_Guns[gunHand];
	const auto stop = [&] { m_BeltTime[gunHand] = m_BeltPath[gunHand] = 0.0f; };
	if (!m_CanUseBelt || !IsManual(gunHand) || gun.parts->kind != GunParts::Magazine || m_Hands[1 - gunHand].action != Action::None)
	{
		stop();
		return;
	}
	GunState &state = GetState(gun);
	const float *palm = vr.m_Grab.GetHand(gunHand).palm;
	float local[3];
	vr.m_Grab.GetBody().ToLocal(palm, local);
	const bool isAtBelt = std::fabs(local[0]) < 0.40f && local[1] < -0.36f && local[1] > -0.86f && local[2] > -0.36f && local[2] < 0.22f;
	if (!isAtBelt || (!state.isOut && !state.isFresh))
	{
		stop();
		return;
	}
	if (m_BeltTime[gunHand] > 0.0f)
		m_BeltPath[gunHand] += Distance(palm, m_BeltLast[gunHand]);
	memcpy(m_BeltLast[gunHand], palm, sizeof(m_BeltLast[gunHand]));
	m_BeltTime[gunHand] += seconds;
	constexpr float insertPath = 0.09f, rackPath = 0.10f; // meters
	if (state.isOut)
	{
		if (m_BeltTime[gunHand] < 0.15f || m_BeltPath[gunHand] < insertPath || Clock::now() - state.changed < std::chrono::milliseconds(350))
			return;
		stop();
		if (!HasReserve(gun))
		{
			vr.m_Grab.Vibrate(gunHand, 0.15f, 0.2f);
			Game::logMsg("[Reload] nothing left on the belt");
			return;
		}
		int bullets = GetMagazineSize(vr.m_Grab.GetHand(gunHand).hasSecondPistol ? C_WeaponCSBase::PISTOL : vr.m_Grab.GetHand(gunHand).weaponID);
		if (!state.isEndless && state.ammoType >= 0)
			bullets = std::min(bullets, m_Ammo.amounts[state.ammoType]);
		const bool isReady = !state.isEmpty;
		Call(vr, game, "InsertMagazine", gun, isReady ? 1 : 0);
		state.isOut = state.isOldInside = false;
		state.magazine = bullets;
		if (isReady && state.clip >= 0 && bullets >= 0)
			state.clip += bullets;
		state.isFresh = !isReady;
		state.changed = state.inserted = Clock::now();
		state.insertedFrom = 0.05f * m_UnitsPerMeter;
		if (!isReady && gun.slideBone < 0)
		{
			Call(vr, game, "RackSlide", gun, 1);
			state.isFresh = state.isEmpty = false;
		}
		vr.m_Grab.Vibrate(gunHand, 0.08f, 1.0f);
		Game::logMsg("[Reload] a magazine from the belt, one hand");
	}
	else if (m_BeltPath[gunHand] > rackPath && Clock::now() - state.changed > std::chrono::milliseconds(250))
	{
		stop();
		Load(vr, game, gunHand);
		m_Fired[gunHand] = Clock::now();
		vr.m_Grab.Vibrate(gunHand, 0.06f, 1.0f);
	}
}

void VrReload::UpdatePump(VR &vr, Game &game, int gunHand)
{
	const GunInHand &gun = m_Guns[gunHand];
	GunState &state = GetState(gun);
	const VrGrab::HandState &support = vr.m_Grab.GetHand(1 - gunHand);
	if (!state.needsPump || !support.isSupporting)
	{
		// Locked, or nobody holds it
		state.pumpFront = -1.0f;
		if (!support.isSupporting)
			state.isPumpBack = false;
		return;
	}

	float palms[2][3];
	for (int i = 0; i < 2; ++i)
		GetPalm(vr.m_Hands.GetTransform(static_cast<VrHands::Hand>(i)), i == VrHands::Hand_Left, palms[i]);
	float along = 0.0f;
	for (int row = 0; row < 3; ++row)
		along += (palms[1 - gunHand][row] - palms[gunHand][row]) * gun.axes[row][2] / m_UnitsPerMeter;
	if (state.pumpFront < 0.0f || along > state.pumpFront)
		state.pumpFront = along;
	const float pull = state.pumpFront - along;
	m_Pull[gunHand] = std::clamp(pull * m_UnitsPerMeter, 0.0f, gun.parts->travel);

	if (!state.isPumpBack && pull > PumpBackDistance)
	{
		state.isPumpBack = true;
		Call(vr, game, "RackSlide", gun, 0);
		vr.m_Grab.EjectShell(gunHand);
		vr.m_Grab.Vibrate(1 - gunHand, 0.05f, 0.9f);
		vr.m_Grab.Vibrate(gunHand, 0.04f, 0.5f);
	}
	else if (state.isPumpBack && pull < PumpFrontDistance)
	{
		// Without a shell there is nothing to put into the chamber
		state.isPumpBack = false;
		state.needsPump = state.clip == 0;
		vr.m_Grab.Vibrate(1 - gunHand, 0.05f, 1.0f);
		vr.m_Grab.Vibrate(gunHand, 0.04f, 0.6f);
	}
}

void VrReload::TakeOut(VR &vr, Game &game, int gunHand, bool isFalling)
{
	const GunInHand &gun = m_Guns[gunHand];
	GunState &state = GetState(gun);
	const bool wasFresh = state.isFresh; // its bullets aren't in the gun yet
	state.isOut = true;
	state.isFresh = false;
	state.changed = Clock::now();
	Call(vr, game, "EjectMagazine", gun, (m_LosesBullets ? 1 : 0) | (wasFresh ? 2 : 0));
	if (!wasFresh)
	{
		// One bullet stays in the chamber
		state.magazine = state.clip >= 0 ? std::max(state.clip - 1, 0) : -1;
		state.clip = std::min(state.clip, 1);
		state.isOldInside = true;
	}
	vr.m_Grab.Vibrate(gunHand, 0.04f, 0.6f);
	if (!isFalling)
		return;

	Loose loose;
	MakeLoose(gun, gun.axes, gun.seat, loose);
	const float down = -40.0f;
	const float velocity[3] = { gun.axes[0][1] * down, gun.axes[1][1] * down, gun.axes[2][1] * down };
	LetFall(loose, gun.seat, velocity);
}

bool VrReload::Eject(VR &vr, Game &game)
{
	if (!m_IsEnabled || !vr.m_Grab.IsManaged())
		return false;
	int best = -1;
	for (int i = 0; i < 2; ++i)
	{
		if (!IsManual(i) || m_Guns[i].parts->kind != GunParts::Magazine)
			continue;
		const GunState &state = GetState(m_Guns[i]);
		if (state.isOut)
			continue;
		// The empty one first, then the one that shoots
		const auto rank = [&](int hand)
		{
			const GunState &other = GetState(m_Guns[hand]);
			return (other.isEmpty && !other.isFresh ? 2 : 0) + (vr.m_Grab.GetWeaponHand() == hand ? 1 : 0);
		};
		if (best < 0 || rank(i) > rank(best))
			best = i;
	}
	if (best >= 0)
		TakeOut(vr, game, best, true);
	return best >= 0 || m_IsBlocking;
}

void VrReload::SetEmpty(GunState &state)
{
	// After the last shot the slide stays back
	if (!state.isEmpty)
		state.isClosed = false;
	state.isEmpty = true;
}

// The first bullet of a new magazine goes into the chamber
void VrReload::Load(VR &vr, Game &game, int gunHand)
{
	GunState &state = GetState(m_Guns[gunHand]);
	Call(vr, game, "RackSlide", m_Guns[gunHand], state.isOldInside ? 3 : 1);
	state.isFresh = state.isEmpty = state.isClosed = false;
	state.changed = Clock::now();
}

bool VrReload::ReleaseSlide(VR &vr, Game &game)
{
	if (!m_IsEnabled || !vr.m_Grab.IsManaged())
		return false;
	bool hasReleased = false;
	for (int i = 0; i < 2; ++i)
	{
		if (!IsManual(i) || m_Guns[i].parts->kind != GunParts::Magazine)
			continue;
		GunState &state = GetState(m_Guns[i]);
		if (!state.isEmpty || state.isClosed)
			continue;
		if (state.isFresh)
		{
			Load(vr, game, i);
		}
		else if (m_Guns[i].parts->locksOpen)
		{
			// Nothing to load. A magazine that comes later needs the slide to be pulled.
			state.isClosed = true;
			Call(vr, game, "RackSlide", m_Guns[i], 0);
		}
		else
		{
			continue;
		}
		vr.m_Grab.Vibrate(i, 0.05f, 0.9f);
		hasReleased = true;
	}
	return hasReleased;
}

void VrReload::StartAction(VR &vr, Game &game, int handIndex)
{
	const int gunHand = 1 - handIndex;
	if (!IsManual(gunHand))
		return;
	const GunInHand &gun = m_Guns[gunHand];
	GunState &state = GetState(gun);
	HandState &hand = m_Hands[handIndex];

	const HandMatrix &controller = vr.m_Hands.GetTransform(static_cast<VrHands::Hand>(handIndex));
	float palm[3];
	GetPalm(controller, handIndex == VrHands::Hand_Left, palm);
	const float toSlide = gun.slideBone >= 0 ? Distance(palm, gun.slide) / m_UnitsPerMeter : 1000.0f;
	const float toMagazine = Distance(palm, gun.seat) / m_UnitsPerMeter;
	float local[3];
	vr.m_Grab.GetBody().ToLocal(vr.m_Grab.GetHand(handIndex).palm, local);
	float palmWorld[3] = { palm[0], palm[1], palm[2] };
	const bool isAtPile = !IsAtBelt(local) && !state.isEndless && vr.m_Life.IsAtPile(palmWorld);
	const bool isAtBelt = IsAtBelt(local) || isAtPile;

	// Without a magazine the belt comes first, even if the gun is held low
	if (gun.parts->kind == GunParts::Magazine && !(state.isOut && isAtBelt))
	{
		float below;
		const bool canPullOut = !state.isOut && IsAtSeat(gun, palm, 0.0f, below);
		if (toSlide < SlideDistance && (state.isFresh || !canPullOut || toSlide < toMagazine))
		{
			hand.action = Action::Pulling;
			hand.isPulled = false;
			hand.itemId = gun.itemId;
			for (int axis = 0; axis < 3; ++axis)
				hand.start[axis] = palm[axis] - gun.slide[axis];
			vr.m_Grab.Vibrate(handIndex, 0.03f, 0.5f);
			return;
		}
		if (canPullOut)
		{
			TakeOut(vr, game, gunHand, false);
			hand.action = Action::Holding;
			hand.isArmed = false;
			hand.isOld = state.isOldInside;
			hand.bullets = state.magazine;
			hand.itemId = gun.itemId;
			vr.m_Grab.Vibrate(handIndex, 0.04f, 0.7f);
			return;
		}
	}

	if (!isAtBelt)
		return;
	if (isAtPile)
		Call(vr, game, "TakeFromPile", gun, -1);
	else if (!HasReserve(gun))
	{
		Game::logMsg("[Reload] nothing left on the belt");
		vr.m_Grab.Vibrate(handIndex, 0.15f, 0.2f);
		return;
	}
	hand.action = Action::Holding;
	hand.isArmed = true;
	hand.isOld = false;
	hand.bullets = GetMagazineSize(vr.m_Grab.GetHand(gunHand).hasSecondPistol ? C_WeaponCSBase::PISTOL : vr.m_Grab.GetHand(gunHand).weaponID);
	if (!state.isEndless && state.ammoType >= 0 && !isAtPile)
		hand.bullets = std::min(hand.bullets, m_Ammo.amounts[state.ammoType]);
	hand.itemId = gun.itemId;
	vr.m_Grab.Vibrate(handIndex, 0.05f, 0.8f);
	Game::logMsg("[Reload] took %s", gun.parts->kind == GunParts::Magazine ? "a magazine" : "a shell");
}

void VrReload::UpdateAction(VR &vr, Game &game, int handIndex)
{
	const int gunHand = 1 - handIndex;
	HandState &hand = m_Hands[handIndex];
	const VrGrab::HandState &grab = vr.m_Grab.GetHand(handIndex);
	const GunInHand &gun = m_Guns[gunHand];
	const bool hasGun = IsManual(gunHand) && gun.itemId == hand.itemId;

	const HandMatrix &controller = vr.m_Hands.GetTransform(static_cast<VrHands::Hand>(handIndex));
	float palm[3];
	GetPalm(controller, handIndex == VrHands::Hand_Left, palm);

	if (hand.action == Action::Pulling)
	{
		if (!hasGun || !grab.isTriggerPressed)
		{
			hand.action = Action::None;
			return;
		}
		float pull = 0.0f;
		for (int axis = 0; axis < 3; ++axis)
			pull += (hand.start[axis] - (palm[axis] - gun.slide[axis])) * gun.axes[axis][2];
		m_Pull[gunHand] = std::clamp(pull, 0.0f, gun.parts->travel);
		// It can be pulled again without letting go of it
		if (pull < gun.parts->travel * ReturnedAmount)
			hand.isPulled = false;
		if (hand.isPulled || pull < gun.parts->travel * PulledAmount)
			return;

		hand.isPulled = true;
		GunState &state = GetState(gun);
		state.isJammed = false;
		if (state.isFresh)
		{
			Load(vr, game, gunHand);
		}
		else if (!state.isEmpty && state.clip != 0)
		{
			// The bullet from the chamber falls out, and the next one takes its place
			Call(vr, game, "RackSlide", gun, 4);
			vr.m_Grab.EjectShell(gunHand);
			state.changed = Clock::now();
			if (state.clip > 0)
				--state.clip;
			if (state.clip == 0)
			{
				SetEmpty(state);
				state.isClosed = state.isOut;
			}
		}
		else
		{
			// An empty magazine holds it back
			Call(vr, game, "RackSlide", gun, 0);
			state.isClosed = state.isOut;
		}
		vr.m_Grab.Vibrate(handIndex, 0.05f, 1.0f);
		vr.m_Grab.Vibrate(gunHand, 0.05f, 0.7f);
		return;
	}

	if (!hasGun)
	{
		hand.action = Action::None;
		return;
	}
	float axes[3][3], middle[3];
	GunAxes(controller, axes);
	for (int row = 0; row < 3; ++row)
		middle[row] = palm[row] + axes[row][1] * (gun.parts->kind == GunParts::Magazine ? 1.2f : 0.3f);
	Loose loose;
	MakeLoose(gun, axes, middle, loose);
	for (int row = 0; row < 3; ++row)
		hand.place[row] = middle[row] + axes[row][1] * 3.4f;
	hand.hasBone = gun.magazineBone < static_cast<int>(loose.bones.size());
	if (hand.hasBone)
		hand.bone = loose.bones[gun.magazineBone];

	GunState &state = GetState(gun);
	float below = 0.0f;
	const bool isAtSeat = gun.parts->kind == GunParts::Magazine && IsAtSeat(gun, middle, grab.isTriggerPressed ? 0.0f : DropTolerance, below);
	const bool canInsert = state.isOut && hand.isArmed && isAtSeat;
	if (!grab.isTriggerPressed && !canInsert)
	{
		// Back to the belt, with the bullets that are in it
		float local[3];
		vr.m_Grab.GetBody().ToLocal(grab.palm, local);
		if (IsAtBelt(local) && gun.parts->kind == GunParts::Magazine)
		{
			if (hand.isOld && m_LosesBullets)
				Call(vr, game, "KeepMagazine", gun, -1);
			vr.m_Grab.Vibrate(handIndex, 0.04f, 0.6f);
			hand.action = Action::None;
			return;
		}
		float velocity[3];
		for (int row = 0; row < 3; ++row)
			velocity[row] = Dot(vr.m_TrackingToWorld.m[row], grab.velocity);
		LetFall(loose, middle, velocity);
		hand.action = Action::None;
		return;
	}

	const float distance = Distance(middle, gun.seat) / m_UnitsPerMeter;
	float unused;
	if (gun.parts->kind == GunParts::Magazine && !IsAtSeat(gun, middle, ArmDistance, unused))
		hand.isArmed = true;
	bool isInserted = false;
	if (gun.parts->kind == GunParts::Shells)
	{
		const bool isFull = vr.m_Grab.IsActive(gunHand) && m_Ammo.clip >= GetShellCapacity(m_Ammo.weaponID);
		if (distance < ShellDistance && !isFull)
		{
			Call(vr, game, "InsertShell", gun, -1);
			if (state.clip >= 0)
				++state.clip;
			isInserted = true;
		}
	}
	else if (canInsert)
	{
		// Without a bullet in the chamber it can't shoot yet
		const bool isReady = !state.isEmpty;
		const bool isOld = hand.isOld && m_LosesBullets;
		Call(vr, game, "InsertMagazine", gun, (isReady ? 1 : 0) | (isOld ? 2 : 0));
		state.isOut = false;
		state.isOldInside = isOld;
		state.magazine = hand.bullets;
		if (isReady && state.clip >= 0 && hand.bullets >= 0)
			state.clip += hand.bullets;
		state.isFresh = !isReady;
		state.changed = state.inserted = Clock::now();
		state.insertedFrom = std::max(below, 0.0f) * m_UnitsPerMeter;
		if (!isReady && gun.slideBone < 0)
		{
			Call(vr, game, "RackSlide", gun, isOld ? 3 : 1);
			state.isFresh = state.isEmpty = false;
		}
		isInserted = true;
	}
	if (isInserted)
	{
		hand.action = Action::None;
		vr.m_Grab.Vibrate(handIndex, 0.06f, 1.0f);
		vr.m_Grab.Vibrate(gunHand, 0.06f, 0.8f);
		return;
	}
	m_Loose.push_back(loose);
}

void VrReload::Update(VR &vr, Game &game, const Ammo &ammo, float floor)
{
	const Clock::time_point now = Clock::now();
	const float deltaSeconds = std::min(std::chrono::duration<float>(now - m_LastUpdate).count(), 0.05f);
	m_LastUpdate = now;
	m_UnitsPerMeter = vr.m_VRScale;
	m_Ammo = ammo;
	m_Loose.clear();

	const bool isAvailable = m_IsEnabled && vr.m_Grab.IsManaged() && vr.AreHandsVisible();
	m_IsBlocking = false;
	m_IsAvailable = isAvailable;
	for (int i = 0; i < 2; ++i)
	{
		GunInHand gun;
		if (isAvailable && FindGun(vr, i, gun))
			m_Guns[i] = std::move(gun);
		else
			m_Guns[i].parts = nullptr;
		m_Pull[i] = 0.0f;
	}
	if (!isAvailable)
	{
		m_Hands[0].action = m_Hands[1].action = Action::None;
		return;
	}

	// A gun whose parts aren't known is reloaded by the game
	bool isUnknown = false;
	for (int i = 0; i < 2; ++i)
	{
		if (vr.m_Grab.GetHand(i).GetSlot() == Holster::None || !vr.m_Grab.IsActive(i))
			continue;
		if (!IsManual(i))
		{
			const VrFit::Model *model;
			VrFit::Part part;
			std::vector<HandMatrix> bones;
			isUnknown = HasMagazine(ammo.weaponID) && vr.m_Grab.PoseItem(vr, i, model, part, bones);
			continue;
		}
		m_Unknown.erase(ammo.weaponID);
		GunState &state = GetState(m_Guns[i]);
		state.ammoType = ammo.type >= 0 && ammo.type < 32 ? ammo.type : -1;
		state.isEndless = ammo.weaponID == C_WeaponCSBase::PISTOL || ammo.weaponID == C_WeaponCSBase::MAGNUM;
		if (ammo.clip >= 0 && now - state.changed > ClipDelay)
		{
			state.clip = ammo.clip;
			if (ammo.clip == 0)
			{
				SetEmpty(state);
			}
			else if (!state.isOut)
			{
				state.isEmpty = state.isFresh = false;
			}
		}
	}
	// Right after drawing it can be taken for the one before
	if (!isUnknown)
		m_UnknownSince = now;
	else if (now - m_UnknownSince > UnknownDelay && m_Unknown.insert(ammo.weaponID).second)
		Game::logMsg("[Reload] weapon %d is reloaded by the game", ammo.weaponID);
	m_IsBlocking = IsBlocking(ammo.weaponID);

	for (int i = 0; i < 2; ++i)
	{
		HandState &hand = m_Hands[i];
		const VrGrab::HandState &grab = vr.m_Grab.GetHand(i);
		const bool isFree = grab.GetSlot() == Holster::None && !grab.isSupporting && !vr.m_Sights.IsHolding(i);
		const bool justPressed = grab.isTriggerPressed && !hand.wasPressed;
		hand.wasPressed = grab.isTriggerPressed;
		if (!isFree)
			hand.action = Action::None;
		else if (hand.action == Action::None && justPressed)
			StartAction(vr, game, i);
		if (hand.action != Action::None)
			UpdateAction(vr, game, i);
	}

	for (int i = 0; i < 2; ++i)
	{
		if (!IsPump(i))
			continue;
		UpdatePump(vr, game, i);
		// The game may have loaded the model again
		if (now > m_NextEventCheck)
		{
			m_NextEventCheck = now + std::chrono::seconds(1);
			RemovePumpEvents(m_Guns[i].model->header);
		}
	}

	for (int i = 0; i < 2; ++i)
		UpdateBelt(vr, game, i, deltaSeconds);
	UpdateFalling(deltaSeconds, floor);
	for (const Falling &falling : m_Falling)
		m_Loose.push_back(falling.loose);
}

void VrReload::ApplyParts(int handIndex, std::vector<HandMatrix> &bones) const
{
	if (!IsManual(handIndex))
		return;
	const GunInHand &gun = m_Guns[handIndex];
	const auto found = m_States.find(gun.weapon);
	if (found == m_States.end() || bones.size() != gun.model->parents.size())
		return;
	const GunState &state = found->second;
	if (IsPump(handIndex) && gun.bones.size() == bones.size())
		bones = gun.bones;

	float offset = m_Pull[handIndex];
	if (gun.parts->locksOpen && state.isEmpty && !state.isClosed)
		offset = gun.parts->travel;
	else if (state.isJammed)
		offset = std::max(offset, gun.parts->travel * JammedPull);
	if (IsPistol(handIndex))
	{
		// Back at once, and forward again
		const float age = std::chrono::duration<float>(Clock::now() - m_Fired[handIndex]).count();
		if (age < 0.11f)
			offset = std::max(offset, gun.parts->travel * std::min(1.0f, (0.11f - age) / 0.065f));
	}
	const bool isMoving = gun.slideBone >= 0 && offset > 0.0f;
	const bool isOut = gun.parts->kind == GunParts::Magazine && state.isOut;
	// Slides the rest of the way in
	const float progress = std::chrono::duration<float>(Clock::now() - state.inserted).count() / std::chrono::duration<float>(InsertTime).count();
	const float missing = !isOut && progress < 1.0f ? state.insertedFrom * (1.0f - progress) : 0.0f;
	if (!isMoving && !isOut && missing <= 0.0f)
		return;

	const HandMatrix magazine = bones[gun.magazineBone];
	const float inside[3] = { magazine.m[0][3], magazine.m[1][3], magazine.m[2][3] };
	for (size_t i = 0; i < bones.size(); ++i)
	{
		const int bone = static_cast<int>(i);
		if (isOut && (gun.model->IsBelow(bone, gun.magazineBone) || gun.model->IsBelow(bone, gun.spareBone)))
		{
			Collapse(bones[i], inside);
		}
		else if (missing > 0.0f && gun.model->IsBelow(bone, gun.magazineBone))
		{
			for (int row = 0; row < 3; ++row)
				bones[i].m[row][3] -= gun.axes[row][1] * missing;
		}
		else if (isMoving && gun.model->IsBelow(bone, gun.slideBone))
		{
			for (int row = 0; row < 3; ++row)
				bones[i].m[row][3] -= gun.axes[row][2] * offset;
		}
	}
}
