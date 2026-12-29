#include "vr_sights.h"

#include <Windows.h>
#include <d3d9.h>
#include <d3dcompiler.h>
#include "sdk.h"
#include "trace.h"
#include "game.h"
#include "hooks.h"
#include "vr.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <sstream>

namespace
{
	constexpr float BarrelDirection[3] = { 0.0f, -0.70711f, -0.70711f };

	// All in meters
	constexpr float LyingScale = 1.2f; // a little bigger, they are easy to miss
	constexpr float GrabDistance = 0.10f;
	constexpr float MountDistance = 0.15f;
	constexpr float TakeOffDistance = 0.07f;
	constexpr float WorkDistance = 2.5f; // sights only come off next to others

	// In game units
	constexpr float SearchRange = 700.0f;
	constexpr float GroupRange = 260.0f; // every kind lies there once
	constexpr float LyingHeight = 0.17f; // of the origin
	constexpr float LightRange = 420.0f;
	constexpr float Gravity = 600.0f;
	constexpr unsigned int SolidMask = 0x4600400B;

	constexpr int NumSights = static_cast<int>(SightType::Count) - 1;

	const uint8_t DotColors[][3] = { { 255, 36, 24 }, { 48, 255, 72 }, { 70, 170, 255 }, { 255, 176, 32 } };

	// Good, hurt, badly hurt, white, gray, dark, and the first three again for temporary health
	const uint8_t NumberColors[][3] = { { 90, 235, 110 }, { 255, 190, 50 }, { 255, 60, 45 }, { 215, 225, 230 }, { 150, 160, 168 }, { 38, 43, 47 },
		{ 40, 104, 52 }, { 118, 86, 24 }, { 118, 32, 26 } };

	bool IsBright(PropType type)
	{
		return type == PropType::Ember || type == PropType::EmberBright || type == PropType::CigarEmber || type == PropType::CigarEmberBright;
	}

	int GetHealthColor(int health)
	{
		return health >= 40 ? 0 : health >= 25 ? 1 : 2;
	}

	const char VertexShaderSource[] = R"HLSL(
float4 clipRows[4] : register(c0);
float4 light : register(c4);
float4 worldRows[3] : register(c5);

struct Output
{
	float4 position : POSITION0;
	float4 color : COLOR0;
	float3 normal : TEXCOORD0;
	float3 world : TEXCOORD1;
	float3 local : TEXCOORD2;
	float3 localNormal : TEXCOORD3;
};

Output main(float3 position : POSITION0, float3 normal : NORMAL0, float4 color : COLOR0)
{
	Output output;
	float4 local = float4(position, 1.0);
	output.position = float4(dot(local, clipRows[0]), dot(local, clipRows[1]), dot(local, clipRows[2]), dot(local, clipRows[3]));
	output.position.z = max(output.position.z, 0.0);
	output.color = color;
	output.normal = float3(dot(normal, worldRows[0].xyz), dot(normal, worldRows[1].xyz), dot(normal, worldRows[2].xyz));
	output.world = float3(dot(local, worldRows[0]), dot(local, worldRows[1]), dot(local, worldRows[2]));
	output.local = position;
	output.localNormal = normal;
	return output;
}
)HLSL";

	const char PixelShaderSource[] = R"HLSL(
float4 light : register(c0);
float4 eye : register(c1); // w: scale of the wear

float Hash(float3 p)
{
	return frac(sin(dot(p, float3(12.99, 78.23, 37.72))) * 43758.55);
}

float Noise(float3 p)
{
	float3 cell = floor(p);
	float3 f = frac(p);
	f = f * f * (3.0 - 2.0 * f);
	float4 low = float4(Hash(cell), Hash(cell + float3(1, 0, 0)), Hash(cell + float3(0, 1, 0)), Hash(cell + float3(1, 1, 0)));
	float4 high = float4(Hash(cell + float3(0, 0, 1)), Hash(cell + float3(1, 0, 1)), Hash(cell + float3(0, 1, 1)), Hash(cell + float3(1, 1, 1)));
	float4 z = lerp(low, high, f.z);
	float2 y = lerp(z.xy, z.zw, f.y);
	return lerp(y.x, y.y, f.x);
}

float4 main(float4 color : COLOR0, float3 normal : TEXCOORD0, float3 world : TEXCOORD1, float3 local : TEXCOORD2) : COLOR0
{
	normal = normalize(normal);
	float3 view = normalize(eye.xyz - world);
	float diffuse = light.w + (1.0 - light.w) * (dot(normal, light.xyz) * 0.5 + 0.5);
	float3 halfway = normalize(view + light.xyz);
	float shine = pow(saturate(dot(normal, halfway)), 24.0) * 0.35 + pow(1.0 - saturate(dot(normal, view)), 4.0) * 0.12;
	float wear = Noise(local * eye.w) * 0.6 + Noise(local * eye.w * 4.3) * 0.4;
	return float4(color.rgb * diffuse * (0.72 + 0.56 * wear) + shine * color.a * (0.6 + 0.6 * wear), 1.0);
}
)HLSL";

	// Sights. The metal is painted, with bare steel in its scratches. color.a tells what it is:
	// rubber, metal, or a coated lens.
	const char MetalShaderSource[] = R"HLSL(
sampler metal : register(s0); // around 0.5, a: how much paint is gone
float4 light : register(c0);
float4 eye : register(c1);
float4 scale : register(c2); // xy: of the texture, z: 1 if there is one

float4 Sample(float2 place)
{
	return tex2D(metal, place * scale.xy);
}

float4 main(float4 color : COLOR0, float3 normal : TEXCOORD0, float3 world : TEXCOORD1, float3 local : TEXCOORD2, float3 localNormal : TEXCOORD3) : COLOR0
{
	normal = normalize(normal);
	float3 weight = pow(abs(normalize(localNormal)), 4.0);
	weight /= weight.x + weight.y + weight.z;
	float4 surface = Sample(local.zy + 3.1) * weight.x + Sample(local.zx + 7.7) * weight.y + Sample(local.xy) * weight.z;
	surface = lerp(float4(0.5, 0.5, 0.5, 0.0), surface, scale.z);
	float isLens = step(0.95, color.a);
	float isMetal = smoothstep(0.30, 0.42, color.a) * (1.0 - isLens);
	float bare = saturate(surface.a * 2.4) * isMetal;

	// Scratches are deep
	float height = surface.r - surface.a * 0.6;
	float3 dx = ddx(world), dy = ddy(world);
	float3 a = cross(dy, normal), b = cross(normal, dx);
	float area = dot(dx, a);
	float3 slope = sign(area) * (ddx(height) * a + ddy(height) * b);
	normal = normalize(abs(area) * normal - slope * 0.035 * isMetal + normal * 1e-9);

	float3 view = normalize(eye.xyz - world);
	float facing = saturate(dot(normal, view));
	float fresnel = pow(1.0 - facing, 4.0);
	float3 base = color.rgb * lerp(1.0, pow(surface.r * 2.0, 2.4), isMetal);
	base = lerp(base, float3(0.66, 0.66, 0.64), bare * 0.85);
	float diffuse = light.w + (1.0 - light.w) * (dot(normal, light.xyz) * 0.5 + 0.5);

	// A bright sky, a light horizon, and a dark ground
	float3 mirrored = reflect(-view, normal);
	float horizon = (mirrored.z - 0.12) * 4.5;
	float around = lerp(0.08, 0.62, smoothstep(-0.35, 0.65, mirrored.z)) + exp(-horizon * horizon) * 0.38;
	float shine = pow(saturate(dot(normal, normalize(view + light.xyz))), lerp(16.0, 46.0, isMetal));

	float3 painted = base * diffuse * (1.0 - 0.35 * isMetal) + around * lerp(0.03, base * 0.75 + 0.05, isMetal) * (0.75 + 0.5 * surface.r)
		+ shine * lerp(0.05, 0.55 * (base + 0.25), isMetal) + fresnel * around * 0.22;
	float3 lens = color.rgb * 0.5 + around * lerp(float3(0.30, 0.12, 0.62), float3(0.9, 0.5, 0.25), fresnel) * 0.9 + shine;
	return float4(lerp(painted, lens, isLens), 1.0);
}
)HLSL";

	// normal.xy is the position on the glass in game units
	const char GlassShaderSource[] = R"HLSL(
float4 dotPosition : register(c0); // xy: on the glass, z: distance to the eye, w: visible
float4 dotColor : register(c1);
float4 shape : register(c2); // half width, half height, corner, ring

float4 main(float4 color : COLOR0, float3 normal : TEXCOORD0) : COLOR0
{
	float2 position = normal.xy;
	float2 corner = abs(position) - shape.xy + shape.z;
	float edge = length(max(corner, 0.0)) + min(max(corner.x, corner.y), 0.0) - shape.z;
	float inside = saturate(0.5 - edge / max(fwidth(edge), 0.0001));

	// The size is an angle, it doesn't depend on how close the eye is
	float2 offset = (position - dotPosition.xy) / dotPosition.z;
	float radius = length(offset);
	float blur = max(fwidth(radius), 0.0003);
	float center = saturate((0.0026 - radius) / blur + 0.5);
	float glow = exp(-radius * radius / 0.00003) * 0.35;
	float ring = saturate((0.0012 - abs(radius - 0.0200)) / blur + 0.5);
	float2 a = abs(offset);
	float tick = saturate((0.0011 - min(a.x, a.y)) / blur + 0.5) * saturate((0.0040 - abs(max(a.x, a.y) - 0.0225)) / blur + 0.5);
	float reticle = max(max(center, glow), max(ring, tick) * shape.w * 0.9) * dotPosition.w;

	float3 glass = float3(0.42, 0.55, 0.62);
	float alpha = max(0.06 + 0.10 * saturate(1.0 + edge * 6.0), reticle);
	float3 reticleColor = lerp(dotColor.rgb, float3(1, 1, 1), center * 0.35);
	return float4(lerp(glass, reticleColor, saturate(reticle * 1.5)), alpha * inside);
}
)HLSL";

	// Added to what is there. It fades to the sides, so that it has no edge.
	const char GlowShaderSource[] = R"HLSL(
float4 glow : register(c0); // w: how quickly it fades
float4 eye : register(c1); // w: 1 / length

