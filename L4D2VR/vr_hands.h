#pragma once
#include "openvr.h"
#include "vr_hands_mesh.h"
#include "vr_scope.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

struct IDirect3DDevice9;
struct IDirect3DVertexDeclaration9;
struct IDirect3DVertexShader9;
struct IDirect3DPixelShader9;
struct IDirect3DVertexBuffer9;
struct IDirect3DIndexBuffer9;
struct IDirect3DTexture9;
struct ID3D10Blob;

// Returns null and sets the error on failure.
ID3D10Blob *CompileHandShader(const char *source, const char *profile, std::string &error);

// Two independent hands that follow the physical controllers.
class VrHands
{
public:
	enum Hand
	{
		Hand_Left,
		Hand_Right,
		Hand_Count
	};

	// Loads the glove files from the given directory (with trailing separator).
	bool Init(vr::IVRInput *input, const char *directory);

	// Reads the finger poses. Call once per frame, after UpdateActionState.
	void UpdateFingers();

	// Transform from the controller's raw pose space (meters) to the game world.
	void SetTransform(Hand hand, const HandMatrix &controllerToWorld);
	void Hide(Hand hand);
	// Draws the glove somewhere else than the controller, until the next SetTransform.
	// How much blood is on a hand, and how dry it is. Both from 0 to 1.
	void SetBlood(Hand hand, float amount, float dryness)
	{
		m_Hands[hand].blood = amount;
		m_Hands[hand].dryness = dryness;
	}
	void SetGloveTransform(Hand hand, const HandMatrix &gloveToWorld) { m_Hands[hand].glove = gloveToWorld; }
	// Shows the arms of a survivor ("bill", "mechanic_new") instead of the gloves, if
	// tools/bake_arms.py has made them.
	void SetCharacter(const std::string &name);
	// Where the arm starts and where its elbow hangs to, in the game world.
	void SetShoulder(Hand hand, const float position[3], const float elbowDirection[3]);
	const HandMatrix &GetTransform(Hand hand) const { return m_Hands[hand].world; }

	// eyeSurface is an IDirect3DSurface9. All device state is restored afterwards.
	// The lens is optional.
	bool Draw(void *eyeSurface, const HandView &view, class VrSights &sights, const ScopeLens *lens);

	// True once the hands have been drawn successfully, so the game's own arms can go.
	bool HasDrawn() const { return m_HasDrawn; }
	// Whether there is an arm that can wear a watch.
	bool HasWrist(Hand hand) const { return m_Hands[hand].visible && m_Hands[hand].hasWrist; }
	// In the world, see HandArm::GetWrist. From the last drawing.
	const HandMatrix &GetWrist(Hand hand) const { return m_Hands[hand].wrist; }
	const std::string &GetError() const { return m_Error; }

private:
	// What a hand looks like
	struct HandLook
	{
		HandMesh mesh;
		HandArm arm;
		std::vector<int> jointToBone; // -1 for the joints of the arm
		std::vector<HandMatrix> palette;

		IDirect3DVertexBuffer9 *vertexBuffer = nullptr;
		IDirect3DIndexBuffer9 *indexBuffer = nullptr;
		IDirect3DTexture9 *texture = nullptr;
	};

	struct HandState
	{
		HandLook gloves;
		HandLook *look = nullptr;
		vr::VRActionHandle_t action = vr::k_ulInvalidActionHandle;
		std::vector<vr::VRBoneTransform_t> bones;
		float shoulder[3] = {};
		float elbowDirection[3] = {};
		HandMatrix world = {};
		float blood = 0.0f;
		float dryness = 0.0f;
		HandMatrix glove = {};
		HandMatrix wrist = {}; // in the world, from the last drawing
		bool hasWrist = false;
		bool visible = false;
	};

	bool ResolveBones(HandState &hand);
	bool CreateResources(IDirect3DDevice9 *device);
	bool CreateLookResources(IDirect3DDevice9 *device, HandLook &look);
	static bool LoadLook(HandLook &look, const std::string &path, bool isLeft, std::string &error);
	bool Fail(const std::string &error);

	vr::IVRInput *m_Input = nullptr;
	HandState m_Hands[Hand_Count];
	std::string m_Directory;
	std::string m_Character;
	std::map<std::string, std::unique_ptr<HandLook[]>> m_Arms; // left and right, null if missing

	IDirect3DDevice9 *m_Device = nullptr;
	IDirect3DVertexDeclaration9 *m_VertexDeclaration = nullptr;
	IDirect3DVertexShader9 *m_VertexShader = nullptr;
	IDirect3DPixelShader9 *m_PixelShader = nullptr;

	VrScopeRenderer m_Scope;

	bool m_Ready = false;
	bool m_HasDrawn = false;
	std::string m_Error;
};
