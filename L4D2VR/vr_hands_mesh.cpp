#include "vr_hands_mesh.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

HandMatrix HandMatrixIdentity()
{
	return { { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } } };
}

HandMatrix HandMatrixMultiply(const HandMatrix &a, const HandMatrix &b)
{
	HandMatrix out;
	for (int row = 0; row < 3; ++row)
	{
		for (int column = 0; column < 4; ++column)
		{
			out.m[row][column] = a.m[row][0] * b.m[0][column] + a.m[row][1] * b.m[1][column] + a.m[row][2] * b.m[2][column];
		}
		out.m[row][3] += a.m[row][3];
	}
	return out;
}

HandMatrix HandMatrixFromPose(float px, float py, float pz, float qw, float qx, float qy, float qz)
{
	const float length = std::sqrt(qw * qw + qx * qx + qy * qy + qz * qz);
	if (!(length > 0.0001f))
	{
		qw = 1.0f;
		qx = qy = qz = 0.0f;
	}
	else
	{
		qw /= length;
		qx /= length;
		qy /= length;
		qz /= length;
	}

	return { {
		{ 1 - 2 * (qy * qy + qz * qz), 2 * (qx * qy - qz * qw), 2 * (qx * qz + qy * qw), px },
		{ 2 * (qx * qy + qz * qw), 1 - 2 * (qx * qx + qz * qz), 2 * (qy * qz - qx * qw), py },
		{ 2 * (qx * qz - qy * qw), 2 * (qy * qz + qx * qw), 1 - 2 * (qx * qx + qy * qy), pz },
	} };
}

bool HandMesh::Load(const char *path, std::string &error)
{
	*this = HandMesh();

	std::ifstream file(path, std::ios::binary);
	if (!file)
	{
		error = std::string("cannot open ") + path;
		return false;
	}

	struct
	{
		char magic[4];
		uint32_t vertexCount;
		uint32_t indexCount;
		uint32_t jointCount;
		uint32_t textureSize;
	} header = {};
	file.read(reinterpret_cast<char *>(&header), sizeof(header));

	if (!file || memcmp(header.magic, "VRH1", 4) != 0 ||
		header.vertexCount == 0 || header.vertexCount > 65535 ||
		header.indexCount == 0 || header.indexCount % 3 != 0 || header.indexCount > 1000000 ||
		header.jointCount == 0 || header.jointCount > MaxJoints ||
		header.textureSize == 0 || header.textureSize > 4096)
	{
		error = std::string("invalid hand file ") + path;
		return false;
	}

	for (uint32_t i = 0; i < header.jointCount; ++i)
	{
		char name[33] = {};
		HandMatrix matrix;
		file.read(name, 32);
		file.read(reinterpret_cast<char *>(&matrix), sizeof(matrix));
		jointNames.push_back(name);
		inverseBind.push_back(matrix);
	}

	vertices.resize(header.vertexCount);
	indices.resize(header.indexCount);
	textureSize = header.textureSize;
	texture.resize(static_cast<size_t>(textureSize) * textureSize * 4);
	file.read(reinterpret_cast<char *>(vertices.data()), vertices.size() * sizeof(HandVertex));
	file.read(reinterpret_cast<char *>(indices.data()), indices.size() * sizeof(uint16_t));
	file.read(reinterpret_cast<char *>(texture.data()), texture.size());

	bool valid = static_cast<bool>(file);
	for (const HandVertex &vertex : vertices)
	{
		for (uint8_t joint : vertex.joints)
			valid = valid && joint < header.jointCount;
	}
	for (uint16_t index : indices)
		valid = valid && index < header.vertexCount;

	if (!valid)
	{
		*this = HandMesh();
		error = std::string("corrupt hand file ") + path;
	}
	return valid;
}

namespace
{
	constexpr float Pi = 3.14159265f;
	constexpr float UpperArmLength = 0.274f;

	float Dot(const float a[3], const float b[3])
	{
		return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
	}

	void Cross(const float a[3], const float b[3], float out[3])
	{
		out[0] = a[1] * b[2] - a[2] * b[1];
		out[1] = a[2] * b[0] - a[0] * b[2];
		out[2] = a[0] * b[1] - a[1] * b[0];
	}

	float Normalize(float v[3])
	{
		const float length = std::sqrt(Dot(v, v));
		if (length > 1e-6f)
		{
			for (int i = 0; i < 3; ++i)
				v[i] /= length;
		}
		return length;
	}

