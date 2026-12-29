#include "vr_player.h"
#include "vr.h"
#include <Windows.h>
#include "sdk.h"
#include "game.h"
#include "offsets.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
	// Relative to the neck of VrBody, in meters: x right, y up, z back
	constexpr float NeckPlace[3] = { 0.0f, -0.15f, 0.09f };
	constexpr float PelvisPlace[3] = { 0.0f, 0.0f, 0.07f }; // height doesn't matter
	constexpr float ShoulderPlace[3] = { 0.175f, -0.18f, 0.06f };
	constexpr float HeadDepth = 2.0f; // game units below the neck bone

	// studiohdr_t and mstudiobone_t
	constexpr int StudioId = 0x54534449;
	constexpr int ChecksumOffset = 8;
	constexpr int NumBonesOffset = 156;
	constexpr int BonesOffset = 160;
	constexpr int BoneSize = 216;
	constexpr int BoneParentOffset = 4;
	constexpr int MaxBones = 128;

	// Where things are on the body, relative to the neck like above
	struct Place
	{
		float position[3];
		float axes[2][3]; // forward and up of a gun, or thumb side and fingers of a hand
	};
	constexpr Place RiflePlace = { { 0.11f, -0.27f, 0.25f }, { { -0.28f, -0.96f, 0.0f }, { 0.96f, -0.28f, 0.0f } } };
	constexpr Place SlingPlace = { { 0.06f, -0.42f, -0.17f }, { { -0.45f, -0.89f, 0.0f }, { -0.89f, 0.45f, 0.0f } } };
	constexpr Place SecondRiflePlace = { { -0.13f, -0.27f, 0.29f }, { { 0.28f, -0.96f, 0.0f }, { 0.96f, 0.28f, 0.0f } } };
	constexpr Place PistolPlace = { { 0.205f, -0.52f, 0.06f }, { { 0.05f, -0.98f, -0.17f }, { 0.0f, 0.17f, -0.98f } } };
	constexpr Place LeftPistolPlace = { { -0.205f, -0.52f, 0.12f }, { { -0.05f, -0.98f, -0.17f }, { 0.0f, 0.17f, -0.98f } } };
	constexpr Place MeleePlace = { { 0.215f, -0.46f, 0.12f }, { { 0.06f, -0.93f, 0.36f }, { 0.0f, 0.36f, 0.93f } } };
	constexpr Place ThrowablePlace = { { -0.215f, -0.54f, 0.02f }, { { -0.08f, 1.0f, 0.0f }, { -1.0f, -0.08f, 0.0f } } };
	constexpr Place PackPlace = { { -0.09f, -0.33f, 0.27f }, { { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } } };
	constexpr Place PillsPlace = { { 0.03f, -0.33f, -0.10f }, { { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, -1.0f } } };

	// The middle of things that are held at their edge: fingers, cross product, thumb side of
	// the hand, in game units
	const struct
	{
		const char *name;
		float middle[3];
	} Middles[] =
	{
		{ "v_medkit.", { 0.0f, 3.9f, 0.5f } },
		{ "v_defibrillator.", { 1.3f, 5.7f, 0.0f } },
		{ "_ammopack.", { -0.2f, 6.0f, -1.2f } },
		{ "v_adrenaline.", { -0.7f, 0.0f, -1.9f } },
	};

	template<typename T>
	T Read(const char *data, int offset)
	{
		T value;
		memcpy(&value, data + offset, sizeof(value));
		return value;
	}
}

void VrPlayer::Reset()
{
	m_Header = nullptr;
	m_IsPending = m_IsDrawing = m_HasFloor = m_IsUpright = false;
}

