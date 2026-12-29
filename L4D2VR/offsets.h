#pragma once
#include "sigscanner.h"
#include "game.h"


struct Offset
{
    std::string moduleName;
    int offset;
    int address;
    std::string signature;
    int sigOffset;

    Offset(std::string moduleName, int currentOffset, std::string signature, int sigOffset = 0)
    {
        this->moduleName = moduleName;
        this->offset = currentOffset;
        this->signature = signature;
        this->sigOffset = sigOffset;

        int newOffset = SigScanner::VerifyOffset(moduleName, currentOffset, signature, sigOffset);
        if (newOffset > 0)
        {
            this->offset = newOffset;
        }
            
        if (newOffset == -1)
        {
            Game::errorMsg(("Signature not found: " + signature).c_str());
            return;
        }

        this->address = (uintptr_t)GetModuleHandle(moduleName.c_str()) + this->offset;
    }
};

class Offsets
{
public:
    Offset RenderView =                  { "client.dll", 0x1D6C30, "55 8B EC 81 EC ? ? ? ? 53 56 57 8B D9" };
    Offset g_pClientMode =               { "client.dll", 0x228351, "89 04 B5 ? ? ? ? E8", 3 };
    Offset DispatchParticleEffect =      { "client.dll", 0x14F940, "55 8B EC 8B 45 08 50 E8 ? ? ? ? 8B 4D 1C 8B 55 18 51 8B 4D 14 52 8B 55 10 51 8B 4D 0C 52 51 50 E8 ? ? ? ? 83 C4 1C 5D C3" };
    Offset CreateTracer =                { "client.dll", 0x1ACB40, "55 8B EC 83 EC 60 53 0F 57 C0 F3 0F 10 0D ? ? ? ? 33 C0 F3 0F 11 45 B8 F3 0F 11 45 BC F3 0F 11 45 C0 F3 0F 11 45 C4 F3 0F 11 45 C8 F3 0F 11 45 CC F3 0F 11 45 DC F3 0F 11 45 E0" };
    Offset CreateParticle =              { "client.dll", 0x152290, "55 8B EC 56 57 8B 7D 08 8B F1 8B 0D ? ? ? ? 57 E8 ? ? ? ? 85 C0 75 17 57 68 ? ? ? ? FF 15 ? ? ? ? 83 C4 08 33 C0 5F 5E 5D C2 1C 00 8B 4D 20" };
    Offset CreateParticleByIndex =       { "client.dll", 0x152240, "55 8B EC 8B 45 08 56 8B F1 8B 0D ? ? ? ? 50 E8 ? ? ? ? 85 C0 75 05 5E 5D C2 1C 00 8B 4D 20" };
    Offset CalcViewModelView =           { "client.dll", 0x287270, "55 8B EC 83 EC 48 A1 ? ? ? ? 33 C5 89 45 FC 8B 45 10 8B 10" };
    Offset ClientFireTerrorBullets =     { "client.dll", 0x2F4350, "55 8B EC 81 EC ? ? ? ? A1 ? ? ? ? 33 C5 89 45 FC 8B 45 08 8B 4D 10"};
    Offset WriteUsercmdDeltaToBuffer =   { "client.dll", 0x134790, "55 8B EC 83 EC 60 0F 57 C0 8B 55 0C" };
    Offset WriteUsercmd =                { "client.dll", 0x1AAD50, "55 8B EC A1 ? ? ? ? 83 78 30 00 53 8B 5D 10 56 57" };
    Offset g_pppInput =                  { "client.dll", 0xA8A22, "8B 0D ? ? ? ? 8B 01 8B 50 58 FF E2", 2 };
    Offset AdjustEngineViewport =        { "client.dll", 0x31A890, "55 8B EC 8B 0D ? ? ? ? 85 C9 74 17" };
    Offset TestMeleeSwingClient =        { "client.dll", 0x30C040, "55 8B EC 81 EC ? ? ? ? A1 ? ? ? ? 33 C5 89 45 FC 53 56 8B 75 08 57 8B D9 E8 ? ? ? ? 8B" };
    Offset GetMeleeWeaponInfoClient =    { "client.dll", 0x30B570, "8B 81 ? ? ? ? 50 B9 ? ? ? ? E8 ? ? ? ? C3" };
    Offset IsSplitScreen =               { "client.dll", 0x1B2A60, "33 C0 83 3D ? ? ? ? ? 0F 9D C0" };
    Offset PrePushRenderTarget =         { "client.dll", 0xA8C80, "55 8B EC 8B C1 56 8B 75 08 8B 0E 89 08 8B 56 04 89" };

