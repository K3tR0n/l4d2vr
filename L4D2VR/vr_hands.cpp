#include "vr_hands.h"
#include "vr_sights.h"

#include <Windows.h>
#include <d3d9.h>
#include <d3dcompiler.h>
#include "sdk.h"
#include "game.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace
{
	constexpr UINT BoneRegister = 8;

	const char VertexShaderSource[] = R"HLSL(
float4 clipRows[4] : register(c0);
float4 light : register(c4);
float4 worldRows[3] : register(c5);
float4 boneRows[192] : register(c8);

struct Input
{
	float3 position : POSITION0;
	float3 normal : NORMAL0;
	float2 uv : TEXCOORD0;
	float4 weights : BLENDWEIGHT0;
	float4 joints : BLENDINDICES0;
};

struct Output
{
	float4 position : POSITION0;
	float2 uv : TEXCOORD0;
	float light : TEXCOORD1;
};

float3 SkinPosition(float4 position, int joint)
{
	int row = joint * 3;
	return float3(dot(position, boneRows[row]), dot(position, boneRows[row + 1]), dot(position, boneRows[row + 2]));
}

float3 SkinNormal(float3 normal, int joint)
{
	int row = joint * 3;
	return float3(dot(normal, boneRows[row].xyz), dot(normal, boneRows[row + 1].xyz), dot(normal, boneRows[row + 2].xyz));
}

Output main(Input input)
{
	Output output;
	int4 joints = int4(input.joints);
	float4 bindPosition = float4(input.position, 1.0);

	float4 position = float4(
		SkinPosition(bindPosition, joints.x) * input.weights.x +
		SkinPosition(bindPosition, joints.y) * input.weights.y +
		SkinPosition(bindPosition, joints.z) * input.weights.z +
		SkinPosition(bindPosition, joints.w) * input.weights.w, 1.0);
	float3 normal =
		SkinNormal(input.normal, joints.x) * input.weights.x +
		SkinNormal(input.normal, joints.y) * input.weights.y +
		SkinNormal(input.normal, joints.z) * input.weights.z +
		SkinNormal(input.normal, joints.w) * input.weights.w;
	normal = normalize(float3(dot(normal, worldRows[0].xyz), dot(normal, worldRows[1].xyz), dot(normal, worldRows[2].xyz)));

	output.position = float4(dot(position, clipRows[0]), dot(position, clipRows[1]), dot(position, clipRows[2]), dot(position, clipRows[3]));
	// The near plane matches the weapon's, but don't cut off hands that are closer than that.
	output.position.z = max(output.position.z, 0.0);
	output.uv = input.uv;
	output.light = light.w + (1.0 - light.w) * (dot(normal, light.xyz) * 0.5 + 0.5);
	return output;
}
)HLSL";

	const char PixelShaderSource[] = R"HLSL(
sampler2D gloveTexture : register(s0);
float4 blood : register(c0); // amount, dryness, seed

float Hash(float2 p)
{
	return frac(sin(dot(p, float2(12.99, 78.23))) * 43758.55);
}

float Noise(float2 p)
{
	float2 cell = floor(p);
	float2 f = frac(p);
	f = f * f * (3.0 - 2.0 * f);
	return lerp(lerp(Hash(cell), Hash(cell + float2(1, 0)), f.x), lerp(Hash(cell + float2(0, 1)), Hash(cell + float2(1, 1)), f.x), f.y);
}