float4 main(float4 color : COLOR0, float3 normal : TEXCOORD0, float3 world : TEXCOORD1, float3 local : TEXCOORD2) : COLOR0
{
	float facing = abs(dot(normalize(normal), normalize(eye.xyz - world)));
	float along = pow(saturate(1.0 + local.z * eye.w), 1.3);
	return float4(glow.rgb * color.a * along * pow(facing, glow.w), 1.0);
}
)HLSL";

	// normal.x goes from -1 to 1 across the flame, y from its foot to above the tip, z is different
	// for every flame. The result is added, but the bright part also hides what is behind it.
	const char FlameShaderSource[] = R"HLSL(
float4 state : register(c0); // time, how wild it is, brightness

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

float4 main(float4 color : COLOR0, float3 normal : TEXCOORD0) : COLOR0
{
	float time = state.x, wild = state.y, seed = normal.z;
	float tip = 0.86 + 0.14 * Noise(float2(seed, time * 3.1));
	float v = normal.y / tip;
	float up = saturate(v);
	float sway = (Noise(float2(v * 1.6 - time * 2.6 + seed, seed * 3.0)) - 0.5) * (0.55 + wild * 0.9) * pow(up, 1.6)
		+ wild * (Noise(float2(normal.x * 2.2 + seed, v * 3.0 - time * 4.0)) - 0.5) * 0.5 * up;
	float width = max(1.086 * pow(max(v + 0.015, 0.0001), 0.52) * pow(max(1.0 - v, 0.0001), 0.82), 0.001);
	float side = abs(normal.x + sway) / width;
	float body = (1.0 - smoothstep(0.45, 1.0, side)) * step(v, 1.0) * step(-0.015, v);

	// Blue at the foot, dark around the wick, orange at the tip and the sides
	float blue = 1.0 - smoothstep(0.0, 0.24, v);
	float top = smoothstep(0.55, 1.0, v);
	float dark = (1.0 - smoothstep(0.04, 0.34, v)) * (1.0 - smoothstep(0.0, 0.75, side));
	float3 warm = lerp(float3(1.0, 0.80, 0.42), float3(1.0, 0.40, 0.07), smoothstep(0.15, 0.95, side + top * 0.55)) * (1.35 - 0.55 * top);
	float3 light = warm * (1.0 - blue * 0.92) + float3(0.10, 0.25, 0.95) * blue * (0.35 + 0.65 * smoothstep(0.3, 0.9, side)) * 0.75;
	light *= (1.0 - dark * 0.75) * state.z;
	return float4(light * body, body * (0.55 - 0.35 * blue));
}
)HLSL";

	// normal: across from -1 to 1, along, how far it has come apart
	const char RibbonShaderSource[] = R"HLSL(
float4 tint : register(c0);

float4 main(float4 color : COLOR0, float3 normal : TEXCOORD0) : COLOR0
{
	float first = (normal.x - sin(normal.y * 1.7 + 1.3) * 0.48 * normal.z) / (0.17 + 0.10 * normal.z);
	float second = (normal.x - sin(normal.y * 1.13 + 4.0) * 0.60 * normal.z) / (0.30 + 0.06 * normal.z);
	float thread = exp(-first * first) + 0.55 * exp(-second * second);
	float smoke = thread * saturate((1.0 - abs(normal.x)) * 4.0) * color.a * tint.a;
	return float4(tint.rgb * smoke, smoke);
}
)HLSL";

	// normal.xy goes from -1 to 1, z is different for every puff. Already multiplied with alpha, so
	// that light has none.
	const char PuffShaderSource[] = R"HLSL(
float4 tint : register(c0);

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

float4 main(float4 color : COLOR0, float3 normal : TEXCOORD0) : COLOR0
{
	float inside = saturate(1.0 - dot(normal.xy, normal.xy));
	float2 place = normal.xy * 1.7 + normal.z;
	float cloud = Noise(place) * 0.6 + Noise(place * 2.3) * 0.4;
	float smoke = inside * inside * saturate(cloud * 1.9 - 0.25) * tint.a;
	float light = inside * inside * inside;
	return tint.a > 0.0 ? float4(tint.rgb * smoke, smoke) : float4(tint.rgb * light, 0.0);
}
)HLSL";

	// normal.xy goes from -1 to 1, z is different for every splat. Multiplied with alpha.
	const char SplatShaderSource[] = R"HLSL(
float4 state : register(c0); // alpha, dryness, bile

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

float4 main(float4 color : COLOR0, float3 normal : TEXCOORD0) : COLOR0
{
	float2 p = normal.xy;
	float radius = length(p);
	float2 way = p / max(radius, 0.001);
	// Fingers in all directions, and drops around them
	float edge = 0.30 + 0.34 * Noise(way * 2.3 + normal.z) + 0.16 * Noise(way * 6.1 + normal.z * 2.0);
	float body = 1.0 - smoothstep(edge - 0.10, edge + 0.05, radius);
	float drops = smoothstep(0.76, 0.86, Noise(p * 7.5 + normal.z * 3.0)) * (1.0 - smoothstep(0.55, 0.95, radius));
	float thick = Noise(p * 3.7 + normal.z) * 0.5 + 0.5;
	float alpha = saturate(max(body, drops * 0.8)) * state.x * lerp(0.55, 1.0, thick);
	float3 blood = lerp(float3(0.30, 0.006, 0.004), float3(0.11, 0.012, 0.006), state.y) * (1.25 - 0.55 * thick);
	float3 bile = lerp(float3(0.30, 0.34, 0.05), float3(0.15, 0.16, 0.03), state.y) * (1.30 - 0.75 * thick);
	blood = lerp(blood, bile, state.z);
	return float4(blood * alpha, alpha);
}
)HLSL";

	// The surface of the barrel, from the muzzle to negative z
	void BuildGlow(const VrSights::Barrel &barrel, SightMesh &mesh)
	{
		constexpr int sides = 24, steps = 4;
		constexpr int numRings = (VrSights::Barrel::NumRadii - 1) * steps + 2;
		for (int ring = 0; ring < numRings; ++ring)
		{
			// The first one is a bit in front, so that the air around it doesn't end at once
			float along = -0.45f, radius = barrel.radii[0];
			if (ring > 0)
			{
				const int first = std::min((ring - 1) / steps, VrSights::Barrel::NumRadii - 2);
				const float part = static_cast<float>(ring - 1 - first * steps) / steps;
				along = VrSights::Barrel::Distances[first] + (VrSights::Barrel::Distances[first + 1] - VrSights::Barrel::Distances[first]) * part;
				radius = barrel.radii[first] + (barrel.radii[first + 1] - barrel.radii[first]) * part;
			}
			for (int side = 0; side < sides; ++side)
			{
				const float angle = side * 6.2831853f / sides;
				SightVertex vertex = {};
				vertex.normal[0] = std::cos(angle);
				vertex.normal[1] = std::sin(angle);
				vertex.position[0] = vertex.normal[0] * radius;
				vertex.position[1] = vertex.normal[1] * radius;
				vertex.position[2] = -along;
				vertex.color[3] = ring > 0 ? 255 : 0;
				mesh.vertices.push_back(vertex);
				if (ring + 1 == numRings)
					continue;
				const int a = ring * sides + side, b = ring * sides + (side + 1) % sides;
				for (const int index : { a, b, a + sides, b, b + sides, a + sides })
					mesh.indices.push_back(static_cast<uint16_t>(index));
			}
		}
	}

	float Dot(const float a[3], const float b[3])
	{
		return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
	}

	float Distance(const float a[3], const float b[3])
	{
		const float delta[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
		return std::sqrt(Dot(delta, delta));
	}

	void TransformPoint(const HandMatrix &matrix, const float in[3], float out[3])
	{
		for (int row = 0; row < 3; ++row)
			out[row] = Dot(matrix.m[row], in) + matrix.m[row][3];
	}

	// The matrix may be scaled
	void Direction(const HandMatrix &matrix, const float in[3], float out[3])
	{
		for (int row = 0; row < 3; ++row)
			out[row] = Dot(matrix.m[row], in);
		const float length = std::max(std::sqrt(Dot(out, out)), 1e-6f);
		for (int row = 0; row < 3; ++row)
			out[row] /= length;
	}

	// Moves the origin along the matrix's own axes, and scales what comes after it
	HandMatrix Moved(const HandMatrix &matrix, float x, float y, float z, float scale = 1.0f)
	{
		const float offset[3] = { x, y, z };
		float origin[3];
		TransformPoint(matrix, offset, origin);
		HandMatrix out;
		for (int row = 0; row < 3; ++row)
		{
			for (int column = 0; column < 3; ++column)
				out.m[row][column] = matrix.m[row][column] * scale;
			out.m[row][3] = origin[row];
		}
		return out;
	}

	template <typename T>
	void SafeRelease(T *&pointer)
	{
		if (pointer)
			pointer->Release();
		pointer = nullptr;
	}
}

const float VrSights::Barrel::Distances[NumRadii] = { 0.0f, 0.5f, 1.0f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 11.0f };

VrSights::VrSights()
{
	for (int i = 1; i < static_cast<int>(SightType::Count); ++i)
		BuildSightMesh(static_cast<SightType>(i), m_SightMeshes[i].data);
	BuildWatch(m_WatchMesh.data);
}

void VrSights::Init(const char *settingsFile)
{
	m_SettingsFile = settingsFile;
	LoadMetal();
	std::ifstream file(m_SettingsFile);
	std::string line;
	while (std::getline(file, line))
	{
		const size_t equals = line.find('=');
		if (equals == std::string::npos)
			continue;
		const std::string key = line.substr(0, equals);
		std::istringstream value(line.substr(equals + 1));
		if (key == "color")
		{
			int color = 0;
			if (value >> color)
				m_Color = std::clamp(color, 0, NumColors - 1);
			continue;
		}

		std::string name;
		Setting setting;
		if (!(value >> name >> setting.position))
			continue;
		setting.position = std::clamp(setting.position, 0.0f, 1.0f);
		for (int i = 0; i < static_cast<int>(SightType::Count); ++i)
		{
			setting.type = static_cast<SightType>(i);
			if (name == GetSightInfo(setting.type).name)
				m_Settings[key] = setting;
		}
	}
	Game::logMsg("[Sights] %d weapons were changed", static_cast<int>(m_Settings.size()));
}

