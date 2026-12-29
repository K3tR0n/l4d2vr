#include "vr_body.h"

#include <algorithm>
#include <cmath>

namespace
{
	constexpr float Pi = 3.14159265f;
	constexpr float MaxHeadTurn = 40.0f * Pi / 180.0f;
	constexpr float FollowSeconds = 2.0f;

	struct Zone
	{
		Holster holster;
		float center[3]; // relative to the neck, in body orientation
		float grabRadius;
		float storeRadius;
	};

	constexpr Zone Zones[] =
	{
		{ Holster::Primary, { 0.20f, 0.00f, 0.06f }, 0.24f, 0.32f },
		{ Holster::Medkit, { -0.20f, 0.00f, 0.06f }, 0.24f, 0.32f },
		{ Holster::Secondary, { 0.22f, -0.55f, -0.04f }, 0.23f, 0.32f },
		{ Holster::Throwable, { -0.22f, -0.55f, -0.04f }, 0.23f, 0.32f },
		{ Holster::Pills, { 0.00f, -0.26f, -0.16f }, 0.13f, 0.22f },
	};

	// Everything behind the upper body belongs to the shoulder holsters, however far the
	// hand reaches over the shoulder.
	bool IsBehindBack(const float local[3])
	{
		return local[2] > 0.06f && local[1] > -0.40f;
	}

	float Distance(const float a[3], const float b[3])
	{
		return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
	}

	float WrapAngle(float angle)
	{
		return std::remainder(angle, 2.0f * Pi);
	}
}

void VrBody::Update(const HandMatrix &head, float deltaSeconds)
{
	// The neck stays in place when looking up or down, unlike the headset.
	const float neckOffset[3] = { 0.0f, -0.10f, 0.08f };
	for (int row = 0; row < 3; ++row)
		m_Neck[row] = head.m[row][0] * neckOffset[0] + head.m[row][1] * neckOffset[1] + head.m[row][2] * neckOffset[2] + head.m[row][3];

	// Horizontal view direction. When looking almost straight down or up, the top or
	// bottom of the head points forward instead.
	float x = -head.m[0][2];
	float z = -head.m[2][2];
	const float pitch = -head.m[1][2];
	if (std::fabs(pitch) > 0.8f)
	{
		const float sign = pitch < 0.0f ? 1.0f : -1.0f;
		x = head.m[0][1] * sign;
		z = head.m[2][1] * sign;
	}
	const float headYaw = std::atan2(-x, -z);

	if (!m_Valid)
	{
		m_Yaw = headYaw;
		m_Valid = true;
		return;
	}

	float turn = WrapAngle(headYaw - m_Yaw);
	const float clamped = std::clamp(turn, -MaxHeadTurn, MaxHeadTurn);
	m_Yaw += turn - clamped;
	m_Yaw = WrapAngle(m_Yaw + clamped * std::clamp(deltaSeconds / FollowSeconds, 0.0f, 1.0f));
}

void VrBody::UpdateLean(const HandMatrix &head, float standing)
{
	const float drop = standing > 0.0f ? standing - head.m[1][3] : 0.0f;
	const float down = std::asin(std::clamp(head.m[1][2], -1.0f, 1.0f)) * 180.0f / Pi; // of the view, in degrees
	// Behind cover the player looks ahead and still needs the holsters
	const float ease = m_IsBent ? 0.75f : 1.0f;
	m_IsBent = (drop > 0.12f * ease && down > 42.0f * ease) || (drop > 0.22f * ease && down > 22.0f * ease);
}

void VrBody::ToLocal(const float position[3], float local[3]) const
{
	const float delta[3] = { position[0] - m_Neck[0], position[1] - m_Neck[1], position[2] - m_Neck[2] };
	ToLocalDirection(delta, local);
}

void VrBody::ToLocalDirection(const float direction[3], float local[3]) const
{
	const float c = std::cos(m_Yaw);
	const float s = std::sin(m_Yaw);
	local[0] = c * direction[0] - s * direction[2];
	local[1] = direction[1];
	local[2] = s * direction[0] + c * direction[2];
}

void VrBody::FromLocal(const float local[3], float position[3]) const
{
	const float c = std::cos(m_Yaw);
	const float s = std::sin(m_Yaw);
	position[0] = m_Neck[0] + c * local[0] + s * local[2];
	position[1] = m_Neck[1] + local[1];
	position[2] = m_Neck[2] - s * local[0] + c * local[2];
}

Holster VrBody::FindHolster(const float position[3]) const
{
	if (!m_Valid)
		return Holster::None;

	float local[3];
	ToLocal(position, local);
	if (IsBehindBack(local))
		return m_IsBent && local[1] < -0.12f ? Holster::None : local[0] >= 0.0f ? Holster::Primary : Holster::Medkit;
	if (m_IsBent)
		return Holster::None;

	Holster best = Holster::None;
	float bestDistance = 1.0f; // relative to the zone's radius
	for (const Zone &zone : Zones)
	{
		const float distance = Distance(local, zone.center) / zone.grabRadius;
		if (distance < bestDistance)
		{
			bestDistance = distance;
			best = zone.holster;
		}
	}
	return best;
}

bool VrBody::CanStore(Holster holster, const float position[3]) const
{
	if (!m_Valid)
		return false;

	float local[3];
	ToLocal(position, local);
	if ((holster == Holster::Primary || holster == Holster::Medkit) && IsBehindBack(local))
		return true;

	for (const Zone &zone : Zones)
	{
		if (zone.holster == holster)
			return Distance(local, zone.center) < zone.storeRadius;
	}
	return false;
}
