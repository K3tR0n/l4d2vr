#include "vr_fit.h"
#include <Windows.h>
#include "sdk.h"
#include "game.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
	const char *const BoneNames[] =
	{
		"Hand", "Finger1", "Finger4",
		// Middle and ring finger, curled around the grip
		"Finger2", "Finger21", "Finger22", "Finger3", "Finger31", "Finger32"
	};
	constexpr int NumBones = sizeof(BoneNames) / sizeof(BoneNames[0]);

	// Distance from where the game holds it to the end of the handle, in game units
	const struct
	{
		const char *name;
		float shift;
	} HandleShifts[] =
	{
		{ "v_bat.", 3.5f },
		{ "v_cricket_bat.", 6.0f },
		{ "v_crowbar.", 8.0f },
		{ "v_electric_guitar.", 10.5f },
		{ "v_fireaxe.", 17.0f },
		{ "v_golfclub.", 20.0f },
		{ "v_katana.", 8.5f },
		{ "v_pitchfork.", 7.0f },
		{ "v_shovel.", 20.0f },
	};

	// The same points of the right glove when making a fist, in the controller's raw pose space
	constexpr float GloveWrist[3] = { 0.034f, 0.037f, 0.165f };
	constexpr float GloveIndex[3] = { 0.038f, -0.001f, 0.080f };
	constexpr float GlovePinky[3] = { 0.030f, -0.042f, 0.135f };

	// Layout of studiohdr_t and mstudiobone_t
	constexpr int StudioId = 0x54534449; // IDST
	constexpr int ChecksumOffset = 8;
	constexpr int NumBonesOffset = 156;
	constexpr int BonesOffset = 160;
	constexpr int BoneSize = 216;
	constexpr int BoneParentOffset = 4;
	// mstudioattachment_t
	constexpr int NumAttachmentsOffset = 240;
	constexpr int AttachmentsOffset = 244;
	constexpr int AttachmentSize = 92;
	constexpr int AttachmentBoneOffset = 8;
	constexpr int AttachmentMatrixOffset = 12;

	template<typename T>
	T Read(const char *data, int offset)
	{
		T value;
		memcpy(&value, data + offset, sizeof(value));
		return value;
	}

	float Dot(const float a[3], const float b[3])
	{
		return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
	}

	void Cross(const float a[3], const float b[3], float out[3])
	{
		for (int i = 0; i < 3; ++i)
			out[i] = a[(i + 1) % 3] * b[(i + 2) % 3] - a[(i + 2) % 3] * b[(i + 1) % 3];
	}

	bool Normalize(float v[3])
	{
		const float length = std::sqrt(Dot(v, v));
		if (!(length > 1e-4f))
			return false;
		for (int i = 0; i < 3; ++i)
			v[i] /= length;
		return true;
	}

	// Columns: direction of the fingers, their cross product, direction to the thumb
	bool HandAxes(const float wrist[3], const float index[3], const float pinky[3], float axes[3][3])
	{
		float up[3], fingers[3];
		for (int i = 0; i < 3; ++i)
		{
			up[i] = index[i] - pinky[i];
			fingers[i] = (index[i] + pinky[i]) * 0.5f - wrist[i];
		}
		if (!Normalize(up))
			return false;
		const float along = Dot(fingers, up);
		for (int i = 0; i < 3; ++i)
			fingers[i] -= up[i] * along;
		if (!Normalize(fingers))
			return false;

		for (int i = 0; i < 3; ++i)
		{
			const int j = (i + 1) % 3;
			const int k = (i + 2) % 3;
			axes[i][0] = fingers[i];
			axes[i][1] = up[j] * fingers[k] - up[k] * fingers[j];
			axes[i][2] = up[i];
		}
		return true;
	}

	void ToWorld(const HandMatrix &matrix, const float in[3], bool mirror, float out[3])
	{
		const float x = mirror ? -in[0] : in[0];
		for (int row = 0; row < 3; ++row)
			out[row] = matrix.m[row][0] * x + matrix.m[row][1] * in[1] + matrix.m[row][2] * in[2] + matrix.m[row][3];
	}

	void Column(const HandMatrix &matrix, int column, float out[3])
	{
		for (int row = 0; row < 3; ++row)
			out[row] = matrix.m[row][column];
	}

	// Rotation of the glove when making a fist, in the world
	bool GloveAxes(const HandMatrix &controllerToWorld, bool isLeftHand, float axes[3][3])
	{
		float wrist[3], index[3], pinky[3];
		ToWorld(controllerToWorld, GloveWrist, isLeftHand, wrist);
		ToWorld(controllerToWorld, GloveIndex, isLeftHand, index);
		ToWorld(controllerToWorld, GlovePinky, isLeftHand, pinky);
		return HandAxes(wrist, index, pinky, axes);
	}

	// Where the game's own hand holds the item, in the world
	bool HandFrame(const VrFit::Model &model, const std::vector<HandMatrix> &bones, int side, float grip[3], float axes[3][3])
	{
		const int *indices = model.handBones[side];
		float points[NumBones][3];
		for (int i = 0; i < NumBones; ++i)
			Column(bones[indices[i]], 3, points[i]);
		if (!HandAxes(points[0], points[1], points[2], axes))
			return false;

		for (int axis = 0; axis < 3; ++axis)
		{
			grip[axis] = 0.0f;
			for (int i = 3; i < NumBones; ++i)
				grip[axis] += points[i][axis] / (NumBones - 3);
			grip[axis] -= axes[axis][2] * model.handleShift;
		}
		return true;
	}
}

