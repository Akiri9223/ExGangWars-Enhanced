#include "GameTypes.h"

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

void InitRawGamePointers()
{
    // Initialised at compile time; kept as a function so startup order is explicit.
}

} // namespace exgw