float4 main(float2 uv : TEXCOORD0, float light : TEXCOORD1) : COLOR0
{
	float3 color = tex2D(gloveTexture, uv).rgb;
	// Big smears, and small drops around them
	float2 place = uv + blood.z;
	float smear = Noise(place * 9.0) * 0.55 + Noise(place * 23.0) * 0.30 + Noise(place * 61.0) * 0.15;
	float drops = Noise(place * 95.0 + 7.0) * 0.8 + Noise(place * 14.0 + 3.0) * 0.2;
	float edge = 1.0 - blood.x * 0.62;
	float cover = saturate(max((smear - edge * 0.86) * 9.0, (drops - edge * 0.60 - 0.36) * 9.0)) * step(0.01, blood.x);
	float3 stain = lerp(float3(0.36, 0.012, 0.010), float3(0.13, 0.030, 0.018), blood.y) * (0.7 + 0.6 * smear);
	color = lerp(color, stain, cover * 0.90);
	return float4(color * light + cover * (1.0 - blood.y) * pow(saturate(light), 6.0) * 0.10, 1.0);
}
)HLSL";

	template <typename T>
	void SafeRelease(T *&pointer)
	{
		if (pointer)
			pointer->Release();
		pointer = nullptr;
	}

	HandMatrix ToMatrix(const vr::VRBoneTransform_t &bone)
	{
		return HandMatrixFromPose(
			bone.position.v[0], bone.position.v[1], bone.position.v[2],
			bone.orientation.w, bone.orientation.x, bone.orientation.y, bone.orientation.z);
	}
}

ID3DBlob *CompileHandShader(const char *source, const char *profile, std::string &error)
{
	static const pD3DCompile compile = []() -> pD3DCompile
	{
		HMODULE module = LoadLibraryA("d3dcompiler_47.dll");
		return module ? reinterpret_cast<pD3DCompile>(GetProcAddress(module, "D3DCompile")) : nullptr;
	}();
	if (!compile)
	{
		error = "d3dcompiler_47.dll is not available";
		return nullptr;
	}

	ID3DBlob *code = nullptr;
	ID3DBlob *messages = nullptr;
	const HRESULT result = compile(source, strlen(source), nullptr, nullptr, nullptr, "main", profile, 0, 0, &code, &messages);
	if (FAILED(result))
	{
		error = std::string("cannot compile shader ") + profile;
		if (messages)
			error += std::string(": ") + static_cast<const char *>(messages->GetBufferPointer());
		SafeRelease(code);
	}
	SafeRelease(messages);
	return code;
}

bool VrHands::Fail(const std::string &error)
{
	m_Error = error;
	m_Ready = false;
	m_HasDrawn = false;
	return false;
}

bool VrHands::LoadLook(HandLook &look, const std::string &path, bool isLeft, std::string &error)
{
	if (!look.mesh.Load(path.c_str(), error))
		return false;
	look.arm.Init(look.mesh);

	// Until the runtime reports a skeleton, show an open hand where it is held on the controller.
	const float side = isLeft ? 1.0f : -1.0f;
	const HandMatrix wrist = HandMatrixFromPose(
		-0.034038f * side, 0.036503f, 0.164722f,
		-0.055147f, -0.078608f, -0.920279f * side, 0.379296f * side);
	look.palette.assign(look.mesh.jointNames.size(), wrist);
	return true;
}

bool VrHands::Init(vr::IVRInput *input, const char *directory)
{
	static const char *const fileNames[Hand_Count] = { "left.vrhand", "right.vrhand" };
	static const char *const actionNames[Hand_Count] = { "/actions/base/in/skeleton_lefthand", "/actions/base/in/skeleton_righthand" };

	m_Input = input;
	m_Directory = directory;
	for (int i = 0; i < Hand_Count; ++i)
	{
		HandState &hand = m_Hands[i];
		std::string error;
		if (!LoadLook(hand.gloves, m_Directory + fileNames[i], i == Hand_Left, error))
			return Fail(error);
		hand.look = &hand.gloves;

		if (input->GetActionHandle(actionNames[i], &hand.action) != vr::VRInputError_None)
			hand.action = vr::k_ulInvalidActionHandle;
	}

	m_Ready = true;
	return true;
}