int VrFit::Model::FindBone(const char *bone) const
{
	for (size_t i = 0; i < boneNames.size(); ++i)
	{
		if (boneNames[i] == bone)
			return static_cast<int>(i);
	}
	return -1;
}

bool VrFit::Model::IsBelow(int bone, int parent) const
{
	while (bone >= 0 && bone != parent)
		bone = parents[bone];
	return bone >= 0 && parent >= 0;
}

void VrFit::Reset()
{
	m_Models.clear();
	m_Current = -1;
	m_Items.clear();
	m_Weapons.clear();
	m_NotedWeapon = nullptr;
	m_NotedCount = 0;
	m_NewItem = m_NewCount = 0;
	m_NewModel = -1;
	m_IsPair = m_IsPairSwapped = false;
	m_PairShotChecks = 0;
}

VrFit::Model *VrFit::Find(const char *header, const ModelRenderInfo_t &info)
{
	const int checksum = Read<int>(header, ChecksumOffset);
	for (Model &model : m_Models)
	{
		if (model.header == header && model.checksum == checksum)
			return &model;
	}

	// Only viewmodels are of interest
	const char *name = g_Game->m_ModelInfo->GetModelName(info.pModel);
	if (!name || !strstr(name, "/v_") || strstr(name, "/arms/"))
		return nullptr;

	// The same model can be loaded again at another address
	Model *result = nullptr;
	for (Model &model : m_Models)
	{
		if (model.name == name)
			result = &model;
	}
	if (!result)
	{
		m_Models.emplace_back();
		result = &m_Models.back();
	}

	Model &model = *result;
	model = Model();
	model.header = header;
	model.checksum = checksum;
	model.name = name;
	model.isPair = strstr(name, "dual_pistol") != nullptr;
	for (const auto &entry : HandleShifts)
	{
		if (strstr(name, entry.name))
			model.handleShift = entry.shift;
	}

	int found = 0;
	const int numBones = Read<int>(header, NumBonesOffset);
	const int bonesOffset = Read<int>(header, BonesOffset);
	for (int bone = 0; bone < numBones; ++bone)
	{
		const int offset = bonesOffset + bone * BoneSize;
		const char *boneName = header + offset + Read<int>(header, offset);
		model.parents.push_back(Read<int>(header, offset + BoneParentOffset));
		model.boneNames.push_back(boneName);

		if (strcmp(boneName, "ValveBiped.weapon_bone") == 0)
			model.weaponBones[0] = bone;
		else if (strcmp(boneName, "ValveBiped.weapon_bone_l") == 0)
			model.weaponBones[1] = bone;
		else if (strcmp(boneName, "ValveBiped.weapon_clip") == 0)
			model.clipBone = bone;

		for (int side = 0; side < 2; ++side)
		{
			const char *prefix = side == 0 ? "ValveBiped.Bip01_R_" : "ValveBiped.Bip01_L_";
			const size_t length = strlen(prefix);
			if (strncmp(boneName, prefix, length) != 0)
				continue;
			for (int i = 0; i < NumBones; ++i)
			{
				if (strcmp(boneName + length, BoneNames[i]) == 0)
				{
					model.handBones[side][i] = bone;
					++found;
				}
			}
		}
	}
	const int numAttachments = Read<int>(header, NumAttachmentsOffset);
	const int attachmentsOffset = Read<int>(header, AttachmentsOffset);
	for (int i = 0; i < numAttachments; ++i)
	{
		const int offset = attachmentsOffset + i * AttachmentSize;
		const char *name = header + offset + Read<int>(header, offset);
		VrFit::Attachment *attachment = nullptr;
		const int bone = Read<int>(header, offset + AttachmentBoneOffset);
		if (bone < 0 || bone >= numBones)
			continue;
		// The names of a pair's attachments are mixed up in some custom models
		int side = 0;
		for (int parent = bone; model.isPair && parent >= 0; parent = model.parents[parent])
		{
			if (parent == model.weaponBones[1] || parent == model.handBones[1][0])
			{
				side = 1;
				break;
			}
			if (parent == model.weaponBones[0] || parent == model.handBones[0][0])
				break;
		}
		if (strcmp(name, "muzzle_flash") == 0 || strcmp(name, "muzzle_flash_r") == 0 || strcmp(name, "muzzle_flash_l") == 0)
			attachment = &model.muzzle[side];
		else if (strcmp(name, "shell") == 0 || strcmp(name, "shell_r") == 0 || strcmp(name, "shell_l") == 0)
			attachment = &model.shell[side];
		if (!attachment)
			continue;
		attachment->bone = bone;
		attachment->local = Read<HandMatrix>(header, offset + AttachmentMatrixOffset);
	}
	for (int side = 0; side < 2; ++side)
	{
		model.gunBones[side] = model.weaponBones[side];
		for (int bone = model.muzzle[side].bone; bone >= 0 && bone != model.weaponBones[side]; bone = model.parents[bone])
		{
			// Right below a hand
			const int parent = model.parents[bone];
			if (parent < 0 || (parent != model.handBones[0][0] && parent != model.handBones[1][0]))
				continue;
			model.gunBones[side] = bone;
			Game::logMsg("[Fit] %s has a gun bone of its own, %d", name, bone);
			break;
		}
	}
	model.hasHand = found == NumBones * 2;
	if (!model.hasHand)
		Game::logMsg("[Fit] %s has no hands", name);
	return result;
}