	// Removes the part along a unit vector. False if nothing is left.
	bool MakePerpendicular(float v[3], const float axis[3])
	{
		const float along = Dot(v, axis);
		for (int i = 0; i < 3; ++i)
			v[i] -= axis[i] * along;
		return Normalize(v) > 1e-3f;
	}

	void Rotate(const HandMatrix &matrix, const float in[3], float out[3])
	{
		for (int row = 0; row < 3; ++row)
			out[row] = Dot(matrix.m[row], in);
	}

	// Of a rotation and translation
	HandMatrix InverseRigid(const HandMatrix &matrix)
	{
		HandMatrix out;
		for (int row = 0; row < 3; ++row)
		{
			for (int column = 0; column < 3; ++column)
				out.m[row][column] = matrix.m[column][row];
			out.m[row][3] = -(matrix.m[0][row] * matrix.m[0][3] + matrix.m[1][row] * matrix.m[1][3] + matrix.m[2][row] * matrix.m[2][3]);
		}
		return out;
	}

	// Columns x, z cross x, z * stretch. x has to be perpendicular to z.
	HandMatrix ArmFrame(const float origin[3], const float x[3], const float z[3], float stretch)
	{
		float y[3];
		Cross(z, x, y);
		HandMatrix out;
		for (int row = 0; row < 3; ++row)
		{
			out.m[row][0] = x[row];
			out.m[row][1] = y[row];
			out.m[row][2] = z[row] * stretch;
			out.m[row][3] = origin[row];
		}
		return out;
	}
}

void HandArm::Init(const HandMesh &mesh)
{
	*this = HandArm();
	int lower[LowerJoints] = { -1, -1, -1, -1 };
	int upper = -1;
	for (int joint = 0; joint < static_cast<int>(mesh.jointNames.size()); ++joint)
	{
		const std::string &name = mesh.jointNames[joint];
		if (name.compare(0, 6, "wrist_") == 0)
			m_Wrist = joint;
		else if (name == "arm_upper")
			upper = joint;
		for (int i = 0; i < LowerJoints; ++i)
		{
			if (name == "arm_lower_" + std::to_string(i))
				lower[i] = joint;
		}
	}
	if (m_Wrist < 0 || upper < 0 || *std::min_element(lower, lower + LowerJoints) < 0)
		return;

	m_InverseLower = mesh.inverseBind[lower[0]];
	m_InverseUpper = mesh.inverseBind[upper];
	const HandMatrix bindLower = InverseRigid(m_InverseLower);
	const HandMatrix bindUpper = InverseRigid(m_InverseUpper);
	float hinge[3], elbow[3], side[3];
	for (int row = 0; row < 3; ++row)
	{
		m_WristPosition[row] = bindLower.m[row][3];
		m_Lateral[row] = bindLower.m[row][0];
		m_ToElbow[row] = bindLower.m[row][2];
		hinge[row] = bindUpper.m[row][0];
		elbow[row] = bindUpper.m[row][3] - bindLower.m[row][3];
	}
	m_LowerLength = std::sqrt(Dot(elbow, elbow));
	Cross(m_ToElbow, hinge, side);
	m_BindTwist = std::atan2(Dot(m_Lateral, side), Dot(m_Lateral, hinge));
	std::copy(lower, lower + LowerJoints, m_Lower);
	m_Upper = upper;
}

HandMatrix HandArm::GetWrist(const std::vector<HandMatrix> &palette) const
{
	return HandMatrixMultiply(palette[m_Lower[0]], InverseRigid(m_InverseLower));
}