    Offset ServerFireTerrorBullets =     { "server.dll", 0x3C3FC0, "55 8B EC 81 EC ? ? ? ? A1 ? ? ? ? 33 C5 89 45 FC 8B 45 08 8B 4D 10" };
    Offset ReadUserCmd =                 { "server.dll", 0x205100, "55 8B EC 53 8B 5D 10 56 57 8B 7D 0C 53" };
    Offset ProcessUsercmds =             { "server.dll", 0xEF710, "55 8B EC B8 ? ? ? ? E8 ? ? ? ? A1 ? ? ? ? 33 C5 89 45 FC 8B 45 0C 8B 55 08" };
    Offset CBaseEntity_entindex =        { "server.dll", 0x25390, "8B 41 28 85 C0 75 01 C3 8B 0D ? ? ? ? 2B 41 58 C1 F8 04 C3 CC CC CC CC CC CC CC CC CC CC CC 55"};
    Offset TestMeleeSwingServer =        { "server.dll", 0x3E79E0, "24 FF D2 5B 5F 5E C3", 20};
    Offset DoMeleeSwingServer =          { "server.dll", 0x3E84C0, "55 8B EC 83 EC 3C 53 56 8B F1 E8 ? ? ? ? 8B D8 85" };
    Offset StartMeleeSwingServer =       { "server.dll", 0x3E8780, "55 8B EC 53 56 8B F1 8B 86 ? ? ? ? 50 B9 ? ? ? ? E8 ? ? ? ? 8B" };
    Offset PrimaryAttackServer =         { "server.dll", 0x3E8AB0, "56 57 8B F1 E8 ? ? ? ? 8B F8 85 FF 0F 84 ? ? ? ? 8B 87 ? ? ? ? 83 F8 FF" };
    Offset ItemPostFrameServer =         { "server.dll", 0x3E8BA0, "56 57 8B F1 E8 ? ? ? ? 8B CE E8 ? ? ? ? 8B F8 85 FF 0F 84 ? ? ? ? 53" };
    Offset StartLagCompensation =        { "server.dll", 0x187C60, "55 8B EC 83 EC 64 53 33 C0 56 89 4D F8 57 83 C1 04 89 45 9C" };
    Offset PlayerCurrentCommand =        { "server.dll", 0x1880CC, "8B 9F ? ? ? ? 89 5D EC 85 DB 75 0E 68", 2 };
    Offset PlayerItemPostFrameServer =   { "server.dll", 0x7D680, "55 8B EC 83 EC 10 53 56 8B F1 8B 06 8B 90 34 02 00 00 57 FF D2 8B D8 8B 06 8B 90 30 02 00 00 8D 4D F0 51 8B CE FF D2 89 45 FC 33 FF" };
    Offset GetPrimaryAttackActivity =    { "server.dll", 0x3E7630, "55 8B EC 53 8B 5D 08 56 57 8B BB ? ? ? ?" };
    Offset GetActiveWeapon =             { "server.dll", 0x464F0, "55 8B EC 8B 45 0C 56 8B 75 08 50 56 E8 ? ? ? ? 84 C0 74 47 8B", -64 };
    Offset GetMeleeWeaponInfo =          { "server.dll", 0x3E67D0, "8B 81 ? ? ? ? 50 B9 ? ? ? ? E8 ? ? ? ? C3" };
    Offset EyePosition =                 { "server.dll", 0x6D610, "55 8B EC 56 8B F1 8B 86 ? ? ? ? C1 E8 0B A8 01 74 05 E8 ? ? ? ? 8B 45 08 F3" };

    // CTerrorGun::Reload and the shotguns' one, in both modules
    Offset ReloadServer =                { "server.dll", 0x3E8930, "55 8B EC 83 EC 08 53 56 8B F1 E8 ? ? ? ? 8B D8 85 DB 0F 84 ? ? ? ? 8B 83 ? ? ? ? 83 F8 FF 74 29 8B 15" };
    Offset ReloadShotgunServer =         { "server.dll", 0x3C3060, "55 8B EC 83 EC 08 56 57 8B F1 E8 ? ? ? ? 8B F8 85 FF 0F 84 ? ? ? ? 8B 87 ? ? ? ? A8 01 0F 85 ? ? ? ? A9 00 08 00 00 0F 85" };
    Offset ReloadClient =                { "client.dll", 0x30C220, "56 57 8B F1 E8 ? ? ? ? 8B F8 85 FF 0F 84 ? ? ? ? 8B 87 ? ? ? ? 83 F8 FF 74 29 8B 15" };
    Offset ReloadShotgunClient =         { "client.dll", 0x2F1DB0, "55 8B EC 51 56 57 8B F1 E8 ? ? ? ? 8B F8 85 FF 0F 84 ? ? ? ? 8B 87 ? ? ? ? A8 01 0F 85" };

    // CGameMovement::LadderMove in both modules
    Offset LadderMoveClient =            { "client.dll", 0x104420, "55 8B EC 81 EC C0 00 00 00 A1 ? ? ? ? 33 C5 89 45 FC 56 8B F1 8B 46 04 80 B8 44 01 00 00 08 75" };
    Offset LadderMoveServer =            { "server.dll", 0xFBA20, "55 8B EC 81 EC C0 00 00 00 A1 ? ? ? ? 33 C5 89 45 FC 56 8B F1 8B 46 04 80 B8 72 01 00 00 08 75" };
    // DispatchParticleEffect with the name of an attachment
    Offset DispatchParticleAttached =    { "client.dll", 0x150A60, "55 8B EC 53 56 8B 75 10 57 83 CF FF 85 F6 74 53 8B 06 8B 90 A8 00 00 00 8B CE FF D2 85 C0 74 43" };