const VrFit::Model *VrFit::Capture(const void *state, const ModelRenderInfo_t &info, const void *boneToWorld, int slot, int item)
{
	if (!state || !info.pModel || !boneToWorld)
		return nullptr;

	// The first members of DrawModelState_t are the studiohdr_t and studiohwdata_t
	const char *header = static_cast<const char *const *>(state)[0];
	if (!header || Read<int>(header, 0) != StudioId)
		return nullptr;

	Model *found = Find(header, info);
	if (!found)
		return nullptr;
	Model &model = *found;
	m_Current = static_cast<int>(found - m_Models.data());

	model.hardwareData = static_cast<const void *const *>(state)[1];
	model.model = info.pModel;
	model.skin = info.skin;
	model.body = info.body;
	model.bones.resize(model.parents.size());
	memcpy(model.bones.data(), boneToWorld, model.bones.size() * sizeof(HandMatrix));

	// The viewmodel can still show the previous weapon for a moment, or even switch back and
	// forth while the server and the client disagree. Only trust what stays the same.
	constexpr int captures = 6; // two per frame
	if (item > 0)
	{
		constexpr int replaceCaptures = 60; // a second pistol gives an item another model
		if (item != m_NewItem || m_Current != m_NewModel)
			m_NewCount = 0;
		m_NewItem = item;
		m_NewModel = m_Current;
		++m_NewCount;

		const auto known = m_Items.find(item);
		const bool isKnown = known != m_Items.end();
		if ((!isKnown && m_NewCount >= captures) || (isKnown && known->second != m_Current && m_NewCount >= replaceCaptures))
		{
			Game::logMsg("[Fit] item %d is %s", item, model.name.c_str());
			m_Items[item] = m_Current;
		}
	}
	if (slot == 2)
		m_IsPair = model.isPair;

	float grip[3], axes[3][3];
	if (!model.hasHand || !HandFrame(model, model.bones, 0, grip, axes))
		return &model;

	Vector forward, right, up;
	QAngle angles = info.angles;
	QAngle::AngleVectors(angles, &forward, &right, &up);
	const float basis[3][3] = { { forward.x, forward.y, forward.z }, { -right.x, -right.y, -right.z }, { up.x, up.y, up.z } };
	const float offset[3] = { grip[0] - info.origin.x, grip[1] - info.origin.y, grip[2] - info.origin.z };

	// Not set up yet, or something unexpected
	if (!(Dot(offset, offset) < 100.0f * 100.0f))
		return &model;

	for (int row = 0; row < 3; ++row)
	{
		model.grip[row] = Dot(basis[row], offset);
		for (int column = 0; column < 3; ++column)
		{
			const float axis[3] = { axes[0][column], axes[1][column], axes[2][column] };
			model.axes[row][column] = Dot(basis[row], axis);
		}
	}

	for (int row = 0; row < 3; ++row)
	{
		model.basis[row][0] = basis[1][row];
		model.basis[row][1] = basis[2][row];
		model.basis[row][2] = basis[0][row];
	}
	UpdateRest(model, info.origin, item > 0 && m_NewCount >= captures);
	if (model.isPair)
		UpdatePairSwap(model);

	if (!model.isFitted)
	{
		model.isFitted = true;
		Game::logMsg("[Fit] %s slot %d grip %.1f %.1f %.1f", model.name.c_str(), slot, model.grip[0], model.grip[1], model.grip[2]);
	}
	return &model;
}

