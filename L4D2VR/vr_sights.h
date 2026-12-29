#pragma once
// Sights on the weapons, and the ones that lie next to the weapons of a map.
#include "vr_fit.h"
#include "vr_hands_mesh.h"
#include "vr_scope.h"
#include "vr_sight_mesh.h"

#include <chrono>
#include <map>
#include <set>
#include <string>
#include <vector>

class Game;
class VR;
struct IDirect3DDevice9;
struct IDirect3DIndexBuffer9;
struct IDirect3DPixelShader9;
struct IDirect3DTexture9;
struct IDirect3DVertexBuffer9;
struct IDirect3DVertexDeclaration9;
struct IDirect3DVertexShader9;

class VrSights
{
public:
	VrSights();

	// The choices are kept in this file.
	void Init(const char *settingsFile);

	// Called when there is no local player, e.g. between maps.
	void Reset();

	// Once per frame, before the hands grab something.
	void Update(VR &vr, Game &game, const void *localPlayer, bool isInStartArea);

	// Whether one lies closer than this, in game units.
	bool IsNearSight(const float position[3], float distance) const;

	// An empty hand starts to grab. Returns true if it took a sight.
	bool Grab(VR &vr, int hand);
	void Release(VR &vr, int hand);
	bool IsHolding(int hand) const { return m_Hands[hand].held != SightType::None; }

	// Tells which weapon a hand holds and where it was drawn, null for none. held is the
	// transform from the controller's raw pose to the world.
	void SetWeapon(int hand, const VrFit::Model *model, const std::vector<HandMatrix> *bones, bool isSecond, const HandMatrix &held, float unitsPerMeter);

	// Where a bullet has to start to hit what the sight shows. The barrel is far below it.
	bool GetShotOrigin(int hand, const HandMatrix &held, float origin[3]) const;

	// The sight on this hand's weapon, if it magnifies. frame is the sight's transform.
	bool GetMagnifier(int hand, HandMatrix &frame, VrScope::Eyepiece &eyepiece, float &zoom) const;

	struct Vitals
	{
		int health = 0;    // without the part that goes away
		int temporary = 0;
		bool isDown = false;
		char initial = 0;  // of a teammate's name
	};
	// The watch shows the health, the teammates' and how many bullets are left for the gun in
	// the hand, if that isn't negative.
	void SetWatch(bool isWorn, const Vitals &own, const std::vector<Vitals> &teammates, int bullets)
	{
		m_IsWatchWorn = isWorn;
		m_Own = own;
		m_Teammates = teammates;
		m_Bullets = bullets;
	}
	// Of the arms that were just drawn, null if there is none.
	void SetWrist(int hand, const HandMatrix *wrist)
	{
		m_HasWrist[hand] = wrist != nullptr;
		if (wrist)
			m_Wrists[hand] = *wrist;
	}
	// Things that are drawn until they are cleared. With a wrist the frame is relative to that
	// hand's, otherwise it's in the world. Both start from meters.
	void ClearProps() { m_Props.clear(); }
	void AddProp(PropType type, const HandMatrix &frame, int wrist = -1) { m_Props.push_back({ type, wrist, frame, false }); }
	// The same for something that isn't held: walls and everything else can be in front of it.
	void AddWorldProp(PropType type, const HandMatrix &frame) { m_Props.push_back({ type, -1, frame, true }); }
	// The hot end of the barrel that a hand holds. It's drawn onto the weapon's model, so it goes
	// with all animations. Units are the game's, heat goes from 0 to about 1.
	struct Barrel
	{
		static constexpr int NumRadii = 9;
		static const float Distances[NumRadii];
		float start;            // from the muzzle's attachment to the metal
		float radii[NumRadii];  // at these distances from there
		float length;           // of the part that can glow
	};
	void ClearGlows() { m_Glows.clear(); }
	void AddGlow(int hand, const Barrel *barrel, float length, float heat) { m_Glows.push_back({ hand, barrel, length, heat }); }
	// The end of the barrel as it was last drawn, null if it isn't known.
	const float *GetDrawnMuzzle(int hand) const { return HasMuzzle(m_Hands[hand]) ? m_Hands[hand].muzzle : nullptr; }
	const float *GetDrawnForward(int hand) const { return m_Hands[hand].forward; }
	// Something soft in the air. With alpha 0 the color is added like light, otherwise it's smoke.
	void ClearPuffs()
	{
		m_Puffs.clear();
		m_Ribbons.clear();
	}
	// A thread of smoke, from its source on. Spread tells how far it has come apart, 0 to 1.
	struct RibbonPoint
	{
		float position[3];
		float width;
		float alpha;
		float spread;
		float along;
	};
	void AddRibbon(std::vector<RibbonPoint> points) { m_Ribbons.push_back(std::move(points)); }
	// Blood in front of the eyes, over everything else. x and y: to the right and up, in parts of the
	// distance. Call with every frame.
	struct Splat
	{
		float x, y;
		float size;
		float alpha;
		float dryness;
		float seed;
		float bile; // 1: a boomer's, not blood
	};
	void SetSplats(const HandMatrix &head, const std::vector<Splat> &splats)
	{
		m_Head = head;
		m_Splats = splats;
	}
	void AddPuff(const float position[3], float radius, const float color[3], float alpha, float seed)
	{
		m_Puffs.push_back({ { position[0], position[1], position[2] }, radius, { color[0], color[1], color[2] }, alpha, seed });
	}
	// A number in the air next to something that a hand holds, negative for none.
	void SetLabel(int hand, int number, const float place[3])
	{
		m_Labels[hand].number = number;
		for (int i = 0; i < 3 && number >= 0; ++i)
			m_Labels[hand].place[i] = place[i];
	}