void HandArm::Solve(const HandMatrix &wrist, const float shoulder[3], const float elbowHint[3], std::vector<HandMatrix> &palette)
{
	if (!HasArm())
		return;

	float start[3], behind[3], lateral[3];
	Rotate(wrist, m_WristPosition, start);
	Rotate(wrist, m_ToElbow, behind);
	Rotate(wrist, m_Lateral, lateral);
	float line[3];
	for (int i = 0; i < 3; ++i)
	{
		start[i] += wrist.m[i][3];
		line[i] = shoulder[i] - start[i];
	}
	const float distance = std::max(Normalize(line), 0.05f);

	// Two circles meet where the elbow is. The arm gets longer before it is completely straight.
	const float stretch = std::max(1.0f, distance / ((m_LowerLength + UpperArmLength) * 0.985f));
	const float lower = m_LowerLength * stretch;
	const float upper = UpperArmLength * stretch;
	const float along = std::clamp((lower * lower - upper * upper + distance * distance) / (2.0f * distance), -lower * 0.98f, lower * 0.98f);
	const float radius = std::sqrt(std::max(lower * lower - along * along, 0.0f));

	// The elbow hangs down, but the forearm would also like to continue the hand
	float natural[3], pole[3], hint[3];
	for (int i = 0; i < 3; ++i)
	{
		natural[i] = behind[i] * lower - line[i] * along;
		hint[i] = elbowHint[i];
	}
	const float along2 = Dot(natural, line);
	for (int i = 0; i < 3; ++i)
		natural[i] = (natural[i] - line[i] * along2) / lower;
	if (!MakePerpendicular(hint, line))
		hint[0] = hint[1] = hint[2] = 0.0f;
	for (int i = 0; i < 3; ++i)
		pole[i] = hint[i] * 0.8f + natural[i];
	if (Normalize(pole) < 1e-3f)
	{
		pole[0] = 0.0f;
		pole[1] = -1.0f;
		pole[2] = 0.1f;
		MakePerpendicular(pole, line);
	}

	float elbow[3], toElbow[3], toShoulder[3], hinge[3], side[3];
	for (int i = 0; i < 3; ++i)
	{
		elbow[i] = start[i] + line[i] * along + pole[i] * radius;
		toElbow[i] = elbow[i] - start[i];
		toShoulder[i] = shoulder[i] - elbow[i];
	}
	Normalize(toElbow);
	Normalize(toShoulder);
	Cross(pole, line, hinge);
	MakePerpendicular(hinge, toElbow);
	Cross(toElbow, hinge, side);

	// The forearm twists along its length, from the elbow's axis to the hand
	float twist = 0.0f;
	if (MakePerpendicular(lateral, toElbow))
		twist = std::atan2(Dot(lateral, side), Dot(lateral, hinge)) - m_BindTwist;
	m_Twist = std::remainder(twist - m_Twist, 2.0f * Pi) + m_Twist;
	if (std::fabs(m_Twist) > Pi * 1.25f)
		m_Twist = std::remainder(m_Twist, 2.0f * Pi);

	for (int joint = 0; joint < LowerJoints; ++joint)
	{
		const float angle = m_BindTwist + m_Twist * (1.0f - static_cast<float>(joint) / (LowerJoints - 1));
		float x[3];
		for (int i = 0; i < 3; ++i)
			x[i] = hinge[i] * std::cos(angle) + side[i] * std::sin(angle);
		palette[m_Lower[joint]] = HandMatrixMultiply(ArmFrame(start, x, toElbow, stretch), m_InverseLower);
	}
	MakePerpendicular(hinge, toShoulder);
	palette[m_Upper] = HandMatrixMultiply(ArmFrame(elbow, hinge, toShoulder, stretch), m_InverseUpper);
}

void BuildHandViewProjection(const HandView &view, float out[4][4])
{
	const float xScale = 1.0f / std::tan(view.fovDegrees * 3.14159265f / 360.0f);
	const float yScale = xScale * view.aspect;
	const float zScale = view.zFar / (view.zFar - view.zNear);

	const auto viewRow = [&](const float axis[3], float scale, float offset, float row[4])
	{
		row[0] = axis[0] * scale;
		row[1] = axis[1] * scale;
		row[2] = axis[2] * scale;
		row[3] = -(axis[0] * view.origin[0] + axis[1] * view.origin[1] + axis[2] * view.origin[2]) * scale + offset;
	};
	viewRow(view.right, xScale, 0.0f, out[0]);
	viewRow(view.up, yScale, 0.0f, out[1]);
	viewRow(view.forward, zScale, -view.zNear * zScale, out[2]);
	viewRow(view.forward, 1.0f, 0.0f, out[3]);
}

void MultiplyHandClipMatrix(const float viewProjection[4][4], const HandMatrix &world, float out[4][4])
{
	for (int row = 0; row < 4; ++row)
	{
		const float *a = viewProjection[row];
		for (int column = 0; column < 4; ++column)
			out[row][column] = a[0] * world.m[0][column] + a[1] * world.m[1][column] + a[2] * world.m[2][column];
		out[row][3] += a[3];
	}
}