// Made from the texture of a rifle of the game, for a lack of our own
void VrSights::LoadMetal()
{
	const size_t slash = m_SettingsFile.find_last_of("/\\");
	std::ifstream file(m_SettingsFile.substr(0, slash == std::string::npos ? 0 : slash + 1) + "sight_metal.vrtex", std::ios::binary);
	char magic[4] = {};
	uint32_t size[2] = {};
	file.read(magic, sizeof(magic));
	file.read(reinterpret_cast<char *>(size), sizeof(size));
	if (!file || memcmp(magic, "VRT1", 4) != 0 || size[0] == 0 || size[1] == 0 || size[0] > 4096 || size[1] > 4096)
	{
		Game::logMsg("[Sights] sight_metal.vrtex is missing");
		return;
	}
	m_MetalPixels.resize(static_cast<size_t>(size[0]) * size[1] * 4);
	file.read(reinterpret_cast<char *>(m_MetalPixels.data()), m_MetalPixels.size());
	if (!file)
		m_MetalPixels.clear();
	m_MetalSize[0] = static_cast<int>(size[0]);
	m_MetalSize[1] = static_cast<int>(size[1]);
}

void VrSights::CreateMetal(IDirect3DDevice9 *device)
{
	std::vector<uint8_t> pixels;
	pixels.swap(m_MetalPixels); // not needed anymore
	if (pixels.empty() || FAILED(device->CreateTexture(m_MetalSize[0], m_MetalSize[1], 0, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &m_Metal, nullptr)))
		return;
	int width = m_MetalSize[0], height = m_MetalSize[1];
	for (DWORD level = 0; level < m_Metal->GetLevelCount(); ++level)
	{
		D3DLOCKED_RECT rect = {};
		if (FAILED(m_Metal->LockRect(level, &rect, nullptr, 0)))
		{
			SafeRelease(m_Metal);
			return;
		}
		for (int y = 0; y < height; ++y)
			memcpy(static_cast<uint8_t *>(rect.pBits) + y * rect.Pitch, &pixels[static_cast<size_t>(y) * width * 4], width * 4);
		m_Metal->UnlockRect(level);

		const int nextWidth = std::max(width / 2, 1), nextHeight = std::max(height / 2, 1);
		std::vector<uint8_t> next(static_cast<size_t>(nextWidth) * nextHeight * 4);
		for (int y = 0; y < nextHeight; ++y)
		{
			for (int x = 0; x < nextWidth * 4; ++x)
			{
				const int left = x / 4 * 2, right = std::min(left + 1, width - 1), top = std::min(y * 2, height - 1), bottom = std::min(top + 1, height - 1);
				const auto at = [&](int column, int row) { return static_cast<int>(pixels[(static_cast<size_t>(row) * width + column) * 4 + x % 4]); };
				next[static_cast<size_t>(y) * nextWidth * 4 + x] = static_cast<uint8_t>((at(std::min(left, width - 1), top) + at(right, top) + at(std::min(left, width - 1), bottom) + at(right, bottom) + 2) / 4);
			}
		}
		pixels.swap(next);
		width = nextWidth;
		height = nextHeight;
	}
}

void VrSights::Save() const
{
	std::ofstream file(m_SettingsFile, std::ios::trunc);
	file << "color=" << m_Color << "\n";
	for (const auto &entry : m_Settings)
		file << entry.first << "=" << GetSightInfo(entry.second.type).name << " " << entry.second.position << "\n";
	if (!file)
		Game::logMsg("[Sights] cannot write %s", m_SettingsFile.c_str());
}

void VrSights::Reset()
{
	for (HandState &hand : m_Hands)
		hand = HandState();
	for (Label &label : m_Labels)
		label = Label();
	m_IsWatchWorn = false;
	m_Props.clear();
	m_Lying.clear();
	m_Searched.clear();
	m_CanTakeOff = false;
	m_NextSearch = Clock::time_point();
}

VrSights::Setting VrSights::GetSetting(const SightMount &mount) const
{
	const auto found = m_Settings.find(mount.weapon);
	if (found != m_Settings.end())
		return found->second;
	return { mount.preset, (mount.z - mount.from) / (mount.to - mount.from) };
}

void VrSights::SetSetting(const SightMount &mount, const Setting &setting)
{
	m_Settings[mount.weapon] = setting;
	Game::logMsg("[Sights] %s on %s at %.2f", GetSightInfo(setting.type).name, mount.weapon, setting.position);
	Save();
}

bool VrSights::HasWeapon(const HandState &hand) const
{
	return hand.mount && Clock::now() - hand.lastSeen < std::chrono::milliseconds(200);
}

bool VrSights::HasMuzzle(const HandState &hand) const
{
	return Clock::now() - hand.muzzleSeen < std::chrono::milliseconds(100);
}

HandMatrix VrSights::GetSightFrame(const HandState &hand, const Setting &setting) const
{
	const SightMount &mount = *hand.mount;
	return Moved(hand.weapon, mount.x, mount.y + mount.riser, mount.from + (mount.to - mount.from) * setting.position);
}

void VrSights::GetPalm(int hand, float palm[3]) const
{
	const float grip[3] = { hand == 0 ? -GloveGrip[0] : GloveGrip[0], GloveGrip[1], GloveGrip[2] };
	TransformPoint(m_Hands[hand].transform, grip, palm);
}

void VrSights::SetWeapon(int handIndex, const VrFit::Model *model, const std::vector<HandMatrix> *bones, bool isSecond, const HandMatrix &held, float unitsPerMeter)
{
	HandState &hand = m_Hands[handIndex];
	HandMatrix end;
	if (model && bones && VrFit::GetAttachment(model->muzzle[isSecond ? 1 : 0], *bones, end))
	{
		// Models have the attachment turned differently. The axis that is the barrel is found while
		// the gun is held still.
		float barrel[3], best = 0.0f;
		Direction(held, BarrelDirection, barrel);
		int axis = 1;
		for (int i = 0; i < 3; ++i)
		{
			const float along = end.m[0][i] * barrel[0] + end.m[1][i] * barrel[1] + end.m[2][i] * barrel[2];
			if (std::fabs(along) > std::fabs(best))
			{
				best = along;
				axis = along > 0.0f ? i + 1 : -i - 1;
			}
		}
		const auto key = std::make_pair(model->name, isSecond);
		if (std::fabs(best) > 0.94f)
			m_MuzzleAxes[key] = axis;
		else if (m_MuzzleAxes.count(key))
			axis = m_MuzzleAxes[key];
		for (int row = 0; row < 3; ++row)
		{
			hand.muzzle[row] = end.m[row][3];
			hand.forward[row] = axis > 0 ? end.m[row][axis - 1] : -end.m[row][-axis - 1];
		}
		const float length = std::max(std::sqrt(Dot(hand.forward, hand.forward)), 1e-6f);
		for (float &value : hand.forward)
			value /= length;
		hand.muzzleSeen = Clock::now();
	}

	const SightMount *mount = model && bones ? FindSightMount(model->name.c_str(), static_cast<uint32_t>(model->checksum), isSecond) : nullptr;

	HandMatrix frame = {};
	bool hasFrame = false;
	if (mount && mount->frame == SightMount::WeaponBone)
	{
		const int bone = model->weaponBones[isSecond ? 1 : 0];
		hasFrame = bone >= 0 && bone < static_cast<int>(bones->size());
		if (hasFrame)
			frame = (*bones)[bone];
	}
	else if (mount)
	{
		HandMatrix muzzle;
		hasFrame = VrFit::GetAttachment(model->muzzle[isSecond ? 1 : 0], *bones, muzzle);
		for (int row = 0; row < 3 && hasFrame; ++row)
		{
			frame.m[row][0] = -muzzle.m[row][2];
			frame.m[row][1] = muzzle.m[row][1];
			frame.m[row][2] = muzzle.m[row][0];
			frame.m[row][3] = muzzle.m[row][3];
		}
	}
	if (!hasFrame)
	{
		hand.mount = nullptr;
		hand.hasLine = false;
		return;
	}

	if (hand.mount != mount)
		hand.hasLine = false;
	hand.mount = mount;
	hand.weapon = frame;
	hand.lastSeen = Clock::now();
	Direction(held, BarrelDirection, hand.direction);

	// The line of sight as seen from the controller. The weapon jumps when it shoots, so this
	// follows slowly.
	const Setting setting = GetSetting(*mount);
	const SightInfo &info = GetSightInfo(setting.type);
	float point[3];
	if (setting.type == SightType::None)
	{
		const float local[3] = { mount->ironX, mount->ironY, mount->z };
		TransformPoint(frame, local, point);
	}
	else
	{
		TransformPoint(GetSightFrame(hand, setting), info.window, point);
	}
	float relative[3], line[3];
	for (int row = 0; row < 3; ++row)
		relative[row] = point[row] - held.m[row][3];
	for (int axis = 0; axis < 3; ++axis)
		line[axis] = (held.m[0][axis] * relative[0] + held.m[1][axis] * relative[1] + held.m[2][axis] * relative[2]) / (unitsPerMeter * unitsPerMeter);
	const float toPalm[3] = { line[0], line[1] - GloveGrip[1], line[2] - GloveGrip[2] };
	const float along = Dot(toPalm, BarrelDirection);
	for (int axis = 0; axis < 3; ++axis)
		line[axis] -= BarrelDirection[axis] * along;

	// Not while the weapon is somewhere else, e.g. when it's reloaded
	const float palm[3] = { 0.0f, GloveGrip[1], GloveGrip[2] };
	if (Distance(line, palm) > 0.35f)
		return;
	const float amount = hand.hasLine ? 0.08f : 1.0f;
	for (int axis = 0; axis < 3; ++axis)
		hand.line[axis] += (line[axis] - hand.line[axis]) * amount;
	hand.hasLine = true;
}

bool VrSights::GetShotOrigin(int hand, const HandMatrix &held, float origin[3]) const
{
	if (!m_Hands[hand].hasLine || !HasWeapon(m_Hands[hand]))
		return false;
	TransformPoint(held, m_Hands[hand].line, origin);
	return true;
}