    // What CTerrorPlayer::PlayerRunCommand calls when a ladder is reached and left
    Offset MountLadder =                 { "server.dll", 0x316110, "56 68 ? ? ? ? 8B F1 E8 ? ? ? ? 8B CE E8 ? ? ? ? 6A 00 8B CE E8 ? ? ? ? 8B CE E8 ? ? ? ? 50 E8 ? ? ? ? 83 C4 04 84 C0 74 20 8B CE" };
    Offset LeaveLadder =                 { "server.dll", 0x2FC430, "56 8B F1 E8 ? ? ? ? 50 E8 ? ? ? ? 83 C4 04 84 C0 74 56 8B CE E8 ? ? ? ? 85 C0 74 4B" };
    // Of C_TerrorGun, whether the player sees it in his hands
    Offset ShowsWeapon =                 { "client.dll", 0x30F890, "55 8B EC 56 8B 75 08 57 8B F9 85 F6 0F 84 ? ? ? ? 80 BE 47 01 00 00 00 75 1B 80 BE A9 1E 00 00 00" };
    // The same in the server. Without it nothing can be drawn there.
    Offset ShowsWeaponServer =           { "server.dll", 0x3ED930, "55 8B EC 56 8B 75 08 57 8B F9 85 F6 0F 84 ? ? ? ? 8B 06 8B 90 E4 07 00 00 8B CE FF D2 84 C0 74 14 8B CF E8 ? ? ? ? 83 B8 94 08 00 00 00" };
    // CBaseCombatWeapon::SetWeaponVisible, with the viewmodel
    Offset SetWeaponVisible =            { "server.dll", 0x4F3E0, "55 8B EC 53 56 8B F1 8B 86 E8 13 00 00 33 DB 57 83 F8 FF 74 56 8B 15 ? ? ? ? 8B C8 81 E1 FF 0F 00 00" };
    // C_BaseEntity::UpdateVisibility
    Offset UpdateVisibility =            { "client.dll", 0x488F0, "55 8B EC 83 EC 2C A1 ? ? ? ? 33 C5 89 45 FC 57 8B F9 8B 8F 60 01 00 00 8D 87 60 01 00 00 89 4D D4" };
    // CClientShadowMgr::ComputeShadowDepthTextures
    Offset ShadowDepth =                 { "client.dll", 0xCD610, "55 8B EC 81 EC 18 09 00 00 A1 ? ? ? ? 33 C5 89 45 FC 8B 45 08 53 56 8B F1 8B 0D ? ? ? ? 33 DB" };
    // CBaseEntity::TakeDamage
    Offset TakeDamage =                  { "server.dll", 0x55C60, "55 8B EC 83 EC 6C 57 8B F9 8B 0D ? ? ? ? 85 C9 0F 84 ? ? ? ? 8B 11 56 8B 75 08 8B 46 48 50" };
    // CFlashlightEffect::UpdateLight
    Offset UpdateFlashlight =            { "client.dll", 0xEE8A0, "55 8B EC 81 EC 00 01 00 00 A1 ? ? ? ? 33 C5 89 45 FC 8B 45 10 8B 55 18 53 8B 5D 0C 56 8B F1 8B 4D 14" };

    Offset AnimatingDrawModel =          { "client.dll", 0x2BCE0, "55 8B EC 83 EC 24 A1 ? ? ? ? 89 4D FC 33 C9 89 4D EC 89 4D F0 39 48 08 74 37 8B 40 08 68" };

    Offset FindUseEntity =               { "server.dll", 0x34E8B0, "55 8B EC B8 80 13 00 00 E8 ? ? ? ? A1 ? ? ? ? 33 C5 89 45 FC 0F 57 C9 F3 0F 10 45 0C 0F 2F C8 F3 0F 10 55 08" };

    Offset GetRenderTarget =             { "materialsystem.dll", 0x2CD30, "83 79 4C 00" };
    Offset Viewport =                    { "materialsystem.dll", 0x2E010, "55 8B EC 83 EC 28 8B C1" };
    Offset GetViewport =                 { "materialsystem.dll", 0x2D240, "55 8B EC 8B 41 4C 8B 49 40 8D 04 C0 83 7C 81 ? ?" };
    Offset PushRenderTargetAndViewport = { "materialsystem.dll", 0x2D5F0, "55 8B EC 83 EC 24 8B 45 08 8B 55 10 89" };
    Offset PopRenderTargetAndViewport =  { "materialsystem.dll", 0x2CE80, "56 8B F1 83 7E 4C 00" };

    Offset DrawModelExecute =            { "engine.dll", 0xE05E0, "55 8B EC 81 EC ? ? ? ? A1 ? ? ? ? 33 C5 89 45 FC 8B 45 10 56 8B 75 08 57 8B" };
    Offset VGui_Paint =                  { "engine.dll", 0x115CE0, "55 8B EC E8 ? ? ? ? 8B 10 8B C8 8B 52 38" };
};