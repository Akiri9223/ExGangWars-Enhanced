#include "OriginalWar.h"

#include "Config.h"
#include "GameTypes.h"
#include "Log.h"
#include "RadarManager.h"
#include "ZoneManager.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdint>

#include "RawPatch.h"
#include "safetyhook.hpp"

#include "CGangWars.h"
#include "CStats.h"
#include "enums/eGangID.h"
#include "enums/eStats.h"

namespace exgw
{

GangPatchInfo g_gangPatchInfo[10]{};

namespace
{

bool g_installed = false;
bool g_blockNewCJWarStart = false;
safetyhook::InlineHook* g_canPlayerStartAGangWarHereHook = nullptr;

bool IsZoneInfoEnabledByManager(const CZoneInfo* zoneInfo)
{
    const ZoneManager& zones = ZoneManager::Get();
    if (!zones.IsReady() || zoneInfo == nullptr || ZoneInfos == nullptr || TotalZoneInfos <= 0)
        return true;

    const uintptr_t address = reinterpret_cast<uintptr_t>(zoneInfo);
    const uintptr_t base = reinterpret_cast<uintptr_t>(ZoneInfos);
    if (address < base)
        return true;

    const uintptr_t offset = address - base;
    if (offset % sizeof(RawZoneInfo) != 0)
        return true;

    const size_t index = offset / sizeof(RawZoneInfo);
    if (index >= static_cast<size_t>(TotalZoneInfos))
        return true;

    if (!zones.IsKnownInfoIndex(static_cast<int>(index)))
        return true;

    return zones.IsEnabledInfoIndex(static_cast<int>(index));
}

// The game's CJ-war start predicate is used both for player-provoked wars and
// for map colouring. Only Enhanced-enabled zones (the 53 vanilla CJ-war
// territories plus explicit [EnhancedZones] entries) may pass it.
bool __cdecl HookedCanPlayerStartAGangWarHere(CZoneInfo* zoneInfo)
{
    const bool originalResult = g_canPlayerStartAGangWarHereHook &&
        g_canPlayerStartAGangWarHereHook->unsafe_ccall<bool, CZoneInfo*>(zoneInfo);
    return originalResult && IsZoneInfoEnabledByManager(zoneInfo);
}

// This function needs to remove its parameter from the stack by itself.
int32_t __stdcall PickDefensiveGang(RawZoneInfo* pZone)
{
    int32_t currentStrongestGang = -1;
    int32_t strongestGangStrength = -1;

    for (int32_t i = 0; i < kNumGangs; ++i)
    {
        if (g_gangPatchInfo[i].canFightWith && pZone->gangStrength[i] > strongestGangStrength)
        {
            strongestGangStrength = pZone->gangStrength[i];
            currentStrongestGang = i;
        }
    }

    // Should never be -1, but default to Ballas as the original mod does.
    return currentStrongestGang != -1 ? currentStrongestGang : 0;
}

// This function needs to remove its parameter from the stack by itself.
bool __stdcall CanNotPedtypeBeProvoked(int32_t nPedType)
{
    if (nPedType >= 7 && nPedType <= 16)
        return g_gangPatchInfo[nPedType - 7].canFightWith == false;

    return true;
}

int32_t GetRivalGangsTotalDensity(uint32_t zoneInfoIndex)
{
    // Non-enabled native gang areas (San Fierro and the four Aztecas mission
    // areas) must not act as attackers/defenders in the original CJ war system
    // unless explicitly enabled through INI.
    if (ZoneManager::Get().IsReady() &&
        ZoneManager::Get().IsKnownInfoIndex(static_cast<int>(zoneInfoIndex)) &&
        !ZoneManager::Get().IsEnabledInfoIndex(static_cast<int>(zoneInfoIndex)))
    {
        return 0;
    }

    int32_t totalStrength = 0;
    const int capacity = GetZoneArrayCapacity();
    const auto info = std::min<uint32_t>(
        zoneInfoIndex, static_cast<uint32_t>(capacity - 1));
    for (int32_t i = 0; i < kNumGangs; ++i)
    {
        if (g_gangPatchInfo[i].canFightWith)
            totalStrength += ZoneInfos[info].gangStrength[i];
    }
    return totalStrength;
}

void __cdecl HookedFillZonesWithGangColours(bool disableColours)
{
    RadarManager::FillZonesWithGangColours(disableColours);
}

void __cdecl UpdateTerritoryUnderControlPercentage()
{
    std::pair<uint8_t, int32_t> zonesForGang[kNumGangs];
    int32_t totalTerritories = 0;

    uint8_t index = 0;
    for (auto& it : zonesForGang)
        it.first = index++;

    const int navCount = std::clamp<int>(
        TotalNavigationZones, 0, GetZoneArrayCapacity());
    for (int32_t i = 0; i < navCount; ++i)
    {
        const uint32_t infoIndex = NavigationZones[i].zoneInfoIndex;
        if (infoIndex == 0 || infoIndex >= static_cast<uint32_t>(TotalZoneInfos))
            continue;

        bool countMe = false;
        for (uint32_t j = 0; j < kNumGangs; ++j)
        {
            if ((j == 1 || g_gangPatchInfo[j].canFightWith) &&
                ZoneInfos[infoIndex].gangStrength[j] != 0)
            {
                countMe = true;
                break;
            }
        }

        if (!countMe)
            continue;

        if (ZoneManager::Get().IsReady() &&
            ZoneManager::Get().IsKnownInfoIndex(static_cast<int>(infoIndex)) &&
            !ZoneManager::Get().IsEnabledInfoIndex(static_cast<int>(infoIndex)))
        {
            continue;
        }

        uint8_t popularity[kNumGangs]{};
        for (uint8_t j = 0; j < kNumGangs; ++j)
        {
            popularity[j] = (j == 1 || g_gangPatchInfo[j].canFightWith)
                ? ZoneInfos[infoIndex].gangStrength[j]
                : 0;
        }

        const auto it = std::max_element(std::begin(popularity), std::end(popularity));
        zonesForGang[std::distance(std::begin(popularity), it)].second++;
        ++totalTerritories;
    }

    CStats::SetStatValue(STAT_TERRITORIES_HELD, static_cast<float>(zonesForGang[1].second));
    CStats::SetStatValue(STAT_HIGHEST_NUMBER_OF_TERRITORIES_HELD,
        std::max(static_cast<float>(zonesForGang[1].second),
                 CStats::GetStatValue(STAT_HIGHEST_NUMBER_OF_TERRITORIES_HELD)));

    if (totalTerritories != 0)
    {
        CGangWars::TerritoryUnderControlPercentage =
            static_cast<float>(zonesForGang[1].second) / static_cast<float>(totalTerritories);

        std::partial_sort(std::begin(zonesForGang), std::begin(zonesForGang) + 3,
            std::end(zonesForGang),
            [](const auto& left, const auto& right) {
                if (right.second < left.second) return true;
                if (left.second < right.second) return false;
                if (left.first == 1) return true;
                if (right.first == 1) return false;
                return left.first < right.first;
            });

        CGangWars::GangRatings[0] = zonesForGang[0].first;
        CGangWars::GangRatings[1] = zonesForGang[1].first;
        CGangWars::GangRatings[2] = zonesForGang[2].first;
        CGangWars::GangRatingStrength[0] = zonesForGang[0].second;
        CGangWars::GangRatingStrength[1] = zonesForGang[1].second;
        CGangWars::GangRatingStrength[2] = zonesForGang[2].second;
    }
    else
    {
        CGangWars::TerritoryUnderControlPercentage = 0.0f;
    }
}

void InstallCJWarStartHook()
{
    auto hook = safetyhook::InlineHook::create(
        reinterpret_cast<void*>(static_cast<uintptr_t>(0x443F80)),
        reinterpret_cast<void*>(&HookedCanPlayerStartAGangWarHere));
    if (!hook)
    {
        Log("ERROR failed to install CJ war zone eligibility hook (error=%d)",
            static_cast<int>(hook.error().type));
        return;
    }

    g_canPlayerStartAGangWarHereHook =
        new safetyhook::InlineHook(std::move(*hook));
    Log("CJ war zone eligibility hook installed");
}

void Patch_SA_10()
{
    InjectCall(0x572440, reinterpret_cast<void*>(&HookedFillZonesWithGangColours), true);
    InjectCall(0x44665D, reinterpret_cast<void*>(&UpdateTerritoryUnderControlPercentage));

    // cmp eax, 1 \ jz loc_4463EC
    NopBytes(0x446272, 4);
    PatchValue<uint8_t>(0x446278, 1);
    PatchValue<uint8_t>(0x44627A, 0x84);

    // push edx \ call CanNotPedtypeBeProvoked \ test al, al
    PatchValue<uint8_t>(0x443968, 0x52);
    PatchValue<uint16_t>(0x44396E, 0xC084);
    InjectCall(0x443969, reinterpret_cast<void*>(&CanNotPedtypeBeProvoked));

    // Allow defensive gang wars in entire state.
    PatchValue<uint16_t>(0x443B9D, 0x65EB);

    // push edx \ push ebx \ call GetRivalGangsTotalDensity \ ...
    PatchValue<uint16_t>(0x443B55, 0x5352);
    InjectCall(0x443B55 + 2, reinterpret_cast<void*>(&GetRivalGangsTotalDensity));
    PatchValue<uint32_t>(0x443B55 + 7, 0x5A04C483);
    PatchValue<uint32_t>(0x443B55 + 11, 0x8311DB6B);
    PatchValue<uint32_t>(0x443B55 + 15, 0x909014F8);
    NopBytes(0x443B55 + 19, 3);

    // lea edx, CTheZones::ZoneInfoArray[ebx] \ push edx \ call PickDefensiveGang
    PatchValue<uint16_t>(0x443C3B, 0x938D);
    PatchValue<uint8_t>(0x443C65, 0x52);
    NopBytes(0x443C6B, 2);
    InjectCall(0x443C66, reinterpret_cast<void*>(&PickDefensiveGang));

    // mov ecx, CustomGangInfo.nBlipIndex[ecx*8] \ push ecx
    PatchValue<uint16_t>(0x4443EB, 0x0C8B);
    PatchValue<uint8_t>(0x4443ED, 0xCD);
    PatchValue<void*>(0x4443EE, &g_gangPatchInfo->attackBlip);
    PatchValue<uint8_t>(0x4443F2, 0x51);
    PatchValue<uint16_t>(0x4443F3, 0x0DEB);

    // mov edx, CustomGangInfo.nColour[eax*8]
    NopBytes(0x44438C, 6);
    NopBytes(0x4443B0, 3);
    PatchValue<uint16_t>(0x444399, 0x148B);
    PatchValue<uint8_t>(0x44439B, 0xC5);
    PatchValue<void*>(0x44439C, &g_gangPatchInfo->red);
    PatchValue<uint16_t>(0x4443A0, 0x09EB);
}

} // namespace

void OriginalWar::SyncFromConfig()
{
    const auto& config = ConfigManager::Get();
    for (int i = 0; i < kNumGangs; ++i)
    {
        g_gangPatchInfo[i].canFightWith = config.gangs[i].canFightWith;
        g_gangPatchInfo[i].showOnMap = config.gangs[i].showOnMap;
        g_gangPatchInfo[i].red = config.gangs[i].r;
        g_gangPatchInfo[i].green = config.gangs[i].g;
        g_gangPatchInfo[i].blue = config.gangs[i].b;
        g_gangPatchInfo[i].attackBlip = config.gangs[i].attackBlip;
    }
}

bool OriginalWar::Install()
{
    if (g_installed)
        return true;

    SyncFromConfig();

    const GameExecutable executable = DetectGameExecutable();
    const uintptr_t moduleBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    Log("Original CJ war: detected executable=%d moduleBase=0x%X",
        static_cast<int>(executable), static_cast<unsigned>(moduleBase));

    // The ExGangWars patch table uses absolute 0x400000-based addresses. Refuse
    // to write anything if the executable was relocated or is not 1.0 US.
    if (executable != GameExecutable::SA10US || moduleBase != 0x400000)
    {
        Log("Original CJ war: unsupported executable or image base (expected 1.0 US at 0x400000), "
            "patches NOT installed");
        return false;
    }

    Patch_SA_10();
    InstallCJWarStartHook();
    g_installed = true;
    Log("Original CJ war: ExGangWars 1.2 patches applied (1.0 US)");
    return true;
}

bool OriginalWar::IsInstallSupported()
{
    return g_installed;
}

bool OriginalWar::IsCJWarActive()
{
    return CGangWars::State != NOT_IN_WAR || CGangWars::State2 != NO_ATTACK;
}

void OriginalWar::RefreshMapColours()
{
    if (g_installed)
        RadarManager::FillZonesWithGangColours(false);
}

void OriginalWar::RefreshTerritoryStats()
{
    if (g_installed)
        UpdateTerritoryUnderControlPercentage();
}

bool OriginalWar::BlockNewCJWarStart(bool block)
{
    const bool previous = g_blockNewCJWarStart;
    g_blockNewCJWarStart = block;
    return previous;
}

bool OriginalWar::IsNewCJWarBlocked()
{
    return g_blockNewCJWarStart;
}

} // namespace exgw