void VrFit::UpdateRest(Model &model, const Vector &origin, bool isCertain)
{
	// Both wrists and the weapon itself, relative to the viewmodel
	const int tracked[3] = { model.handBones[0][0], model.handBones[1][0], model.weaponBones[0] >= 0 ? model.weaponBones[0] : model.handBones[0][0] };
	float movement = 0.0f;
	for (int i = 0; i < 3; ++i)
	{
		const HandMatrix &bone = model.bones[tracked[i]];
		const float offset[3] = { bone.m[0][3] - origin.x, bone.m[1][3] - origin.y, bone.m[2][3] - origin.z };
		for (int axis = 0; axis < 3; ++axis)
		{
			const float value = model.basis[0][axis] * offset[0] + model.basis[1][axis] * offset[1] + model.basis[2][axis] * offset[2];
			movement += std::fabs(value - model.lastPoints[i][axis]);
			model.lastPoints[i][axis] = value;
		}
	}

	constexpr float maxMovement = 0.06f; // game units, breathing is slower than that
	constexpr int maxCount = 30;
	model.stillCount = movement < maxMovement ? std::min(model.stillCount + 1, maxCount) : 0;
	if (isCertain && (model.restBones.empty() || model.stillCount >= model.restCount))
	{
		model.restCount = model.stillCount;
		model.restBones = model.bones;
		memcpy(model.restPoints, model.lastPoints, sizeof(model.restPoints));
		memcpy(model.restBasis, model.basis, sizeof(model.restBasis));
	}
}