void VrHands::SetCharacter(const std::string &name)
{
	if (!m_Ready || name == m_Character)
		return;
	m_Character = name;

	auto found = m_Arms.find(name);
	if (found == m_Arms.end())
	{
		std::unique_ptr<HandLook[]> looks(new HandLook[Hand_Count]);
		std::string error;
		const std::string path = m_Directory + "arms_" + name;
		if (!LoadLook(looks[Hand_Left], path + "_left.vrhand", true, error)
			|| !LoadLook(looks[Hand_Right], path + "_right.vrhand", false, error)
			|| !looks[Hand_Left].arm.HasArm() || !looks[Hand_Right].arm.HasArm())
			looks.reset();
		Game::logMsg("[Hands] arms of \"%s\"%s%s", name.c_str(), looks ? "" : " not available, using gloves: ", looks ? "" : error.c_str());
		found = m_Arms.emplace(name, std::move(looks)).first;
	}
	for (int i = 0; i < Hand_Count; ++i)
		m_Hands[i].look = found->second ? &found->second[i] : &m_Hands[i].gloves;
}

void VrHands::SetShoulder(Hand hand, const float position[3], const float elbowDirection[3])
{
	std::copy(position, position + 3, m_Hands[hand].shoulder);
	std::copy(elbowDirection, elbowDirection + 3, m_Hands[hand].elbowDirection);
}

bool VrHands::ResolveBones(HandState &hand)
{
	HandLook &look = *hand.look;
	if (!look.jointToBone.empty())
		return true;

	uint32_t boneCount = 0;
	if (m_Input->GetBoneCount(hand.action, &boneCount) != vr::VRInputError_None || boneCount == 0)
		return false;

	std::vector<int> jointToBone(look.mesh.jointNames.size(), -1);
	for (uint32_t bone = 0; bone < boneCount; ++bone)
	{
		char name[vr::k_unMaxBoneNameLength] = {};
		if (m_Input->GetBoneName(hand.action, static_cast<vr::BoneIndex_t>(bone), name, sizeof(name)) != vr::VRInputError_None)
			return false;

		for (size_t joint = 0; joint < jointToBone.size(); ++joint)
		{
			if (_stricmp(look.mesh.jointNames[joint].c_str(), name) == 0)
				jointToBone[joint] = static_cast<int>(bone);
		}
	}
	for (size_t joint = 0; joint < jointToBone.size(); ++joint)
	{
		if (jointToBone[joint] < 0 && look.mesh.jointNames[joint].compare(0, 4, "arm_") != 0)
			return false;
	}

	look.jointToBone = jointToBone;
	hand.bones.resize(boneCount);
	return true;
}

void VrHands::UpdateFingers()
{
	if (!m_Ready)
		return;

	for (HandState &hand : m_Hands)
	{
		if (hand.action == vr::k_ulInvalidActionHandle)
			continue;

		vr::InputSkeletalActionData_t actionData = {};
		if (m_Input->GetSkeletalActionData(hand.action, &actionData, sizeof(actionData)) != vr::VRInputError_None || !actionData.bActive)
			continue;
		if (!ResolveBones(hand))
			continue;
		if (m_Input->GetSkeletalBoneData(hand.action, vr::VRSkeletalTransformSpace_Model, vr::VRSkeletalMotionRange_WithoutController,
			hand.bones.data(), static_cast<uint32_t>(hand.bones.size())) != vr::VRInputError_None)
			continue;

		HandLook &look = *hand.look;
		for (size_t joint = 0; joint < look.palette.size(); ++joint)
		{
			if (look.jointToBone[joint] >= 0)
				look.palette[joint] = HandMatrixMultiply(ToMatrix(hand.bones[look.jointToBone[joint]]), look.mesh.inverseBind[joint]);
		}
	}
}

void VrHands::SetTransform(Hand hand, const HandMatrix &controllerToWorld)
{
	m_Hands[hand].world = controllerToWorld;
	m_Hands[hand].glove = controllerToWorld;
	m_Hands[hand].visible = true;
}

void VrHands::Hide(Hand hand)
{
	m_Hands[hand].visible = false;
}

