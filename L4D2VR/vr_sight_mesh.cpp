#include "vr_sight_mesh.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <string>

namespace
{
	constexpr float Pi = 3.14159265f;

	struct Color
	{
		uint8_t red, green, blue, shine;
	};
	constexpr Color Metal = { 44, 45, 48, 120 };
	constexpr Color LightMetal = { 62, 63, 66, 150 };
	constexpr Color Bracket = { 74, 76, 80, 121 };
	constexpr Color Steel = { 118, 117, 113, 220 };
	constexpr Color Rubber = { 25, 25, 26, 25 };
	constexpr Color Black = { 10, 10, 11, 20 };
	constexpr Color Coating = { 40, 26, 58, 255 };
	constexpr Color Marking = { 190, 188, 178, 40 };

	struct Point
	{
		float x, y;
	};

	class Builder
	{
	public:
		explicit Builder(SightMesh &mesh) : m_Mesh(mesh) {}

		int Add(const float position[3], const float normal[3], Color color)
		{
			SightVertex vertex;
			const float length = std::max(std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]), 1e-6f);
			for (int i = 0; i < 3; ++i)
			{
				vertex.position[i] = position[i];
				vertex.normal[i] = normal[i] / length;
			}
			vertex.color[0] = color.blue;
			vertex.color[1] = color.green;
			vertex.color[2] = color.red;
			vertex.color[3] = color.shine;
			m_Mesh.vertices.push_back(vertex);
			return static_cast<int>(m_Mesh.vertices.size()) - 1;
		}

		void Triangle(int a, int b, int c)
		{
			for (int index : { a, b, c })
				m_Mesh.indices.push_back(static_cast<uint16_t>(index));
		}

		void Quad(int a, int b, int c, int d)
		{
			Triangle(a, b, c);
			Triangle(a, c, d);
		}

		// Between two outlines of the same length. The normals follow the outline.
		void Wall(const std::vector<Point> &from, float fromZ, const std::vector<Point> &to, float toZ, float slope, bool isInside, bool isSmooth, Color color)
		{
			const int count = static_cast<int>(from.size());
			const float side = isInside ? -1.0f : 1.0f;
			for (int i = 0; i < count; ++i)
			{
				const int next = (i + 1) % count;
				Point normals[2];
				for (int end = 0; end < 2; ++end)
				{
					const int at = end == 0 ? i : next;
					const Point &a = isSmooth ? from[(at + count - 1) % count] : from[i];
					const Point &b = isSmooth ? from[(at + 1) % count] : from[next];
					const float length = std::max(std::hypot(b.x - a.x, b.y - a.y), 1e-6f);
					normals[end] = { (b.y - a.y) / length * side, -(b.x - a.x) / length * side };
				}
				const float positions[4][3] = {
					{ from[i].x, from[i].y, fromZ }, { from[next].x, from[next].y, fromZ },
					{ to[next].x, to[next].y, toZ }, { to[i].x, to[i].y, toZ } };
				int corners[4];
				for (int k = 0; k < 4; ++k)
				{
					const Point &flat = normals[k == 1 || k == 2 ? 1 : 0];
					const float normal[3] = { flat.x, flat.y, slope };
					corners[k] = Add(positions[k], normal, color);
				}
				Quad(corners[0], corners[1], corners[2], corners[3]);
			}
		}

		void Ring(const std::vector<Point> &outer, const std::vector<Point> &inner, float z, float direction, Color color)
		{
			const float normal[3] = { 0.0f, 0.0f, direction };
			const int count = static_cast<int>(outer.size());
			const int first = static_cast<int>(m_Mesh.vertices.size());
			for (int i = 0; i < count; ++i)
			{
				const float a[3] = { outer[i].x, outer[i].y, z };
				const float b[3] = { inner[i].x, inner[i].y, z };
				Add(a, normal, color);
				Add(b, normal, color);
			}
			for (int i = 0; i < count; ++i)
			{
				const int next = (i + 1) % count;
				Quad(first + i * 2, first + next * 2, first + next * 2 + 1, first + i * 2 + 1);
			}
		}

		// Convex, or at least visible from its first point
		void Cap(const std::vector<Point> &outline, float z, float direction, Color color)
		{
			const float normal[3] = { 0.0f, 0.0f, direction };
			const int first = static_cast<int>(m_Mesh.vertices.size());
			for (const Point &point : outline)
			{
				const float position[3] = { point.x, point.y, z };
				Add(position, normal, color);
			}
			for (int i = 1; i + 1 < static_cast<int>(outline.size()); ++i)
				Triangle(first, first + i, first + i + 1);
		}

		int GetCount() const { return static_cast<int>(m_Mesh.vertices.size()); }

		// Everything was built along z. Axis 0 turns z into x, 1 into y.
		void Place(int first, int axis, float x, float y, float z)
		{
			for (int i = first; i < GetCount(); ++i)
			{
				SightVertex &vertex = m_Mesh.vertices[i];
				for (float *v : { vertex.position, vertex.normal })
				{
					const float old[3] = { v[0], v[1], v[2] };
					if (axis == 0)
					{
						v[0] = old[2];
						v[1] = old[1];
						v[2] = -old[0];
					}
					else if (axis == 1)
					{
						v[0] = old[0];
						v[1] = old[2];
						v[2] = -old[1];
					}
				}
				vertex.position[0] += x;
				vertex.position[1] += y;
				vertex.position[2] += z;
			}
		}

	private:
		SightMesh &m_Mesh;
	};

	std::vector<Point> RoundedRect(float cx, float cy, float halfWidth, float halfHeight, float corner, int steps = 6)
	{
		std::vector<Point> outline;
		corner = std::min(corner, std::min(halfWidth, halfHeight));
		for (int quarter = 0; quarter < 4; ++quarter)
		{
			const float sx = quarter == 0 || quarter == 3 ? 1.0f : -1.0f;
			const float sy = quarter < 2 ? 1.0f : -1.0f;
			for (int i = 0; i <= steps; ++i)
			{
				const float angle = (quarter + static_cast<float>(i) / steps) * Pi * 0.5f;
				outline.push_back({ cx + sx * (halfWidth - corner) + std::cos(angle) * corner, cy + sy * (halfHeight - corner) + std::sin(angle) * corner });
			}
		}
		return outline;
	}

	std::vector<Point> Circle(float cx, float cy, float radius, int count)
	{
		std::vector<Point> outline;
		for (int i = 0; i < count; ++i)
		{
			const float angle = i * 2.0f * Pi / count;
			outline.push_back({ cx + std::cos(angle) * radius, cy + std::sin(angle) * radius });
		}
		return outline;
	}

	struct Station
	{
		float z, radius;
	};

	// Turned on a lathe
	void Lathe(Builder &builder, float cx, float cy, const std::vector<Station> &stations, bool isInside, Color color, int count = 40)
	{
		for (size_t i = 0; i + 1 < stations.size(); ++i)
		{
			const Station &a = stations[i];
			const Station &b = stations[i + 1];
			const float side = isInside ? -1.0f : 1.0f;
			if (std::fabs(b.z - a.z) < 1e-4f)
			{
				const bool isShrinking = b.radius < a.radius;
				builder.Ring(Circle(cx, cy, a.radius, count), Circle(cx, cy, b.radius, count), a.z, (isShrinking ? 1.0f : -1.0f) * side, color);
				continue;
			}
			const float slope = -(b.radius - a.radius) / (b.z - a.z) * side;
			builder.Wall(Circle(cx, cy, a.radius, count), a.z, Circle(cx, cy, b.radius, count), b.z, slope, isInside, true, color);
		}
	}

	void Disc(Builder &builder, float cx, float cy, float z, float radius, float direction, Color color)
	{
		builder.Cap(Circle(cx, cy, radius, 40), z, direction, color);
	}

	// A block with rounded edges along z and beveled ends
	void Block(Builder &builder, float cx, float cy, float halfWidth, float halfHeight, float z0, float z1, float corner, float bevel, Color color)
	{
		const std::vector<Point> outer = RoundedRect(cx, cy, halfWidth, halfHeight, corner, 3);
		const std::vector<Point> inner = RoundedRect(cx, cy, halfWidth - bevel, halfHeight - bevel, corner, 3);
		builder.Cap(inner, z0, -1.0f, color);
		builder.Wall(inner, z0, outer, z0 + bevel, -1.0f, false, false, color);
		builder.Wall(outer, z0 + bevel, outer, z1 - bevel, 0.0f, false, false, color);
		builder.Wall(outer, z1 - bevel, inner, z1, 1.0f, false, false, color);
		builder.Cap(inner, z1, 1.0f, color);
	}

	// The same with a hole
	void Frame(Builder &builder, float cy, float halfWidth, float halfHeight, float corner, float thickness, float z0, float z1, float bevel, Color color, Color inside)
	{
		const std::vector<Point> outer = RoundedRect(0.0f, cy, halfWidth, halfHeight, corner);
		const std::vector<Point> edge = RoundedRect(0.0f, cy, halfWidth - bevel, halfHeight - bevel, corner - bevel);
		const std::vector<Point> hole = RoundedRect(0.0f, cy, halfWidth - thickness, halfHeight - thickness, std::max(corner - thickness, 0.02f));
		builder.Ring(edge, hole, z0, -1.0f, color);
		builder.Wall(edge, z0, outer, z0 + bevel, -1.0f, false, true, color);
		builder.Wall(outer, z0 + bevel, outer, z1 - bevel, 0.0f, false, true, color);
		builder.Wall(outer, z1 - bevel, edge, z1, 1.0f, false, true, color);
		builder.Ring(edge, hole, z1, 1.0f, color);
		builder.Wall(hole, z0, hole, z1, 0.0f, true, true, inside);
	}

	// Seen from the side: the outline's x is z forward. Goes through from x0 to x1.
	void Plate(Builder &builder, const std::vector<Point> &outline, float x0, float x1, Color color)
	{
		const int first = builder.GetCount();
		std::vector<Point> turned;
		for (const Point &point : outline)
			turned.push_back({ -point.x, point.y });
		builder.Cap(turned, x0, -1.0f, color);
		builder.Cap(turned, x1, 1.0f, color);
		// Which way around it goes doesn't matter for the caps, but it does for the sides
		float area = 0.0f;
		for (size_t i = 0; i < turned.size(); ++i)
		{
			const Point &a = turned[i];
			const Point &b = turned[(i + 1) % turned.size()];
			area += a.x * b.y - b.x * a.y;
		}
		builder.Wall(turned, x0, turned, x1, 0.0f, area < 0.0f, false, color);
		builder.Place(first, 0, 0.0f, 0.0f, 0.0f);
	}

	// A knob with grooves, along x (axis 0) or y (axis 1). Negative lengths point the other way.
	void Knob(Builder &builder, int axis, float x, float y, float z, float radius, float length, int grooves, Color color, Color cap)
	{
		const int first = builder.GetCount();
		const float end = length;
		const float direction = length > 0.0f ? 1.0f : -1.0f;
		std::vector<Point> outline;
		for (int i = 0; i < grooves; ++i)
		{
			const float step = 2.0f * Pi / grooves;
			for (const auto &corner : { Station{ 0.0f, 1.0f }, Station{ 0.55f, 1.0f }, Station{ 0.65f, 0.92f }, Station{ 0.9f, 0.92f } })
				outline.push_back({ std::cos((i + corner.z) * step) * radius * corner.radius, std::sin((i + corner.z) * step) * radius * corner.radius });
		}
		std::vector<Point> edge = outline;
		for (Point &point : edge)
		{
			point.x *= 0.88f;
			point.y *= 0.88f;
		}
		const float bevel = radius * 0.12f * direction;
		builder.Wall(outline, 0.0f, outline, end - bevel, 0.0f, false, false, color);
		builder.Wall(outline, end - bevel, edge, end, direction, false, false, color);
		builder.Cap(edge, end, direction, color);
		// A slot for a coin
		const std::vector<Point> slot = RoundedRect(0.0f, 0.0f, radius * 0.62f, radius * 0.09f, 0.0f, 1);
		builder.Cap(slot, end + 0.006f * direction, direction, cap);
		builder.Place(first, axis, x, y, z);
	}

	void Screw(Builder &builder, int axis, float x, float y, float z, float radius, float direction)
	{
		const int first = builder.GetCount();
		const float height = 0.05f * direction;
		const std::vector<Point> outline = Circle(0.0f, 0.0f, radius, 16);
		builder.Wall(outline, 0.0f, outline, height, 0.0f, false, true, Steel);
		builder.Cap(outline, height, direction, Steel);
		builder.Cap(Circle(0.0f, 0.0f, radius * 0.5f, 6), height + 0.004f * direction, direction, Black);
		builder.Place(first, axis, x, y, z);
	}

	// Holds on to the rail
	void Clamp(Builder &builder, float halfWidth, float z0, float z1, float top)
	{
		Block(builder, 0.0f, top * 0.5f - 0.06f, halfWidth, top * 0.5f + 0.06f, z0, z1, 0.05f, 0.05f, Bracket);
		const float middle = (z0 + z1) * 0.5f;
		Block(builder, -halfWidth - 0.04f, 0.02f, 0.10f, 0.16f, z0 + 0.12f, z1 - 0.12f, 0.04f, 0.03f, Bracket);
		Screw(builder, 0, -halfWidth - 0.13f, 0.02f, middle - (z1 - z0) * 0.22f, 0.10f, -1.0f);
		Screw(builder, 0, -halfWidth - 0.13f, 0.02f, middle + (z1 - z0) * 0.22f, 0.10f, -1.0f);
	}

	const SightInfo Infos[] =
	{
		{ "none", { 0.0f, 0.0f, 0.0f }, 0.0f, 0.0f, 0.0f, 1.0f, false },
		{ "reflex", { 0.0f, 1.17f, 0.52f }, 0.63f, 0.53f, 0.24f, 1.0f, false },
		{ "reddot", { 0.0f, 1.36f, 0.75f }, 0.64f, 0.64f, 0.64f, 1.0f, false },
		{ "holo", { 0.0f, 1.42f, 0.55f }, 0.80f, 0.60f, 0.12f, 1.0f, true },
		{ "scope3x", { 0.0f, 1.45f, -2.12f }, 0.70f, 0.70f, 0.70f, 3.0f, false },
	};
	// The body in a color, other parts stay steel
	constexpr Color Bodies[][2] =
	{
		{ Metal, LightMetal },
		{ { 156, 30, 24, 120 }, { 78, 80, 84, 150 } },   // anodized red
		{ { 34, 78, 140, 120 }, { 80, 83, 88, 150 } },   // anodized blue
		{ { 178, 140, 88, 120 }, { 84, 80, 74, 150 } },  // desert tan
		{ { 88, 104, 54, 120 }, { 76, 78, 76, 150 } },   // olive green
	};
	static_assert(sizeof(Bodies) / sizeof(Bodies[0]) == static_cast<size_t>(SightType::Count), "one for every sight");
	static_assert(sizeof(Infos) / sizeof(Infos[0]) == static_cast<size_t>(SightType::Count), "one for every sight");

	// Measured from the weapons' viewmodels
	const SightMount Mounts[] =
	{
		// model, weapon, sight if none was chosen, checksum, second gun of a pair, frame, x, y, z, from, to, riser, iron sights
		{ "v_pistola.", "pistol", SightType::Reflex, 2003122783u, false, SightMount::WeaponBone, 0.63f, 3.80f, 4.6f, 4.0f, 7.5f, 0.0f, 0.63f, 3.96f },
		{ "v_dual_pistola.", "pistol", SightType::Reflex, 4198512708u, false, SightMount::WeaponBone, 0.63f, 3.80f, 4.6f, 4.0f, 7.5f, 0.0f, 0.63f, 3.96f },
		{ "v_dual_pistola.", "pistol", SightType::Reflex, 4198512708u, true, SightMount::WeaponBone, 0.0f, 2.13f, 4.0f, 3.2f, 7.5f, 0.0f, 0.0f, 2.30f },
		{ "v_desert_eagle.", "magnum", SightType::Reflex, 2917316943u, false, SightMount::WeaponBone, 0.48f, 5.15f, 5.0f, 4.6f, 11.0f, 0.0f, 0.48f, 5.42f },
		{ "v_smg.", "smg", SightType::RedDot, 4032219149u, false, SightMount::WeaponBone, -0.02f, 3.66f, 1.5f, -2.0f, 6.0f, 0.20f, 0.0f, 4.10f },
		{ "v_silenced_smg.", "smg_silenced", SightType::RedDot, 3360499204u, false, SightMount::WeaponBone, -0.09f, 3.61f, 3.0f, 1.2f, 4.8f, 0.0f, -0.09f, 4.15f },
		{ "v_smg_mp5.", "smg_mp5", SightType::RedDot, 746074130u, false, SightMount::WeaponBone, -0.16f, 5.10f, 5.0f, 4.0f, 10.0f, 0.35f, -0.16f, 5.80f },
		{ "v_rifle.", "rifle", SightType::RedDot, 3277618588u, false, SightMount::WeaponBone, -0.03f, 6.80f, 4.6f, 3.0f, 7.0f, 0.0f, -0.03f, 6.95f },
		{ "v_rifle_ak47.", "rifle_ak47", SightType::Holographic, 3270340604u, false, SightMount::WeaponBone, 0.0f, 4.64f, 5.0f, 1.0f, 9.0f, 0.0f, 0.0f, 5.34f },
		{ "v_desert_rifle.", "rifle_desert", SightType::Holographic, 3776611816u, false, SightMount::WeaponBone, 0.0f, 5.60f, 6.0f, 3.2f, 13.0f, 1.40f, 0.0f, 7.70f },
		{ "v_m60.", "rifle_m60", SightType::Holographic, 3932682610u, false, SightMount::WeaponBone, 0.0f, 6.68f, 0.5f, -3.0f, 2.8f, 2.50f, 0.0f, 8.30f },
		{ "v_pumpshotgun.", "pumpshotgun", SightType::Reflex, 1072869431u, false, SightMount::WeaponBone, 0.0f, 3.93f, 6.0f, 3.5f, 10.0f, 0.0f, 0.0f, 4.28f },
		{ "v_shotgun_chrome.", "shotgun_chrome", SightType::Reflex, 2213402774u, false, SightMount::WeaponBone, 0.0f, 3.93f, 7.5f, 6.0f, 10.0f, 0.0f, 0.0f, 4.50f },
		{ "v_autoshotgun.", "autoshotgun", SightType::Holographic, 3958882222u, false, SightMount::WeaponBone, 0.02f, 4.74f, 8.0f, 5.8f, 11.0f, 0.15f, 0.02f, 5.25f },
		{ "v_shotgun_spas.", "shotgun_spas", SightType::Reflex, 3826711315u, false, SightMount::WeaponBone, 0.01f, 6.08f, 9.0f, 7.0f, 13.0f, 0.0f, 0.01f, 6.25f },
		// Custom models. Their bones are different, but the flash is where the barrel ends. It's
		// rolled to the side in both of them.
		{ "v_pistola.", "pistol", SightType::Reflex, 3955489712u, false, SightMount::RolledMuzzle, 0.04f, 0.45f, -5.2f, -6.0f, -2.0f, 0.0f, 0.04f, 0.62f },
		{ "v_dual_pistola.", "pistol", SightType::Reflex, 33679482u, false, SightMount::RolledMuzzle, 0.04f, 0.45f, -5.2f, -6.0f, -2.0f, 0.0f, 0.04f, 0.62f },
		{ "v_dual_pistola.", "pistol", SightType::Reflex, 33679482u, true, SightMount::RolledMuzzle, 0.04f, 0.45f, -5.2f, -6.0f, -2.0f, 0.0f, 0.04f, 0.62f },
		{ "v_m60.", "rifle_m60", SightType::Holographic, 2112555709u, false, SightMount::RolledMuzzle, 0.15f, 2.32f, -39.0f, -42.0f, -36.5f, 2.30f, 0.15f, 4.10f },
	};

	void BuildReflex(Builder &builder)
	{
		Clamp(builder, 0.52f, -0.75f, 0.75f, 0.24f);
		Block(builder, 0.0f, 0.42f, 0.66f, 0.22f, -0.95f, 0.72f, 0.10f, 0.07f, LightMetal);
		// The glass leans on two wings
		Frame(builder, 1.12f, 0.79f, 0.71f, 0.38f, 0.13f, 0.34f, 0.70f, 0.05f, Metal, Black);
		for (float side : { -1.0f, 1.0f })
		{
			const std::vector<Point> wing = { { 0.40f, 0.50f }, { 0.40f, 1.42f }, { 0.22f, 1.30f }, { -0.30f, 0.72f }, { -0.55f, 0.50f } };
			Plate(builder, wing, side * 0.69f, side * 0.785f, Metal);
			Screw(builder, 1, side * 0.42f, 0.63f, -0.62f, 0.11f, 1.0f);
		}
		// The emitter
		Block(builder, 0.0f, 0.68f, 0.17f, 0.09f, -0.55f, -0.15f, 0.04f, 0.03f, Black);
		Knob(builder, 0, 0.64f, 0.42f, -0.30f, 0.15f, 0.09f, 12, Rubber, Marking);
		Knob(builder, 0, 0.64f, 0.42f, 0.10f, 0.15f, 0.09f, 12, Rubber, Marking);
		for (int i = 0; i < 4; ++i)
			Block(builder, -0.665f, 0.42f, 0.015f, 0.14f, -0.80f + i * 0.13f, -0.74f + i * 0.13f, 0.0f, 0.005f, Black);
	}

	void BuildRedDot(Builder &builder)
	{
		const float cy = Infos[static_cast<int>(SightType::RedDot)].window[1];
		Clamp(builder, 0.50f, -0.80f, 0.80f, 0.30f);
		Block(builder, 0.0f, 0.40f, 0.36f, 0.28f, -0.62f, 0.62f, 0.06f, 0.05f, Metal);
		Lathe(builder, 0.0f, cy, { { -1.45f, 0.70f }, { -1.45f, 0.82f }, { -1.39f, 0.87f }, { -1.05f, 0.87f }, { -0.98f, 0.79f }, { 0.98f, 0.79f }, { 1.05f, 0.87f }, { 1.39f, 0.87f }, { 1.45f, 0.82f }, { 1.45f, 0.70f } }, false, Metal);
		Lathe(builder, 0.0f, cy, { { -1.45f, 0.70f }, { -1.20f, 0.66f }, { 1.20f, 0.66f }, { 1.45f, 0.70f } }, true, Black);
		for (float z : { -0.86f, 0.86f })
			Lathe(builder, 0.0f, cy, { { z - 0.05f, 0.79f }, { z - 0.05f, 0.83f }, { z + 0.05f, 0.83f }, { z + 0.05f, 0.79f } }, false, LightMetal);
		// Turrets
		Block(builder, 0.0f, cy + 0.80f, 0.40f, 0.13f, -0.42f, 0.42f, 0.08f, 0.05f, Metal);
		Knob(builder, 1, 0.0f, cy + 0.92f, 0.0f, 0.30f, 0.22f, 16, LightMetal, Marking);
		Block(builder, -0.80f, cy, 0.13f, 0.40f, -0.42f, 0.42f, 0.08f, 0.05f, Metal);
		Knob(builder, 0, -0.92f, cy, 0.0f, 0.36f, -0.28f, 20, LightMetal, Marking);
	}

	void BuildHolographic(Builder &builder)
	{
		Clamp(builder, 0.56f, -1.20f, 1.00f, 0.26f);
		Block(builder, 0.0f, 0.46f, 0.74f, 0.26f, -1.55f, 1.35f, 0.08f, 0.07f, Metal);
		Frame(builder, 1.36f, 1.00f, 0.80f, 0.20f, 0.14f, -0.35f, 1.20f, 0.06f, LightMetal, Black);
		for (float side : { -1.0f, 1.0f })
		{
			// The hood's cheeks reach down
			const std::vector<Point> cheek = { { -0.95f, 0.36f }, { 1.22f, 0.36f }, { 1.10f, 1.50f }, { -0.25f, 1.50f } };
			Plate(builder, cheek, side * 0.90f, side * 1.02f, LightMetal);
			Screw(builder, 0, side * 1.02f, 0.62f, -0.45f, 0.10f, side);
			Screw(builder, 0, side * 1.02f, 0.62f, 0.85f, 0.10f, side);
			for (int i = 0; i < 3; ++i)
				Block(builder, side * 1.025f, 1.12f, 0.012f, 0.20f, 0.10f + i * 0.24f, 0.22f + i * 0.24f, 0.0f, 0.004f, Black);
		}
		// The battery lies across the front
		const int first = builder.GetCount();
		Lathe(builder, 0.0f, 0.0f, { { -0.78f, 0.0f }, { -0.78f, 0.30f }, { -0.72f, 0.36f }, { 0.60f, 0.36f }, { 0.66f, 0.30f }, { 0.66f, 0.0f } }, false, Metal, 24);
		builder.Place(first, 0, 0.0f, 0.44f, 1.55f);
		Knob(builder, 0, -0.76f, 0.44f, 1.55f, 0.26f, -0.12f, 14, LightMetal, Marking);
		// Buttons
		for (float side : { -1.0f, 1.0f })
			Block(builder, side * 0.30f, 0.50f, 0.20f, 0.12f, -1.63f, -1.50f, 0.05f, 0.03f, Rubber);
		Block(builder, -0.30f, 0.50f, 0.09f, 0.015f, -1.637f, -1.62f, 0.0f, 0.002f, Marking);
		Block(builder, 0.30f, 0.50f, 0.09f, 0.015f, -1.637f, -1.62f, 0.0f, 0.002f, Marking);
		Block(builder, 0.30f, 0.50f, 0.015f, 0.09f, -1.637f, -1.62f, 0.0f, 0.002f, Marking);
	}

	void BuildScope(Builder &builder)
	{
		const SightInfo &info = Infos[static_cast<int>(SightType::Scope)];
		const float cy = info.window[1];
		Clamp(builder, 0.52f, -1.05f, 1.15f, 0.30f);
		Block(builder, 0.0f, 0.46f, 0.38f, 0.32f, -0.85f, 0.95f, 0.06f, 0.05f, Metal);
		// Eyecup, eyepiece, body, objective
		Lathe(builder, 0.0f, cy, { { -2.35f, 0.76f }, { -2.35f, 0.92f }, { -2.28f, 0.98f }, { -1.75f, 0.94f }, { -1.75f, 0.90f } }, false, Rubber);
		for (float z : { -2.12f, -1.98f, -1.84f })
			Lathe(builder, 0.0f, cy, { { z, 0.93f }, { z, 1.00f }, { z + 0.06f, 1.00f }, { z + 0.06f, 0.93f } }, false, Rubber);
		Lathe(builder, 0.0f, cy, { { -1.75f, 0.90f }, { -1.10f, 0.90f }, { -0.85f, 0.72f }, { 0.75f, 0.72f }, { 1.05f, 0.86f }, { 2.05f, 0.86f }, { 2.05f, 0.92f }, { 2.30f, 0.92f }, { 2.35f, 0.88f }, { 2.35f, 0.78f } }, false, Metal);
		Lathe(builder, 0.0f, cy, { { -1.02f, 0.80f }, { -1.02f, 0.92f }, { -0.94f, 0.92f }, { -0.94f, 0.76f } }, false, Marking);
		Lathe(builder, 0.0f, cy, { { -2.35f, 0.76f }, { -2.08f, info.halfWidth } }, true, Black);
		Disc(builder, 0.0f, cy, -2.08f, info.halfWidth + 0.02f, -1.0f, Black);
		Lathe(builder, 0.0f, cy, { { 2.08f, 0.76f }, { 2.35f, 0.78f } }, true, Black);
		Disc(builder, 0.0f, cy, 2.10f, 0.78f, 1.0f, Coating);
		// Turrets
		Block(builder, 0.0f, cy + 0.02f, 0.80f, 0.80f, -0.40f, 0.44f, 0.30f, 0.06f, LightMetal);
		Knob(builder, 1, 0.0f, cy + 0.80f, 0.02f, 0.34f, 0.34f, 18, Metal, Marking);
		Knob(builder, 0, -0.78f, cy, 0.02f, 0.34f, -0.34f, 18, Metal, Marking);
		Knob(builder, 0, 0.78f, cy, 0.02f, 0.30f, 0.20f, 18, Metal, Marking);
		// Rings that hold the tube
		for (float z : { -0.68f, 0.56f })
			Lathe(builder, 0.0f, cy, { { z - 0.09f, 0.70f }, { z - 0.09f, 0.80f }, { z + 0.09f, 0.80f }, { z + 0.09f, 0.70f } }, false, LightMetal);
	}
}

