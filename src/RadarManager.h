#pragma once

#include "GameTypes.h"
#include "CRGBA.h"

namespace exgw
{

class RadarManager
{
public:
    static void FillZonesWithGangColours(bool disableColours);
    static void DrawDynamicWarOverlay(bool inMenu);
    static CRGBA GetGangColour(int gang, uint8_t alpha = 255);
    static bool CanGangShowOnMap(int gang);
    static void UpdateInfoColour(int infoIndex, RawZoneInfo& info, bool disableColours);
};

} // namespace exgw
