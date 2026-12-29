#include "vr_radio.h"
#include "vr.h"
#include <Windows.h>
#include "sdk.h"
#include "game.h"
#include "hooks.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{
	const char *const RadioModel = "cs_office/radio.mdl";
	constexpr uintptr_t OriginOffset = 0x124;
	constexpr float RadioReach = 15.0f; // from its middle, in game units
	constexpr float RadioHandle = 20.0f; // above its origin
	constexpr float ShoulderPlace[3] = { 0.205f, 0.015f, 0.03f }; // of its bottom, from the neck in meters
	constexpr float Lips[3] = { 0.0f, -0.088f, -0.030f };
	constexpr int NumSips = 5;

	float Length(const float v[3])
	{
		return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	}

	float Distance(const float a[3], const float b[3])
	{
		const float offset[3] = { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
		return Length(offset);
	}

	void ToWorld(VR &vr, const float in[3], float out[3])
	{
		const HandMatrix &m = vr.m_TrackingToWorld;
		for (int row = 0; row < 3; ++row)
			out[row] = m.m[row][0] * in[0] + m.m[row][1] * in[1] + m.m[row][2] * in[2] + m.m[row][3];
	}

	// Out of the fist, on the thumb's side
	void GetThumb(VR &vr, int hand, float thumb[3])
	{
		const HandMatrix held = vr.GetHeldTransform(hand);
		for (int row = 0; row < 3; ++row)
			thumb[row] = held.m[row][1] * 0.598f - held.m[row][2] * 0.801f;
		const float length = std::max(Length(thumb), 1e-6f);
		for (int row = 0; row < 3; ++row)
			thumb[row] /= length;
	}

	const char *GetModelName(const void *entity)
	{
		// C_BaseAnimating::m_pStudioHdr
		constexpr uintptr_t studioOffset = 0x934;
		constexpr int studioId = 0x54534449;
		const char *const *studio = entity ? *reinterpret_cast<const char *const *const *>(static_cast<const char *>(entity) + studioOffset) : nullptr;
		const char *header = studio ? *studio : nullptr;
		int id = 0;
		if (header)
			memcpy(&id, header, sizeof(id));
		return id == studioId ? header + 12 : nullptr;
	}

	bool IsProp(int index, bool isPhysics)
	{
		const char *name = Hooks::GetNetworkClass(index);
		return name && strstr(name, isPhysics ? "PhysicsProp" : "DynamicProp") != nullptr;
	}

	bool HasSeparators(std::string name, const char *part)
	{
		std::replace(name.begin(), name.end(), '\\', '/');
		std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return name.find(part) != std::string::npos;
	}

	// Plays files with what Windows has for that. It can take a moment, and has to be asked by the
	// same thread every time.
	class Player
	{
	public:
		void Set(bool isPlaying, float volume)
		{
			std::lock_guard<std::mutex> lock(m_Mutex);
			m_IsWanted = isPlaying;
			m_WantedVolume = volume;
			if (isPlaying && !m_HasThread)
			{
				m_HasThread = true;
				std::thread([this] { Run(); }).detach();
			}
		}
		void Skip()
		{
			std::lock_guard<std::mutex> lock(m_Mutex);
			++m_Skips;
		}

	private:
		typedef DWORD(WINAPI *tSend)(LPCWSTR command, LPWSTR result, UINT size, HANDLE callback);

		static void Find(const std::filesystem::path &folder, std::vector<std::filesystem::path> &files)
		{
			std::error_code error;
			for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
			{
				std::wstring type = it->path().extension().wstring();
				std::transform(type.begin(), type.end(), type.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
				if (type == L".mp3" || type == L".wav" || type == L".wma" || type == L".m4a")
					files.push_back(std::filesystem::absolute(it->path(), error));
			}
			std::sort(files.begin(), files.end());
		}

		void Run()
		{
			const HMODULE library = LoadLibraryA("winmm.dll");
			const tSend send = library ? reinterpret_cast<tSend>(GetProcAddress(library, "mciSendStringW")) : nullptr;
			if (!send)
			{
				Game::logMsg("[Radio] Windows can't play music");
				return;
			}
			std::error_code error;
			std::filesystem::create_directories(L"VR\\music", error);
			std::vector<std::filesystem::path> files;
			size_t track = 0;
			int skips = 0, failures = 0;
			bool isOpen = false, isPaused = false;
			int volume = -1;
			const auto command = [&](const std::wstring &text) { return send(text.c_str(), nullptr, 0, nullptr); };
			const auto close = [&]
			{
				if (isOpen)
					command(L"close l4d2vrradio");
				isOpen = isPaused = false;
				volume = -1;
			};
			for (;; Sleep(60))
			{
				bool isWanted;
				float wantedVolume;
				int wantedSkips;
				{
					std::lock_guard<std::mutex> lock(m_Mutex);
					isWanted = m_IsWanted;
					wantedVolume = m_WantedVolume;
					wantedSkips = m_Skips;
				}
				if (wantedSkips != skips)
				{
					close();
					track += wantedSkips - skips;
					skips = wantedSkips;
				}
				if (!isWanted)
				{
					if (isOpen && !isPaused)
					{
						command(L"pause l4d2vrradio");
						isPaused = true;
					}
					continue;
				}
				if (isOpen && isPaused)
				{
					command(L"resume l4d2vrradio");
					isPaused = false;
				}
				if (isOpen)
				{
					wchar_t mode[32] = {};
					if (send(L"status l4d2vrradio mode", mode, 32, nullptr) != 0 || wcscmp(mode, L"stopped") == 0)
					{
						close();
						++track;
					}
				}
				if (!isOpen)
				{
					// The player may have added some
					files.clear();
					Find(L"VR\\music", files);
					if (files.empty())
					{
						Find(L"left4dead2\\sound\\music\\flu\\jukebox", files);
						Find(L"left4dead2_dlc1\\sound\\music\\flu\\jukebox", files);
						Find(L"left4dead2_dlc2\\sound\\music\\flu\\jukebox", files);
					}
					if (files.empty() || failures > static_cast<int>(files.size()))
					{
						if (failures != -1)
							Game::logMsg("[Radio] no music, %d files", static_cast<int>(files.size()));
						failures = 0;
						Sleep(3000);
						continue;
					}
					track %= files.size();
					const std::wstring path = files[track].wstring();
					if (command(L"open \"" + path + L"\" type mpegvideo alias l4d2vrradio") != 0 || command(L"play l4d2vrradio") != 0)
					{
						command(L"close l4d2vrradio");
						Game::logMsg("[Radio] can't play file %d", static_cast<int>(track));
						++track;
						++failures;
						continue;
					}
					failures = 0;
					isOpen = true;
					Game::logMsg("[Radio] plays file %d of %d", static_cast<int>(track) + 1, static_cast<int>(files.size()));
				}
				const int loud = std::clamp(static_cast<int>(wantedVolume * 1000.0f), 0, 1000);
				if (std::abs(loud - volume) > 8 || (loud == 0 && volume != 0))
				{
					volume = loud;
					command(L"setaudio l4d2vrradio volume to " + std::to_wstring(loud));
				}
			}
		}

		std::mutex m_Mutex;
		bool m_HasThread = false;
		bool m_IsWanted = false;
		float m_WantedVolume = 0.0f;
		int m_Skips = 0;
	};

	// Its thread runs until the game ends
	Player &GetPlayer()
	{
		static Player *player = new Player();
		return *player;
	}
}

void VrRadio::Reset()
{
	if (m_IsOn)
		GetPlayer().Set(false, 0.0f);
	m_Place = World;
	m_IsOn = m_HasScattered = false;
	m_Radio.entity = nullptr;
	m_Radio.index = m_WorldIndex = 0;
	for (Shown &bottle : m_Bottles)
	{
		bottle.entity = nullptr;
		bottle.index = 0;
	}
	m_Sips.clear();
	m_Drunk = m_Wanted = m_Sway = 0.0f;
	m_Since = m_NextSearch = Clock::time_point();
}

const Vector *VrRadio::GetOrigin(const void *entity) const
{
	for (const Shown *shown : { &m_Radio, &m_Bottles[0], &m_Bottles[1] })
	{
		if (entity && shown->entity.load() == entity)
			return &shown->origin;
	}
	return nullptr;
}

const QAngle *VrRadio::GetAngles(const void *entity) const
{
	for (const Shown *shown : { &m_Radio, &m_Bottles[0], &m_Bottles[1] })
	{
		if (entity && shown->entity.load() == entity)
			return &shown->angles;
	}
	return nullptr;
}

bool VrRadio::Grab(VR &vr, Game &game, int handIndex)
{
	if (!m_IsEnabled || m_Place == LeftHand || m_Place == RightHand)
		return false;
	float palm[3];
	ToWorld(vr, vr.m_Grab.GetHand(handIndex).palm, palm);
	if (m_Place == Shoulder)
	{
		const float middle[3] = { m_Radio.origin.x, m_Radio.origin.y, m_Radio.origin.z + 10.0f };
		if (Distance(middle, palm) > RadioReach)
			return false;
		m_Place = handIndex;
	}
	else
	{
		if (!m_WorldIndex)
			return false;
		const float middle[3] = { m_WorldPlace[0], m_WorldPlace[1], m_WorldPlace[2] + 10.0f };
		const float below = palm[2] - middle[2];
		const bool isUnder = below > 0.0f && below < 40.0f && std::hypot(middle[0] - palm[0], middle[1] - palm[1]) < 12.0f;
		if (Distance(middle, palm) > RadioReach && !isUnder)
			return false;
		char call[96];
		snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.TakeRadio,%d)", m_WorldIndex);
		vr.m_Grab.CallScript(game, call);
		m_Place = handIndex;
		m_WorldIndex = 0;
		m_Radio.entity = nullptr;
		m_Radio.index = 0;
		m_TakenAt = Clock::now();
		Game::logMsg("[Radio] taken");
	}
	m_WasTrigger = true; // not on by accident
	m_HasSkipped = true;
	vr.m_Grab.Vibrate(handIndex, 0.06f, 0.8f);
	return true;
}