const SightInfo &GetSightInfo(SightType type)
{
	return Infos[static_cast<int>(type)];
}

const SightMount *FindSightMount(const char *model, uint32_t checksum, bool isSecond)
{
	// The path's case varies
	std::string name = model;
	for (char &letter : name)
		letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
	const size_t slash = name.find_last_of("/\\");
	if (slash != std::string::npos)
		name.erase(0, slash + 1);
	for (const SightMount &mount : Mounts)
	{
		if (mount.checksum == checksum && mount.isSecond == isSecond && name.compare(0, std::strlen(mount.model), mount.model) == 0)
			return &mount;
	}
	return nullptr;
}

void BuildSightMesh(SightType type, SightMesh &mesh)
{
	mesh = SightMesh();
	Builder builder(mesh);
	switch (type)
	{
	case SightType::Reflex:
		BuildReflex(builder);
		break;
	case SightType::RedDot:
		BuildRedDot(builder);
		break;
	case SightType::Holographic:
		BuildHolographic(builder);
		break;
	case SightType::Scope:
		BuildScope(builder);
		break;
	default:
		break;
	}

	// Every sight has its own color, so that they can be told apart from far away
	for (SightVertex &vertex : mesh.vertices)
	{
		const bool isBody = vertex.color[3] == Metal.shine, isLight = vertex.color[3] == LightMetal.shine;
		if (!isBody && !isLight)
			continue;
		const Color &color = Bodies[static_cast<int>(type)][isLight ? 1 : 0];
		vertex.color[0] = color.blue;
		vertex.color[1] = color.green;
		vertex.color[2] = color.red;
	}
}