bool VrSights::GetMagnifier(int handIndex, HandMatrix &frame, VrScope::Eyepiece &eyepiece, float &zoom) const
{
	const HandState &hand = m_Hands[handIndex];
	if (!HasWeapon(hand))
		return false;
	const Setting setting = GetSetting(*hand.mount);
	const SightInfo &info = GetSightInfo(setting.type);
	if (info.zoom <= 1.0f)
		return false;
	frame = GetSightFrame(hand, setting);
	std::copy(info.window, info.window + 3, eyepiece.center);
	eyepiece.radius = info.halfWidth;
	zoom = info.zoom;
	return true;
}

bool VrSights::IsNearSight(const float position[3], float distance) const
{
	return std::any_of(m_Lying.begin(), m_Lying.end(), [&](const Lying &sight) { return Distance(sight.position, position) < distance; });
}

// Next to a weapon, on whatever that lies on
bool VrSights::FindPlace(VR &vr, Game &game, const void *localPlayer, const float weapon[3], float yaw, const std::vector<const float *> &weapons, Lying &sight) const
{
	CTraceFilterSkipNPCsAndPlayers filter(static_cast<IHandleEntity *>(const_cast<void *>(localPlayer)), 0);
	// To its sides first
	for (const float turn : { 1.57f, -1.57f, 1.05f, -2.09f, 2.09f, -1.05f, 0.4f, 3.54f, 0.0f, 3.14f })
	{
		for (const float reach : { 13.0f, 17.0f, 22.0f })
		{
			const float x = weapon[0] + std::cos(yaw + turn) * reach, y = weapon[1] + std::sin(yaw + turn) * reach;
			CGameTrace trace;
			Ray_t ray;
			ray.Init(Vector(x, y, weapon[2] + 11.0f), Vector(x, y, weapon[2] - 9.0f), Vector(-1.6f, -1.6f, -0.2f), Vector(1.6f, 1.6f, 0.2f));
			game.m_EngineTrace->TraceRay(ray, SolidMask, &filter, &trace);
			if (trace.startsolid || trace.allsolid || trace.fraction >= 1.0f || trace.plane.normal.z < 0.95f)
				continue;
			const float position[3] = { trace.endpos.x, trace.endpos.y, trace.endpos.z - 0.2f };
			// It would fall off with half of it in the air
			ray.Init(Vector(x, y, position[2] + 1.0f), Vector(x + (x - weapon[0]) / reach * 2.5f, y + (y - weapon[1]) / reach * 2.5f, position[2] - 1.5f), Vector(-0.3f, -0.3f, -0.2f), Vector(0.3f, 0.3f, 0.2f));
			game.m_EngineTrace->TraceRay(ray, SolidMask, &filter, &trace);
			if (trace.startsolid || trace.fraction >= 1.0f)
				continue;
			if (IsNearSight(position, 7.0f) || vr.m_Touch.m_Smoke.IsNearPack(position, 5.0f)
				|| std::any_of(weapons.begin(), weapons.end(), [&](const float *other) { return other != weapon && Distance(other, position) < 9.0f; }))
				continue;
			std::copy(position, position + 3, sight.position);
			return true;
		}
	}
	return false;
}

void VrSights::FindPlaces(VR &vr, Game &game, const void *localPlayer, bool isInStartArea)
{
	const float here[3] = { vr.m_HmdPosAbs.x, vr.m_HmdPosAbs.y, vr.m_HmdPosAbs.z };
	constexpr uintptr_t originOffset = 0x124, anglesOffset = 0x118;
	std::vector<const float *> weapons;
	std::vector<int> entities;
	const int last = std::min(game.m_ClientEntityList->GetHighestEntityIndex(), 2047);
	for (int i = 1; i <= last; ++i)
	{
		const char *name = Hooks::GetNetworkClass(i);
		if (!name || strcmp(name, "CWeaponSpawn") != 0)
			continue;
		const char *entity = reinterpret_cast<const char *>(game.m_ClientEntityList->GetClientEntity(i));
		if (!entity || Distance(reinterpret_cast<const float *>(entity + originOffset), here) > SearchRange)
			continue;
		weapons.push_back(reinterpret_cast<const float *>(entity + originOffset));
		entities.push_back(i);
	}

	for (size_t i = 0; i < weapons.size(); ++i)
	{
		if (!m_Searched.insert(entities[i]).second)
			continue;
		const float *weapon = weapons[i];
		const float yaw = *reinterpret_cast<const float *>(reinterpret_cast<const char *>(weapon) - originOffset + anglesOffset + 4) / 57.29578f;
		// The place decides, so that a map is always the same
		const unsigned int hash = static_cast<unsigned int>(static_cast<int>(weapon[0]) * 83492791 ^ static_cast<int>(weapon[1]) * 73856093 ^ static_cast<int>(weapon[2]) * 19349663);
		const int count = isInStartArea ? 2 : 1;
		for (int n = 0, found = 0; n < NumSights && found < count; ++n)
		{
			Lying sight;
			sight.type = static_cast<SightType>((hash / 16 + n) % NumSights + 1);
			if (std::any_of(m_Lying.begin(), m_Lying.end(), [&](const Lying &other) { return other.type == sight.type && Distance(other.position, weapon) < GroupRange; }))
				continue;
			if (!FindPlace(vr, game, localPlayer, weapon, yaw, weapons, sight))
				break;
			sight.yaw = yaw + 0.5f + n * 1.9f;
			m_Lying.push_back(sight);
			++found;
			Game::logMsg("[Sights] %s lies at %.0f %.0f %.0f", GetSightInfo(sight.type).name, sight.position[0], sight.position[1], sight.position[2]);
		}
	}
}

void VrSights::Drop(VR &vr, SightType type, const float position[3], float yaw)
{
	Game &game = *vr.m_Game;
	const void *player = game.GetClientEntity(game.m_EngineClient->GetLocalPlayer());
	CTraceFilterSkipNPCsAndPlayers filter(static_cast<IHandleEntity *>(const_cast<void *>(player)), 0);
	const Vector start(position[0], position[1], position[2]), end(position[0], position[1], position[2] - 600.0f);
	CGameTrace trace;
	Ray_t ray;
	ray.Init(start, end, Vector(-0.8f, -0.8f, -0.2f), Vector(0.8f, 0.8f, 0.2f));
	game.m_EngineTrace->TraceRay(ray, SolidMask, &filter, &trace);
	Lying sight;
	sight.type = type;
	std::copy(position, position + 3, sight.position);
	sight.yaw = yaw;
	sight.isFalling = true;
	// A hand inside of something, or above nothing
	sight.floor = trace.startsolid || trace.fraction >= 1.0f ? position[2] : trace.endpos.z - 0.2f;
	m_Lying.push_back(sight);
}

int VrSights::FindLying(const float palm[3]) const
{
	int best = -1;
	float bestDistance = GrabDistance * m_UnitsPerMeter;
	for (size_t i = 0; i < m_Lying.size(); ++i)
	{
		const float center[3] = { m_Lying[i].position[0], m_Lying[i].position[1], m_Lying[i].position[2] + 1.0f };
		const float distance = Distance(center, palm);
		if (distance < bestDistance)
		{
			bestDistance = distance;
			best = static_cast<int>(i);
		}
	}
	return best;
}

float VrSights::DistanceToMountedSight(int handIndex) const
{
	const HandState &other = m_Hands[1 - handIndex];
	if (!HasWeapon(other))
		return 1000.0f;
	const Setting setting = GetSetting(*other.mount);
	if (setting.type == SightType::None)
		return 1000.0f;
	float palm[3], center[3];
	GetPalm(handIndex, palm);
	TransformPoint(GetSightFrame(other, setting), GetSightInfo(setting.type).window, center);
	return Distance(palm, center) / m_UnitsPerMeter;
}

void VrSights::Update(VR &vr, Game &game, const void *localPlayer, bool isInStartArea)
{
	const Clock::time_point now = Clock::now();
	const float seconds = std::min(std::chrono::duration<float>(now - m_LastUpdate).count(), 0.1f);
	m_LastUpdate = now;
	m_UnitsPerMeter = vr.m_VRScale;
	for (int i = 0; i < NumHands; ++i)
		m_Hands[i].transform = vr.m_Hands.GetTransform(static_cast<VrHands::Hand>(i));

	if (!vr.m_Grab.IsManaged() || !vr.AreHandsVisible())
	{
		for (HandState &hand : m_Hands)
			hand.held = SightType::None;
		return;
	}
	if (now > m_NextSearch)
	{
		m_NextSearch = now + std::chrono::milliseconds(1100);
		FindPlaces(vr, game, localPlayer, isInStartArea);
	}

	for (Lying &sight : m_Lying)
	{
		if (!sight.isFalling)
			continue;
		sight.speed += Gravity * seconds;
		sight.position[2] -= sight.speed * seconds;
		if (sight.position[2] <= sight.floor)
		{
			sight.position[2] = sight.floor;
			sight.isFalling = false;
		}
	}

	// Not by accident in the middle of a fight
	const float head[3] = { vr.m_HmdPosAbs.x, vr.m_HmdPosAbs.y, vr.m_HmdPosAbs.z };
	m_CanTakeOff = isInStartArea || IsNearSight(head, WorkDistance * m_UnitsPerMeter);

	for (int i = 0; i < NumHands; ++i)
	{
		HandState &hand = m_Hands[i];
		const VrGrab::HandState &grab = vr.m_Grab.GetHand(i);
		// The trigger changes the color of the dot
		if (IsHolding(i) && grab.isTriggerPressed && !hand.wasTrigger)
		{
			m_Color = (m_Color + 1) % NumColors;
			vr.m_Grab.Vibrate(i, 0.05f, 0.8f);
			Save();
		}
		hand.wasTrigger = grab.isTriggerPressed;

		float palm[3];
		GetPalm(i, palm);
		const bool isEmpty = !IsHolding(i) && grab.GetSlot() == Holster::None && !grab.isSupporting;
		const int hovered = isEmpty ? FindLying(palm) : -1;
		const bool isAtMounted = isEmpty && hovered < 0 && m_CanTakeOff && DistanceToMountedSight(i) < TakeOffDistance;
		if ((hovered != hand.hovered && hovered >= 0) || (isAtMounted && !hand.isAtMounted))
			vr.m_Grab.Vibrate(i, 0.02f, 0.3f);
		hand.hovered = hovered;
		hand.isAtMounted = isAtMounted;
	}
}

