#pragma once

#include <cstddef>
#include <cstdint>

namespace exgw
{

// This layout is read directly by the original ExGangWars code patches. Keep
// it 8-byte packed: game code uses a scale of 8 and fixed offsets 1 and 4.
struct GangPatchInfo
{
    bool canFightWith : 1;
    bool showOnMap : 1;
    uint8_t red;
    uint8_t green;
    uint8_t blue;
    uint32_t attackBlip;
};
static_assert(sizeof(GangPatchInfo) == 8, "GangPatchInfo must remain 8 bytes for game patches");
static_assert(offsetof(GangPatchInfo, red) == 1, "GangPatchInfo colour offset changed");
static_assert(offsetof(GangPatchInfo, attackBlip) == 4, "GangPatchInfo blip offset changed");

extern GangPatchInfo g_gangPatchInfo[10];

class OriginalWar
{
public:
    static bool Install();
    static void SyncFromConfig();

    static bool IsCJWarActive();
    static bool IsInstallSupported();

    // Called from the game's 0x572440 hook by the patched code itself.
    static void RefreshMapColours();
    static void RefreshTerritoryStats();

    static bool BlockNewCJWarStart(bool block);
    static bool IsNewCJWarBlocked();
};

} // namespace exgw