void VrPlayer::ReadModel(const char *header)
{
	m_Header = header;
	m_Checksum = Read<int>(header, ChecksumOffset);
	m_Roles.clear();
	m_Pelvis = m_Neck = -1;

	const int numBones = Read<int>(header, NumBonesOffset);
	const int bonesOffset = Read<int>(header, BonesOffset);
	for (int bone = 0; bone < numBones; ++bone)
	{
		const int offset = bonesOffset + bone * BoneSize;
		const char *name = header + offset + Read<int>(header, offset);
		const int parent = Read<int>(header, offset + BoneParentOffset);
		Role role = parent >= 0 && parent < bone ? m_Roles[parent] : Body;
		if (strcmp(name, "ValveBiped.Bip01_Head1") == 0)
			role = Head;
		else if (strcmp(name, "ValveBiped.Bip01_L_UpperArm") == 0)
			role = LeftArm;
		else if (strcmp(name, "ValveBiped.Bip01_R_UpperArm") == 0)
			role = RightArm;
		else if (strcmp(name, "ValveBiped.Bip01_Pelvis") == 0)
			m_Pelvis = bone;
		else if (strcmp(name, "ValveBiped.Bip01_Neck1") == 0)
			m_Neck = bone;
		m_Roles.push_back(role);
	}
}

void VrPlayer::Draw(VR &vr, void *localPlayer)
{
	if (!m_IsPending || m_IsDrawing)
		return;
	m_IsPending = false;
	m_IsUpright = false;
	if (!m_IsEnabled || !localPlayer || !vr.m_Grab.GetBody().IsValid())
		return;

	// The player's own function skips it in first person, the one of C_BaseAnimating doesn't.
	// That is an IClientRenderable, 4 bytes in.
	struct RenderableInstance { unsigned char alpha; };
	typedef int(__thiscall *tDrawModel)(void *thisptr, int flags, const RenderableInstance &instance);
	static const tDrawModel drawModel = reinterpret_cast<tDrawModel>(g_Game->m_Offsets->AnimatingDrawModel.address);
	constexpr int studioRender = 1;
	constexpr uintptr_t readyToDrawOffset = 0x160; // C_BaseAnimating::m_bReadyToDraw, from the renderable
	char *renderable = static_cast<char *>(localPlayer) + 4;
	bool &isReady = *reinterpret_cast<bool *>(renderable + readyToDrawOffset);
	const bool wasReady = isReady;
	const RenderableInstance instance = { 255 };

	m_IsDrawing = true;
	isReady = true;
	drawModel(renderable, studioRender, instance);
	isReady = wasReady;
	m_IsDrawing = false;
}