namespace
{
	float GetHandMovement(const VrFit::Model &model, int side)
	{
		float sum = 0.0f;
		for (int axis = 0; axis < 3; ++axis)
		{
			const float difference = model.lastPoints[side][axis] - model.restPoints[side][axis];
			sum += difference * difference;
		}
		return std::sqrt(sum);
	}
}

void VrFit::OnPairShot(bool isSecondPistol)
{
	if (m_Current < 0 || !m_Models[m_Current].isPair)
		return;
	m_WasSecondPistol = isSecondPistol;
	m_PairShotChecks = 16; // two per frame
	for (int side = 0; side < 2; ++side)
		m_PairMovement[side] = GetHandMovement(m_Models[m_Current], side);
}

void VrFit::UpdatePairSwap(const Model &model)
{
	if (m_PairShotChecks <= 0 || model.restBones.empty())
		return;
	--m_PairShotChecks;

	// Only the recoil of the new shot counts, the last one may still be going on
	constexpr float minMovement = 0.25f; // game units
	const float right = GetHandMovement(model, 0) - m_PairMovement[0];
	const float left = GetHandMovement(model, 1) - m_PairMovement[1];
	if (std::max(right, left) < minMovement)
		return;
	m_PairShotChecks = 0;
	// Each hand keeps its gun. They used to trade places so that the one that shot could move, but
	// they aren't held quite the same, so both jumped sideways.
}

bool VrFit::Apply(const HandMatrix &controllerToWorld, bool isLeftHand, bool keepAngles, Vector &origin, QAngle &angles) const
{
	if (m_Current < 0 || !m_Models[m_Current].isFitted)
		return false;
	const Model &model = m_Models[m_Current];

	// Viewmodel to world, columns: forward, left, up
	float rotation[3][3];
	if (keepAngles)
	{
		Vector forward, right, up;
		QAngle::AngleVectors(angles, &forward, &right, &up);
		const float columns[3][3] = { { forward.x, forward.y, forward.z }, { -right.x, -right.y, -right.z }, { up.x, up.y, up.z } };
		for (int row = 0; row < 3; ++row)
		{
			for (int column = 0; column < 3; ++column)
				rotation[row][column] = columns[column][row];
		}
	}
	else
	{
		float glove[3][3];
		if (!GloveAxes(controllerToWorld, isLeftHand, glove))
			return false;
		for (int row = 0; row < 3; ++row)
		{
			for (int column = 0; column < 3; ++column)
				rotation[row][column] = Dot(glove[row], model.axes[column]);
		}
		const Vector forward(rotation[0][0], rotation[1][0], rotation[2][0]);
		const Vector up(rotation[0][2], rotation[1][2], rotation[2][2]);
		QAngle::VectorAngles(forward, up, angles);
	}

	float grip[3];
	ToWorld(controllerToWorld, GloveGrip, isLeftHand, grip);
	origin.x = grip[0] - Dot(rotation[0], model.grip);
	origin.y = grip[1] - Dot(rotation[1], model.grip);
	origin.z = grip[2] - Dot(rotation[2], model.grip);
	return true;
}

bool VrFit::Pose(const Model &model, bool isAtRest, const HandMatrix &controllerToWorld, bool isLeftHand, bool isGun, Part part, std::vector<HandMatrix> &bones) const
{
	float grip[3], axes[3][3];
	ToWorld(controllerToWorld, GloveGrip, isLeftHand, grip);

	if (isGun)
	{
		// The barrel points where the viewmodel looks, like for the active weapon. That is 45
		// degrees down from the controller's raw pose.
		constexpr float h = 0.70710678f;
		const float directions[3][3] = { { -1.0f, 0.0f, 0.0f }, { 0.0f, h, -h }, { 0.0f, -h, -h } };
		for (int column = 0; column < 3; ++column)
		{
			float axis[3];
			for (int row = 0; row < 3; ++row)
				axis[row] = Dot(controllerToWorld.m[row], directions[column]);
			if (!Normalize(axis))
				return false;
			for (int row = 0; row < 3; ++row)
				axes[row][column] = axis[row];
		}
	}
	else if (!GloveAxes(controllerToWorld, isLeftHand, axes))
	{
		return false;
	}
	return PoseAt(model, isAtRest, grip, axes, isGun, part, bones);
}

