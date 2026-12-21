#pragma once

#include <cstdint>

namespace exgw
{

constexpr int kMaxNavigationZones = 380;
constexpr int kMaxMapZones = 39;
constexpr int kMaxZoneInfos = 380;
constexpr int kNumGangs = 10;

// GTA:SA 1.0 US CZone layout is 0x20 bytes. The CZone declaration in the
// current Plugin-SDK headers is stale for SA and is deliberately not used.
struct RawZone
{
    char     infoLabel[8];
    char     textLabel[8];
    int16_t  x1, y1, z1;
    int16_t  x2, y2, z2;
    uint16_t zoneInfoIndex;
    uint8_t  type;
    uint8_t  level;
};
static_assert(sizeof(RawZone) == 0x20, "RawZone layout must match GTA:SA CZone");

// GTA:SA CZoneInfo layout is 0x11 bytes.
// flags: bits 0-4 population type, bits 5-6 RadarMode, bit 7 IsNoCops.
struct RawZoneInfo
{
    uint8_t gangStrength[kNumGangs];
    uint8_t dealerStrength;
    uint8_t r, g, b, a;
    uint8_t flags;
    uint8_t populationRace;

    uint8_t GetRadarMode() const { return (flags >> 5) & 3u; }
    void SetRadarMode(uint8_t mode)
    {
        flags = static_cast<uint8_t>((flags & ~(3u << 5)) | ((mode & 3u) << 5));
    }
    bool HasAnyGangStrength() const
    {
        for (uint8_t strength : gangStrength)
        {
            if (strength != 0)
                return true;
        }
        return false;
    }
};
static_assert(sizeof(RawZoneInfo) == 0x11, "RawZoneInfo layout must match GTA:SA CZoneInfo");

extern int16_t&     TotalNavigationZones;
extern RawZone*     NavigationZones;
extern int16_t&     TotalZoneInfos;
extern RawZoneInfo* ZoneInfos;
extern int16_t&     TotalMapZones;
extern RawZone*     MapZones;

// Reads the NavigationZone/ZoneInfo capacity currently patched into the game.
// Without a zone limit adjuster this is the original 380.
int GetZoneArrayCapacity();

// Resolves the current NavigationZone and ZoneInfo array bases through the
// game's own accessors. FLA patches those accessors after relocating the arrays.
void RefreshZoneArrayPointers();

void InitRawGamePointers();

} // namespace exgw