// Hangs from the hand by its handle, or stands on the shoulder
void VrRadio::PoseRadio(VR &vr)
{
	if (m_Place == World)
		return;
	float along[3], place[3];
	if (m_Place == Shoulder)
	{
		const float side = m_IsLeftShoulder ? -1.0f : 1.0f;
		const float bottom[3] = { ShoulderPlace[0] * side, ShoulderPlace[1], ShoulderPlace[2] };
		const float ahead[3] = { ShoulderPlace[0] * side, ShoulderPlace[1], ShoulderPlace[2] - 0.5f };
		float tracking[3], front[3], frontWorld[3];
		vr.m_Grab.GetBody().FromLocal(bottom, tracking);
		vr.m_Grab.GetBody().FromLocal(ahead, front);
		ToWorld(vr, tracking, place);
		ToWorld(vr, front, frontWorld);
		for (int row = 0; row < 3; ++row)
			along[row] = frontWorld[row] - place[row];
	}
	else
	{
		ToWorld(vr, vr.m_Grab.GetHand(m_Place).palm, place);
		GetThumb(vr, m_Place, along);
		place[2] -= RadioHandle;
	}
	const float flat = std::hypot(along[0], along[1]);
	if (flat > 0.05f)
	{
		// Its width goes along y, x is where the speakers are: away from the head
		const float turn = m_Place == Shoulder && m_IsLeftShoulder ? 180.0f : 0.0f;
		m_Radio.angles = QAngle(0.0f, std::atan2(along[1], along[0]) * 57.29578f - 90.0f + turn, 0.0f);
	}
	m_Radio.origin = Vector(place[0], place[1], place[2]);
}