bool VrFit::PoseAt(const Model &model, bool isAtRest, const float newGrip[3], const float newAxes[3][3], bool isGun, Part part, std::vector<HandMatrix> &bones) const
{
	const int side = part == Part::LeftGun ? 1 : 0;
	const bool useRest = isAtRest && !model.restBones.empty();
	const std::vector<HandMatrix> &source = useRest ? model.restBones : model.bones;
	const auto &basis = useRest ? model.restBasis : model.basis;
	if (!model.hasHand || source.empty())
		return false;

	// Two matching frames: how the item is held in the game, and how it should be held
	float oldGrip[3], oldAxes[3][3];
	if (!HandFrame(model, source, side, oldGrip, oldAxes))
		return false;
	if (isGun)
		memcpy(oldAxes, basis, sizeof(oldAxes));

	// The guns of a pair don't point exactly forward, but the bullets do
	if (isGun && part != Part::All && model.muzzle[side].bone >= 0 && !model.restBones.empty())
	{
		const HandMatrix muzzle = HandMatrixMultiply(model.restBones[model.muzzle[side].bone], model.muzzle[side].local);
		const float barrel[3] = { muzzle.m[0][0], muzzle.m[1][0], muzzle.m[2][0] };
		float local[3]; // left, up, forward
		for (int column = 0; column < 3; ++column)
			local[column] = model.restBasis[0][column] * barrel[0] + model.restBasis[1][column] * barrel[1] + model.restBasis[2][column] * barrel[2];
		if (Normalize(local) && local[2] > 0.85f)
		{
			float axes[3][3], forward[3], left[3], up[3];
			for (int row = 0; row < 3; ++row)
			{
				forward[row] = Dot(basis[row], local);
				up[row] = basis[row][1];
			}
			Cross(up, forward, left);
			if (Normalize(left))
			{
				Cross(forward, left, up);
				for (int row = 0; row < 3; ++row)
				{
					axes[row][0] = left[row];
					axes[row][1] = up[row];
					axes[row][2] = forward[row];
				}
				memcpy(oldAxes, axes, sizeof(oldAxes));
			}
		}
	}

	HandMatrix move;
	for (int row = 0; row < 3; ++row)
	{
		for (int column = 0; column < 3; ++column)
			move.m[row][column] = Dot(newAxes[row], oldAxes[column]);
		move.m[row][3] = newGrip[row] - Dot(move.m[row], oldGrip);
	}

	bones.resize(source.size());
	for (size_t i = 0; i < bones.size(); ++i)
		bones[i] = HandMatrixMultiply(move, source[i]);

	if (part != Part::All)
	{
		// Shrink the other gun to a point inside of this one. Its bones belong to the second
		// weapon bone, or to the hand that holds it in many custom models.
		const int hidden[2] = { model.weaponBones[1 - side], model.handBones[1 - side][0] };
		for (size_t i = 0; i < bones.size(); ++i)
		{
			int bone = static_cast<int>(i);
			while (bone >= 0 && bone != hidden[0] && bone != hidden[1])
				bone = model.parents[bone];
			if (bone < 0)
				continue;
			HandMatrix &matrix = bones[i];
			for (int row = 0; row < 3; ++row)
			{
				matrix.m[row][0] = matrix.m[row][1] = matrix.m[row][2] = 0.0f;
				matrix.m[row][3] = newGrip[row];
			}
		}
	}
	return true;
}

