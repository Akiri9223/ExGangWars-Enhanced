#include "GameTypes.h"

#include "CTheZones.h"

#include <algorithm>

namespace exgw
{

// GTA:SA 1.0 US (verified against the original 1.0 US executable layout and
// gta-reversed's TheZones.h). The Plugin-SDK names for these fields are
// misleading: its "ZoneInfoArray" is NavigationZoneArray and its
// "MapZoneArray" is ZoneInfoArray.
int16_t&     TotalNavigationZones = *reinterpret_cast<int16_t*>(0xBA3794);
RawZone*     NavigationZones      = reinterpret_cast<RawZone*>(0xBA3798);
int16_t&     TotalZoneInfos       = *reinterpret_cast<int16_t*>(0xBA1DE8);
RawZoneInfo* ZoneInfos            = reinterpret_cast<RawZoneInfo*>(0xBA1DF0);
int16_t&     TotalMapZones        = *reinterpret_cast<int16_t*>(0xBA1900);
RawZone*     MapZones             = reinterpret_cast<RawZone*>(0xBA1908);

int GetZoneArrayCapacity()
{
    // fastman92 Limit Adjuster rewrites the immediate of this mov ecx, 380
    // instruction to its configured Navigation zones limit. The same count is
    // used for both NavigationZoneArray and ZoneInfoArray.
    const auto* instruction = reinterpret_cast<const uint8_t*>(0x572679);
    if (instruction[0] == 0xB9)
    {
        const uint32_t value = *reinterpret_cast<const uint32_t*>(instruction + 1);
        if (value >= static_cast<uint32_t>(kMaxNavigationZones) && value <= 32767u)
            return static_cast<int>(value);
    }
    return kMaxNavigationZones;
}

void RefreshZoneArrayPointers()
{
    if (CZone* navigationBase = CTheZones::GetInfoZone(0))
        NavigationZones = reinterpret_cast<RawZone*>(navigationBase);

    const int capacity = GetZoneArrayCapacity();
    const int navCount = std::clamp(static_cast<int>(TotalNavigationZones), 0, capacity);
    if (NavigationZones == nullptr || navCount <= 1)
        return;

    // There is no public by-index getter for CZoneInfo. Ask the game for the
    // info of a real zone, then subtract that zone's info index to recover the
    // base of the possibly relocated ZoneInfoArray.
    for (int i = 1; i < navCount; ++i)
    {
        const RawZone& zone = NavigationZones[i];
        if (zone.type > 1)
            continue;

        CVector point;
        point.x = (static_cast<float>(zone.x1) + static_cast<float>(zone.x2)) * 0.5f;
        point.y = (static_cast<float>(zone.y1) + static_cast<float>(zone.y2)) * 0.5f;
        point.z = (static_cast<float>(zone.z1) + static_cast<float>(zone.z2)) * 0.5f;

        CZone* outZone = nullptr;
        CZoneInfo* info = CTheZones::GetZoneInfo(&point, &outZone);
        if (info == nullptr || outZone == nullptr)
            continue;

        const auto* outRaw = reinterpret_cast<const RawZone*>(outZone);
        const int infoIndex = static_cast<int>(outRaw->zoneInfoIndex);
        if (infoIndex < 0 || infoIndex >= capacity)
            continue;

        ZoneInfos = reinterpret_cast<RawZoneInfo*>(info) - infoIndex;
        return;
    }
}

void InitRawGamePointers()
{
    // Initialised at compile time; kept as a function so startup order is explicit.
}

} // namespace exgw