void BuildSightRiser(float height, SightMesh &mesh)
{
	mesh = SightMesh();
	Builder builder(mesh);
	Block(builder, 0.0f, height * 0.5f, 0.34f, height * 0.5f, -0.70f, 0.70f, 0.04f, 0.04f, Metal);
	Block(builder, 0.0f, 0.07f, 0.48f, 0.11f, -0.85f, 0.85f, 0.03f, 0.03f, Metal);
	Block(builder, 0.0f, height - 0.05f, 0.48f, 0.05f, -0.85f, 0.85f, 0.03f, 0.02f, Metal);
	for (float side : { -1.0f, 1.0f })
		Screw(builder, 0, side * 0.34f, height * 0.5f, 0.0f, 0.10f, side);
}

const float WatchScreen[3] = { 0.0f, 0.0425f, 0.042f };

void BuildWatch(SightMesh &mesh)
{
	mesh = SightMesh();
	Builder builder(mesh);
	Frame(builder, 0.0015f, 0.0395f, 0.0345f, 0.030f, 0.0035f, 0.031f, 0.053f, 0.001f, Rubber, Rubber);
	const int first = builder.GetCount();
	Lathe(builder, 0.0f, 0.0f, { { 0.0f, 0.0f }, { 0.0f, 0.0200f }, { 0.0020f, 0.0220f }, { 0.0085f, 0.0230f }, { 0.0100f, 0.0222f }, { 0.0106f, 0.0206f }, { 0.0101f, 0.0198f } }, false, Metal, 48);
	Disc(builder, 0.0f, 0.0f, 0.0102f, WatchRadius, 1.0f, Black);
	builder.Place(first, 1, 0.0f, 0.0318f, WatchScreen[2]);
	// The crown, on the side of the hand
	const int crown = builder.GetCount();
	Lathe(builder, 0.0f, 0.0f, { { -0.0268f, 0.0f }, { -0.0268f, 0.0022f }, { -0.0225f, 0.0026f } }, false, Steel, 12);
	builder.Place(crown, 2, 0.0f, 0.0372f, WatchScreen[2]);
}

