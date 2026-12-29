#pragma once
// The sights that can be mounted on weapons. They are built from simple shapes, there are no
// model files. Units are game units, x left, y up, z forward, the origin is on the rail.
#include <cstdint>
#include <vector>

struct SightVertex
{
	float position[3];
	float normal[3];
	uint8_t color[4]; // blue, green, red, and how much it shines
};

struct SightMesh
{
	std::vector<SightVertex> vertices;
	std::vector<uint16_t> indices;
};

enum class SightType
{
	None,
	Reflex,
	RedDot,
	Holographic,
	Scope, // magnifies
	Count
};

struct SightInfo
{
	const char *name;   // in the settings file
	float window[3];    // center of the glass
	float halfWidth;
	float halfHeight;
	float corner;       // radius, the same as the other two for round glass
	float zoom;         // 1 if it only has a dot
	bool hasRing;       // around the dot
};

// Where a sight goes on a weapon's viewmodel
struct SightMount
{
	enum Frame
	{
		WeaponBone,  // x left, y up, z forward
		RolledMuzzle // the attachment at the end of the barrel, for custom models that have it rolled to the side
	};
	const char *model;  // start of the file name
	const char *weapon; // name in the settings file, both guns of a pair have the same
	SightType preset;
	uint32_t checksum;
	bool isSecond;     // the left one of two pistols
	Frame frame;
	float x, y, z;     // on top of the weapon
	float from, to;    // it can be moved along the weapon
	float riser;       // height it has to be lifted to see over the weapon's own sights
	float ironX, ironY; // the line along the weapon's own sights
};

// Null for unknown models.
const SightMount *FindSightMount(const char *model, uint32_t checksum, bool isSecond);

const SightInfo &GetSightInfo(SightType type);
void BuildSightMesh(SightType type, SightMesh &mesh);
// A block that lifts a sight over the weapon's own sights. Its bottom is at the origin.
void BuildSightRiser(float height, SightMesh &mesh);
// A digital watch in meters, for the wrist of HandArm::GetWrist on the left. The numbers go to
// WatchScreen, x is to the fingers and y to the little finger there.
void BuildWatch(SightMesh &mesh);
extern const float WatchScreen[3];
constexpr float WatchRadius = 0.0200f;
// Flat, around the origin. From and to are parts of a turn, clockwise from the top.
void BuildRing(float inner, float outer, float from, float to, const uint8_t color[3], SightMesh &mesh);
// One unit high: a letter that a survivor's name starts with, + for health, | for a magazine
void BuildSymbol(char symbol, const uint8_t color[3], SightMesh &mesh);
// Seven segments, one unit high, around the origin: x right, y up, seen from +z
constexpr float DigitWidth = 0.56f;
void BuildDigit(int digit, const uint8_t color[3], SightMesh &mesh);
// Small things that hands use, in meters
enum class PropType
{
	BandageRoll, // around x
	BandageArc,  // a sixteenth of a ring with radius 1 around z, from the angle 0
	Strip,       // cloth from the origin to z = 1
	Lighter,     // y up, the flame is at LighterFlame
	Flame,       // y up, one unit high, shines by itself
	BurntPaper,      // the dark edge next to the ember, these are around z too
	CigaretteFilter, // these go from the origin to z = 1
	CigarettePaper,
	CigaretteAsh,
	Ember,           // shine by themselves
	EmberBright,
	CigarHead,       // with the band
	CigarBody,
	CigarAsh,
	CigarEmber,
	CigarEmberBright,
	CigarettePack,   // lies on the ground, z up
	CigarTin,
	Cartridge,       // around z, from the origin to z = CartridgeLength
	MagnumCartridge, // these have the same size
	RifleCartridge,
	AkCartridge,
	SniperCartridge,
	ShotShell,
	Cord,            // these go from the origin to z = 1
	Stream,
	Puddle,          // on the ground, z up, radius PuddleRadius
	Rope,            // from the origin to z = 1
	RopeCoil,        // lies on the ground, z up
	HandPrintLeft,   // of blood: y to the fingers, z away from the wall
	HandPrintRight,
	BloodStroke,     // one wide and long in both directions
	BurnMark,        // of a cigarette, z away from the surface
	Count
};
constexpr int BandageArcs = 16; // for one turn
constexpr float BandageWidth = 0.034f;
constexpr float LighterFlame = 0.047f;
constexpr float CigaretteRadius = 0.0039f;
constexpr float CigaretteFilter = 0.024f; // lengths
constexpr float CigarettePaper = 0.060f;
constexpr float CigarRadius = 0.0082f;
constexpr float CigarHeadLength = 0.030f;
constexpr float CigarBodyLength = 0.090f;
constexpr float CartridgeLength = 0.026f;
constexpr float CartridgeRadius = 0.0046f;
constexpr float PuddleRadius = 0.26f;
void BuildProp(PropType type, SightMesh &mesh);