bool VrHands::CreateLookResources(IDirect3DDevice9 *device, HandLook &look)
{
	if (look.texture)
		return true;

	HandMesh &mesh = look.mesh;
	const UINT vertexBytes = static_cast<UINT>(mesh.vertices.size() * sizeof(HandVertex));
	const UINT indexBytes = static_cast<UINT>(mesh.indices.size() * sizeof(uint16_t));

	void *data = nullptr;
	if (FAILED(device->CreateVertexBuffer(vertexBytes, D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, &look.vertexBuffer, nullptr)) ||
		FAILED(look.vertexBuffer->Lock(0, 0, &data, 0)))
		return Fail("cannot create hand vertex buffer");
	memcpy(data, mesh.vertices.data(), vertexBytes);
	look.vertexBuffer->Unlock();

	if (FAILED(device->CreateIndexBuffer(indexBytes, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_MANAGED, &look.indexBuffer, nullptr)) ||
		FAILED(look.indexBuffer->Lock(0, 0, &data, 0)))
		return Fail("cannot create hand index buffer");
	memcpy(data, mesh.indices.data(), indexBytes);
	look.indexBuffer->Unlock();

	if (FAILED(device->CreateTexture(mesh.textureSize, mesh.textureSize, 0, 0, D3DFMT_X8R8G8B8, D3DPOOL_MANAGED, &look.texture, nullptr)))
		return Fail("cannot create hand texture");

	// Fill all mip levels, each one is a box filtered version of the previous one.
	std::vector<uint8_t> pixels;
	pixels.swap(mesh.texture); // not needed anymore
	UINT size = mesh.textureSize;
	for (DWORD level = 0; level < look.texture->GetLevelCount(); ++level)
	{
		D3DLOCKED_RECT rect = {};
		if (FAILED(look.texture->LockRect(level, &rect, nullptr, 0)))
			return Fail("cannot fill hand texture");
		for (UINT y = 0; y < size; ++y)
			memcpy(static_cast<uint8_t *>(rect.pBits) + y * rect.Pitch, &pixels[static_cast<size_t>(y) * size * 4], size * 4);
		look.texture->UnlockRect(level);

		const UINT nextSize = size / 2;
		if (nextSize == 0)
			break;
		std::vector<uint8_t> next(static_cast<size_t>(nextSize) * nextSize * 4);
		for (UINT y = 0; y < nextSize; ++y)
		{
			for (UINT x = 0; x < nextSize; ++x)
			{
				for (UINT channel = 0; channel < 4; ++channel)
				{
					const size_t top = (static_cast<size_t>(y) * 2 * size + x * 2) * 4 + channel;
					const size_t bottom = top + static_cast<size_t>(size) * 4;
					next[(static_cast<size_t>(y) * nextSize + x) * 4 + channel] =
						static_cast<uint8_t>((pixels[top] + pixels[top + 4] + pixels[bottom] + pixels[bottom + 4]) / 4);
				}
			}
		}
		pixels.swap(next);
		size = nextSize;
	}
	return true;
}