	// Expects the state that VrHands sets up, and changes it freely.
	void Draw(IDirect3DDevice9 *device, const float viewProjection[4][4], const float worldProjection[4][4], const float eye[3]);

private:
	using Clock = std::chrono::steady_clock;
	static constexpr int NumHands = 2;
	static constexpr int NumColors = 4;

	struct Setting
	{
		SightType type = SightType::None;
		float position = 0.5f; // along the part of the weapon where it can be
	};

	struct HandState
	{
		SightType held = SightType::None;
		int hovered = -1; // in m_Lying
		bool isAtMounted = false; // at the sight of the other hand's gun
		bool wasTrigger = false;
		HandMatrix transform = {}; // of the controller

		const SightMount *mount = nullptr;
		HandMatrix weapon = {}; // frame of the mount, without scale
		float direction[3] = {}; // of the bullets
		Clock::time_point lastSeen;

		Clock::time_point muzzleSeen;
		float muzzle[3] = {};
		float forward[3] = {};

		bool hasLine = false;
		float line[3] = {}; // in the controller's raw pose space
	};

	struct Mesh
	{
		SightMesh data;
		IDirect3DVertexBuffer9 *vertices = nullptr;
		IDirect3DIndexBuffer9 *indices = nullptr;
	};

	struct Glass
	{
		SightType type;
		HandMatrix frame;
		float scale;
		float direction[3];
		bool isInWorld;
	};

	// One that lies somewhere
	struct Lying
	{
		SightType type;
		float position[3];
		float yaw;
		bool isFalling = false;
		float floor = 0.0f;
		float speed = 0.0f;
	};

	Setting GetSetting(const SightMount &mount) const;
	void SetSetting(const SightMount &mount, const Setting &setting);
	void Save() const;
	HandMatrix GetSightFrame(const HandState &hand, const Setting &setting) const;
	bool HasWeapon(const HandState &hand) const;
	bool HasMuzzle(const HandState &hand) const;
	void AddFlames();
	void FindPlaces(VR &vr, Game &game, const void *localPlayer, bool isInStartArea);
	bool FindPlace(VR &vr, Game &game, const void *localPlayer, const float weapon[3], float yaw, const std::vector<const float *> &weapons, Lying &sight) const;
	// Lets one fall to the ground.
	void Drop(VR &vr, SightType type, const float position[3], float yaw);
	void AddLight(const Lying &sight, const float eye[3]);
	void GetPalm(int hand, float palm[3]) const;
	float DistanceToMountedSight(int hand) const;
	// -1 for nothing
	int FindLying(const float palm[3]) const;

