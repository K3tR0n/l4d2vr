#pragma once
// Platform independent part of the VR hands: baked glove mesh, skinning palette and
// matrices. Glove files are produced by tools/bake_hands.py.
//
// The approach (SteamVR gloves skinned by the OpenVR skeleton and drawn into the eye
// render targets) is based on keyou91/l4d2vr.
#include <cstdint>
#include <string>
#include <vector>

// Row major affine matrix, last row is 0 0 0 1.
struct HandMatrix
{
	float m[3][4];
};

HandMatrix HandMatrixIdentity();
HandMatrix HandMatrixMultiply(const HandMatrix &a, const HandMatrix &b);
// Quaternion does not need to be normalized.
HandMatrix HandMatrixFromPose(float px, float py, float pz, float qw, float qx, float qy, float qz);

struct HandVertex
{
	float position[3];
	float normal[3];
	float uv[2];
	float weights[4];
	uint8_t joints[4];
};
static_assert(sizeof(HandVertex) == 52, "must match tools/bake_hands.py");

struct HandMesh
{
	static constexpr uint32_t MaxJoints = 64;

	std::vector<std::string> jointNames;
	std::vector<HandMatrix> inverseBind;
	std::vector<HandVertex> vertices;
	std::vector<uint16_t> indices;
	std::vector<uint8_t> texture; // BGRA
	uint32_t textureSize = 0;

	bool Load(const char *path, std::string &error);
};

// The arm of a mesh made by tools/bake_arms.py. Only the hand is tracked, the elbow has to be
// guessed.
class HandArm
{
public:
	// Looks up the joints. Without an arm everything else does nothing.
	void Init(const HandMesh &mesh);
	bool HasArm() const { return m_Upper >= 0; }

	// Fills in the arm's part of the palette. wrist is the palette entry of the wrist, the
	// shoulder and the direction the elbow hangs to are in the same space, in meters.
	void Solve(const HandMatrix &wrist, const float shoulder[3], const float elbowHint[3], std::vector<HandMatrix> &palette);

	// The wrist after solving: x to the thumb's side of a left hand, y out of the back of it,
	// z to the elbow.
	HandMatrix GetWrist(const std::vector<HandMatrix> &palette) const;

	int GetWristJoint() const { return m_Wrist; }

private:
	static constexpr int LowerJoints = 4;

	int m_Wrist = -1;
	int m_Lower[LowerJoints] = { -1, -1, -1, -1 };
	int m_Upper = -1;
	HandMatrix m_InverseLower = {};
	HandMatrix m_InverseUpper = {};
	float m_WristPosition[3] = {}; // in the bind pose, like the following ones
	float m_ToElbow[3] = {};
	float m_Lateral[3] = {};
	float m_LowerLength = 0.0f;
	float m_BindTwist = 0.0f; // from the elbow's axis to the hand
	float m_Twist = 0.0f;     // of the hand against the bind pose, continuous
};

struct HandView
{
	float origin[3];
	float forward[3];
	float right[3];
	float up[3];
	float fovDegrees; // horizontal
	float aspect;
	float zNear;
	float zFar;
	float worldNear; // of the scene without the weapon
	float worldFar;
};

// World to clip space, rows are meant for dot(position, row).
void BuildHandViewProjection(const HandView &view, float out[4][4]);
void MultiplyHandClipMatrix(const float viewProjection[4][4], const HandMatrix &world, float out[4][4]);