bool VrFit::HoldStill(const Model &model, const HandMatrix &controllerToWorld, bool isLeftHand, Part part, std::vector<HandMatrix> &bones) const
{
	const int bone = model.gunBones[part == Part::LeftGun ? 1 : 0];
	std::vector<HandMatrix> rest;
	if (bone < 0 || model.restBones.empty() || bones.size() != model.restBones.size() || bone >= static_cast<int>(bones.size())
		|| !Pose(model, true, controllerToWorld, isLeftHand, true, part, rest))
		return false;

	const HandMatrix &from = bones[bone];
	const HandMatrix &to = rest[bone];
	HandMatrix move;
	for (int row = 0; row < 3; ++row)
	{
		for (int column = 0; column < 3; ++column)
			move.m[row][column] = to.m[row][0] * from.m[column][0] + to.m[row][1] * from.m[column][1] + to.m[row][2] * from.m[column][2];
		const float origin[3] = { from.m[0][3], from.m[1][3], from.m[2][3] };
		move.m[row][3] = to.m[row][3] - Dot(move.m[row], origin);
	}
	for (HandMatrix &matrix : bones)
		matrix = HandMatrixMultiply(move, matrix);
	return true;
}

void VrFit::NoteWeapon(void *weapon)
{
	constexpr int captures = 12; // two per frame, longer than the viewmodel may lag behind
	if (weapon != m_NotedWeapon || m_Current != m_NotedModel)
		m_NotedCount = 0;
	m_NotedWeapon = weapon;
	m_NotedModel = m_Current;
	if (weapon && m_Current >= 0 && ++m_NotedCount >= captures)
		m_Weapons[weapon] = m_Current;
}

const VrFit::Model *VrFit::GetWeaponModel(void *weapon) const
{
	const auto found = m_Weapons.find(weapon);
	return found != m_Weapons.end() ? GetLoaded(found->second) : nullptr;
}

const VrFit::Model *VrFit::GetItemModel(int item) const
{
	const auto found = m_Items.find(item);
	return found != m_Items.end() ? GetLoaded(found->second) : nullptr;
}

const VrFit::Model *VrFit::GetLoaded(int index) const
{
	const Model &model = m_Models[index];

	// The game may have unloaded it in the meantime
	if (!model.isFitted || !model.hardwareData || IsBadReadPtr(model.header, BonesOffset + 4) || IsBadReadPtr(model.hardwareData, 16))
		return nullptr;
	return Read<int>(model.header, 0) == StudioId && Read<int>(model.header, ChecksumOffset) == model.checksum ? &model : nullptr;
}

void VrFit::MoveMagazine(const Model &model, float progress, const float down[3], std::vector<HandMatrix> &bones)
{
	constexpr float distance = 12.0f; // game units
	if (model.clipBone < 0 || model.clipBone >= static_cast<int>(bones.size()) || progress < 0.12f || progress > 0.72f)
		return;
	float offset = 0.0f;
	const bool isGone = progress > 0.30f && progress < 0.52f;
	if (progress <= 0.30f)
		offset = distance * (progress - 0.12f) / 0.18f;
	else if (progress >= 0.52f)
		offset = distance * (0.72f - progress) / 0.20f;

	const HandMatrix origin = bones[model.clipBone];
	for (size_t i = 0; i < bones.size(); ++i)
	{
		int bone = static_cast<int>(i);
		while (bone >= 0 && bone != model.clipBone)
			bone = model.parents[bone];
		if (bone < 0)
			continue;
		HandMatrix &matrix = bones[i];
		for (int row = 0; row < 3; ++row)
		{
			if (isGone)
			{
				matrix.m[row][0] = matrix.m[row][1] = matrix.m[row][2] = 0.0f;
				matrix.m[row][3] = origin.m[row][3];
			}
			else
			{
				matrix.m[row][3] += down[row] * offset;
			}
		}
	}
}