	bool CreateResources(IDirect3DDevice9 *device);
	void LoadMetal();
	void CreateMetal(IDirect3DDevice9 *device);
	bool DrawMesh(IDirect3DDevice9 *device, Mesh &mesh, const HandMatrix &transform);
	// center is the middle of the number, height in the units of the frame.
	void DrawNumber(IDirect3DDevice9 *device, int number, int color, const HandMatrix &frame, float height);
	void DrawSymbol(IDirect3DDevice9 *device, char symbol, int color, const HandMatrix &frame, float height);
	// Percent of a turn. The radii are in tenths of millimeters.
	void DrawRing(IDirect3DDevice9 *device, int inner, int outer, int from, int to, int color, const HandMatrix &frame);
	void DrawVitals(IDirect3DDevice9 *device, int inner, int outer, const Vitals &vitals, const HandMatrix &frame);
	void DrawWatch(IDirect3DDevice9 *device);
	void DrawProps(IDirect3DDevice9 *device, bool areBright, bool areInWorld);
	// With the depth of the scene instead of the one that weapons have.
	void UseWorld(IDirect3DDevice9 *device, bool isWorld);
	void DrawFlames(IDirect3DDevice9 *device, const float eye[3]);
	void DrawRibbons(IDirect3DDevice9 *device, const float eye[3]);
	void DrawLabels(IDirect3DDevice9 *device, const float eye[3]);
	void DrawGlows(IDirect3DDevice9 *device, const float eye[3]);
	void DrawPuffs(IDirect3DDevice9 *device, const float eye[3], bool areFar);
	void DrawGlass(IDirect3DDevice9 *device, const Glass &glass, const float eye[3]);

	std::string m_SettingsFile;
	std::map<std::string, Setting> m_Settings;
	int m_Color = 0;

	HandState m_Hands[NumHands];
	float m_UnitsPerMeter = 43.2f;

	std::vector<Lying> m_Lying;
	std::set<int> m_Searched; // weapons of the map, by entity
	bool m_CanTakeOff = false;
	Clock::time_point m_NextSearch;
	Clock::time_point m_LastUpdate;

	Mesh m_SightMeshes[static_cast<int>(SightType::Count)];
	std::map<int, Mesh> m_Risers; // by height in hundredths

	struct Label
	{
		int number = -1;
		float place[3] = {};
	};
	Label m_Labels[NumHands];
	bool m_IsWatchWorn = false;
	bool m_HasWrist[NumHands] = {};
	HandMatrix m_Wrists[NumHands] = {};
	struct Prop
	{
		PropType type;
		int wrist;
		HandMatrix frame;
		bool isInWorld;
	};
	std::vector<Prop> m_Props;
	Mesh m_PropMeshes[static_cast<int>(PropType::Count)];
	struct Glow
	{
		int hand;
		const Barrel *barrel;
		float length;
		float heat;
	};
	std::vector<Glow> m_Glows;
	struct Puff
	{
		float position[3];
		float radius;
		float color[3];
		float alpha;
		float seed;
	};
	std::vector<Puff> m_Puffs;
	IDirect3DPixelShader9 *m_PuffShader = nullptr;
	std::vector<std::vector<RibbonPoint>> m_Ribbons;
	IDirect3DPixelShader9 *m_RibbonShader = nullptr;
	IDirect3DPixelShader9 *m_FlameShader = nullptr;
	IDirect3DPixelShader9 *m_SplatShader = nullptr;
	HandMatrix m_Head = {}; // x right, y up, z back
	std::vector<Splat> m_Splats;
	void DrawSplats(IDirect3DDevice9 *device);
	float m_NearProjection[4][4] = {};
	float m_WorldProjection[4][4] = {};
	std::map<std::pair<std::string, bool>, int> m_MuzzleAxes; // of a model's attachment: 1 to 3, negative for the opposite
	std::vector<Prop> m_Flames;
	std::map<const Barrel *, Mesh> m_GlowMeshes;
	IDirect3DPixelShader9 *m_GlowShader = nullptr;
	Vitals m_Own;
	std::vector<Vitals> m_Teammates;
	int m_Bullets = -1;
	Mesh m_WatchMesh;
	std::map<int, Mesh> m_Digits; // color * 10 + digit
	std::map<int, Mesh> m_Symbols; // color * 256 + letter
	std::map<int, Mesh> m_Rings;

	float m_ViewProjection[4][4] = {};
	IDirect3DVertexDeclaration9 *m_VertexDeclaration = nullptr;
	IDirect3DVertexShader9 *m_VertexShader = nullptr;
	IDirect3DPixelShader9 *m_PixelShader = nullptr;
	IDirect3DPixelShader9 *m_MetalShader = nullptr;
	IDirect3DTexture9 *m_Metal = nullptr; // worn steel, may be missing
	int m_MetalSize[2] = {};
	std::vector<uint8_t> m_MetalPixels;
	IDirect3DPixelShader9 *m_GlassShader = nullptr;
	bool m_Failed = false;
};