void BuildRing(float inner, float outer, float from, float to, const uint8_t color[3], SightMesh &mesh)
{
	mesh = SightMesh();
	Builder builder(mesh);
	const int steps = std::max(static_cast<int>((to - from) * 72.0f + 0.99f), 1);
	constexpr float normal[3] = { 0.0f, 0.0f, 1.0f };
	int last[2] = {};
	for (int i = 0; i <= steps; ++i)
	{
		const float angle = (from + (to - from) * i / steps) * 2.0f * Pi;
		int now[2];
		for (int k = 0; k < 2; ++k)
		{
			const float radius = k ? outer : inner;
			const float position[3] = { std::sin(angle) * radius, std::cos(angle) * radius, 0.0f };
			now[k] = builder.Add(position, normal, { color[0], color[1], color[2], 0 });
		}
		if (i > 0)
			builder.Quad(last[0], last[1], now[1], now[0]);
		std::copy(now, now + 2, last);
	}
}

void BuildSymbol(char symbol, const uint8_t color[3], SightMesh &mesh)
{
	mesh = SightMesh();
	Builder builder(mesh);
	const Color main = { color[0], color[1], color[2], 0 };
	const auto stroke = [&](float x0, float y0, float x1, float y1, float half, Color paint)
	{
		const float length = std::max(std::sqrt((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0)), 1e-6f);
		const float dx = (y1 - y0) / length * half, dy = -(x1 - x0) / length * half;
		builder.Cap({ { x0 + dx, y0 + dy }, { x1 + dx, y1 + dy }, { x1 - dx, y1 - dy }, { x0 - dx, y0 - dy } }, 0.0f, 1.0f, paint);
	};
	constexpr float w = 0.27f, h = 0.42f, t = 0.095f;
	switch (symbol)
	{
	case '+':
		stroke(0.0f, -0.5f, 0.0f, 0.5f, 0.17f, main);
		stroke(-0.5f, 0.0f, 0.5f, 0.0f, 0.17f, main);
		break;
	case '|':
	{
		// A curved magazine with a round on top
		constexpr Color brass = { 226, 170, 70, 0 };
		const Point left[] = { { -0.23f, 0.24f }, { -0.22f, 0.02f }, { -0.16f, -0.19f }, { -0.06f, -0.38f } };
		const Point right[] = { { 0.19f, 0.24f }, { 0.20f, 0.06f }, { 0.25f, -0.10f }, { 0.33f, -0.25f } };
		for (int i = 0; i < 3; ++i)
			builder.Cap({ left[i], left[i + 1], right[i + 1], right[i] }, 0.0f, 1.0f, main);
		builder.Cap({ { -0.08f, -0.43f }, { -0.04f, -0.52f }, { 0.41f, -0.36f }, { 0.36f, -0.28f } }, 0.0f, 1.0f, main);
		builder.Cap({ { -0.21f, 0.30f }, { 0.12f, 0.30f }, { 0.33f, 0.40f }, { 0.12f, 0.50f }, { -0.21f, 0.50f } }, 0.0f, 1.0f, brass);
		break;
	}
	case 'N':
		stroke(-w, -h - t, -w, h + t, t, main);
		stroke(w, -h - t, w, h + t, t, main);
		stroke(-w, h, w, -h, t, main);
		break;
	case 'C':
		stroke(-w, -h - t, -w, h + t, t, main);
		stroke(-w, h, w + t, h, t, main);
		stroke(-w, -h, w + t, -h, t, main);
		break;
	case 'E':
	case 'F':
		stroke(-w, -h - t, -w, h + t, t, main);
		stroke(-w, h, w + t, h, t, main);
		stroke(-w, 0.0f, w, 0.0f, t, main);
		if (symbol == 'E')
			stroke(-w, -h, w + t, -h, t, main);
		break;
	case 'L':
		stroke(-w, -h - t, -w, h + t, t, main);
		stroke(-w, -h, w + t, -h, t, main);
		break;
	case 'Z':
		stroke(-w - t, h, w + t, h, t, main);
		stroke(-w - t, -h, w + t, -h, t, main);
		stroke(w, h, -w, -h, t, main);
		break;
	case 'B':
	case 'R':
		stroke(-w, -h - t, -w, h + t, t, main);
		stroke(-w, h, w, h, t, main);
		stroke(-w, 0.0f, w, 0.0f, t, main);
		stroke(w, h - t * 0.5f, w, t * 0.5f, t, main);
		if (symbol == 'B')
		{
			stroke(-w, -h, w, -h, t, main);
			stroke(w, -t * 0.5f, w, -h + t * 0.5f, t, main);
		}
		else
		{
			stroke(-0.02f, 0.0f, w + t * 0.4f, -h - t, t, main);
		}
		break;
	default:
		break;
	}
}