void VrPlayer::CollectItems(VR &vr, std::vector<Item> &items) const
{
	items.clear();
	if (!m_IsEnabled || !m_IsUpright)
		return;

	const VrBody &body = vr.m_Grab.GetBody();
	const auto add = [&](const VrFit::Model &model, const Place &place, bool isGun, VrFit::Part part)
	{
		// Direction from the body to the world, without scale
		const auto turn = [&](const float local[3], float out[3])
		{
			const float zero[3] = {};
			float from[3], to[3];
			body.FromLocal(zero, from);
			body.FromLocal(local, to);
			float length = 0.0f;
			for (int row = 0; row < 3; ++row)
			{
				out[row] = 0.0f;
				for (int column = 0; column < 3; ++column)
					out[row] += vr.m_TrackingToWorld.m[row][column] * (to[column] - from[column]);
				length += out[row] * out[row];
			}
			length = std::max(std::sqrt(length), 1e-6f);
			for (int row = 0; row < 3; ++row)
				out[row] /= length;
		};
		float first[3], second[3], third[3];
		turn(place.axes[0], first);
		turn(place.axes[1], second);
		// left = up x forward, and the hand's middle axis = thumb side x fingers
		const float *a = isGun ? second : first;
		const float *b = isGun ? first : second;
		for (int i = 0; i < 3; ++i)
			third[i] = a[(i + 1) % 3] * b[(i + 2) % 3] - a[(i + 2) % 3] * b[(i + 1) % 3];

		float axes[3][3], tracking[3], grip[3];
		body.FromLocal(place.position, tracking);
		for (int row = 0; row < 3; ++row)
		{
			axes[row][0] = isGun ? third[row] : second[row];
			axes[row][1] = isGun ? second[row] : third[row];
			axes[row][2] = first[row];
			grip[row] = vr.m_TrackingToWorld.m[row][3];
			for (int column = 0; column < 3; ++column)
				grip[row] += vr.m_TrackingToWorld.m[row][column] * tracking[column];
		}
		for (const auto &entry : Middles)
		{
			if (isGun || model.name.find(entry.name) == std::string::npos)
				continue;
			for (int row = 0; row < 3; ++row)
				grip[row] -= axes[row][0] * entry.middle[0] + axes[row][1] * entry.middle[1] + axes[row][2] * entry.middle[2];
			break;
		}

		Item item;
		item.model = &model;
		if (vr.m_Fit.PoseAt(model, true, grip, axes, isGun, part, item.bones))
			items.push_back(std::move(item));
	};

	for (int place = 0; place < VrGrab::NumWorn; ++place)
	{
		VrGrab::Stored stored;
		if (!vr.m_Grab.GetWorn(place, stored))
			continue;
		const VrFit::Model *model = vr.m_Fit.GetWeaponModel(stored.weapon);
		if (!model && stored.itemId)
			model = vr.m_Fit.GetItemModel(stored.itemId);
		if (model)
			add(*model, place == VrGrab::OnBack ? RiflePlace : place == VrGrab::OnChest ? SlingPlace : SecondRiflePlace, true, VrFit::Part::All);
	}

	for (int slot = 1; slot <= VrGrab::NumItems; ++slot)
	{
		for (int extra = 0; extra < 2; ++extra)
		{
			VrGrab::Stored stored;
			if (!vr.m_Grab.GetStored(static_cast<Holster>(slot), extra != 0, stored))
				continue;
			const VrFit::Model *model = vr.m_Fit.GetWeaponModel(stored.weapon);
			if (!model && stored.itemId)
				model = vr.m_Fit.GetItemModel(stored.itemId);
			if (!model)
				continue;
			const bool isMelee = model->name.find("/melee/") != std::string::npos;
			switch (static_cast<Holster>(slot))
			{
			case Holster::Primary:
				if (extra)
					add(*model, SecondRiflePlace, true, VrFit::Part::All);
				break;
			case Holster::Secondary:
				if (isMelee)
				{
					const bool isChainsaw = model->name.find("chainsaw") != std::string::npos;
					add(*model, isChainsaw ? SecondRiflePlace : MeleePlace, isChainsaw, VrFit::Part::All);
				}
				else if (model->isPair)
				{
					add(*model, PistolPlace, true, VrFit::Part::RightGun);
					add(*model, LeftPistolPlace, true, VrFit::Part::LeftGun);
				}
				else
				{
					add(*model, extra ? LeftPistolPlace : PistolPlace, true, VrFit::Part::All);
				}
				break;
			case Holster::Throwable:
				add(*model, ThrowablePlace, false, VrFit::Part::All);
				break;
			case Holster::Medkit:
				add(*model, PackPlace, false, VrFit::Part::All);
				break;
			case Holster::Pills:
				add(*model, PillsPlace, false, VrFit::Part::All);
				break;
			default:
				break;
			}
		}
	}
}