bool VrSights::Grab(VR &vr, int handIndex)
{
	HandState &hand = m_Hands[handIndex];
	if (hand.hovered >= 0 && hand.hovered < static_cast<int>(m_Lying.size()))
	{
		hand.held = m_Lying[hand.hovered].type;
		m_Lying.erase(m_Lying.begin() + hand.hovered);
		m_Hands[0].hovered = m_Hands[1].hovered = -1;
	}
	else if (hand.isAtMounted && HasWeapon(m_Hands[1 - handIndex]))
	{
		const SightMount &mount = *m_Hands[1 - handIndex].mount;
		Setting setting = GetSetting(mount);
		if (setting.type == SightType::None)
			return false;
		hand.held = setting.type;
		setting.type = SightType::None;
		SetSetting(mount, setting);
		m_Hands[1 - handIndex].hasLine = false;
	}
	else
	{
		return false;
	}
	hand.isAtMounted = false;
	// This press isn't meant for the color
	hand.wasTrigger = true;
	vr.m_Grab.Vibrate(handIndex, 0.06f, 0.8f);
	return true;
}

void VrSights::Release(VR &vr, int handIndex)
{
	HandState &hand = m_Hands[handIndex];
	HandState &other = m_Hands[1 - handIndex];
	const SightType type = hand.held;
	hand.held = SightType::None;
	if (type == SightType::None)
		return;
	float palm[3];
	GetPalm(handIndex, palm);
	const float yaw = std::atan2(-hand.transform.m[1][2] - hand.transform.m[1][1], -hand.transform.m[0][2] - hand.transform.m[0][1]);
	if (!HasWeapon(other))
	{
		Drop(vr, type, palm, yaw);
		return;
	}

	// The closest point on the part of the weapon where sights go
	const SightMount &mount = *other.mount;
	const float relative[3] = { palm[0] - other.weapon.m[0][3], palm[1] - other.weapon.m[1][3], palm[2] - other.weapon.m[2][3] };
	float local[3];
	for (int axis = 0; axis < 3; ++axis)
		local[axis] = other.weapon.m[0][axis] * relative[0] + other.weapon.m[1][axis] * relative[1] + other.weapon.m[2][axis] * relative[2];
	const float z = std::clamp(local[2], mount.from, mount.to);
	const float place[3] = { mount.x, mount.y + mount.riser + 1.0f, z };
	if (Distance(local, place) > MountDistance * m_UnitsPerMeter)
	{
		Drop(vr, type, palm, yaw);
		return;
	}

	// The one before falls down
	const Setting old = GetSetting(mount);
	if (old.type != SightType::None)
	{
		const HandMatrix frame = GetSightFrame(other, old);
		const float position[3] = { frame.m[0][3], frame.m[1][3], frame.m[2][3] };
		Drop(vr, old.type, position, yaw + 1.0f);
	}
	SetSetting(mount, { type, (z - mount.from) / (mount.to - mount.from) });
	other.hasLine = false;
	vr.m_Grab.Vibrate(handIndex, 0.08f, 1.0f);
	vr.m_Grab.Vibrate(1 - handIndex, 0.08f, 1.0f);
}

bool VrSights::CreateResources(IDirect3DDevice9 *device)
{
	if (m_GlassShader)
		return true;
	if (m_Failed)
		return false;

	const D3DVERTEXELEMENT9 elements[] =
	{
		{ 0, offsetof(SightVertex, position), D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
		{ 0, offsetof(SightVertex, normal), D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_NORMAL, 0 },
		{ 0, offsetof(SightVertex, color), D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 0 },
		D3DDECL_END()
	};

	std::string error;
	ID3DBlob *vertexCode = CompileHandShader(VertexShaderSource, "vs_3_0", error);
	ID3DBlob *pixelCode = vertexCode ? CompileHandShader(PixelShaderSource, "ps_3_0", error) : nullptr;
	ID3DBlob *metalCode = pixelCode ? CompileHandShader(MetalShaderSource, "ps_3_0", error) : nullptr;
	ID3DBlob *glassCode = metalCode ? CompileHandShader(GlassShaderSource, "ps_3_0", error) : nullptr;
	ID3DBlob *glowCode = glassCode ? CompileHandShader(GlowShaderSource, "ps_3_0", error) : nullptr;
	ID3DBlob *puffCode = glowCode ? CompileHandShader(PuffShaderSource, "ps_3_0", error) : nullptr;
	ID3DBlob *flameCode = puffCode ? CompileHandShader(FlameShaderSource, "ps_3_0", error) : nullptr;
	ID3DBlob *ribbonCode = flameCode ? CompileHandShader(RibbonShaderSource, "ps_3_0", error) : nullptr;
	ID3DBlob *splatCode = ribbonCode ? CompileHandShader(SplatShaderSource, "ps_3_0", error) : nullptr;
	m_Failed = !ribbonCode
		|| FAILED(device->CreatePixelShader(static_cast<const DWORD *>(metalCode->GetBufferPointer()), &m_MetalShader))
		|| FAILED(device->CreatePixelShader(static_cast<const DWORD *>(flameCode->GetBufferPointer()), &m_FlameShader))
		|| FAILED(device->CreatePixelShader(static_cast<const DWORD *>(ribbonCode->GetBufferPointer()), &m_RibbonShader))
		|| FAILED(device->CreateVertexDeclaration(elements, &m_VertexDeclaration))
		|| FAILED(device->CreateVertexShader(static_cast<const DWORD *>(vertexCode->GetBufferPointer()), &m_VertexShader))
		|| FAILED(device->CreatePixelShader(static_cast<const DWORD *>(pixelCode->GetBufferPointer()), &m_PixelShader))
		|| FAILED(device->CreatePixelShader(static_cast<const DWORD *>(puffCode->GetBufferPointer()), &m_PuffShader))
		|| FAILED(device->CreatePixelShader(static_cast<const DWORD *>(glowCode->GetBufferPointer()), &m_GlowShader))
		|| FAILED(device->CreatePixelShader(static_cast<const DWORD *>(glassCode->GetBufferPointer()), &m_GlassShader));
	// Everything else works without this one
	if (ribbonCode && (!splatCode || FAILED(device->CreatePixelShader(static_cast<const DWORD *>(splatCode->GetBufferPointer()), &m_SplatShader))))
		Game::logMsg("[Sights] no blood on the face: %s", error.c_str());
	SafeRelease(vertexCode);
	SafeRelease(pixelCode);
	SafeRelease(glassCode);
	SafeRelease(metalCode);
	SafeRelease(glowCode);
	SafeRelease(puffCode);
	SafeRelease(flameCode);
	SafeRelease(ribbonCode);
	SafeRelease(splatCode);
	if (m_Failed)
	{
		SafeRelease(m_GlassShader);
		Game::logMsg("[Sights] disabled: %s", error.empty() ? "cannot create shaders" : error.c_str());
	}
	else
	{
		CreateMetal(device);
	}
	return !m_Failed;
}

bool VrSights::DrawMesh(IDirect3DDevice9 *device, Mesh &mesh, const HandMatrix &transform)
{
	if (!mesh.indices)
	{
		const UINT vertexBytes = static_cast<UINT>(mesh.data.vertices.size() * sizeof(SightVertex));
		const UINT indexBytes = static_cast<UINT>(mesh.data.indices.size() * sizeof(uint16_t));
		void *data = nullptr;
		SafeRelease(mesh.vertices);
		if (vertexBytes == 0
			|| FAILED(device->CreateVertexBuffer(vertexBytes, D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, &mesh.vertices, nullptr))
			|| FAILED(mesh.vertices->Lock(0, 0, &data, 0)))
			return false;
		memcpy(data, mesh.data.vertices.data(), vertexBytes);
		mesh.vertices->Unlock();
		if (FAILED(device->CreateIndexBuffer(indexBytes, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_MANAGED, &mesh.indices, nullptr)))
			return false;
		if (FAILED(mesh.indices->Lock(0, 0, &data, 0)))
		{
			SafeRelease(mesh.indices);
			return false;
		}
		memcpy(data, mesh.data.indices.data(), indexBytes);
		mesh.indices->Unlock();
	}

	float clip[4][4];
	MultiplyHandClipMatrix(m_ViewProjection, transform, clip);
	device->SetVertexShaderConstantF(0, &clip[0][0], 4);
	device->SetVertexShaderConstantF(5, &transform.m[0][0], 3);
	device->SetStreamSource(0, mesh.vertices, 0, sizeof(SightVertex));
	device->SetIndices(mesh.indices);
	return SUCCEEDED(device->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0,
		static_cast<UINT>(mesh.data.vertices.size()), 0, static_cast<UINT>(mesh.data.indices.size() / 3)));
}

void VrSights::DrawNumber(IDirect3DDevice9 *device, int number, int color, const HandMatrix &frame, float height)
{
	int digits[4];
	int count = 0;
	number = std::clamp(number, 0, 9999);
	do
	{
		digits[count++] = number % 10;
		number /= 10;
	} while (number > 0);

	const float step = DigitWidth + 0.20f;
	for (int i = 0; i < count; ++i)
	{
		Mesh &mesh = m_Digits[color * 10 + digits[i]];
		if (mesh.data.vertices.empty())
			BuildDigit(digits[i], NumberColors[color], mesh.data);
		DrawMesh(device, mesh, Moved(frame, ((count - 1) * 0.5f - i) * step * height, 0.0f, 0.0f, height));
	}
}

void VrSights::UseWorld(IDirect3DDevice9 *device, bool isWorld)
{
	memcpy(m_ViewProjection, isWorld ? m_WorldProjection : m_NearProjection, sizeof(m_ViewProjection));
	D3DVIEWPORT9 viewport = {};
	device->GetViewport(&viewport);
	viewport.MinZ = 0.0f;
	viewport.MaxZ = isWorld ? 1.0f : 0.1f;
	device->SetViewport(&viewport);
}

void VrSights::DrawProps(IDirect3DDevice9 *device, bool areBright, bool areInWorld)
{
	const auto draw = [&](const Prop &prop)
	{
		if (prop.type == PropType::Flame || prop.isInWorld != areInWorld || IsBright(prop.type) != areBright || (prop.wrist >= 0 && !m_HasWrist[prop.wrist]))
			return;
		Mesh &mesh = m_PropMeshes[static_cast<int>(prop.type)];
		if (mesh.data.vertices.empty())
			BuildProp(prop.type, mesh.data);
		DrawMesh(device, mesh, prop.wrist >= 0 ? HandMatrixMultiply(m_Wrists[prop.wrist], prop.frame) : prop.frame);
	};
	for (const Prop &prop : m_Props)
		draw(prop);
}