void VrRadio::UpdateRadio(VR &vr, Game &game, Clock::time_point now)
{
	// The one the script has made for the hand, or one that stands around
	if (now > m_NextSearch || (m_Place != World && !m_Radio.index))
	{
		m_NextSearch = now + std::chrono::milliseconds(600);
		const float here[3] = { vr.m_HmdPosAbs.x, vr.m_HmdPosAbs.y, vr.m_HmdPosAbs.z };
		float nearest = 4000.0f;
		const int before = m_WorldIndex;
		if (m_Place == World)
			m_WorldIndex = 0;
		const int last = m_Place != World && m_Radio.index ? 0 : std::min(game.m_ClientEntityList->GetHighestEntityIndex(), 2047);
		for (int i = 1; i <= last; ++i)
		{
			if (!IsProp(i, m_Place == World))
				continue;
			const void *entity = game.m_ClientEntityList->GetClientEntity(i);
			const char *name = GetModelName(entity);
			if (!name || !HasSeparators(name, RadioModel))
				continue;
			if (m_Place != World)
			{
				m_Radio.index = i;
				PoseRadio(vr);
				m_Radio.entity = entity;
				break;
			}
			// The one that plays stays the one
			const float distance = m_IsOn && i == before ? 0.0f : Distance(reinterpret_cast<const float *>(static_cast<const char *>(entity) + OriginOffset), here);
			if (distance < nearest)
			{
				nearest = distance;
				m_WorldIndex = i;
			}
		}
	}

	if (m_Place == World)
	{
		const void *entity = m_WorldIndex ? game.m_ClientEntityList->GetClientEntity(m_WorldIndex) : nullptr;
		if (entity)
			memcpy(m_WorldPlace, static_cast<const char *>(entity) + OriginOffset, sizeof(m_WorldPlace));
		else if (m_WorldIndex)
			m_WorldIndex = 0;
	}
	else
	{
		const void *entity = m_Radio.index ? game.m_ClientEntityList->GetClientEntity(m_Radio.index) : nullptr;
		if ((m_Radio.index && entity != m_Radio.entity.load()) || (!m_Radio.index && now - m_TakenAt > std::chrono::seconds(3)))
		{
			Game::logMsg("[Radio] is gone");
			m_Radio.entity = nullptr;
			m_Radio.index = 0;
			m_Place = World;
			m_IsOn = false;
		}
		PoseRadio(vr);
	}

	if (m_Place == LeftHand || m_Place == RightHand)
	{
		const int handIndex = m_Place;
		const VrGrab::HandState &grab = vr.m_Grab.GetHand(handIndex);
		// A short pull switches it on and off, a long one plays the next song
		const bool isPulled = grab.isTriggerPressed;
		if (isPulled && !m_WasTrigger)
		{
			m_TriggerSince = now;
			m_HasSkipped = false;
		}
		if (isPulled && !m_HasSkipped && m_IsOn && now - m_TriggerSince > std::chrono::milliseconds(550))
		{
			m_HasSkipped = true;
			GetPlayer().Skip();
			vr.m_Grab.Vibrate(handIndex, 0.05f, 0.9f);
		}
		if (!isPulled && m_WasTrigger && !m_HasSkipped)
		{
			m_IsOn = !m_IsOn;
			vr.m_Grab.Vibrate(handIndex, 0.04f, 0.7f);
			Hooks::PlayGunSound("buttons/button17.wav", 0.5f);
			Game::logMsg("[Radio] %s", m_IsOn ? "on" : "off");
		}
		m_WasTrigger = isPulled;

		if (grab.released)
		{
			float local[3];
			vr.m_Grab.GetBody().ToLocal(grab.palm, local);
			const bool isAtShoulder = std::fabs(local[0]) > 0.07f && std::fabs(local[0]) < 0.50f && local[1] > -0.16f && local[2] > -0.38f && local[2] < 0.35f;
			if (isAtShoulder && Length(grab.velocity) < 1.2f)
			{
				m_IsLeftShoulder = local[0] < 0.0f;
				m_Place = Shoulder;
				vr.m_Grab.Vibrate(handIndex, 0.06f, 0.6f);
				Game::logMsg("[Radio] on the shoulder");
			}
			else
			{
				float thrown[3];
				const HandMatrix &m = vr.m_TrackingToWorld;
				for (int row = 0; row < 3; ++row)
					thrown[row] = m.m[row][0] * grab.velocity[0] + m.m[row][1] * grab.velocity[1] + m.m[row][2] * grab.velocity[2];
				char call[200];
				snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.DropRadio,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f)",
					m_Radio.origin.x, m_Radio.origin.y, m_Radio.origin.z, m_Radio.angles.y, thrown[0], thrown[1], thrown[2]);
				vr.m_Grab.CallScript(game, call);
				m_WorldPlace[0] = m_Radio.origin.x;
				m_WorldPlace[1] = m_Radio.origin.y;
				m_WorldPlace[2] = m_Radio.origin.z;
				m_Radio.entity = nullptr;
				m_Radio.index = 0;
				m_Place = World;
				m_NextSearch = now + std::chrono::milliseconds(150);
				Game::logMsg("[Radio] put down");
			}
		}
	}

	const float here[3] = { vr.m_HmdPosAbs.x, vr.m_HmdPosAbs.y, vr.m_HmdPosAbs.z };
	const float distance = m_Place == World ? Distance(m_WorldPlace, here) : 0.0f;
	const float closeness = std::clamp(1.0f - distance / 1500.0f, 0.0f, 1.0f);
	GetPlayer().Set(m_IsOn, 0.62f * closeness * closeness * m_Volume);
	if (m_IsOn && now > m_NextNoise)
	{
		m_NextNoise = now + std::chrono::milliseconds(2500);
		const float *place = m_Place == World ? m_WorldPlace : here;
		char call[140];
		snprintf(call, sizeof(call), "script ::L4D2VR.Run(::L4D2VR.RadioNoise,%.1f,%.1f,%.1f,%d)", place[0], place[1], place[2], m_Place == World ? 0 : 1);
		vr.m_Grab.CallScript(game, call);
	}
}

