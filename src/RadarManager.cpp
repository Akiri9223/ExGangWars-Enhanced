#include "RadarManager.h"

#include "BattleManager.h"
#include "Config.h"
#include "Log.h"

#include <windows.h>

#include <algorithm>
#include <cmath>

#include "CGangWars.h"
#include "CRadar.h"
#include "CRect.h"
#include "CTimer.h"
#include "ZoneManager.h"

namespace exgw
{

CRGBA RadarManager::GetGangColour(int gang, uint8_t alpha)
{
    const auto& config = ConfigManager::Get();
    if (gang < 0 || gang >= kNumGangs || !config.gangs[gang].showOnMap)
        return CRGBA(0, 0, 0, 0);
    return CRGBA(config.gangs[gang].r, config.gangs[gang].g, config.gangs[gang].b, alpha);
}

bool RadarManager::CanGangShowOnMap(int gang)
{
    return ConfigManager::Get().IsGangColorVisible(gang);
}

void RadarManager::UpdateInfoColour(int infoIndex, RawZoneInfo& info, bool disableColours)
{
    const auto& config = ConfigManager::Get();

    uint32_t totalDensity = 0;
    uint32_t red = 0, green = 0, blue = 0;

    for (int gang = 0; gang < kNumGangs; ++gang)
    {
        if (!config.gangs[gang].showOnMap)
            continue;

        const uint32_t density = info.gangStrength[gang];
        totalDensity += density;
        red += static_cast<uint32_t>(config.gangs[gang].r) * density;
        green += static_cast<uint32_t>(config.gangs[gang].g) * density;
        blue += static_cast<uint32_t>(config.gangs[gang].b) * density;
    }

    const ZoneManager& zones = ZoneManager::Get();
    const bool classificationKnown =
        zones.IsReady() && zones.IsKnownInfoIndex(infoIndex);
    const bool enhancedZoneAllowed =
        !classificationKnown || zones.IsEnabledInfoIndex(infoIndex);
    const bool canStartWar = enhancedZoneAllowed &&
        CGangWars::CanPlayerStartAGangWarHere(reinterpret_cast<CZoneInfo*>(&info));
    const bool useColour = totalDensity != 0 && !disableColours && canStartWar;

    // RadarMode bit 0 is the original game's "use gang colour" flag.
    // bit 1 is used by the original CJ war for flashing.
    info.SetRadarMode(useColour ? 1 : 0);

    const uint32_t densityForAlpha = std::max<uint32_t>(1, totalDensity);
    uint8_t alpha = static_cast<uint8_t>(std::min<uint32_t>(120, 3 * totalDensity));
    if (totalDensity != 0)
        alpha = std::max<uint8_t>(55, alpha);

    info.r = static_cast<uint8_t>(red / densityForAlpha);
    info.g = static_cast<uint8_t>(green / densityForAlpha);
    info.b = static_cast<uint8_t>(blue / densityForAlpha);
    info.a = alpha;
}

void RadarManager::FillZonesWithGangColours(bool disableColours)
{
    const int count = std::clamp<int>(TotalZoneInfos, 0, GetZoneArrayCapacity());
    for (int i = 0; i < count; ++i)
        UpdateInfoColour(i, ZoneInfos[i], disableColours);
}

void RadarManager::DrawDynamicWarOverlay(bool inMenu)
{
    auto& zones = ZoneManager::Get();
    if (!zones.IsReady())
        return;

    // Use real time so the pulse keeps animating while the pause-menu map is
    // open. The game timer can be paused by the front-end menu.
    const uint32_t now = static_cast<uint32_t>(GetTickCount());
    const bool originalOverlayActive = CGangWars::bGangWarsActive;

    for (const auto& zone : zones.Zones())
    {
        if (!zone.isGangTerritory)
            continue;

        // When the original gang-war overlay is inactive, draw all Enhanced
        // territories ourselves so ownership colours are always visible. When
        // it is active, the original overlay draws the static colours and only
        // dynamic war zones need the extra independent pulse.
        if (!zone.dynamicWarActive && originalOverlayActive)
            continue;

        CRGBA color;
        if (zone.dynamicWarActive)
        {
            // The war zone pulses in the defending owner's colour. The pulse
            // is independent of the original CJ gang-war RadarMode state.
            const float wave = static_cast<float>(now % 1024u) / 1024.0f;
            const float pulse = 0.5f + 0.5f * std::sin(wave * 6.28318530718f);
            const uint8_t alpha = static_cast<uint8_t>(60.0f + 170.0f * pulse);
            color = GetGangColour(zone.ownerGang, alpha);
            if (color.a == 0)
                color = CRGBA(220, 220, 220, alpha);
        }
        else
        {
            if (zone.zoneInfoIndex < 0 || zone.zoneInfoIndex >= TotalZoneInfos)
                continue;
            const RawZoneInfo& info = ZoneInfos[zone.zoneInfoIndex];
            if (info.a == 0)
                continue;
            color = CRGBA(info.r, info.g, info.b, info.a);
        }

        CRadar::DrawAreaOnRadar(
            CRect(static_cast<float>(zone.x1), static_cast<float>(zone.y1),
                  static_cast<float>(zone.x2), static_cast<float>(zone.y2)),
            color, inMenu);
    }

    // Battle NPC markers are drawn directly instead of using CRadar blip
    // traces, whose shared 175-slot pool was exhausted by high NPC counts.
    BattleManager::Get().DrawRadarMarkers();
}

} // namespace exgw