void VrSights::DrawWatch(IDirect3DDevice9 *device)
{
	const HandMatrix &wrist = m_Wrists[0];
	// The top of the numbers is at the little finger's side, so that they can be read with the
	// arm in front of the chest
	HandMatrix screen;
	for (int row = 0; row < 3; ++row)
	{
		screen.m[row][0] = -wrist.m[row][2];
		screen.m[row][1] = -wrist.m[row][0];
		screen.m[row][2] = wrist.m[row][1];
		screen.m[row][3] = Dot(wrist.m[row], WatchScreen) + wrist.m[row][3];
	}
	const float step = DigitWidth + 0.20f; // of the digits
	DrawVitals(device, 168, 193, m_Own, screen);

	// Everything is centered together with its symbol
	const int health = m_Own.health + m_Own.temporary;
	const int color = m_Own.isDown ? 2 : GetHealthColor(health);
	const bool hasBullets = m_Bullets >= 0, hasTeam = !m_Teammates.empty();
	const auto row = [&](char symbol, int symbolColor, float symbolSize, int number, int numberColor, float height, float y)
	{
		const int digits = number > 999 ? 4 : number > 99 ? 3 : number > 9 ? 2 : 1;
		const float gap = height * 0.24f;
		const float numberWidth = (digits * step - 0.20f) * height;
		const float left = -(symbolSize + gap + numberWidth) * 0.5f;
		DrawSymbol(device, symbol, symbolColor, Moved(screen, left + symbolSize * 0.5f, y, 0.0f), symbolSize);
		DrawNumber(device, number, numberColor, Moved(screen, left + symbolSize + gap + numberWidth * 0.5f, y, 0.0f), height);
	};
	const float top = hasTeam ? 0.0055f : hasBullets ? 0.0035f : 0.0f;
	row('+', color, 0.0058f, health, color == 0 ? 3 : color, 0.0090f, top);
	if (hasBullets)
		row('|', 3, 0.0072f, m_Bullets, 3, 0.0052f, top - 0.0088f);

	const int count = std::min(static_cast<int>(m_Teammates.size()), 3);
	for (int i = 0; i < count; ++i)
	{
		const Vitals &mate = m_Teammates[i];
		const HandMatrix place = Moved(screen, (i - (count - 1) * 0.5f) * 0.0078f, -0.0106f, 0.0f);
		DrawVitals(device, 27, 35, mate, place);
		const bool isDead = mate.health <= 0;
		DrawSymbol(device, mate.initial, isDead ? 5 : mate.isDown ? 2 : 3, place, 0.0029f);
	}
}

void VrSights::DrawSymbol(IDirect3DDevice9 *device, char symbol, int color, const HandMatrix &frame, float height)
{
	Mesh &mesh = m_Symbols[color * 256 + static_cast<unsigned char>(symbol)];
	if (mesh.data.vertices.empty())
		BuildSymbol(symbol, NumberColors[color], mesh.data);
	if (!mesh.data.vertices.empty())
		DrawMesh(device, mesh, Moved(frame, 0.0f, 0.0f, 0.0f, height));
}

void VrSights::DrawRing(IDirect3DDevice9 *device, int inner, int outer, int from, int to, int color, const HandMatrix &frame)
{
	if (to <= from)
		return;
	Mesh &mesh = m_Rings[((inner * 128 + from) * 128 + to) * 16 + color];
	if (mesh.data.vertices.empty())
		BuildRing(inner * 0.0001f, outer * 0.0001f, from * 0.01f, to * 0.01f, NumberColors[color], mesh.data);
	DrawMesh(device, mesh, frame);
}

void VrSights::DrawVitals(IDirect3DDevice9 *device, int inner, int outer, const Vitals &vitals, const HandMatrix &frame)
{
	const int health = std::clamp(vitals.health, 0, 100);
	const int all = std::clamp(vitals.health + vitals.temporary, 0, 100);
	const int color = vitals.isDown ? 2 : GetHealthColor(all);
	DrawRing(device, inner, outer, all, 100, 5, frame);
	DrawRing(device, inner, outer, health, all, color + 6, frame);
	DrawRing(device, inner, outer, 0, health, color, frame);
}

void VrSights::DrawLabels(IDirect3DDevice9 *device, const float eye[3])
{
	for (const Label &label : m_Labels)
	{
		if (label.number < 0)
			continue;
		// Turned to the eye, upright
		float axes[3][3] = {};
		float *right = axes[0], *up = axes[1], *forward = axes[2];
		const float distance = std::max(Distance(eye, label.place), 1e-3f);
		for (int i = 0; i < 3; ++i)
			forward[i] = (eye[i] - label.place[i]) / distance;
		const float flat = std::sqrt(forward[0] * forward[0] + forward[1] * forward[1]);
		if (flat < 0.02f)
			continue;
		right[0] = -forward[1] / flat;
		right[1] = forward[0] / flat;
		up[0] = forward[1] * right[2] - forward[2] * right[1];
		up[1] = forward[2] * right[0] - forward[0] * right[2];
		up[2] = forward[0] * right[1] - forward[1] * right[0];
		HandMatrix frame;
		for (int row = 0; row < 3; ++row)
		{
			for (int column = 0; column < 3; ++column)
				frame.m[row][column] = axes[column][row] * m_UnitsPerMeter;
			frame.m[row][3] = label.place[row];
		}
		DrawNumber(device, label.number, 3, frame, 0.017f);
	}
}

// Flames lick around a barrel that is far too hot
void VrSights::AddFlames()
{
	m_Flames.clear();
	constexpr float flameHeat = 0.80f;
	const float clock = std::fmod(std::chrono::duration<float>(Clock::now().time_since_epoch()).count(), 1000.0f);
	for (const Glow &glow : m_Glows)
	{
		const HandState &hand = m_Hands[glow.hand];
		if (glow.heat < flameHeat || !HasMuzzle(hand))
			continue;
		const float strength = std::min((glow.heat - flameHeat) / 0.25f, 1.0f);
		constexpr int numFlames = 5;
		for (int n = 0; n < numFlames; ++n)
		{
			const float flicker = 0.70f + 0.30f * std::sin(clock * (7.0f + n * 2.3f) + n * 2.1f);
			const float along = glow.barrel->start + 0.3f + glow.length * 0.13f * n;
			const float tall = (0.024f + 0.050f * strength) * (1.0f - 0.12f * n) * flicker * m_UnitsPerMeter;
			HandMatrix flame = {};
			for (int row = 0; row < 3; ++row)
				flame.m[row][3] = hand.muzzle[row] - hand.forward[row] * along;
			flame.m[2][1] = tall;
			m_Flames.push_back({ PropType::Flame, -1, flame, false });
		}
	}
}

// Upright squares that turn to the eye, the shader does the rest
void VrSights::DrawFlames(IDirect3DDevice9 *device, const float eye[3])
{
	const float identity[3][4] = { { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f } };
	device->SetVertexShaderConstantF(0, &m_ViewProjection[0][0], 4);
	device->SetVertexShaderConstantF(5, &identity[0][0], 3);
	const float clock = std::fmod(std::chrono::duration<float>(Clock::now().time_since_epoch()).count(), 500.0f);
	const auto draw = [&](const Prop &prop, float seed, float wildness)
	{
		const float height = std::sqrt(prop.frame.m[0][1] * prop.frame.m[0][1] + prop.frame.m[1][1] * prop.frame.m[1][1] + prop.frame.m[2][1] * prop.frame.m[2][1]);
		float side[2] = { prop.frame.m[1][3] - eye[1], eye[0] - prop.frame.m[0][3] };
		const float length = std::max(std::hypot(side[0], side[1]), 1e-3f);
		const float half = height * 0.29f / length;
		const float state[4] = { clock, wildness, 1.0f, 0.0f };
		SightVertex vertices[4] = {};
		for (int i = 0; i < 4; ++i)
		{
			const float x = i & 1 ? 1.0f : -1.0f, y = i & 2 ? 1.05f : -0.03f;
			vertices[i].position[0] = prop.frame.m[0][3] + side[0] * half * x;
			vertices[i].position[1] = prop.frame.m[1][3] + side[1] * half * x;
			vertices[i].position[2] = prop.frame.m[2][3] + height * y;
			vertices[i].normal[0] = x;
			vertices[i].normal[1] = y;
			vertices[i].normal[2] = seed;
		}
		device->SetPixelShaderConstantF(0, state, 1);
		device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vertices, sizeof(SightVertex));
	};
	for (const Prop &prop : m_Props)
	{
		if (prop.type == PropType::Flame && !prop.isInWorld)
			draw(prop, 3.0f, 0.0f);
	}
	if (std::any_of(m_Props.begin(), m_Props.end(), [](const Prop &prop) { return prop.type == PropType::Flame && prop.isInWorld; }))
	{
		UseWorld(device, true);
		device->SetVertexShaderConstantF(0, &m_ViewProjection[0][0], 4);
		for (const Prop &prop : m_Props)
		{
			if (prop.type == PropType::Flame && prop.isInWorld)
				draw(prop, 3.0f, 0.0f);
		}
		UseWorld(device, false);
		device->SetVertexShaderConstantF(0, &m_ViewProjection[0][0], 4);
	}
	for (size_t i = 0; i < m_Flames.size(); ++i)
		draw(m_Flames[i], 5.0f + i * 1.7f, 1.0f);
}