// The script holds it like every other thing, here it's only shown in the hand
void VrRadio::UpdateBottle(VR &vr, Game &game, int handIndex, Clock::time_point now)
{
	Shown &bottle = m_Bottles[handIndex];
	const VrGrab::HandState &grab = vr.m_Grab.GetHand(handIndex);
	if (!m_CanDrink || !vr.m_Life.IsReaching(handIndex) || !vr.m_IsControllerTracked[handIndex])
	{
		bottle.entity = nullptr;
		bottle.index = 0;
		m_SipSince[handIndex] = Clock::time_point();
		return;
	}
	float palm[3], neck[3];
	ToWorld(vr, grab.palm, palm);
	GetThumb(vr, handIndex, neck);
	if (!bottle.index)
	{
		if (now < m_NextBottleSearch[handIndex])
			return;
		m_NextBottleSearch[handIndex] = now + std::chrono::milliseconds(120);
		float nearest = 15.0f;
		const int last = std::min(game.m_ClientEntityList->GetHighestEntityIndex(), 2047);
		const void *found = nullptr;
		for (int i = 1; i <= last; ++i)
		{
			if (!IsProp(i, true) || m_Bottles[1 - handIndex].index == i)
				continue;
			const void *entity = game.m_ClientEntityList->GetClientEntity(i);
			if (!entity || Distance(reinterpret_cast<const float *>(static_cast<const char *>(entity) + OriginOffset), palm) > nearest)
				continue;
			const char *name = GetModelName(entity);
			if (!name || !HasSeparators(name, "glassbottle") || HasSeparators(name, "chunk"))
				continue;
			nearest = Distance(reinterpret_cast<const float *>(static_cast<const char *>(entity) + OriginOffset), palm);
			bottle.index = i;
			found = entity;
		}
		if (!found)
			return;
		Game::logMsg("[Radio] a bottle in the hand");
		bottle.entity = found;
	}
	else if (game.m_ClientEntityList->GetClientEntity(bottle.index) != bottle.entity.load())
	{
		// Broken
		bottle.entity = nullptr;
		bottle.index = 0;
		return;
	}
	// Its neck is up, the fingers are around the lower half
	bottle.origin = Vector(palm[0] + neck[0] * 2.0f, palm[1] + neck[1] * 2.0f, palm[2] + neck[2] * 2.0f);
	const HandMatrix held = vr.GetHeldTransform(handIndex);
	float side[3] = { held.m[0][0], held.m[1][0], held.m[2][0] };
	const float width = std::max(Length(side), 1e-6f);
	QAngle::VectorAngles(Vector(side[0] / width, side[1] / width, side[2] / width), Vector(neck[0], neck[1], neck[2]), bottle.angles);

	HandMatrix head;
	memcpy(&head, &vr.m_Poses[vr::k_unTrackedDeviceIndex_Hmd].mDeviceToAbsoluteTracking, sizeof(head));
	float tracking[3], lips[3];
	for (int row = 0; row < 3; ++row)
		tracking[row] = head.m[row][0] * Lips[0] + head.m[row][1] * Lips[1] + head.m[row][2] * Lips[2] + head.m[row][3];
	ToWorld(vr, tracking, lips);
	const float opening[3] = { palm[0] + neck[0] * 9.5f, palm[1] + neck[1] * 9.5f, palm[2] + neck[2] * 9.5f };
	const bool isDrinking = Distance(opening, lips) < 6.5f && neck[2] < 0.45f && m_Sips[bottle.index] < NumSips;
	if (!isDrinking)
	{
		m_SipSince[handIndex] = Clock::time_point();
		return;
	}
	if (m_SipSince[handIndex] == Clock::time_point())
		m_SipSince[handIndex] = now;
	vr.m_Grab.Vibrate(handIndex, 0.02f, 0.12f);
	if (now - m_SipSince[handIndex] < std::chrono::milliseconds(900))
		return;
	m_SipSince[handIndex] = now;
	++m_Sips[bottle.index];
	m_Wanted = std::min(m_Wanted + 0.17f, 1.0f);
	vr.m_Grab.Vibrate(handIndex, 0.08f, 0.5f);
	vr.m_Grab.CallScript(game, "script ::L4D2VR.Run(::L4D2VR.Drink)");
	Game::logMsg("[Radio] drank, %d left, drunk %.2f", NumSips - m_Sips[bottle.index], m_Wanted);
}

