// ExGangWars Enhanced - GTA San Andreas ASI
// Based on ExGangWars by Silent (MIT License).

#include "plugin.h"
#include "common.h"
#include "CGame.h"
#include "CPlayerPed.h"
#include "CTimer.h"

#include <windows.h>

#include <cstdint>

#include "BattleManager.h"
#include "Config.h"
#include "DynamicWarManager.h"
#include "GameTypes.h"
#include "Log.h"
#include "OriginalWar.h"
#include "RadarManager.h"
#include "ZoneManager.h"

#include "safetyhook.hpp"

namespace exgw
{

namespace
{
safetyhook::InlineHook* g_zoneLoadHook = nullptr;
safetyhook::InlineHook* g_radarGangOverlayHook = nullptr;
bool g_rescanHookFailed = false;

void __cdecl HookedDrawRadarGangOverlay(bool inMenu)
{
    if (g_radarGangOverlayHook)
        g_radarGangOverlayHook->unsafe_ccall<void, bool>(inMenu);

    RadarManager::DrawDynamicWarOverlay(inMenu);
}

void InstallRadarGangOverlayHook()
{
    auto hook = safetyhook::InlineHook::create(
        reinterpret_cast<void*>(static_cast<uintptr_t>(0x586650)),
        reinterpret_cast<void*>(&HookedDrawRadarGangOverlay));
    if (!hook)
    {
        Log("ERROR failed to install CRadar::DrawRadarGangOverlay hook (error=%d)",
            static_cast<int>(hook.error().type));
        return;
    }

    g_radarGangOverlayHook = new safetyhook::InlineHook(std::move(*hook));
    Log("CRadar::DrawRadarGangOverlay hook installed");
}

void __cdecl HookedZonesLoad()
{
    // Geometry and ownership arrays are read from the save after the original
    // function returns. Defer our scan to the next game tick so CGangWars::Load
    // and the rest of the loading sequence can finish first.
    if (g_zoneLoadHook)
        g_zoneLoadHook->unsafe_ccall();

    // Resolve the current arrays immediately after a save load, before any
    // later game hook uses ZoneInfos/NavigationZones.
    RefreshZoneArrayPointers();

    // The game has just replaced the zone arrays. Drop any old dynamic-war
    // handles before the next game tick scans the restored data.
    Log("Save zone data restored: navigation=%d zoneinfos=%d mapzones=%d",
        TotalNavigationZones, TotalZoneInfos, TotalMapZones);
    DynamicWarManager::Get().OnGameSessionChanged();
    ZoneManager::Get().RequestRescan("CTheZones::Load");
}

void InstallZoneLoadHook()
{
    auto hook = safetyhook::InlineHook::create(
        reinterpret_cast<void*>(static_cast<uintptr_t>(0x5D2F40)),
        reinterpret_cast<void*>(&HookedZonesLoad));
    if (!hook)
    {
        g_rescanHookFailed = true;
        Log("ERROR failed to install CTheZones::Load hook (error=%d)",
            static_cast<int>(hook.error().type));
        return;
    }

    // Deliberately allocated for the process lifetime. Keeping hook objects
    // out of global constructors avoids static-initialisation-order problems:
    // this initializer runs inside the game process before some later
    // translation units' global objects would normally be constructed.
    g_zoneLoadHook = new safetyhook::InlineHook(std::move(*hook));
    Log("CTheZones::Load hook installed");
}
} // namespace

struct Plugin
{
    Plugin()
    {
        Log("Plugin initialized (build=%s %s)", __DATE__, __TIME__);
        InitRawGamePointers();

        ConfigManager::Get().Load();

        if (!OriginalWar::Install())
        {
            Log("ERROR original CJ war patches could not be installed; Enhanced systems will stay inactive");
            return;
        }

        if (!g_rescanHookFailed)
            InstallZoneLoadHook();

        InstallRadarGangOverlayHook();

        DynamicWarManager::Get().Initialize();

        plugin::Events::initGameEvent += [] {
            Log("Game session initialized");
            DynamicWarManager::Get().OnGameSessionChanged();
            ZoneManager::Get().RequestRescan("initGameEvent");
        };

        plugin::Events::restartGameEvent += [] {
            Log("Game restarted");
            DynamicWarManager::Get().OnGameSessionChanged();
            ZoneManager::Get().RequestRescan("restartGameEvent");
        };

        plugin::Events::drawRadarOverlayEvent += [] {
            // Fallback only if the direct overlay hook could not be installed.
            // The direct hook passes the real inMenu flag; the SDK event does
            // not expose it.
            if (!g_radarGangOverlayHook)
                RadarManager::DrawDynamicWarOverlay(false);
        };

        plugin::Events::gameProcessEvent += [] {
            static uint32_t nextCheck = 0;
            const uint32_t now = CTimer::m_snTimeInMilliseconds;

            if (nextCheck == 0 || now >= nextCheck)
            {
                nextCheck = now + 2000;

                if (FindPlayerPed())
                {
                    auto& zones = ZoneManager::Get();
                    const bool forced = zones.IsRescanPending();
                    const char* reason = forced ? zones.PendingReason().c_str() : "periodic";

                    if (forced)
                    {
                        zones.Scan(reason, true);
                    }
                    else if (!DynamicWarManager::Get().IsBusy())
                    {
                        // Fingerprint-based, O(n) only, and never per-frame.
                        // Full ownership/adjacency rebuilds happen only when
                        // the zone data actually changed.
                        zones.Scan(reason, false);
                    }
                }
            }

            DynamicWarManager::Get().Process();
        };
    }
} gPlugin;

} // namespace exgw
