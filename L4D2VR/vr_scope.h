#pragma once
#include "vr_hands_mesh.h"

struct IDirect3DDevice9;
struct IDirect3DTexture9;
struct IDirect3DVertexDeclaration9;
struct IDirect3DVertexShader9;
struct IDirect3DPixelShader9;

// Everything needed to draw the magnified picture onto the eyepiece of a scope.
struct ScopeLens
{
	float center[3];
	float right[3];
	float up[3];
	float radius;
	float shadow[2]; // the eye's sideways offset, moves the dark edge like in a real scope
	float opacity;
	IDirect3DTexture9 *picture;
};

// A real scope: the magnified picture is only visible inside the eyepiece, and only when
// looking into it from up close.
class VrScope
{
public:
	// weaponBone is the "weapon_bone" of the drawn weapon in the world, units are game units.
	// A mounted scope is used instead of the weapon's own one, weaponBone is its transform then.
	struct Eyepiece
	{
		int weaponID;
		float center[3]; // relative to the weapon bone: x left, y up, z forward
		float radius;
	};
	void Update(int weaponID, const Eyepiece *mounted, const HandMatrix *weaponBone, const float eyes[2][3], float unitsPerMeter, float zoom);

	bool IsActive() const { return m_Opacity > 0.0f; }
	// Field of view the picture has to be rendered with, in degrees.
	float GetFov() const { return m_Fov; }

	bool GetLens(const HandMatrix &weaponBone, const float eye[3], ScopeLens &lens) const;

private:
	static const Eyepiece Eyepieces[];

	const Eyepiece *m_Eyepiece = nullptr;
	Eyepiece m_Mounted = {};
	float m_Opacity = 0.0f;
	float m_Fov = 5.0f;
	bool m_Logged = false;
};

// Direct3D part. Expects the state that VrHands sets up, and changes it freely.
class VrScopeRenderer
{
public:
	bool Draw(IDirect3DDevice9 *device, const float viewProjection[4][4], const ScopeLens &lens);

private:
	bool CreateResources(IDirect3DDevice9 *device);

	IDirect3DVertexDeclaration9 *m_VertexDeclaration = nullptr;
	IDirect3DVertexShader9 *m_VertexShader = nullptr;
	IDirect3DPixelShader9 *m_PixelShader = nullptr;
	bool m_Failed = false;
};