// Close enough to be on a visor, and not on what is behind it
void VrSights::DrawSplats(IDirect3DDevice9 *device)
{
	if (m_Splats.empty() || !m_SplatShader)
		return;
	constexpr float distance = 0.26f; // meters
	const float identity[3][4] = { { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f } };
	device->SetVertexShaderConstantF(0, &m_ViewProjection[0][0], 4);
	device->SetVertexShaderConstantF(5, &identity[0][0], 3);
	device->SetPixelShader(m_SplatShader);
	DWORD depth = D3DZB_TRUE;
	device->GetRenderState(D3DRS_ZENABLE, &depth);
	device->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
	for (const Splat &splat : m_Splats)
	{
		const float state[4] = { splat.alpha, splat.dryness, splat.bile, 0.0f };
		SightVertex vertices[4] = {};
		for (int i = 0; i < 4; ++i)
		{
			const float x = i & 1 ? 1.0f : -1.0f, y = i & 2 ? 1.0f : -1.0f;
			for (int row = 0; row < 3; ++row)
				vertices[i].position[row] = m_Head.m[row][3] + distance * (m_Head.m[row][0] * (splat.x + x * splat.size) + m_Head.m[row][1] * (splat.y + y * splat.size) - m_Head.m[row][2]);
			vertices[i].normal[0] = x;
			vertices[i].normal[1] = y;
			vertices[i].normal[2] = splat.seed;
		}
		device->SetPixelShaderConstantF(0, state, 1);
		device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vertices, sizeof(SightVertex));
	}
	device->SetRenderState(D3DRS_ZENABLE, depth);
}

// Smoke that still hangs together
void VrSights::DrawRibbons(IDirect3DDevice9 *device, const float eye[3])
{
	const float identity[3][4] = { { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f } };
	device->SetVertexShaderConstantF(0, &m_ViewProjection[0][0], 4);
	device->SetVertexShaderConstantF(5, &identity[0][0], 3);
	const float tint[4] = { 0.44f, 0.46f, 0.50f, 0.40f };
	device->SetPixelShaderConstantF(0, tint, 1);
	std::vector<SightVertex> vertices;
	for (const std::vector<RibbonPoint> &points : m_Ribbons)
	{
		const int count = static_cast<int>(points.size());
		if (count < 2)
			continue;
		vertices.clear();
		for (int i = 0; i < count; ++i)
		{
			const RibbonPoint &point = points[i];
			const RibbonPoint &a = points[std::max(i - 1, 0)], &b = points[std::min(i + 1, count - 1)];
			const float along[3] = { b.position[0] - a.position[0], b.position[1] - a.position[1], b.position[2] - a.position[2] };
			const float toEye[3] = { eye[0] - point.position[0], eye[1] - point.position[1], eye[2] - point.position[2] };
			float side[3] = { along[1] * toEye[2] - along[2] * toEye[1], along[2] * toEye[0] - along[0] * toEye[2], along[0] * toEye[1] - along[1] * toEye[0] };
			const float length = std::max(std::sqrt(Dot(side, side)), 1e-5f);
			// Right in front of the eye it would be a wall
			const float closeness = std::clamp((std::sqrt(Dot(toEye, toEye)) - 2.5f) / 5.0f, 0.0f, 1.0f);
			for (const float x : { -1.0f, 1.0f })
			{
				SightVertex vertex = {};
				for (int row = 0; row < 3; ++row)
					vertex.position[row] = point.position[row] + side[row] / length * point.width * x;
				vertex.normal[0] = x;
				vertex.normal[1] = point.along;
				vertex.normal[2] = point.spread;
				vertex.color[3] = static_cast<uint8_t>(std::clamp(point.alpha * closeness * 2.5f, 0.0f, 1.0f) * 255.0f + 0.5f);
				vertices.push_back(vertex);
			}
		}
		device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, static_cast<UINT>(vertices.size() - 2), vertices.data(), sizeof(SightVertex));
	}
}

void VrSights::DrawGlows(IDirect3DDevice9 *device, const float eye[3])
{
	for (const Glow &glow : m_Glows)
	{
		const HandState &hand = m_Hands[glow.hand];
		if (!HasMuzzle(hand))
			continue;
		Mesh &mesh = m_GlowMeshes[glow.barrel];
		if (mesh.data.vertices.empty())
			BuildGlow(*glow.barrel, mesh.data);
		const float place[4] = { eye[0], eye[1], eye[2], 1.0f / glow.length };
		device->SetPixelShaderConstantF(1, place, 1);
		// A bit to the eye: the shape isn't exact, and the light must not get stuck in the metal
		float toEye[3] = { eye[0] - hand.muzzle[0], eye[1] - hand.muzzle[1], eye[2] - hand.muzzle[2] };
		const float distance = std::max(std::sqrt(Dot(toEye, toEye)), 1e-3f);
		const float lift = std::min(0.30f, distance * 0.1f) / distance;

		// Metal gets dark red first, then orange and nearly yellow
		constexpr float stages[][4] = { { 0.10f, 0.0f, 0.0f, 0.0f }, { 0.35f, 0.42f, 0.02f, 0.0f }, { 0.65f, 0.95f, 0.16f, 0.02f }, { 1.0f, 1.25f, 0.48f, 0.10f }, { 1.2f, 1.4f, 0.75f, 0.28f } };
		float color[3] = {};
		for (int i = 0; i < 4; ++i)
		{
			const float part = std::clamp((glow.heat - stages[i][0]) / (stages[i + 1][0] - stages[i][0]), 0.0f, 1.0f);
			for (int c = 0; c < 3 && glow.heat >= stages[i][0]; ++c)
				color[c] = stages[i][c + 1] + (stages[i + 1][c + 1] - stages[i][c + 1]) * part;
		}

		// Two directions across the barrel
		const float *forward = hand.forward;
		float side[3] = { forward[1], -forward[0], 0.0f };
		if (std::fabs(forward[2]) > 0.9f)
		{
			side[0] = 0.0f;
			side[1] = forward[2];
			side[2] = -forward[1];
		}
		const float length = std::sqrt(Dot(side, side));
		for (float &value : side)
			value /= length;
		const float up[3] = { side[1] * forward[2] - side[2] * forward[1], side[2] * forward[0] - side[0] * forward[2], side[0] * forward[1] - side[1] * forward[0] };

		// The metal itself, and the air around it
		const struct { float size, light, fade; } shells[] = { { 1.02f, 1.0f, 0.6f }, { 1.5f, 0.30f, 2.2f }, { 2.6f, 0.13f, 3.0f } };
		for (const auto &shell : shells)
		{
			HandMatrix frame;
			for (int row = 0; row < 3; ++row)
			{
				frame.m[row][0] = side[row] * shell.size;
				frame.m[row][1] = up[row] * shell.size;
				frame.m[row][2] = forward[row];
				frame.m[row][3] = hand.muzzle[row] - forward[row] * glow.barrel->start + toEye[row] * lift;
			}
			const float light[4] = { color[0] * shell.light, color[1] * shell.light, color[2] * shell.light, shell.fade };
			device->SetPixelShaderConstantF(0, light, 1);
			DrawMesh(device, mesh, frame);
		}
	}
}

// Squares that are turned to the eye
void VrSights::DrawPuffs(IDirect3DDevice9 *device, const float eye[3], bool areFar)
{
	const float identity[3][4] = { { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f } };
	device->SetVertexShaderConstantF(0, &m_ViewProjection[0][0], 4);
	device->SetVertexShaderConstantF(5, &identity[0][0], 3);
	for (const Puff &puff : m_Puffs)
	{
		float forward[3] = { puff.position[0] - eye[0], puff.position[1] - eye[1], puff.position[2] - eye[2] };
		const float distance = std::sqrt(Dot(forward, forward));
		// Smoke close by goes with the hands, the rest can be behind a wall
		if (distance < 1.2f || (distance > 40.0f) != areFar)
			continue;
		float side[3] = { forward[1], -forward[0], 0.0f };
		const float flat = std::sqrt(Dot(side, side));
		if (flat < 0.01f)
			continue;
		for (int i = 0; i < 3; ++i)
		{
			forward[i] /= distance;
			side[i] /= flat;
		}
		const float up[3] = { side[1] * forward[2] - side[2] * forward[1], side[2] * forward[0] - side[0] * forward[2], side[0] * forward[1] - side[1] * forward[0] };
		// Smoke that is right in front of the eye would be a wall
		const float closeness = std::clamp((distance - 2.0f) / 8.0f, 0.0f, 1.0f);
		const float tint[4] = { puff.color[0], puff.color[1], puff.color[2], puff.alpha * closeness };
		if (puff.alpha > 0.0f && tint[3] < 0.002f)
			continue;
		SightVertex vertices[4] = {};
		for (int i = 0; i < 4; ++i)
		{
			const float x = i & 1 ? 1.0f : -1.0f, y = i & 2 ? 1.0f : -1.0f;
			for (int row = 0; row < 3; ++row)
				vertices[i].position[row] = puff.position[row] + (side[row] * x + up[row] * y) * puff.radius;
			vertices[i].normal[0] = x;
			vertices[i].normal[1] = y;
			vertices[i].normal[2] = puff.seed;
		}
		device->SetPixelShaderConstantF(0, tint, 1);
		device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vertices, sizeof(SightVertex));
	}
}

// A soft gleam on the glass, so that it's noticed on a table in the dark
void VrSights::AddLight(const Lying &sight, const float eye[3])
{
	const float distance = Distance(sight.position, eye);
	const float strength = std::clamp((distance - 28.0f) / 40.0f, 0.0f, 1.0f) * std::clamp((LightRange - distance) / 120.0f, 0.0f, 1.0f);
	if (strength <= 0.0f || sight.isFalling)
		return;
	static const float colors[][3] = { { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.30f, 0.22f }, { 0.30f, 0.60f, 1.0f }, { 1.0f, 0.74f, 0.36f }, { 0.55f, 0.95f, 0.35f } };
	const float clock = std::fmod(std::chrono::duration<float>(Clock::now().time_since_epoch()).count(), 1000.0f);
	const float pulse = 0.62f + 0.38f * std::sin(clock * 2.4f + sight.position[0]);
	const float *tint = colors[static_cast<int>(sight.type)];
	const float color[3] = { tint[0] * 0.42f * strength * pulse, tint[1] * 0.42f * strength * pulse, tint[2] * 0.42f * strength * pulse };
	const float middle[3] = { sight.position[0], sight.position[1], sight.position[2] + GetSightInfo(sight.type).window[1] * LyingScale };
	AddPuff(middle, 0.10f * m_UnitsPerMeter, color, 0.0f, 0.0f);
	const float core[3] = { color[0] * 1.3f + 0.10f * strength * pulse, color[1] * 1.3f + 0.10f * strength * pulse, color[2] * 1.3f + 0.10f * strength * pulse };
	AddPuff(middle, 0.022f * m_UnitsPerMeter, core, 0.0f, 0.0f);
}