void BuildDigit(int digit, const uint8_t color[3], SightMesh &mesh)
{
	mesh = SightMesh();
	Builder builder(mesh);
	// Top, upper right, lower right, bottom, lower left, upper left, middle
	static const uint8_t segments[10] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };
	constexpr float half = 0.065f, gap = 0.015f, x = DigitWidth * 0.5f - half, y = 0.5f - half;
	const struct
	{
		float x0, y0, x1, y1;
	} lines[7] =
	{
		{ -x, y, x, y }, { x, y, x, 0.0f }, { x, 0.0f, x, -y }, { -x, -y, x, -y }, { -x, 0.0f, -x, -y }, { -x, y, -x, 0.0f }, { -x, 0.0f, x, 0.0f }
	};
	for (int i = 0; i < 7; ++i)
	{
		if (!(segments[digit] >> i & 1))
			continue;
		// Pointed at both ends
		const auto &line = lines[i];
		const bool isFlat = line.y0 == line.y1;
		const float from = (isFlat ? line.x0 : line.y1) + gap, to = (isFlat ? line.x1 : line.y0) - gap;
		std::vector<Point> outline = { { from, 0.0f }, { from + half, -half }, { to - half, -half }, { to, 0.0f }, { to - half, half }, { from + half, half } };
		for (Point &point : outline)
			point = isFlat ? Point{ point.x, line.y0 + point.y } : Point{ line.x0 + point.y, point.x };
		builder.Cap(outline, 0.0f, 1.0f, { color[0], color[1], color[2], 0 });
	}
}

namespace
{
	struct RoughStation
	{
		float z, radius;
		Color from, to; // something between them at every point
	};

	// Ash, embers and tobacco leaves aren't smooth
	void Rough(Builder &builder, const std::vector<RoughStation> &stations, float roughness, int sides = 20)
	{
		const auto random = [](int a, int b)
		{
			const float value = std::sin(a * 12.9898f + b * 78.233f) * 43758.547f;
			return value - std::floor(value);
		};
		std::vector<int> last, now;
		for (int s = 0; s < static_cast<int>(stations.size()); ++s)
		{
			const RoughStation &station = stations[s];
			now.clear();
			for (int i = 0; i <= sides; ++i)
			{
				const int side = i % sides;
				const float angle = side * 2.0f * Pi / sides;
				const float radius = station.radius * (1.0f + (random(side, s) - 0.5f) * roughness);
				const float bump = (random(side + 31, s) - 0.5f) * roughness * 2.0f;
				const float slope = s + 1 < static_cast<int>(stations.size()) && stations[s + 1].radius < station.radius * 0.8f ? 0.7f : 0.0f;
				const float length = std::sqrt(1.0f + bump * bump + slope * slope);
				const float normal[3] = { std::cos(angle) / length, std::sin(angle) / length, (bump + slope) / length };
				const float position[3] = { std::cos(angle) * radius, std::sin(angle) * radius, station.z };
				const float mix = random(side + 7, s + 13);
				const auto blend = [mix](uint8_t a, uint8_t b) { return static_cast<uint8_t>(a + (b - a) * mix); };
				now.push_back(builder.Add(position, normal, Color{ blend(station.from.red, station.to.red), blend(station.from.green, station.to.green), blend(station.from.blue, station.to.blue), blend(station.from.shine, station.to.shine) }));
			}
			for (int i = 0; i < sides && s > 0; ++i)
				builder.Quad(last[i], last[i + 1], now[i + 1], now[i]);
			last = now;
		}
	}
}