const HandMatrix *VrPlayer::PoseBones(VR &vr, const void *state, const ModelRenderInfo_t &info, const void *boneToWorld)
{
	const char *header = state ? static_cast<const char *const *>(state)[0] : nullptr;
	if (!header || !boneToWorld || Read<int>(header, 0) != StudioId)
		return nullptr;
	if (header != m_Header || Read<int>(header, ChecksumOffset) != m_Checksum)
		ReadModel(header);
	const int numBones = static_cast<int>(m_Roles.size());
	if (m_Pelvis < 0 || m_Neck < 0 || numBones > MaxBones)
		return nullptr;

	// The engine reads them as aligned vectors
	alignas(16) static HandMatrix bones[MaxBones];
	memcpy(bones, boneToWorld, numBones * sizeof(HandMatrix));

	// Lying on the ground, hanging from a ledge and so on: it can't be under the head
	const float pelvisHeight = bones[m_Pelvis].m[2][3];
	const float neckHeight = bones[m_Neck].m[2][3];
	if (neckHeight - pelvisHeight < 10.0f)
		return nullptr;

	const VrBody &body = vr.m_Grab.GetBody();
	const auto toWorld = [&](float x, float y, float z, float out[3])
	{
		const float local[3] = { x, y, z };
		float tracking[3];
		body.FromLocal(local, tracking);
		for (int row = 0; row < 3; ++row)
		{
			out[row] = vr.m_TrackingToWorld.m[row][3];
			for (int column = 0; column < 3; ++column)
				out[row] += vr.m_TrackingToWorld.m[row][column] * tracking[column];
		}
	};
	float neck[3], pelvis[3], front[3], shoulders[2][3];
	toWorld(NeckPlace[0], NeckPlace[1], NeckPlace[2], neck);
	toWorld(PelvisPlace[0], NeckPlace[1], PelvisPlace[2], pelvis);
	toWorld(NeckPlace[0], NeckPlace[1], NeckPlace[2] - 1.0f, front);
	toWorld(-ShoulderPlace[0], ShoulderPlace[1], ShoulderPlace[2], shoulders[0]);
	toWorld(ShoulderPlace[0], ShoulderPlace[1], ShoulderPlace[2], shoulders[1]);

	// Turn it to where the body points
	constexpr float degrees = 57.29578f;
	const float turn = std::atan2(front[1] - neck[1], front[0] - neck[0]) - info.angles.y / degrees;
	const float c = std::cos(turn), s = std::sin(turn);
	const float center[2] = { bones[m_Neck].m[0][3], bones[m_Neck].m[1][3] };
	const auto rotate = [&](float &x, float &y)
	{
		const float oldX = x;
		x = c * oldX - s * y;
		y = s * oldX + c * y;
	};
	for (int i = 0; i < numBones; ++i)
	{
		HandMatrix &bone = bones[i];
		bone.m[0][3] -= center[0];
		bone.m[1][3] -= center[1];
		for (int column = 0; column < 4; ++column)
			rotate(bone.m[0][column], bone.m[1][column]);
	}

	// Under the head: the animation leans forward, which would put the hips far behind
	const float pelvisOffset[2] = { pelvis[0] - bones[m_Pelvis].m[0][3], pelvis[1] - bones[m_Pelvis].m[1][3] };
	const float neckOffset[2] = { neck[0] - bones[m_Neck].m[0][3], neck[1] - bones[m_Neck].m[1][3] };
	const float floor = info.origin.z;
	m_Floor = floor;
	m_HasFloor = true;
	const float scale = std::clamp((neck[2] - floor) / std::max(neckHeight - floor, 1.0f), 0.45f, 1.3f);
	for (int i = 0; i < numBones; ++i)
	{
		HandMatrix &bone = bones[i];
		const float amount = std::clamp((bone.m[2][3] - pelvisHeight) / (neckHeight - pelvisHeight), 0.0f, 1.0f);
		for (int axis = 0; axis < 2; ++axis)
			bone.m[axis][3] += pelvisOffset[axis] + (neckOffset[axis] - pelvisOffset[axis]) * amount;
		bone.m[2][3] = floor + (bone.m[2][3] - floor) * scale;
	}

	// The arms end where the hands' arms start
	const float head[3] = { bones[m_Neck].m[0][3], bones[m_Neck].m[1][3], bones[m_Neck].m[2][3] - HeadDepth };
	for (int i = 0; i < numBones; ++i)
	{
		if (m_Roles[i] == Body)
			continue;
		const float *point = m_Roles[i] == Head ? head : shoulders[m_Roles[i] == LeftArm ? 0 : 1];
		for (int row = 0; row < 3; ++row)
		{
			bones[i].m[row][0] = bones[i].m[row][1] = bones[i].m[row][2] = 0.0f;
			bones[i].m[row][3] = point[row];
		}
	}

	if (!m_WasLogged)
	{
		m_WasLogged = true;
		Game::logMsg("[Body] drawing, %d bones, height %.2f", numBones, scale);
	}
	m_IsUpright = true;
	return bones;
}