// The world turns slowly to both sides, and the way with it. Not up and down, that makes sick.
void VrRadio::UpdateDrunk(VR &vr, float seconds)
{
	m_Drunk += (m_Wanted - m_Drunk) * std::min(seconds / 6.0f, 1.0f);
	m_Wanted = std::max(m_Wanted - seconds / 110.0f, 0.0f);
	m_Time = std::fmod(m_Time + seconds, 1000.0f);
	const float amount = m_Drunk * m_Drunk * 9.0f + m_Drunk * 2.5f;
	const float sway = amount < 0.05f ? 0.0f : amount * (0.65f * std::sin(m_Time * 0.75f) + 0.35f * std::sin(m_Time * 1.31f + 1.0f));
	vr.m_RotationOffset += sway - m_Sway;
	m_Sway = sway;
}

void VrRadio::Update(VR &vr, Game &game)
{
	const Clock::time_point now = Clock::now();
	const float seconds = std::min(std::chrono::duration<float>(now - m_LastUpdate).count(), 0.1f);
	m_LastUpdate = now;
	if (!vr.m_Grab.IsManaged())
	{
		if (m_IsOn)
			GetPlayer().Set(false, 0.0f);
		return;
	}
	if (m_Since == Clock::time_point())
		m_Since = now;
	if (m_IsEnabled && !m_HasScattered && now - m_Since > std::chrono::seconds(5))
	{
		m_HasScattered = true;
		vr.m_Grab.CallScript(game, "script ::L4D2VR.Run(::L4D2VR.PlaceRadio)");
	}
	if (m_IsEnabled)
		UpdateRadio(vr, game, now);
	for (int i = 0; i < 2; ++i)
		UpdateBottle(vr, game, i, now);
	UpdateDrunk(vr, seconds);
}
