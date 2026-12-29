#include "vr_scope.h"
#include "vr_hands.h"

#include <Windows.h>
#include <d3d9.h>
#include <d3dcompiler.h>
#include "sdk.h"
#include "game.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace
{
	// Distance between eye and eyepiece, in meters
	constexpr float FadeStart = 0.27f;
	constexpr float FadeEnd = 0.20f;
	constexpr float MinDistance = 0.05f;

	const char VertexShaderSource[] = R"HLSL(
float4 clipRows[4] : register(c0);

struct Output
{
	float4 position : POSITION0;
	float2 uv : TEXCOORD0;
};

Output main(float3 position : POSITION0, float2 uv : TEXCOORD0)
{
	Output output;
	float4 world = float4(position, 1.0);
	output.position = float4(dot(world, clipRows[0]), dot(world, clipRows[1]), dot(world, clipRows[2]), dot(world, clipRows[3]));
	output.position.z = max(output.position.z, 0.0);
	output.uv = uv;
	return output;
}
)HLSL";

	// uv is -1 to 1, y up
	const char PixelShaderSource[] = R"HLSL(
sampler2D picture : register(s0);
float4 parameters : register(c0); // xy: shadow offset, z: opacity

float4 main(float2 uv : TEXCOORD0) : COLOR0
{
	float radius = length(uv);
	float3 color = tex2D(picture, float2(uv.x, -uv.y) * 0.5 + 0.5).rgb;

	// Thin cross, thicker towards the edge
	float2 a = abs(uv);
	float width = max(a.x, a.y) > 0.45 ? 0.022 : 0.006;
	float lineMask = 1.0 - smoothstep(width * 0.6, width * 1.4, min(a.x, a.y));
	color *= 1.0 - lineMask;

	// Dark edge
	color *= 1.0 - smoothstep(0.88, 0.98, radius);
	color *= 1.0 - smoothstep(0.90, 1.25, length(uv + parameters.xy));

	return float4(color, parameters.z * (1.0 - smoothstep(0.98, 1.0, radius)));
}
)HLSL";

	struct LensVertex
	{
		float position[3];
		float uv[2];
	};

	float Dot(const float a[3], const float b[3])
	{
		return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
	}

	void Column(const HandMatrix &matrix, int column, float out[3])
	{
		for (int row = 0; row < 3; ++row)
			out[row] = matrix.m[row][column];
	}

	void EyepieceCenter(const HandMatrix &bone, const float local[3], float out[3])
	{
		for (int row = 0; row < 3; ++row)
			out[row] = Dot(bone.m[row], local) + bone.m[row][3];
	}

	// Position of the eye relative to the eyepiece: right, up, behind
	void EyeOffset(const HandMatrix &bone, const float center[3], const float eye[3], float out[3])
	{
		const float delta[3] = { eye[0] - center[0], eye[1] - center[1], eye[2] - center[2] };
		float left[3], up[3], forward[3];
		Column(bone, 0, left);
		Column(bone, 1, up);
		Column(bone, 2, forward);
		out[0] = -Dot(delta, left);
		out[1] = Dot(delta, up);
		out[2] = -Dot(delta, forward);
	}
}

// Measured from the weapons' viewmodels
const VrScope::Eyepiece VrScope::Eyepieces[] =
{
	{ C_WeaponCSBase::HUNTING_RIFLE, { 0.012f, 5.727f, 3.52f }, 0.90f },
	{ C_WeaponCSBase::SNIPER_MILITARY, { 0.0f, 7.999f, -2.70f }, 0.76f },
	{ C_WeaponCSBase::AWP, { -0.067f, 6.882f, -1.62f }, 1.20f },
	{ C_WeaponCSBase::SCOUT, { -0.288f, 6.255f, 7.72f }, 0.88f },
	{ C_WeaponCSBase::SG552, { 0.104f, 8.538f, -0.64f }, 0.52f },
};