bool VrFit::GetAttachment(const Attachment &attachment, const std::vector<HandMatrix> &bones, HandMatrix &transform)
{
	if (attachment.bone < 0 || attachment.bone >= static_cast<int>(bones.size()))
		return false;
	transform = HandMatrixMultiply(bones[attachment.bone], attachment.local);
	return true;
}

const HandMatrix *VrFit::GetWeaponBone() const
{
	if (m_Current < 0)
		return nullptr;
	const Model &model = m_Models[m_Current];
	return model.weaponBones[0] >= 0 && !model.bones.empty() ? &model.bones[model.weaponBones[0]] : nullptr;
}

namespace
{
	// The game's right hand as seen in a mirror is a left one, and the other way around
	void Mirror(const float side[3], float axes[3][3])
	{
		for (int column = 0; column < 3; column += 2)
		{
			const float axis[3] = { axes[0][column], axes[1][column], axes[2][column] };
			const float distance = Dot(axis, side) * 2.0f;
			for (int row = 0; row < 3; ++row)
				axes[row][column] -= side[row] * distance;
		}
		for (int i = 0; i < 3; ++i)
		{
			const int j = (i + 1) % 3;
			const int k = (i + 2) % 3;
			axes[i][1] = axes[j][2] * axes[k][0] - axes[k][2] * axes[j][0];
		}
	}

	bool PlaceGlove(const float grip[3], const float axes[3][3], bool isLeftHand, float unitsPerMeter, HandMatrix &glove)
	{
		float local[3][3];
		if (!GloveAxes(HandMatrixIdentity(), isLeftHand, local))
			return false;
		const float localGrip[3] = { isLeftHand ? -GloveGrip[0] : GloveGrip[0], GloveGrip[1], GloveGrip[2] };
		for (int row = 0; row < 3; ++row)
		{
			for (int column = 0; column < 3; ++column)
				glove.m[row][column] = Dot(axes[row], local[column]) * unitsPerMeter;
			glove.m[row][3] = grip[row] - Dot(glove.m[row], localGrip);
		}
		return true;
	}
}

bool VrFit::GetMainGlove(const Model &model, const std::vector<HandMatrix> &bones, Part part, const float side[3], bool isLeftHand, float unitsPerMeter, HandMatrix &glove) const
{
	float grip[3], axes[3][3];
	const bool isGameLeft = part == Part::LeftGun;
	if (!model.hasHand || bones.empty() || !HandFrame(model, bones, isGameLeft ? 1 : 0, grip, axes))
		return false;
	if (isGameLeft != isLeftHand)
		Mirror(side, axes);
	return PlaceGlove(grip, axes, isLeftHand, unitsPerMeter, glove);
}

bool VrFit::GetSupportGlove(const Model &model, const std::vector<HandMatrix> &bones, bool isMelee, float along, const float side[3], bool isLeftHand, float unitsPerMeter, HandMatrix &glove) const
{
	float mainGrip[3], grip[3], axes[3][3];
	if (!model.hasHand || bones.empty() || !HandFrame(model, bones, 0, mainGrip, axes))
		return false;
	if (isMelee)
	{
		// Same direction as the main hand, but not inside of it
		constexpr float minDistance = 0.10f;
		const float distance = (along < 0.0f ? std::min(along, -minDistance) : std::max(along, minDistance)) * unitsPerMeter;
		for (int row = 0; row < 3; ++row)
			grip[row] = mainGrip[row] + axes[row][2] * distance;
	}
	else
	{
		if (!HandFrame(model, bones, 1, grip, axes))
			return false;
		// The animated hand isn't always on the gun, e.g. while reloading
		const float offset[3] = { grip[0] - mainGrip[0], grip[1] - mainGrip[1], grip[2] - mainGrip[2] };
		if (!(Dot(offset, offset) < 30.0f * 30.0f))
			return false;
		if (!isLeftHand)
			Mirror(side, axes);
	}
	return PlaceGlove(grip, axes, isLeftHand, unitsPerMeter, glove);
}