void VrSights::DrawGlass(IDirect3DDevice9 *device, const Glass &glass, const float eye[3])
{
	const SightInfo &info = GetSightInfo(glass.type);
	const HandMatrix frame = Moved(glass.frame, info.window[0], info.window[1], info.window[2]);

	// The dot is where the line from the eye in the direction of the bullets goes through the glass
	float axes[3][3];
	for (int axis = 0; axis < 3; ++axis)
	{
		for (int row = 0; row < 3; ++row)
			axes[axis][row] = frame.m[row][axis] / glass.scale;
	}
	const float toGlass[3] = { frame.m[0][3] - eye[0], frame.m[1][3] - eye[1], frame.m[2][3] - eye[2] };
	const float distance = Dot(toGlass, axes[2]);
	const float slope = Dot(glass.direction, axes[2]);
	float position[4] = { 0.0f, 0.0f, 1.0f, 0.0f };
	if (distance > 0.5f && slope > 0.5f)
	{
		const float length = distance / slope;
		position[0] = (Dot(glass.direction, axes[0]) * length - Dot(toGlass, axes[0])) / glass.scale;
		position[1] = (Dot(glass.direction, axes[1]) * length - Dot(toGlass, axes[1])) / glass.scale;
		position[2] = length / glass.scale;
		position[3] = 1.0f;
	}
	const uint8_t *color = DotColors[m_Color];
	const float dotColor[4] = { color[0] / 255.0f, color[1] / 255.0f, color[2] / 255.0f, 1.0f };
	const float shape[4] = { info.halfWidth, info.halfHeight, info.corner, info.hasRing ? 1.0f : 0.0f };

	// The vertex shader turns the normal, so it gets an identity matrix and the vertices are
	// transformed here
	SightVertex vertices[4] = {};
	for (int i = 0; i < 4; ++i)
	{
		const float x = (i & 1 ? 1.03f : -1.03f) * info.halfWidth;
		const float y = (i & 2 ? 1.03f : -1.03f) * info.halfHeight;
		for (int row = 0; row < 3; ++row)
			vertices[i].position[row] = frame.m[row][3] + frame.m[row][0] * x + frame.m[row][1] * y;
		vertices[i].normal[0] = x;
		vertices[i].normal[1] = y;
	}
	const float identity[3][4] = { { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f } };
	device->SetVertexShaderConstantF(0, &m_ViewProjection[0][0], 4);
	device->SetVertexShaderConstantF(5, &identity[0][0], 3);
	device->SetPixelShaderConstantF(0, position, 1);
	device->SetPixelShaderConstantF(1, dotColor, 1);
	device->SetPixelShaderConstantF(2, shape, 1);
	device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, vertices, sizeof(SightVertex));
}

void VrSights::Draw(IDirect3DDevice9 *device, const float viewProjection[4][4], const float worldProjection[4][4], const float eye[3])
{
	const bool hasWatch = m_IsWatchWorn && m_HasWrist[0];
	const bool hasLabels = m_Labels[0].number >= 0 || m_Labels[1].number >= 0;
	if (m_Lying.empty() && !hasWatch && !IsHolding(0) && !IsHolding(1) && !hasLabels && m_Props.empty() && m_Glows.empty() && m_Puffs.empty() && m_Ribbons.empty() && m_Splats.empty() && !HasWeapon(m_Hands[0]) && !HasWeapon(m_Hands[1]))
		return;
	if (!CreateResources(device))
		return;
	memcpy(m_NearProjection, viewProjection, sizeof(m_NearProjection));
	memcpy(m_WorldProjection, worldProjection, sizeof(m_WorldProjection));
	memcpy(m_ViewProjection, viewProjection, sizeof(m_ViewProjection));

	const float light[4] = { 0.3f, 0.2f, 0.93f, 0.35f };
	const float fine[4] = { eye[0], eye[1], eye[2], 3.1f };
	const float coarse[4] = { eye[0], eye[1], eye[2], 90.0f }; // props are in meters
	const float metalLight[4] = { 0.3f, 0.2f, 0.93f, 0.50f };
	constexpr float metalPixels = 78.0f; // per game unit, a rifle has a little less
	const float metalScale[4] = { m_Metal ? metalPixels / m_MetalSize[0] : 1.0f, m_Metal ? metalPixels / m_MetalSize[1] : 1.0f, m_Metal ? 1.0f : 0.0f, 0.0f };
	device->SetVertexDeclaration(m_VertexDeclaration);
	device->SetVertexShader(m_VertexShader);
	device->SetPixelShader(m_MetalShader);
	device->SetTexture(0, m_Metal);
	device->SetPixelShaderConstantF(0, metalLight, 1);
	device->SetPixelShaderConstantF(1, fine, 1);
	device->SetPixelShaderConstantF(2, metalScale, 1);

	std::vector<Glass> glasses;
	const auto drawSight = [&](SightType type, const HandMatrix &frame, float scale, const float *direction, bool isInWorld = false)
	{
		DrawMesh(device, m_SightMeshes[static_cast<int>(type)], frame);
		if (GetSightInfo(type).zoom > 1.0f)
			return;
		glasses.emplace_back();
		Glass &glass = glasses.back();
		glass.isInWorld = isInWorld;
		glass.type = type;
		glass.frame = frame;
		glass.scale = scale;
		for (int row = 0; row < 3; ++row)
			glass.direction[row] = direction ? direction[row] : frame.m[row][2] / scale;
	};

	for (int i = 0; i < NumHands; ++i)
	{
		const HandState &hand = m_Hands[i];
		if (HasWeapon(hand))
		{
			const Setting setting = GetSetting(*hand.mount);
			if (setting.type != SightType::None)
			{
				const HandMatrix frame = GetSightFrame(hand, setting);
				if (hand.mount->riser > 0.0f)
				{
					Mesh &riser = m_Risers[static_cast<int>(hand.mount->riser * 100.0f + 0.5f)];
					if (riser.data.vertices.empty())
						BuildSightRiser(hand.mount->riser, riser.data);
					DrawMesh(device, riser, Moved(frame, 0.0f, -hand.mount->riser, 0.0f));
				}
				drawSight(setting.type, frame, 1.0f, hand.direction);
			}
		}
		if (hand.held != SightType::None)
		{
			// Like a weapon in this hand: x left, y up, z forward
			HandMatrix frame;
			const float left[3] = { -1.0f, 0.0f, 0.0f };
			const float up[3] = { 0.0f, 0.70711f, -0.70711f };
			const float *axes[3] = { left, up, BarrelDirection };
			float palm[3];
			GetPalm(i, palm);
			for (int axis = 0; axis < 3; ++axis)
			{
				float direction[3];
				Direction(hand.transform, axes[axis], direction);
				for (int row = 0; row < 3; ++row)
					frame.m[row][axis] = direction[row];
			}
			for (int row = 0; row < 3; ++row)
				frame.m[row][3] = palm[row];
			drawSight(hand.held, Moved(frame, 0.0f, 0.2f, 1.6f), 1.0f, nullptr);
		}
	}

	const size_t numPuffs = m_Puffs.size();
	if (!m_Lying.empty())
	{
		UseWorld(device, true);
		for (size_t i = 0; i < m_Lying.size(); ++i)
		{
			const Lying &sight = m_Lying[i];
			if (Distance(sight.position, eye) > SearchRange * 1.5f)
				continue;
			const bool isHovered = m_Hands[0].hovered == static_cast<int>(i) || m_Hands[1].hovered == static_cast<int>(i);
			const float scale = LyingScale * (isHovered ? 1.12f : 1.0f);
			const float c = std::cos(sight.yaw) * scale, s = std::sin(sight.yaw) * scale;
			const HandMatrix frame = { { { -s, 0.0f, c, sight.position[0] }, { c, 0.0f, s, sight.position[1] }, { 0.0f, scale, 0.0f, sight.position[2] + LyingHeight * scale } } };
			drawSight(sight.type, frame, scale, nullptr, true);
			AddLight(sight, eye);
		}
		UseWorld(device, false);
	}

	device->SetTexture(0, nullptr);
	device->SetPixelShader(m_PixelShader);
	device->SetPixelShaderConstantF(0, light, 1);
	device->SetPixelShaderConstantF(1, coarse, 1);
	if (hasWatch)
		DrawMesh(device, m_WatchMesh, m_Wrists[0]);
	AddFlames();
	DrawProps(device, false, false);
	UseWorld(device, true);
	DrawProps(device, false, true);
	UseWorld(device, false);
	// Numbers shine by themselves
	const float bright[4] = { 0.3f, 0.2f, 0.93f, 1.0f };
	device->SetPixelShaderConstantF(0, bright, 1);
	DrawProps(device, true, false);
	UseWorld(device, true);
	DrawProps(device, true, true);
	UseWorld(device, false);
	if (hasWatch)
		DrawWatch(device);
	if (hasLabels)
		DrawLabels(device, eye);

	device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
	device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
	device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
	if (!m_Glows.empty())
	{
		DWORD culling = D3DCULL_NONE;
		device->GetRenderState(D3DRS_CULLMODE, &culling);
		device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
		device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
		device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
		device->SetRenderState(D3DRS_COLORWRITEENABLE, 0x7);
		device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
		device->SetPixelShader(m_GlowShader);
		DrawGlows(device, eye);
		device->SetRenderState(D3DRS_CULLMODE, culling);
	}
	device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
	device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
	device->SetRenderState(D3DRS_COLORWRITEENABLE, 0x7);
	device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
	device->SetPixelShader(m_GlassShader);
	for (const Glass &glass : glasses)
	{
		UseWorld(device, glass.isInWorld);
		DrawGlass(device, glass, eye);
	}
	UseWorld(device, false);
	{
		// All of these come multiplied with their alpha
		device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
		DWORD culling = D3DCULL_NONE;
		device->GetRenderState(D3DRS_CULLMODE, &culling);
		device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
		device->SetPixelShader(m_PuffShader);
		UseWorld(device, true);
		DrawPuffs(device, eye, true);
		UseWorld(device, false);
		DrawPuffs(device, eye, false);
		device->SetPixelShader(m_RibbonShader);
		DrawRibbons(device, eye);
		device->SetPixelShader(m_FlameShader);
		DrawFlames(device, eye);
		DrawSplats(device);
		device->SetRenderState(D3DRS_CULLMODE, culling);
	}
	m_Puffs.resize(numPuffs);
}