bool VrHands::CreateResources(IDirect3DDevice9 *device)
{
	if (m_Device == device)
		return true;
	if (m_Device)
		return Fail("the Direct3D device has changed");

	const D3DVERTEXELEMENT9 elements[] =
	{
		{ 0, offsetof(HandVertex, position), D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
		{ 0, offsetof(HandVertex, normal), D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_NORMAL, 0 },
		{ 0, offsetof(HandVertex, uv), D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 },
		{ 0, offsetof(HandVertex, weights), D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_BLENDWEIGHT, 0 },
		{ 0, offsetof(HandVertex, joints), D3DDECLTYPE_UBYTE4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_BLENDINDICES, 0 },
		D3DDECL_END()
	};
	if (FAILED(device->CreateVertexDeclaration(elements, &m_VertexDeclaration)))
		return Fail("cannot create hand vertex declaration");

	std::string error;
	ID3DBlob *vertexCode = CompileHandShader(VertexShaderSource, "vs_3_0", error);
	ID3DBlob *pixelCode = vertexCode ? CompileHandShader(PixelShaderSource, "ps_3_0", error) : nullptr;
	if (vertexCode && pixelCode)
	{
		if (FAILED(device->CreateVertexShader(static_cast<const DWORD *>(vertexCode->GetBufferPointer()), &m_VertexShader)) ||
			FAILED(device->CreatePixelShader(static_cast<const DWORD *>(pixelCode->GetBufferPointer()), &m_PixelShader)))
			error = "cannot create hand shaders";
	}
	SafeRelease(vertexCode);
	SafeRelease(pixelCode);
	if (!error.empty())
		return Fail(error);

	m_Device = device;
	return true;
}

bool VrHands::Draw(void *eyeSurface, const HandView &view, VrSights &sights, const ScopeLens *lens)
{
	if (!m_Ready || !eyeSurface || !(m_Hands[Hand_Left].visible || m_Hands[Hand_Right].visible))
		return false;

	IDirect3DSurface9 *target = static_cast<IDirect3DSurface9 *>(eyeSurface);
	IDirect3DDevice9 *device = nullptr;
	if (FAILED(target->GetDevice(&device)) || !device)
		return Fail("the eye texture has no Direct3D device");
	// The device outlives this object, no need to hold a reference.
	device->Release();

	// Resources are created before the state is captured, creating them doesn't change it.
	if (!CreateResources(device))
		return false;
	for (HandState &hand : m_Hands)
	{
		if (!CreateLookResources(device, *hand.look))
			return false;
	}

	IDirect3DStateBlock9 *savedState = nullptr;
	if (FAILED(device->CreateStateBlock(D3DSBT_ALL, &savedState)))
		return Fail("cannot save the Direct3D state");

	IDirect3DSurface9 *savedTarget = nullptr;
	IDirect3DSurface9 *savedDepth = nullptr;
	D3DVIEWPORT9 savedViewport = {};
	device->GetRenderTarget(0, &savedTarget);
	device->GetDepthStencilSurface(&savedDepth);
	device->GetViewport(&savedViewport);

	D3DSURFACE_DESC targetDesc = {};
	target->GetDesc(&targetDesc);
	device->SetRenderTarget(0, target);

	// Source draws the weapon with a depth range of 0 to 0.1, which puts it in front of the
	// world. Using the same range and near/far planes sorts the hands correctly against it.
	const D3DVIEWPORT9 viewport = { 0, 0, targetDesc.Width, targetDesc.Height, 0.0f, 0.1f };
	device->SetViewport(&viewport);

	const struct
	{
		D3DRENDERSTATETYPE state;
		DWORD value;
	} renderStates[] =
	{
		{ D3DRS_ZENABLE, D3DZB_TRUE },
		{ D3DRS_ZWRITEENABLE, TRUE },
		{ D3DRS_ZFUNC, D3DCMP_LESSEQUAL },
		{ D3DRS_DEPTHBIAS, 0 },
		{ D3DRS_SLOPESCALEDEPTHBIAS, 0 },
		{ D3DRS_CULLMODE, D3DCULL_NONE },
		{ D3DRS_FILLMODE, D3DFILL_SOLID },
		{ D3DRS_ALPHABLENDENABLE, FALSE },
		{ D3DRS_ALPHATESTENABLE, FALSE },
		{ D3DRS_STENCILENABLE, FALSE },
		{ D3DRS_SCISSORTESTENABLE, FALSE },
		{ D3DRS_CLIPPLANEENABLE, 0 },
		{ D3DRS_FOGENABLE, FALSE },
		{ D3DRS_SRGBWRITEENABLE, FALSE },
		{ D3DRS_COLORWRITEENABLE, 0xF },
	};
	for (const auto &entry : renderStates)
		device->SetRenderState(entry.state, entry.value);

	device->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
	device->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
	device->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
	device->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP);
	device->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
	device->SetSamplerState(0, D3DSAMP_MIPMAPLODBIAS, 0);
	device->SetSamplerState(0, D3DSAMP_MAXMIPLEVEL, 0);
	device->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);

	device->SetVertexDeclaration(m_VertexDeclaration);
	device->SetVertexShader(m_VertexShader);
	device->SetPixelShader(m_PixelShader);
	device->SetStreamSourceFreq(0, 1);

	// Light from above, world space. w is the ambient part.
	const float light[4] = { 0.3f, 0.2f, 0.93f, 0.35f };
	device->SetVertexShaderConstantF(4, light, 1);

	float viewProjection[4][4];
	BuildHandViewProjection(view, viewProjection);

	HRESULT result = D3D_OK;
	for (HandState &hand : m_Hands)
	{
		if (!hand.visible)
			continue;

		HandLook &look = *hand.look;
		if (look.arm.HasArm())
		{
			// To meters in the glove's space
			float scale = 0.0f;
			for (int row = 0; row < 3; ++row)
				scale += hand.glove.m[row][0] * hand.glove.m[row][0];
			float shoulder[3], elbowDirection[3];
			for (int axis = 0; axis < 3; ++axis)
			{
				shoulder[axis] = elbowDirection[axis] = 0.0f;
				for (int row = 0; row < 3; ++row)
				{
					shoulder[axis] += hand.glove.m[row][axis] * (hand.shoulder[row] - hand.glove.m[row][3]) / scale;
					elbowDirection[axis] += hand.glove.m[row][axis] * hand.elbowDirection[row] / std::sqrt(scale);
				}
			}
			look.arm.Solve(HandMatrix(look.palette[look.arm.GetWristJoint()]), shoulder, elbowDirection, look.palette);
			hand.wrist = HandMatrixMultiply(hand.glove, look.arm.GetWrist(look.palette));
		}
		hand.hasWrist = look.arm.HasArm();

		float clip[4][4];
		MultiplyHandClipMatrix(viewProjection, hand.glove, clip);
		device->SetVertexShaderConstantF(0, &clip[0][0], 4);
		device->SetVertexShaderConstantF(5, &hand.glove.m[0][0], 3);
		device->SetVertexShaderConstantF(BoneRegister, &look.palette[0].m[0][0], static_cast<UINT>(look.palette.size() * 3));

		const float blood[4] = { hand.blood, hand.dryness, &hand == &m_Hands[0] ? 0.0f : 3.7f, 0.0f };
		device->SetPixelShaderConstantF(0, blood, 1);
		device->SetTexture(0, look.texture);
		device->SetStreamSource(0, look.vertexBuffer, 0, sizeof(HandVertex));
		device->SetIndices(look.indexBuffer);
		const HRESULT drawResult = device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0,
			static_cast<UINT>(look.mesh.vertices.size()), 0, static_cast<UINT>(look.mesh.indices.size() / 3));
		if (FAILED(drawResult))
			result = drawResult;
	}

	for (int i = 0; i < Hand_Count; ++i)
		sights.SetWrist(i, HasWrist(static_cast<Hand>(i)) ? &m_Hands[i].wrist : nullptr);
	HandView worldView = view;
	worldView.zNear = view.worldNear;
	worldView.zFar = view.worldFar;
	float worldProjection[4][4];
	BuildHandViewProjection(worldView, worldProjection);
	sights.Draw(device, viewProjection, worldProjection, view.origin);
	if (lens)
		m_Scope.Draw(device, viewProjection, *lens);

	// Setting the render target resets the viewport, so that has to come first.
	device->SetRenderTarget(0, savedTarget);
	device->SetDepthStencilSurface(savedDepth);
	savedState->Apply();
	device->SetViewport(&savedViewport);
	SafeRelease(savedState);
	SafeRelease(savedTarget);
	SafeRelease(savedDepth);

	if (FAILED(result))
		return Fail("cannot draw the hands");

	m_HasDrawn = true;
	return true;
}