void BuildProp(PropType type, SightMesh &mesh)
{
	mesh = SightMesh();
	Builder builder(mesh);
	constexpr Color Cloth = { 214, 208, 194, 0 };
	constexpr Color ClothEdge = { 178, 170, 154, 0 };
	switch (type)
	{
	case PropType::BandageRoll:
	{
		constexpr float half = BandageWidth * 0.5f;
		Lathe(builder, 0.0f, 0.0f, { { -half, 0.006f }, { -half, 0.021f }, { half, 0.021f }, { half, 0.006f } }, false, Cloth, 24);
		Lathe(builder, 0.0f, 0.0f, { { -half, 0.006f }, { half, 0.006f } }, true, ClothEdge, 16);
		// The layers can be seen from the side
		for (float side : { -1.0f, 1.0f })
		{
			for (float radius : { 0.010f, 0.014f, 0.018f })
				builder.Ring(Circle(0.0f, 0.0f, radius + 0.0007f, 24), Circle(0.0f, 0.0f, radius - 0.0007f, 24), side * (half + 0.0003f), side, ClothEdge);
		}
		builder.Place(0, 0, 0.0f, 0.0f, 0.0f);
		break;
	}
	case PropType::BandageArc:
	{
		constexpr float half = BandageWidth * 0.5f;
		constexpr int steps = 3;
		int last[4] = {};
		for (int i = 0; i <= steps; ++i)
		{
			// A bit longer than its share, so that there is no gap
			const float angle = 2.0f * Pi / BandageArcs * i / steps * 1.04f;
			const float normal[3] = { std::cos(angle), std::sin(angle), 0.0f };
			int now[4];
			const float across[4] = { -half, -half * 0.86f, half * 0.86f, half };
			for (int k = 0; k < 4; ++k)
			{
				const float position[3] = { normal[0], normal[1], across[k] };
				now[k] = builder.Add(position, normal, k == 0 || k == 3 ? ClothEdge : Cloth);
			}
			for (int k = 0; k < 3 && i > 0; ++k)
				builder.Quad(last[k], now[k], now[k + 1], last[k + 1]);
			std::copy(now, now + 4, last);
		}
		break;
	}
	case PropType::Strip:
		Block(builder, 0.0f, 0.0f, BandageWidth * 0.5f, 0.0006f, 0.0f, 1.0f, 0.0002f, 0.0001f, Cloth);
		break;
	case PropType::Lighter:
	{
		// The lid hangs open at the side
		Block(builder, 0.0f, 0.0f, 0.0180f, 0.0062f, -0.020f, 0.018f, 0.0025f, 0.0010f, Steel);
		Block(builder, 0.0f, 0.0f, 0.0110f, 0.0048f, 0.018f, 0.032f, 0.0015f, 0.0006f, LightMetal);
		builder.Place(0, 1, 0.0f, 0.0f, 0.0f);
		const int lid = builder.GetCount();
		Block(builder, 0.0f, 0.0f, 0.0085f, 0.0062f, -0.018f, 0.018f, 0.0025f, 0.0010f, Steel);
		builder.Place(lid, 1, 0.0275f, 0.020f, 0.0f);
		const int wheel = builder.GetCount();
		Lathe(builder, 0.0f, 0.0f, { { -0.0030f, 0.0f }, { -0.0030f, 0.0040f }, { 0.0030f, 0.0040f }, { 0.0030f, 0.0f } }, false, Metal, 14);
		builder.Place(wheel, 2, -0.0075f, 0.0345f, 0.0f);
		break;
	}
	case PropType::CigaretteFilter:
	{
		constexpr float r = CigaretteRadius;
		Lathe(builder, 0.0f, 0.0f, { { 0.0f, 0.0f }, { 0.0f, r * 0.94f } }, false, Color{ 226, 214, 190, 0 }, 16);
		Lathe(builder, 0.0f, 0.0f, { { 0.0f, r * 0.94f }, { 0.03f, r }, { 0.92f, r } }, false, Color{ 196, 134, 66, 0 }, 16);
		Lathe(builder, 0.0f, 0.0f, { { 0.92f, r * 1.01f }, { 0.96f, r * 1.01f } }, false, Color{ 190, 160, 84, 60 }, 16);
		Lathe(builder, 0.0f, 0.0f, { { 0.96f, r }, { 1.0f, r } }, false, Color{ 236, 234, 226, 0 }, 16);
		break;
	}
	case PropType::Cartridge:
	{
		constexpr float r = CartridgeRadius, l = CartridgeLength;
		constexpr Color brass = { 132, 96, 44, 60 }, copper = { 112, 66, 40, 50 };
		Lathe(builder, 0.0f, 0.0f, { { 0.0f, 0.0f }, { 0.0f, r * 0.960f }, { l * 0.012f, r * 1.000f }, { l * 0.045f, r * 1.000f }, { l * 0.055f, r * 0.860f }, { l * 0.085f, r * 0.860f }, { l * 0.100f, r * 0.970f }, { l * 0.655f, r * 0.940f }, { l * 0.660f, r * 0.860f } }, false, brass, 20);
		Lathe(builder, 0.0f, 0.0f, { { l * 0.655f, r * 0.850f }, { l * 0.740f, r * 0.840f }, { l * 0.820f, r * 0.760f }, { l * 0.900f, r * 0.600f }, { l * 0.960f, r * 0.380f }, { l * 1.000f, 0.0f } }, false, copper, 20);
		break;
	}
	case PropType::MagnumCartridge:
	{
		constexpr float r = CartridgeRadius, l = CartridgeLength;
		constexpr Color brass = { 142, 128, 98, 70 }, copper = { 116, 70, 42, 50 }, lead = { 46, 46, 50, 30 };
		Lathe(builder, 0.0f, 0.0f, { { 0.0f, 0.0f }, { 0.0f, r * 0.960f }, { l * 0.012f, r * 1.000f }, { l * 0.045f, r * 1.000f }, { l * 0.055f, r * 0.860f }, { l * 0.085f, r * 0.860f }, { l * 0.100f, r * 0.970f }, { l * 0.800f, r * 0.970f }, { l * 0.805f, r * 0.900f } }, false, brass, 20);
		Lathe(builder, 0.0f, 0.0f, { { l * 0.800f, r * 0.890f }, { l * 0.870f, r * 0.840f }, { l * 0.955f, r * 0.620f }, { l * 1.000f, r * 0.500f } }, false, copper, 20);
		Lathe(builder, 0.0f, 0.0f, { { l * 1.000f, r * 0.500f }, { l * 0.985f, r * 0.360f }, { l * 0.930f, r * 0.180f }, { l * 0.920f, 0.0f } }, false, lead, 20);
		break;
	}
	case PropType::RifleCartridge:
	{
		constexpr float r = CartridgeRadius, l = CartridgeLength;
		constexpr Color brass = { 136, 98, 44, 60 }, copper = { 116, 68, 40, 50 };
		Lathe(builder, 0.0f, 0.0f, { { 0.0f, 0.0f }, { 0.0f, r * 0.960f }, { l * 0.006f, r * 1.000f }, { l * 0.020f, r * 1.000f }, { l * 0.026f, r * 0.840f }, { l * 0.042f, r * 0.840f }, { l * 0.052f, r * 0.980f }, { l * 0.620f, r * 0.920f }, { l * 0.690f, r * 0.660f }, { l * 0.775f, r * 0.655f }, { l * 0.778f, r * 0.600f } }, false, brass, 20);
		Lathe(builder, 0.0f, 0.0f, { { l * 0.775f, r * 0.595f }, { l * 0.840f, r * 0.560f }, { l * 0.900f, r * 0.440f }, { l * 0.960f, r * 0.220f }, { l * 1.000f, 0.0f } }, false, copper, 20);
		break;
	}
	case PropType::AkCartridge:
	{
		constexpr float r = CartridgeRadius, l = CartridgeLength;
		constexpr Color steel = { 74, 78, 58, 45 }, copper = { 104, 58, 36, 50 };
		Lathe(builder, 0.0f, 0.0f, { { 0.0f, 0.0f }, { 0.0f, r * 0.960f }, { l * 0.006f, r * 1.000f }, { l * 0.020f, r * 1.000f }, { l * 0.026f, r * 0.840f }, { l * 0.042f, r * 0.840f }, { l * 0.052f, r * 0.980f }, { l * 0.530f, r * 0.880f }, { l * 0.620f, r * 0.720f }, { l * 0.695f, r * 0.715f }, { l * 0.700f, r * 0.680f } }, false, steel, 20);
		Lathe(builder, 0.0f, 0.0f, { { l * 0.695f, r * 0.675f }, { l * 0.770f, r * 0.650f }, { l * 0.860f, r * 0.500f }, { l * 0.940f, r * 0.260f }, { l * 1.000f, r * 0.060f }, { l * 1.000f, 0.0f } }, false, copper, 20);
		break;
	}
	case PropType::SniperCartridge:
	{
		constexpr float r = CartridgeRadius, l = CartridgeLength;
		constexpr Color brass = { 126, 90, 40, 60 }, copper = { 108, 64, 40, 50 }, tip = { 30, 32, 36, 40 };
		Lathe(builder, 0.0f, 0.0f, { { 0.0f, 0.0f }, { 0.0f, r * 0.960f }, { l * 0.006f, r * 1.000f }, { l * 0.020f, r * 1.000f }, { l * 0.026f, r * 0.840f }, { l * 0.042f, r * 0.840f }, { l * 0.052f, r * 0.980f }, { l * 0.600f, r * 0.930f }, { l * 0.680f, r * 0.680f }, { l * 0.770f, r * 0.675f }, { l * 0.773f, r * 0.620f } }, false, brass, 20);
		Lathe(builder, 0.0f, 0.0f, { { l * 0.770f, r * 0.615f }, { l * 0.820f, r * 0.590f }, { l * 0.880f, r * 0.480f }, { l * 0.950f, r * 0.240f }, { l * 0.955f, r * 0.220f } }, false, copper, 20);
		Lathe(builder, 0.0f, 0.0f, { { l * 0.955f, r * 0.220f }, { l * 1.000f, 0.0f } }, false, tip, 20);
		break;
	}
	case PropType::ShotShell:
	{
		constexpr float r = CartridgeRadius, l = CartridgeLength;
		constexpr Color brass = { 134, 100, 48, 60 }, hull = { 112, 20, 18, 30 };
		Lathe(builder, 0.0f, 0.0f, { { 0.0f, 0.0f }, { 0.0f, r }, { l * 0.022f, r }, { l * 0.030f, r * 0.95f }, { l * 0.24f, r * 0.95f } }, false, brass, 24);
		Lathe(builder, 0.0f, 0.0f, { { l * 0.24f, r * 0.93f }, { l * 0.95f, r * 0.93f }, { l * 0.99f, r * 0.84f }, { l, r * 0.70f }, { l * 0.97f, 0.0f } }, false, hull, 24);
		break;
	}
	case PropType::Cord:
		Lathe(builder, 0.0f, 0.0f, { { 0.0f, 0.0022f }, { 1.0f, 0.0022f } }, false, Color{ 26, 26, 28, 30 }, 8);
		break;
	case PropType::Rope:
		Lathe(builder, 0.0f, 0.0f, { { 0.0f, 0.0062f }, { 1.0f, 0.0062f } }, false, Color{ 176, 142, 92, 10 }, 8);
		break;
	case PropType::RopeCoil:
		for (int ring = 0; ring < 4; ++ring)
		{
			constexpr float thick = 0.0085f;
			const float radius = 0.066f + 0.004f * (ring % 2), z = thick + ring * thick * 1.75f;
			std::vector<Station> stations;
			constexpr int count = 8;
			for (int i = 0; i <= count; ++i)
			{
				// Around the rope, from the inside over the top
				const float angle = Pi - i * 2.0f * Pi / count;
				stations.push_back({ z + std::sin(angle) * thick, radius + std::cos(angle) * thick });
			}
			// The upper and outer half, and the inner one
			Lathe(builder, 0.0f, 0.0f, { stations[4], stations[3], stations[2] }, false, Color{ 186, 152, 100, 10 }, 24);
			Lathe(builder, 0.0f, 0.0f, { stations[6], stations[5], stations[4] }, false, Color{ 150, 118, 76, 10 }, 24);
			Lathe(builder, 0.0f, 0.0f, { stations[0], stations[1], stations[2] }, true, Color{ 160, 128, 82, 10 }, 24);
			Lathe(builder, 0.0f, 0.0f, { stations[6], stations[7], stations[8] }, true, Color{ 128, 100, 64, 10 }, 24);
		}
		break;
	case PropType::HandPrintLeft:
	case PropType::HandPrintRight:
	{
		// Seen by the one who has made it: the right hand's thumb is on the left
		const float side = type == PropType::HandPrintRight ? 1.0f : -1.0f;
		constexpr Color wet = { 92, 8, 6, 60 }, thin = { 70, 8, 6, 40 };
		int layer = 0;
		const auto blot = [&](float x, float y, float width, float length, float turn, Color color)
		{
			std::vector<Point> outline;
			constexpr int count = 14;
			const float c = std::cos(turn * side), s = std::sin(turn * side);
			for (int i = 0; i < count; ++i)
			{
				const float angle = i * 2.0f * Pi / count;
				const float rough = 0.92f + 0.10f * std::sin(angle * 3.0f + x * 90.0f) + 0.06f * std::sin(angle * 5.0f + y * 70.0f);
				const float a = std::cos(angle) * width * rough, b = std::sin(angle) * length * rough;
				outline.push_back({ x * side + a * c - b * s, y + a * s + b * c });
			}
			// They overlap, so not all at the same height
			builder.Cap(outline, 0.00012f * layer++, 1.0f, color);
		};
		blot(0.006f, -0.036f, 0.033f, 0.020f, 0.25f, wet);  // the heel of the hand
		blot(-0.020f, -0.018f, 0.015f, 0.027f, 0.45f, wet); // the ball of the thumb
		blot(0.026f, -0.012f, 0.012f, 0.026f, 0.0f, thin);
		blot(0.003f, 0.017f, 0.037f, 0.012f, -0.10f, wet);  // under the fingers
		const float fingers[4][4] = { { -0.029f, 0.052f, 0.074f, 0.10f }, { -0.007f, 0.058f, 0.083f, 0.02f }, { 0.015f, 0.055f, 0.078f, -0.06f }, { 0.036f, 0.044f, 0.062f, -0.18f } };
		for (const auto &finger : fingers)
		{
			blot(finger[0], finger[1] - 0.014f, 0.0068f, 0.010f, finger[3], thin);
			blot(finger[0] - finger[3] * 0.016f, finger[1] + 0.004f, 0.0070f, 0.0095f, finger[3], wet);
			blot(finger[0] - finger[3] * 0.036f, finger[2], 0.0078f, 0.0105f, finger[3], wet);
		}
		blot(-0.052f, 0.004f, 0.0080f, 0.011f, 0.75f, thin);
		blot(-0.066f, 0.022f, 0.0088f, 0.0125f, 0.70f, wet);
		// It runs down
		blot(0.010f, -0.070f, 0.0022f, 0.020f, 0.0f, wet);
		blot(-0.014f, -0.060f, 0.0018f, 0.014f, 0.0f, thin);
		break;
	}
	case PropType::BloodStroke:
	{
		std::vector<Point> outline;
		constexpr int count = 14;
		for (int i = 0; i < count; ++i)
		{
			// Round, but nearly as wide until close to the ends
			const float angle = i * 2.0f * Pi / count;
			const float c = std::cos(angle), s = std::sin(angle);
			outline.push_back({ (c < 0.0f ? -1.0f : 1.0f) * std::pow(std::fabs(c), 0.55f) * (0.94f + 0.06f * std::sin(i * 2.7f)), (s < 0.0f ? -1.0f : 1.0f) * std::pow(std::fabs(s), 0.75f) });
		}
		builder.Cap(outline, 0.0f, 1.0f, Color{ 88, 8, 6, 60 });
		break;
	}
	case PropType::Stream:
		Lathe(builder, 0.0f, 0.0f, { { 0.0f, 0.0060f }, { 0.5f, 0.0052f }, { 1.0f, 0.0062f } }, false, Color{ 214, 170, 84, 255 }, 10);
		break;
	case PropType::Puddle:
	{
		// Irregular, darker than most floors
		std::vector<Point> outline;
		constexpr int count = 28;
		for (int i = 0; i < count; ++i)
		{
			const float angle = i * 2.0f * Pi / count;
			const float radius = PuddleRadius * (0.80f + 0.11f * std::sin(angle * 3.0f + 0.7f) + 0.09f * std::sin(angle * 5.0f + 2.1f));
			outline.push_back({ std::cos(angle) * radius, std::sin(angle) * radius });
		}
		builder.Cap(outline, 0.0f, 1.0f, Color{ 38, 31, 20, 255 });
		break;
	}
	case PropType::BurnMark:
	{
		const auto blot = [](float size, float phase)
		{
			std::vector<Point> outline;
			constexpr int count = 18;
			for (int i = 0; i < count; ++i)
			{
				const float angle = i * 2.0f * Pi / count;
				const float radius = size * (0.86f + 0.12f * std::sin(angle * 3.0f + phase) + 0.08f * std::sin(angle * 7.0f + phase * 2.0f));
				outline.push_back({ std::cos(angle) * radius, std::sin(angle) * radius });
			}
			return outline;
		};
		builder.Cap(blot(CigaretteRadius * 1.75f, 0.4f), 0.0f, 1.0f, Color{ 58, 44, 34, 0 });
		builder.Cap(blot(CigaretteRadius * 1.25f, 1.9f), 0.0003f, 1.0f, Color{ 20, 16, 15, 0 });
		builder.Cap(blot(CigaretteRadius * 0.62f, 3.1f), 0.0006f, 1.0f, Color{ 96, 92, 88, 0 });
		break;
	}
	case PropType::CigarettePaper:
	{
		constexpr float r = CigaretteRadius;
		Lathe(builder, 0.0f, 0.0f, { { 0.0f, r }, { 1.0f, r } }, false, Color{ 236, 234, 226, 0 }, 16);
		// The tobacco at the end
		Lathe(builder, 0.0f, 0.0f, { { 1.0f, r }, { 0.996f, r * 0.9f }, { 0.996f, 0.0f } }, false, Color{ 104, 70, 38, 0 }, 16);
		break;
	}
	case PropType::BurntPaper:
	{
		constexpr float r = CigaretteRadius;
		constexpr Color paper = { 230, 224, 208, 0 }, brown = { 122, 78, 40, 0 }, black = { 34, 26, 22, 0 };
		Rough(builder, { { -0.6f, r * 1.045f, paper, paper }, { 0.1f, r * 1.05f, paper, brown }, { 0.55f, r * 1.045f, brown, black }, { 1.0f, r * 1.02f, black, black } }, 0.02f);
		break;
	}
	case PropType::CigaretteAsh:
	case PropType::CigarAsh:
	{
		const float r = type == PropType::CigarAsh ? CigarRadius : CigaretteRadius;
		constexpr Color light = { 176, 173, 168, 0 }, gray = { 118, 115, 112, 0 }, dark = { 62, 59, 58, 0 };
		Rough(builder, { { 0.0f, r * 0.96f, dark, gray }, { 0.14f, r * 0.97f, gray, light }, { 0.30f, r * 0.93f, dark, light }, { 0.46f, r * 0.95f, gray, light },
			{ 0.62f, r * 0.90f, dark, light }, { 0.78f, r * 0.84f, gray, light }, { 0.91f, r * 0.62f, gray, light }, { 1.0f, r * 0.26f, dark, gray }, { 1.0f, r * 0.01f, dark, gray } }, 0.13f);
		break;
	}
	case PropType::Ember:
	case PropType::EmberBright:
	case PropType::CigarEmber:
	case PropType::CigarEmberBright:
	{
		const bool isCigar = type == PropType::CigarEmber || type == PropType::CigarEmberBright;
		const bool isBright = type == PropType::EmberBright || type == PropType::CigarEmberBright;
		const float r = isCigar ? CigarRadius : CigaretteRadius;
		const Color cold = isBright ? Color{ 236, 82, 20, 0 } : Color{ 62, 18, 10, 0 };
		const Color hot = isBright ? Color{ 255, 196, 96, 0 } : Color{ 206, 62, 18, 0 };
		const Color edge = isBright ? Color{ 170, 44, 12, 0 } : Color{ 40, 16, 12, 0 };
		Rough(builder, { { 0.0f, r * 0.98f, edge, cold }, { 0.25f, r * 1.0f, cold, hot }, { 0.5f, r * 0.99f, cold, hot }, { 0.75f, r * 0.98f, cold, hot }, { 1.0f, r * 0.94f, edge, hot }, { 1.0f, r * 0.01f, cold, hot } }, 0.07f, 24);
		break;
	}
	case PropType::CigarHead:
	{
		constexpr float r = CigarRadius;
		constexpr Color leaf = { 104, 62, 34, 20 }, dark = { 74, 42, 24, 20 };
		Rough(builder, { { 0.0f, r * 0.30f, dark, dark }, { 0.02f, r * 0.62f, leaf, dark }, { 0.09f, r * 0.86f, leaf, dark }, { 0.22f, r * 0.96f, leaf, dark }, { 0.4f, r * 0.99f, leaf, dark }, { 0.7f, r, leaf, dark }, { 1.0f, r, leaf, dark } }, 0.03f);
		// The band
		Lathe(builder, 0.0f, 0.0f, { { 0.50f, r * 1.025f }, { 0.93f, r * 1.025f } }, false, Color{ 142, 22, 24, 90 }, 24);
		for (float z : { 0.50f, 0.87f })
			Lathe(builder, 0.0f, 0.0f, { { z, r * 1.035f }, { z + 0.06f, r * 1.035f } }, false, Color{ 212, 172, 82, 200 }, 24);
		break;
	}
	case PropType::CigarBody:
	{
		constexpr float r = CigarRadius;
		constexpr Color leaf = { 106, 63, 35, 20 }, dark = { 72, 41, 23, 20 };
		std::vector<RoughStation> stations;
		for (int i = 0; i <= 14; ++i)
			stations.push_back({ i / 14.0f, r * (1.0f - 0.04f * i / 14.0f), leaf, dark });
		stations.push_back({ 1.0f, r * 0.01f, dark, Color{ 48, 28, 16, 0 } });
		Rough(builder, stations, 0.025f, 24);
		break;
	}
	case PropType::CigarTin:
	{
		Block(builder, 0.0f, 0.0f, 0.040f, 0.066f, 0.0f, 0.0190f, 0.0040f, 0.0012f, Color{ 78, 50, 26, 110 });
		Block(builder, 0.0f, 0.0f, 0.0405f, 0.0665f, 0.0105f, 0.0122f, 0.0040f, 0.0004f, Color{ 196, 156, 74, 200 });
		Block(builder, 0.0f, 0.0f, 0.024f, 0.036f, 0.0185f, 0.0194f, 0.0030f, 0.0003f, Color{ 206, 168, 88, 200 });
		Block(builder, 0.0f, 0.0f, 0.021f, 0.033f, 0.0190f, 0.0197f, 0.0025f, 0.0002f, Color{ 104, 24, 22, 110 });
		break;
	}
	case PropType::CigarettePack:
	{
		// 55 x 87 x 22 mm, an invented brand: dark red with a light band
		Block(builder, 0.0f, 0.0f, 0.0275f, 0.0435f, 0.0f, 0.0220f, 0.0020f, 0.0008f, Color{ 122, 24, 22, 40 });
		Block(builder, 0.0f, -0.006f, 0.0278f, 0.0085f, 0.0f, 0.0223f, 0.0010f, 0.0004f, Color{ 224, 214, 190, 40 });
		Block(builder, 0.0f, 0.0190f, 0.0278f, 0.0006f, 0.0f, 0.0222f, 0.0003f, 0.0001f, Color{ 60, 10, 10, 0 });
		// Two look out
		for (float x : { -0.010f, 0.003f })
		{
			const int first = builder.GetCount();
			Lathe(builder, 0.0f, 0.0f, { { 0.040f, CigaretteRadius }, { 0.058f, CigaretteRadius }, { 0.058f, 0.0f } }, false, Color{ 196, 134, 66, 0 }, 12);
			// Along y now
			builder.Place(first, 1, x, 0.0f, 0.012f);
		}
		break;
	}
	default:
		break;
	}
}