void VrScope::Update(int weaponID, const Eyepiece *mounted, const HandMatrix *weaponBone, const float eyes[2][3], float unitsPerMeter, float zoom)
{
	m_Opacity = 0.0f;
	m_Eyepiece = nullptr;
	for (const Eyepiece &eyepiece : Eyepieces)
	{
		if (eyepiece.weaponID == weaponID)
			m_Eyepiece = &eyepiece;
	}
	if (mounted)
	{
		m_Mounted = *mounted;
		m_Eyepiece = &m_Mounted;
	}
	if (!m_Eyepiece || !weaponBone)
		return;

	float center[3];
	EyepieceCenter(*weaponBone, m_Eyepiece->center, center);

	float nearest = FadeStart * unitsPerMeter;
	for (int i = 0; i < 2; ++i)
	{
		float offset[3];
		EyeOffset(*weaponBone, center, eyes[i], offset);
		const float distance = std::sqrt(Dot(offset, offset));
		// Only from behind, not from the side
		if (offset[2] > distance * 0.75f)
			nearest = std::min(nearest, distance);
	}

	const float meters = nearest / unitsPerMeter;
	m_Opacity = std::clamp((FadeStart - meters) / (FadeStart - FadeEnd), 0.0f, 1.0f);

	// The lens covers less of the view from further away. Showing the same part of the view
	// divided by the zoom makes everything appear exactly that much larger.
	const float distance = std::max(meters, MinDistance) * unitsPerMeter;
	m_Fov = 2.0f * std::atan(m_Eyepiece->radius / distance / zoom) * 180.0f / 3.14159265f;

	if (IsActive() && !m_Logged)
	{
		m_Logged = true;
		Game::logMsg("[Scope] active, weapon %d, eye distance %.2f m, fov %.1f", weaponID, meters, m_Fov);
	}
}

bool VrScope::GetLens(const HandMatrix &weaponBone, const float eye[3], ScopeLens &lens) const
{
	if (!IsActive() || !m_Eyepiece)
		return false;

	EyepieceCenter(weaponBone, m_Eyepiece->center, lens.center);
	Column(weaponBone, 0, lens.right);
	Column(weaponBone, 1, lens.up);
	for (float &value : lens.right)
		value = -value;
	lens.radius = m_Eyepiece->radius;
	lens.opacity = m_Opacity;

	float offset[3];
	EyeOffset(weaponBone, lens.center, eye, offset);
	for (int i = 0; i < 2; ++i)
		lens.shadow[i] = std::clamp(offset[i] / lens.radius * 0.25f, -1.5f, 1.5f);
	return offset[2] > 0.0f;
}

bool VrScopeRenderer::CreateResources(IDirect3DDevice9 *device)
{
	if (m_PixelShader)
		return true;
	if (m_Failed)
		return false;

	const D3DVERTEXELEMENT9 elements[] =
	{
		{ 0, offsetof(LensVertex, position), D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
		{ 0, offsetof(LensVertex, uv), D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 },
		D3DDECL_END()
	};

	std::string error;
	ID3DBlob *vertexCode = CompileHandShader(VertexShaderSource, "vs_3_0", error);
	ID3DBlob *pixelCode = vertexCode ? CompileHandShader(PixelShaderSource, "ps_3_0", error) : nullptr;
	m_Failed = !pixelCode
		|| FAILED(device->CreateVertexDeclaration(elements, &m_VertexDeclaration))
		|| FAILED(device->CreateVertexShader(static_cast<const DWORD *>(vertexCode->GetBufferPointer()), &m_VertexShader))
		|| FAILED(device->CreatePixelShader(static_cast<const DWORD *>(pixelCode->GetBufferPointer()), &m_PixelShader));
	if (vertexCode)
		vertexCode->Release();
	if (pixelCode)
		pixelCode->Release();

	if (m_Failed)
		Game::logMsg("[Scope] disabled: %s", error.empty() ? "cannot create shaders" : error.c_str());
	return !m_Failed;
}

bool VrScopeRenderer::Draw(IDirect3DDevice9 *device, const float viewProjection[4][4], const ScopeLens &lens)
{
	if (!lens.picture || !CreateResources(device))
		return false;

	LensVertex vertices[4];
	for (int i = 0; i < 4; ++i)
	{
		const float u = i & 1 ? 1.0f : -1.0f;
		const float v = i & 2 ? -1.0f : 1.0f;
		for (int axis = 0; axis < 3; ++axis)
			vertices[i].position[axis] = lens.center[axis] + (lens.right[axis] * u + lens.up[axis] * v) * lens.radius;
		vertices[i].uv[0] = u;
		vertices[i].uv[1] = v;
	}

	device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
	device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
	device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
	device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
	device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
	device->SetRenderState(D3DRS_COLORWRITEENABLE, 0x7);
	device->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
	device->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
	device->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);

	const float parameters[4] = { lens.shadow[0], lens.shadow[1], lens.opacity, 0.0f };
	device->SetVertexDeclaration(m_VertexDeclaration);
	device->SetVertexShader(m_VertexShader);
	device->SetPixelShader(m_PixelShader);
	device->SetVertexShaderConstantF(0, &viewProjection[0][0], 4);
	device->SetPixelShaderConstantF(0, parameters, 1);
	device->SetTexture(0, lens.picture);
	return SUCCEEDED(device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vertices, sizeof(LensVertex)));
}
